"""Generate the FX graph, run C++ scheduling and measure the frozen plans."""
import argparse
import json
import subprocess
from pathlib import Path
import torch
from models import capture, model_for
from calibrate import calibrate

ROOT = Path(__file__).resolve().parents[1]


def save(path, value):
    path.write_text(json.dumps(value, ensure_ascii=False, allow_nan=False, indent=1),encoding='utf-8')


@torch.inference_mode()
def experiment(name, options):
    size = options.size or (224 if name=='resnet18' else 56)
    where = ROOT/options.out/f'{name}_{size}'
    where.mkdir(parents=True, exist_ok=True)
    torch.manual_seed(2026)
    model, channels = model_for(name)
    model.eval()
    x = torch.randn(1, channels, size, size)
    graph, modules = capture(model,x,name)
    print(name, len(graph['nodes']), graph['graph_id'], flush=True)
    if not options.reuse:
        profile = calibrate(model,name,channels,[size*6//7,size*8//7],options.cpu_only)
        save(where/'profile.json', profile)
        save(where/'graph.json', graph)
    else:
        profile = json.loads((where/'profile.json').read_text(encoding='utf-8'))
        if graph != json.loads((where/'graph.json').read_text(encoding='utf-8')):
            raise ValueError('graph changed')
        if (profile['threads']!=options.threads or profile['torch']!=torch.__version__
                or (profile['gpu'] is None)!=options.cpu_only
                or (not options.cpu_only and profile['gpu']!=torch.cuda.get_device_name())):
            raise ValueError('recalibrate for this environment')
    if options.prepare:
        return
    from execute import evaluate
    exe = ROOT/'Scheduler.exe'
    subprocess.run([exe,'plan','--graph',where/'graph.json','--profile',where/'profile.json',
                    '--out',where],check=True)
    plans = json.loads((where/'plan.json').read_text(encoding='utf-8'))
    measurements = evaluate(graph,modules,x,model(x),plans,profile,options)
    from audit import measure_ops, profile_split
    measurements['operator_audit']=measure_ops(graph,modules,plans,profile['devices'])
    measurements['cupti']=profile_split(graph,modules,x,plans,model(x))
    save(where/'measurements.json', measurements)
    subprocess.run([exe,'report','--run',where],check=True)
    if any('error' in r for r in measurements['rows']):
        raise RuntimeError('failed checks, see measurements.json')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--models',nargs='+',default=['fire','branch','wide','deep','residual','resnet18'])
    parser.add_argument('--size',type=int)
    parser.add_argument('--out',default='runs')
    parser.add_argument('--prepare',action='store_true')
    parser.add_argument('--reuse',action='store_true')
    parser.add_argument('--cpu-only',action='store_true')
    parser.add_argument('--threads',type=int,default=4)
    parser.add_argument('--warmup',type=int,default=10)
    parser.add_argument('--repeat',type=int,default=30)
    opts = parser.parse_args()
    if opts.repeat<2 or opts.warmup<0 or (opts.size is not None and opts.size<14):
        parser.error('need >=2 samples, >=0 warmup, size >=14')
    torch.set_num_threads(opts.threads)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    for selected in opts.models:
        experiment(selected,opts)
