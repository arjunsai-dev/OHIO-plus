"""Summarize one optimization suite, including any completed samples of failed jobs."""
import csv
import math
import sys
from pathlib import Path
from statistics import median

VARIANTS = 'mpi v3 v4 width3 all persistent recv-first dest-major capped'.split()
SIZES = (16, 32, 64, 128, 256, 512, 1024)


def load(directory, size, mode):
    samples = {}
    for rep in range(5):
        path = directory / ('%s-%d-%d.log' % (mode, size, rep))
        if not Path(str(path) + '.ok').exists():
            continue
        lines = path.read_text(errors='replace').splitlines()
        header = next(i for i, line in enumerate(lines) if line.startswith('algorithm,'))
        data = [line for line in lines[header+1:] if line.startswith(('mpi,', directory.name + ','))]
        row = next(csv.DictReader([lines[header], data[0]]))
        sample = {k: float(row[k]) for k in ('max_rank_us', 'setup_us', 'shared_send_bytes', 'shared_recv_bytes')}
        if mode == 'phase':
            timer = next(line for line in lines if line.startswith('# max_rank_mean_empty_interval_us='))
            sample['timer'] = float(timer.split('=')[1])
            roles = [[], []]
            for line in lines:
                if line.startswith('# phase_us'):
                    rank = int(line.split()[3].split('=')[1])
                    roles[int(rank % 10 != 0)].append(list(map(float, line.split()[-5:])))
            if list(map(len, roles)) != [6, 54]:
                raise ValueError('Incomplete rank phases in %s' % path)
            sample['roles'] = [[max(col) for col in zip(*role)] for role in roles]
        samples[rep] = sample
    return samples


def mid(samples, key):
    return median([v[key] for v in samples.values()]) if samples else None


def fmt(value):
    return '-' if value is None else '%.3f' % value


def table(headers, rows):
    strings = [headers] + [[str(v) for v in row] for row in rows]
    widths = [max(map(len, col)) for col in zip(*strings)]
    for row in strings:
        print('  '.join(value.rjust(w) for value, w in zip(row, widths)))


def report(suite, variants):
    latency = {(v, b): load(suite/v, b, 'latency') for v in set(variants + ['mpi','v3','v4']) for b in SIZES}
    timing, phases = [], []
    complete = True
    for v in variants:
        failure = suite/v/'failure.txt'
        if failure.exists():
            print(failure.read_text().strip())
            complete = False
        for b in SIZES:
            cand = latency[v, b]
            refs = load(suite/v, b, 'reference')
            profiles = load(suite/v, b, 'phase')
            pairs = cand.keys() & refs.keys()
            complete &= len(pairs) == len(profiles) == 5
            center = mid(cand, 'max_rank_us')
            values = [x['max_rank_us'] for x in cand.values()]
            gains = [refs[i]['max_rank_us']/cand[i]['max_rank_us'] for i in pairs]
            controls = [mid(latency[a, b], 'max_rank_us') for a in ['mpi','v3','v4']]
            recovery = None
            setup = mid(cand, 'setup_us')
            if v == 'persistent' and center and controls[2] and controls[2] > center:
                extra = setup - mid(latency['v4', b], 'setup_us')
                recovery = math.ceil(max(0, extra)/(controls[2]-center))
            send = mid(cand, 'shared_send_bytes')
            recv = mid(cand, 'shared_recv_bytes')
            width = int(recv/(100*b)) if recv is not None and v not in ('mpi','v3') else '-'
            timing.append([v,b,len(cand),fmt(center),fmt(min(values)) if values else '-',fmt(max(values)) if values else '-',
                           len(refs),fmt(mid(refs,'max_rank_us')),len(pairs),fmt(median(gains) if gains else None)] +
                          [fmt(x/center if x and center else None) for x in controls] +
                          [fmt(setup),width,int(send) if cand else '-',int(recv) if cand else '-',recovery if recovery is not None else '-'])
            for idx, role in enumerate(('leader','peer')):
                cols = [fmt(median([x['roles'][idx][k] for x in profiles.values()])) if profiles and v!='mpi' else '-' for k in range(5)]
                phases.append([v,b,role,len(profiles)] + cols + [fmt(mid(profiles,'timer'))])
    print('COMPLETE' if complete else 'PARTIAL')
    print('Latency (us), slowest rank per launch. Speedups are control / candidate.')
    table('variant B n median min max nRef ref_us pairs pairedMPI vsMPI vsV3 vsV4 setup_us width send_B recv_B recover_calls'.split(), timing)
    print('\nPhase times (us/call), median of per-launch role maxima. Timer is the empty interval (us).')
    table('variant B role n pack sync post wait unpack timer'.split(), phases)


if __name__ == '__main__':
    report(Path(sys.argv[1]), sys.argv[2:] or VARIANTS)
