"""Replay device queues. Predicted start times are never used for sleeping."""
import copy
from concurrent.futures import ThreadPoolExecutor
import random
import statistics
import time
from datetime import datetime, timezone
import torch
from models import apply_op, digest, fused


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def validate(graph, plan, variant, mode):
    ids = {n['id']:n for n in graph['nodes']}
    redirects = {bn:c for c,bn in variant['folds'].items()}
    for bn,c in redirects.items():
        require(ids[bn]['op']=='BatchNorm2d' and ids[c]['op']=='Conv2d'
                and ids[bn]['inputs']==[c] and ids[bn]['attrs']['foldable']
                and sum(n['inputs'].count(c) for n in ids.values())==1,'invalid fold')
    expected = {k:[redirects.get(i,i) for i in n['inputs']] for k,n in ids.items() if k not in redirects}
    require(expected==variant['inputs'] and variant['output']==redirects.get(graph['output'], graph['output']),
            'invalid call references')
    members, alloc = plan['members'], plan['allocation']
    require(len(members)==len(alloc) and not members[0] and not members[-1] and alloc[0]==alloc[-1]==0,
            'invalid graph boundary')
    require(all(members[1:-1]) and sorted(sum(members,[]))==sorted(expected),'missing or repeated call')
    owner = {graph['input']:0}
    edges = set()
    for i,group in enumerate(members):
        for call in group:
            for arg in expected[call]:
                require(arg in owner,'graph cycle')
                if owner[arg]!=i:
                    edges.add((owner[arg],i))
            owner[call]=i
    edges.add((owner[variant['output']],len(alloc)-1))
    seen, copies = set(),set()
    queues = [[] for _ in plan['queues']]
    for i,p,d,start,end in plan[mode]['events']:
        require(0<=i<len(alloc) and d==alloc[i] and d in (0,1) and 0<=start<=end,'bad task')
        if p>=0:
            require((p,i) in edges and p in seen and i not in seen and alloc[p]!=d
                    and (p,i) not in copies,'invalid copy')
            copies.add((p,i))
        else:
            require(i not in seen and all(a in seen and (alloc[a]==d or (a,i) in copies)
                    for a,b in edges if b==i),'invalid queue or dependency')
            queues[d].append(i)
            seen.add(i)
    require(queues==plan['queues'] and len(seen)==len(alloc),'incomplete device queue')
    return owner


class Replay:
    def __init__(self,graph,modules,x,plan,v,mode,pool,cache):
        self.plan,self.mode,self.pool = plan,mode,pool
        self.owner = validate(graph,plan,v,mode)
        self.x,self.input,self.out = x, graph['input'],v['output']
        self.calls = {n['id']:n for n in graph['nodes']}
        self.inputs = v['inputs']
        self.alloc = plan['allocation']
        self.gpu = 1 in self.alloc
        self.mixed = self.gpu and 0 in self.alloc[1:-1]
        self.modules = {}
        for name,idx in self.owner.items():
            if name not in modules:
                continue
            bn = v['folds'].get(name)
            dev = 'cuda' if self.alloc[idx] else 'cpu'
            key = (self.calls[name]['ref'],bn,dev)
            if key not in cache:
                module = fused(modules,name,bn) if bn else copy.deepcopy(modules[name])
                cache[key] = module.eval().to(dev)
            self.modules[name] = cache[key]
        self.buffers = {}
        self.events = plan[mode]['events']
        if self.gpu:
            self.compute = torch.cuda.Stream()
            self.links = [torch.cuda.Stream(),torch.cuda.Stream()] if mode=='overlap' else [self.compute]*2
            for i,p,d,_,_ in self.events:
                if p<0:
                    continue
                shape = x.shape if p==0 else self.calls[plan['members'][p][-1]]['shape']
                host = torch.empty(shape,dtype=x.dtype,pin_memory=True)
                self.buffers[p,i] = (host,torch.empty_like(host,device='cuda') if d else None)
            torch.cuda.synchronize()

    @torch.inference_mode()
    def run(self, trace=False, inspect=None):
        members = self.plan['members']
        values = {self.input:self.x}
        futures,done,copied = {},{},{}
        cpu_trace,gpu_trace = [],[]
        if trace and self.gpu:
            zero = torch.cuda.Event(enable_timing=True)
            zero.record()
            zero.synchronize()
        origin = time.perf_counter_ns()

        def resolve(name,i):
            p = self.owner[name]
            if self.alloc[p]==self.alloc[i]:
                return values[name]
            h,g = self.buffers[p,i]
            if self.alloc[i]:
                return g
            copied[p,i].synchronize()
            return h

        def perform(i):
            if i==len(members)-1:
                return resolve(self.out,i)
            for call in members[i]:
                args = [resolve(name,i) for name in self.inputs[call]]
                values[call] = apply_op(self.calls[call],args,self.modules)
                if inspect is not None:
                    inspect[call]=values[call].detach().cpu().clone()
            return None

        @torch.inference_mode()
        def cpu(i):
            a = time.perf_counter_ns()
            result=perform(i)
            if trace and members[i]:
                cpu_trace.append([i,-1,0,(a-origin)/1e6,(time.perf_counter_ns()-origin)/1e6])
            return result

        result=None
        for i,p,d,_,_ in self.events:
            if p<0 and d==0:
                if not i:
                    continue
                if self.mixed:
                    futures[i]=self.pool.submit(cpu,i)
                else:
                    result=cpu(i)
                continue
            stream = self.compute if p<0 else self.links[d]
            if p>=0 and d and p in futures:
                futures[p].result()
            with torch.cuda.stream(stream):
                if p>=0:
                    host,gpu=self.buffers[p,i]
                    if d:
                        host.copy_(values[self.input if not p else members[p][-1]])
                    else:
                        stream.wait_event(done[p])
                else:
                    for a in members[i]:
                        for name in self.inputs[a]:
                            src=self.owner[name]
                            if self.alloc[src]!=d:
                                stream.wait_event(copied[src,i])
                if trace:
                    begin = torch.cuda.Event(enable_timing=True)
                    begin.record(stream)
                if p>=0:
                    if d:
                        gpu.copy_(host,non_blocking=True)
                    else:
                        host.copy_(values[members[p][-1]],non_blocking=True)
                else:
                    perform(i)
                end = torch.cuda.Event(enable_timing=trace)
                end.record(stream)
                if p>=0:
                    copied[p,i]=end
                else:
                    done[i]=end
                if trace:
                    gpu_trace.append((i,p,d,begin,end))
        for idx,f in futures.items():
            value=f.result()
            if idx==len(members)-1:
                result=value
        if self.gpu:
            torch.cuda.synchronize()
        line=cpu_trace
        if trace:
            for i,p,d,a,b in gpu_trace:
                line.append([i,p,d,zero.elapsed_time(a),zero.elapsed_time(b)])
        return result,sorted(line,key=lambda e:e[3])


