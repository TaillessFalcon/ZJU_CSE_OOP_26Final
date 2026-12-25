"""Independent measurements after the scheduler has frozen all plans."""
import copy
import json
import tempfile
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import torch
from models import apply_op, fused, digest
from calibrate import benchmark
from execute import Replay, check_output


def measure_ops(graph,modules,plans,devices):
    shapes={n['id']:n['shape'] for n in graph['nodes']}
    shapes[graph['input']]=graph['shape']
    nodes={n['id']:n for n in graph['nodes']}
    cache={}
    result=[]
    for variant,v in plans['variants'].items():
        for estimate in v['costs']:
            name=estimate['id']
            n=nodes[name]
            bn=v['folds'].get(name)
            dims=[shapes[k] for k in v['inputs'][name]]
            key=digest([n['op'],dims,n['shape'],n['attrs'],bool(bn)])
            if key in cache:
                continue
            cache[key]=True
            for dev,pred in zip(devices,estimate['ms']):
                module=fused(modules,name,bn) if bn else modules.get(name)
                m={name:copy.deepcopy(module).to(dev)} if module is not None else {}
                args=[torch.randn(*s,device=dev) for s in dims]
                actual=benchmark(lambda:apply_op(n,args,m),dev=='cuda')
                result.append(dict(variant=variant,id=name,device=dev,hit=estimate['hit'],
                                   predicted=pred,actual=actual,relative=abs(pred/actual-1)))
    return result


def profile_split(graph,modules,x,plans,reference):
    """CUPTI kernel/memcpy intervals, separate from timed samples and event spans."""
    control=next((p for p in plans['plans'] if p['policy']=='control'),None)
    if control is None:
        return {}
    result={}
    with ThreadPoolExecutor(max_workers=1) as pool, tempfile.TemporaryDirectory() as tmp:
        for mode in ('sync','overlap'):
            r=Replay(graph,modules,x,control,plans['variants']['raw'],mode,pool,{})
            check_output(r.run()[0],reference)
            try:
                with torch.profiler.profile(activities=[torch.profiler.ProfilerActivity.CPU,
                                                       torch.profiler.ProfilerActivity.CUDA]) as prof:
                    r.run()
                path=Path(tmp)/'trace.json'
                prof.export_chrome_trace(str(path))
                events=json.loads(path.read_text(encoding='utf-8',errors='replace'))['traceEvents']
                kernels=[]
                copies=[]
                for e in events:
                    if e.get('cat') not in ('kernel','gpu_memcpy') or 'dur' not in e:
                        continue
                    start=e['ts']
                    (kernels if e['cat']=='kernel' else copies).append((start,start+e['dur']))
                if not kernels or not copies:
                    result[mode]=dict(error='CUDA activity records unavailable')
                    continue
                shared=sum(max(0,min(b,d)-max(a,c)) for a,b in kernels for c,d in copies)
                origin=min(kernels+copies)[0]
                def relative(spans):
                    return [[(a-origin)/1000,(b-origin)/1000] for a,b in spans]
                result[mode]=dict(kernels=relative(kernels),copies=relative(copies),overlap_ms=shared/1000)
            except Exception as e:
                result[mode]=dict(error=str(e))
    return result
