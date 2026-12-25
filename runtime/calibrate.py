"""Time individual kernels and pinned transfers, separately from whole graph validation."""
import copy
import os
import re
import subprocess
import platform
import statistics
import time
import torch
from models import apply_op, capture, digest, fused


def power_plan():
    if os.name != 'nt':
        return 'unrecorded'
    try:
        text=subprocess.check_output(['powercfg','/getactivescheme']).decode('mbcs',errors='replace')
    except (OSError,subprocess.CalledProcessError):
        return 'unrecorded'
    guid=re.search(r'[\da-fA-F]{8}-(?:[\da-fA-F]{4}-){3}[\da-fA-F]{12}',text)
    return text[guid.start():].strip() if guid else 'unrecorded'


def benchmark(fn, cuda, count=15):
    for _ in range(5):
        fn()
    samples = []
    if cuda:
        torch.cuda.synchronize()
        events = [torch.cuda.Event(enable_timing=True) for _ in range(count+1)]
        events[0].record()
        for event in events[1:]:
            fn()
            event.record()
        torch.cuda.synchronize()
        samples = [a.elapsed_time(b) for a,b in zip(events, events[1:])]
    else:
        for _ in range(count):
            start = time.perf_counter_ns()
            fn()
            samples.append((time.perf_counter_ns()-start)/1e6)
    return max(statistics.median(samples), 1e-6)


def calibrate(model, name, channels, sizes, cpu_only):
    devices = ['cpu'] if cpu_only else ['cpu', 'cuda']
    profile = dict(version=1, sizes=sizes, threads=torch.get_num_threads(), torch=str(torch.__version__),
                   cpu=platform.processor(), cuda=torch.version.cuda, devices=devices,
                   gpu=None if cpu_only else torch.cuda.get_device_name(), budget_mb=[4096,4096],
                   samples=[], links={}, power=power_plan(),
                   dtype='float32', layout='NCHW')
    seen = set()
    for size in sizes:
        graph, base = capture(model, torch.randn(1,channels,size,size), name)
        shape = {graph['input']:graph['shape']}
        nodes = {n['id']:n for n in graph['nodes']}
        variants = []
        for n in nodes.values():
            shape[n['id']] = n['shape']
            variants.append((n, None))
            parent = nodes.get(n['inputs'][0])
            if n['op']=='BatchNorm2d' and n['attrs']['foldable'] and parent and parent['op']=='Conv2d':
                conv = copy.deepcopy(parent)
                conv['attrs']['bias'] = True
                variants.append((conv, fused(base, parent['id'], n['id'])))
        for n, folded in variants:
            spec = dict(op=n['op'], attrs=n['attrs'], shape=n['shape'],
                        in_shapes=[shape[k] for k in n['inputs']])
            key = digest(spec)
            if key in seen:
                continue
            seen.add(key)
            ms = []
            for dev in devices:
                args = [torch.randn(*dims, device=dev) for dims in spec['in_shapes']]
                module = folded if folded is not None else base.get(n['id'])
                modules = {n['id']:copy.deepcopy(module).to(dev)} if module is not None else {}
                ms.append(benchmark(lambda: apply_op(n,args,modules), dev=='cuda'))
            profile['samples'].append(dict(spec, ms=ms))
    if not cpu_only:
        for direction in ('h2d', 'd2h'):
            points = []
            for nbytes in [4096,65536,262144,1048576,4194304,16777216]:
                h = torch.empty(nbytes,dtype=torch.uint8,pin_memory=True).zero_()
                d = torch.empty_like(h,device='cuda')
                dst, src = (d,h) if direction=='h2d' else (h,d)
                points.append([nbytes,benchmark(lambda: dst.copy_(src,non_blocking=True),True)])
            xs, ys = zip(*points)
            x, y = statistics.mean(xs), statistics.mean(ys)
            slope = max(sum((u-x)*(v-y) for u,v in points)/sum((u-x)**2 for u in xs),1e-12)
            profile['links'][direction] = dict(points=points,setup=max(0,y-x*slope),ms_byte=slope)
        h = torch.empty(2**21,dtype=torch.uint8,pin_memory=True)
        d = torch.empty_like(h,device='cuda')
        for name, dst, src in [('h2d',d,h),('d2h',h,d)]:
            profile['links'][name]['held_out'] = [h.numel(), benchmark(lambda: dst.copy_(src,non_blocking=True),True)]
    profile['profile_id'] = digest(profile)
    return profile