def check_output(out,reference):
    require(out.shape==reference.shape and out.dtype==reference.dtype,'output shape or type')
    require(bool(torch.isfinite(out).all()),'non-finite output')
    torch.testing.assert_close(out,reference,rtol=1e-3,atol=1e-4)
    return (out-reference).abs().max().item()


def interval(samples):
    rng=random.Random(2026)
    values=sorted(statistics.median(rng.choices(samples,k=len(samples))) for _ in range(2000))
    return [values[49],values[1949]]


def evaluate(graph, modules, x, reference, plans, profile, options):
    started=datetime.now(timezone.utc).isoformat()
    require(plans['version']==1 and plans['graph_id']==graph['graph_id'] and
            plans['profile_id']==profile['profile_id'],'experiment id mismatch')
    require(profile['profile_id']==digest({k:v for k,v in profile.items() if k!='profile_id'}),'modified profile')
    rows,active,cache,signatures=[],[],{},{}
    with ThreadPoolExecutor(max_workers=1) as pool:
        for p in plans['plans']:
            v=plans['variants'][p['variant']]
            base=p['policy'] in ('CPU','GPU')
            for mode in (['sync'] if base else ['sync','overlap']):
                row=dict(id=p['id'],mode=mode,predicted=p[mode]['ms'],samples=[])
                rows.append(row)
                try:
                    runner=Replay(graph,modules,x,p,v,mode,pool,cache)
                    y,_=runner.run()
                    row['max_error']=check_output(y,reference)
                    sig=digest([p['variant'],[sum((p['members'][i] for i in q),[]) for q in p['queues']],mode])
                    row['equivalent']=signatures.setdefault(sig,p['id'])
                    active.append((runner,row))
                except Exception as e:
                    row['error']=str(e)
                    print(p['id'],mode,e)
        rng=random.Random(2026)
        for idx in range(-options.warmup,options.repeat):
            rng.shuffle(active)
            for runner,row in active:
                if 'error' in row:
                    continue
                try:
                    if runner.gpu:
                        torch.cuda.synchronize()
                    start=time.perf_counter_ns()
                    y,_=runner.run()
                    elapsed=(time.perf_counter_ns()-start)/1e6
                    if idx>=0:
                        row['samples'].append(elapsed)
                    if idx==options.repeat-1:
                        check_output(y,reference)
                except Exception as e:
                    row['error']=str(e)
        for runner,row in active:
            if 'error' in row:
                continue
            times=row['samples']
            median=statistics.median(times)
            _,line=runner.run(trace=True)
            row.update(median=median,p95=sorted(times)[(len(times)*95+99)//100-1],events=line,
                       abs_ms=abs(row['predicted']-median),relative=abs(row['predicted']/median-1))
            row['stream_overlap_ms']=sum(max(0,min(e[4],c[4])-max(e[3],c[3]))
                for e in line if e[1]>=0 for c in line if c[1]<0 and c[2]==1)
            print(row['id'],row['mode'],round(median,4),flush=True)
    valid={(r['id'],r['mode']):r for r in rows if 'error' not in r}
    pairs=[]
    for (pid,mode),r in valid.items():
        variant=pid.split('-')[0]
        base=[v['median'] for (k,m),v in valid.items() if k in (variant+'-op-CPU',variant+'-op-GPU')]
        if base:
            r['speedup']=min(base)/r['median']
        other=pid.replace('-EFT','-HEFT')
        for key,kind in [((pid,'overlap'),'transfer'),((other,mode),'policy')]:
            if key not in valid or key==(pid,mode):
                continue
            b=valid[key]
            delta=[i-j for i,j in zip(r['samples'],b['samples'])]
            lo,hi=interval(delta)
            pairs.append(dict(kind=kind,id=pid,mode=mode,delta=statistics.median(delta),ci=[lo,hi],
                correct=None if lo<=0<=hi else (r['predicted']-b['predicted'])*statistics.median(delta)>0))
    for r in rows:
        plan=next(p for p in plans['plans'] if p['id']==r['id'])
        r['queues']=plan['queues']
        r['members']=plan['members']
    return dict(version=1,started_utc=started,graph_id=graph['graph_id'],profile_id=profile['profile_id'],
                plan_digest=digest(plans),rows=rows,pairs=pairs,warmup=options.warmup,repeat=options.repeat,
                environment={k:v for k,v in profile.items() if k!='samples'})
