"""Python 3.9+ standard library. Run from any folder, including paths with spaces."""
import argparse
import csv
import hashlib
import io
import json
import math
import platform
import shutil
import statistics
import subprocess
import tempfile
import zipfile
from collections import defaultdict
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FLAGS = ['-std=c++11', '-O2', '-static', '-Wall', '-Wextra']
SOURCES = ['experiments/benchmark.cpp', 'src/Graph.cpp', 'src/Simulator.cpp', 'src/Scheduler.cpp']
DEPENDENCIES = SOURCES + ['src/Graph.h', 'src/Simulator.h', 'src/Scheduler.h', 'src/Rerank.h']
POLICIES = ['Load', 'EFT', 'LTF-Load', 'LTF-EFT', 'CP-Load', 'CP-EFT', 'EFT-gap', 'HEFT']
FAMILIES = ['chain', 'fork', 'diamond', 'residual', 'network', 'random']
DIMS = ['family', 'n', 'seed', 'devices', 'speed_ratio', 'bandwidth']
METRICS = ['latency_ms', 'speedup', 'utilization', 'gap_lower', 'gap_opt', 'solve_us']
EPS = 1e-8


def digest(data):
    return hashlib.sha256(data).hexdigest()


def source_hashes():
    return {name: digest((ROOT / name).read_bytes().replace(b'\r\n', b'\n')) for name in DEPENDENCIES}


def check(ok, message):
    if not ok:
        raise ValueError(message)


def analyze(raw):
    groups = defaultdict(list)
    reader = csv.DictReader(io.StringIO(raw.decode('ascii')))
    for row in reader:
        if None in row or None in row.values():
            raise ValueError('Malformed raw CSV')
        groups[int(row['case']), row['policy']].append(row)
    check(len(groups) == 2034 * 8, 'incomplete configuration grid')
    cases = []
    for cid in range(1, 2035):
        ref = groups[cid, 'EFT'][0]
        dims = [ref[k] for k in DIMS]
        metrics = []
        for policy in POLICIES:
            rows = groups[cid, policy]
            check(sorted(r['repeat'] for r in rows) == ['1', '2', '3'], 'missing repeat')
            row = rows[0]
            check([row[k] for k in DIMS] == dims, 'unpaired comparison')
            for k in row:
                if k not in ('solve_us', 'repeat'):
                    check(all(r[k] == row[k] for r in rows), f'non-deterministic result {cid}/{policy}/{k}')
            row = row.copy()
            times = [float(r['solve_us']) for r in rows]
            check(all(t >= 0 and math.isfinite(t) for t in times), 'invalid timing')
            row['solve_us'] = statistics.median(times)
            ms, lb = float(row['latency_ms']), float(row['lower_ms'])
            check(0 < lb <= ms + EPS, 'invalid bound')
            check(abs(float(row['serial_ms']) / ms - float(row['speedup'])) < EPS, 'speedup')
            check(abs(ms / lb - 1 - float(row['gap_lower'])) < EPS, 'lower bound gap')
            util = list(map(float, row['device_util'].split('|')))
            check(len(util) == int(row['devices']) and all(0 <= u <= 1 + EPS for u in util)
                  and abs(statistics.mean(util) - float(row['utilization'])) < EPS, 'utilization')
            if row['n'] == '5':
                optimum = float(row['optimum_ms'])
                check(lb <= optimum + EPS and optimum <= ms + EPS and
                      abs(ms / optimum - 1 - float(row['gap_opt'])) < EPS, 'exact gap')
            else:
                check(not row['optimum_ms'] and not row['gap_opt'], 'unexpected exact value')
            metrics.append([float(row[k]) if row[k] != '' else None for k in METRICS])
        cases.append([cid, dims[0], *map(float, dims[1:]), metrics])
    target = {(f, n, seed, m, ratio, bw)
              for f in FAMILIES for seed in (2026, 2027, 2028) for n in (5, 10, 20, 50, 100)
              for m in ((2,) if n == 5 else (1, 2, 4, 8))
              for ratio in ((2,) if n == 5 else ((1,) if m == 1 else (1, 2, 4)))
              for bw in ((2,) if n == 5 or m == 1 else (0.5, 2, 8))}
    check({tuple(c[1:7]) for c in cases} == target, 'missing grid cell')
    return cases


