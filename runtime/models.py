"""Static FP32 FX frontend. No tensors or executable code cross the JSON boundary."""
import copy
import hashlib
import json
import operator
import torch
from torch import nn, fx
from torch.fx.passes.shape_prop import ShapeProp
from torchvision.models import resnet18
from torchvision.models.squeezenet import Fire


class Branch(nn.Module):
    def __init__(self, channels=16, depth=2):
        super().__init__()
        self.left = nn.Sequential(nn.Conv2d(8, channels, 1), nn.ReLU())
        self.right = nn.Sequential(nn.Conv2d(8, 32, 3, padding=1), nn.ReLU(),
                                   *[nn.Conv2d(32, 32, 3, padding=1) for _ in range(depth)],
                                   nn.Conv2d(32, 16, 1))

    def forward(self, x):
        return torch.cat([self.left(x), self.right(x)], 1)


class Residual(nn.Module):
    def __init__(self):
        super().__init__()
        self.conv = nn.Conv2d(8, 8, 3, padding=1)
        self.relu = nn.ReLU()

    def forward(self, x):
        return self.relu(self.conv(self.relu(x)) + x)


def model_for(name):
    if name == 'resnet18':
        from torchvision.models import ResNet18_Weights
        from pathlib import Path
        cache = Path(torch.hub.get_dir())/'checkpoints'/'resnet18-f37072fd.pth'
        if not cache.exists():
            raise FileNotFoundError(f'Cache {ResNet18_Weights.DEFAULT.url} at {cache} first')
        model = resnet18(weights=None)
        model.load_state_dict(torch.load(cache, weights_only=True, map_location='cpu'))
        return model, 3
    if name == 'fire':
        return Fire(64, 16, 64, 64), 64
    if name == 'residual':
        return Residual(), 8
    if name in ('branch', 'wide', 'deep'):
        return Branch(64 if name == 'wide' else 16, 6 if name == 'deep' else 2), 8
    raise ValueError(name)


def digest(obj):
    return hashlib.sha256(json.dumps(obj, sort_keys=True).encode()).hexdigest()[:20]


def pair(x):
    return list(x) if isinstance(x, (list, tuple)) else [x, x]


def describe(m):
    attrs = {}
    if isinstance(m, (nn.Conv2d, nn.MaxPool2d)):
        if getattr(m, 'ceil_mode', False) or isinstance(m.padding, str):
            raise ValueError('only floor pooling and explicit padding supported')
        attrs = dict(kernel=pair(m.kernel_size), stride=pair(m.stride), padding=pair(m.padding),
                     dilation=pair(m.dilation))
    if isinstance(m, nn.Conv2d):
        attrs.update(groups=m.groups, bias=m.bias is not None, padding_mode=m.padding_mode)
    if isinstance(m, nn.BatchNorm2d):
        attrs.update(foldable=m.track_running_stats and m.running_mean is not None and not m.training,
                     eps=m.eps, affine=m.affine)
    if isinstance(m, nn.Linear):
        attrs.update(bias=m.bias is not None)
    if isinstance(m, nn.Flatten):
        attrs.update(start=m.start_dim, end=m.end_dim)
    if isinstance(m, nn.AdaptiveAvgPool2d):
        attrs.update(size=pair(m.output_size))
    return attrs


def capture(model, x, label):
    if x.ndim != 4 or x.dtype != torch.float32 or not x.is_contiguous():
        raise ValueError('expected contiguous NCHW FP32')
    gm = fx.symbolic_trace(copy.deepcopy(model).eval())
    gm.graph.eliminate_dead_code()
    gm.recompile()
    graph = dict(version=1, model=label, dtype='float32', layout='NCHW',
                 shape=list(x.shape), nodes=[])
    modules = {}
    for n in gm.graph.nodes:
        try:
            if n.op == 'placeholder':
                if 'input' in graph:
                    raise ValueError('expected one input')
                graph['input'] = n.name
                continue
            if n.op == 'output':
                graph['output'] = n.args[0].name
                continue
            ref, attrs, weight = '', {}, 0
            args = n.args
            if n.op == 'call_module':
                m = gm.get_submodule(n.target)
                if type(m) not in (nn.Conv2d, nn.BatchNorm2d, nn.ReLU, nn.MaxPool2d,
                                   nn.AdaptiveAvgPool2d, nn.Linear, nn.Flatten) or n.kwargs:
                    raise ValueError(type(m).__name__)
                if getattr(m, 'inplace', False):
                    src = args[0]
                    fresh = (src.op == 'call_module' and not isinstance(
                        gm.get_submodule(src.target), nn.Flatten)) or (
                        src.op == 'call_function' and src.target in (operator.add, torch.add, torch.cat))
                    if len(src.users) != 1 or not fresh:
                        raise ValueError('unsafe inplace alias')
                rule = type(m).__name__
                ref = n.target
                attrs = describe(m)
                weight = sum(t.numel()*t.element_size() for t in m.state_dict().values())
                modules[n.name] = nn.ReLU() if rule == 'ReLU' else m
            elif n.op == 'call_function' and n.target in (operator.add, torch.add) and not n.kwargs:
                rule = 'Add'
            elif n.op == 'call_function' and n.target is torch.cat and set(n.kwargs) <= {'dim'}:
                rule = 'Concat'
                attrs = dict(dim=n.kwargs.get('dim', args[1] if len(args)>1 else 0))
                args = args[0]
            elif n.op == 'call_function' and n.target is torch.flatten and set(n.kwargs) <= {'start_dim','end_dim'}:
                rule = 'Flatten'
                attrs = dict(start=n.kwargs.get('start_dim', args[1] if len(args)>1 else 0),
                             end=n.kwargs.get('end_dim', args[2] if len(args)>2 else -1))
                args = args[:1]
            else:
                raise ValueError(f'unsupported {n.op} {n.target}')
            graph['nodes'].append(dict(id=n.name, op=rule, inputs=[a.name for a in args],
                                       ref=ref, attrs=attrs, weight=weight))
        except Exception as err:
            raise ValueError(f'{n.name}: {err}') from err
    ShapeProp(gm).propagate(x)
    by_id = {n.name:n for n in gm.graph.nodes}
    for node in graph['nodes']:
        meta = by_id[node['id']].meta['tensor_meta']
        if meta.dtype != torch.float32 or meta.memory_format != torch.contiguous_format:
            raise ValueError(f"{node['id']}: non-contiguous or non-FP32")
        node['shape'] = list(meta.shape)
    graph['graph_id'] = digest(graph)
    return graph, modules


def apply_op(node, args, modules):
    kind, a = node['op'], node['attrs']
    if kind == 'Add':
        return args[0] + args[1]
    if kind == 'Concat':
        return torch.cat(args, a['dim'])
    if kind == 'Flatten':
        return torch.flatten(args[0], a['start'], a['end'])
    return modules[node['id']](*args)


def fused(modules, conv, bn):
    return torch.nn.utils.fuse_conv_bn_eval(modules[conv], modules[bn])