def summary(cases):
    output = io.StringIO()
    writer = csv.writer(output, lineterminator='\n')
    writer.writerow(['cohort', 'family', 'policy', 'cases', 'wins_vs_EFT', 'ties_vs_EFT',
                     'losses_vs_EFT', 'median_ms', 'median_speedup', 'median_utilization',
                     'median_gap_lower', 'median_gap_opt', 'median_solve_us'])
    for exact in (False, True):
        for family in ['all'] + FAMILIES:
            subset = [c for c in cases if (c[2] == 5) == exact and family in ('all', c[1])]
            for index, policy in enumerate(POLICIES):
                delta = [c[7][1][0] - c[7][index][0] for c in subset]
                medians = [statistics.median(v) if v[0] is not None else ''
                           for v in zip(*(c[7][index] for c in subset))]
                writer.writerow(['exact' if exact else 'sweep', family, policy, len(subset),
                                 sum(x > EPS for x in delta), sum(abs(x) <= EPS for x in delta),
                                 sum(x < -EPS for x in delta), *medians])
    return output.getvalue().encode('ascii')


def page(cases):
    data = json.dumps([POLICIES, cases], separators=(',', ':'))
    return (ROOT / 'experiments/dashboard.html').read_text(encoding='utf-8').replace(
        '/*RESULTS*/null', data).encode('utf-8')


def pack(out, work, compiler, started):
    raw = (work / 'raw.csv').read_bytes()
    cases = analyze(raw)
    inputs = sorted((work / 'graphs').glob('*.txt'))
    check(len(inputs) == 90, 'graph archive incomplete')
    out.mkdir(parents=True, exist_ok=False)
    hashes = {}
    with zipfile.ZipFile(out / 'measurements.zip', 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for file in [work / 'raw.csv', *inputs]:
            name = file.relative_to(work).as_posix()
            content = file.read_bytes()
            hashes[name] = digest(content)
            z.writestr(name, content)
    (out / 'summary.csv').write_bytes(summary(cases))
    (out / 'index.html').write_bytes(page(cases))
    report = dict(schema=1, start_utc=started, finish_utc=datetime.now(timezone.utc).isoformat(),
                  compiler=compiler, flags=FLAGS, sources=source_hashes(),
                  platform=platform.system(), machine=platform.machine(), python=platform.python_version(),
                  graph_seeds=[2026, 2027, 2028], configurations=len(cases), policies=POLICIES,
                  repeats=3, raw_rows=len(cases)*len(POLICIES)*3, tie_tolerance_ms=EPS,
                  archive_sha256=hashes,
                  files={f.name: digest(f.read_bytes()) for f in sorted(out.iterdir())})
    (out / 'manifest.json').write_bytes((json.dumps(report, indent=2) + '\n').encode())


def audit_schedules(z):
    """Reconstruct execution using the archived graphs, without invoking the C++ simulator."""
    graphs = {}
    for name in z.namelist():
        if not name.startswith('graphs/'):
            continue
        nodes = []
        for line in z.read(name).decode('ascii').splitlines():
            t = line.split()
            if t[0] == 'OP':
                check(t[1] == 'n' + str(len(nodes)), 'graph node order')
                parents = sorted({int(x[1:]) for x in t[3:5] if x != 'x'})
                nodes.append((parents, float(t[5]), int(t[6]) * int(t[7]) / 1e6))
        graphs[name] = nodes
    for row in csv.DictReader(io.StringIO(z.read('raw.csv').decode('ascii'))):
        if row['repeat'] != '1':
            continue
        nodes = graphs['graphs/{family}-{n}-{seed}.txt'.format(**row)]
        n, m = int(row['n']), int(row['devices'])
        bw, ratio = float(row['bandwidth']), float(row['speed_ratio'])
        speeds = [1 + (ratio-1)*d/max(1, m-1) for d in range(m)]
        alloc = list(map(int, row['allocation']))
        order = list(map(int, row['priority_order'].split('|'))) if row['priority_order'] else list(range(n))
        check(len(nodes) == len(alloc) == n and sorted(order) == list(range(n)), 'missing task')
        end, traffic = {}, 0
        slots = [[] for _ in speeds]
        load = [0] * m
        for i in order:
            d = alloc[i]
            parents, cost, _ = nodes[i]
            start = 0
            for p in parents:
                delay = 0 if alloc[p] == d else nodes[p][2] / bw
                start = max(start, end[p] + delay)
                traffic += delay
            duration = cost / speeds[d]
            if row['policy'] in ('HEFT', 'EFT-gap'):
                for a, b in slots[d]:
                    if start + duration <= a:
                        break
                    start = max(start, b)
            elif slots[d]:
                start = max(start, slots[d][-1][1])
            end[i] = start + duration
            slots[d].append((start, end[i]))
            slots[d].sort()
            load[d] += duration
        ms = max(end.values())
        check(abs(ms - float(row['latency_ms'])) <= EPS and
              abs(traffic - float(row['traffic_ms'])) <= EPS, 'independent replay')
        check(abs(sum(op[1] for op in nodes) / max(speeds) - float(row['serial_ms'])) <= EPS,
              'serial baseline')
        for time, u in zip(load, map(float, row['device_util'].split('|'))):
            check(abs(time/ms - u) <= EPS, 'independent device utilization')


def verify(out):
    report = json.loads((out / 'manifest.json').read_text())
    check(report['sources'] == source_hashes(), 'benchmark source has changed')
    for name in ('index.html', 'summary.csv', 'measurements.zip'):
        check(digest((out / name).read_bytes()) == report['files'][name], f'changed file: {name}')
    with zipfile.ZipFile(out / 'measurements.zip') as z:
        check(len(z.namelist()) == 91 and set(z.namelist()) == set(report['archive_sha256']), 'archive members')
        for name in z.namelist():
            check(digest(z.read(name)) == report['archive_sha256'][name], f'changed member: {name}')
        cases = analyze(z.read('raw.csv'))
        audit_schedules(z)
    check(summary(cases) == (out / 'summary.csv').read_bytes(), 'summary mismatch')
    check(page(cases) == (out / 'index.html').read_bytes(), 'page mismatch')
    print('PASS 48,816 rows, 90 inputs, 16,272 independent replays, grid, repeated schedules, metrics, hashes, summary and dashboard')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--verify', type=Path)
    parser.add_argument('--out', type=Path)
    parser.add_argument('--compiler', default='g++')
    args = parser.parse_args()
    if args.verify:
        verify(args.verify)
        return
    start = datetime.now(timezone.utc)
    out = args.out or ROOT / 'output' / start.strftime('study-%Y%m%dT%H%M%S%fZ')
    check(not out.exists(), 'choose a new directory to preserve the previous run')
    compiler = subprocess.check_output([args.compiler, '--version'], text=True).splitlines()[0]
    with tempfile.TemporaryDirectory(prefix='oop-research-') as temp:
        work = Path(temp)
        for name in DEPENDENCIES:
            (work / name).parent.mkdir(exist_ok=True)
            shutil.copyfile(ROOT / name, work / name)
        (work / 'graphs').mkdir()
        subprocess.run([args.compiler, *FLAGS, *SOURCES, '-o', 'bench.exe'], cwd=work, check=True)
        subprocess.run([str(work / 'bench.exe')], cwd=work, check=True)
        pack(out, work, compiler, start.isoformat())
    verify(out)
    print(out)


if __name__ == '__main__':
    main()
