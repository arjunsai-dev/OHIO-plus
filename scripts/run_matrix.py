#!/usr/bin/env python3
"""Separate MPI launches per repetition; seeded randomized algorithm order."""
import argparse
import csv
import datetime
import io
import json
import os
from pathlib import Path
import random
import shlex
import sys
from process import run


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--launcher', default=os.environ.get('MPIEXEC', 'mpiexec'))
    ap.add_argument('--ranks', required=True, type=int)
    ap.add_argument('--expect-nodes', type=int)
    ap.add_argument('--expect-ppn', type=int)
    ap.add_argument('--sizes', default='64,128,256,512,1024')
    ap.add_argument('--algorithms', default='mpi,pairwise,bruck,serial,v1,v2,v3,adaptive')
    ap.add_argument('--repeats', type=int, default=5)
    ap.add_argument('--iterations', type=int, default=1000)
    ap.add_argument('--warmup', type=int, default=100)
    ap.add_argument('--test-ppn', type=int, default=0)
    ap.add_argument('--timeout', type=int, default=600)
    ap.add_argument('--seed', type=int, default=20261121)
    ap.add_argument('--build', default='build')
    ap.add_argument('--output', required=True)
    args = ap.parse_args()
    if min(args.ranks, args.repeats, args.iterations) < 1 or args.warmup < 0:
        ap.error('invalid counts')
    dest = Path(args.output)
    dest.mkdir(parents=True, exist_ok=False)  # never overwrite an experiment
    (dest/'manifest.json').write_text(json.dumps(dict(arguments=vars(args), utc=datetime.datetime.now(datetime.timezone.utc).isoformat(),
        python=sys.version, scope='logical-node local test' if args.test_ppn else 'physical-node run; verify fabric externally'), indent=2))
    rng = random.Random(args.seed)
    jobs = [(m, rep) for m in map(int, args.sizes.split(',')) for rep in range(args.repeats)]
    rng.shuffle(jobs)
    with (dest/'raw.csv').open('w', newline='') as csvfile:
        writer = None
        for m, rep in jobs:
            algorithms = args.algorithms.split(',')
            rng.shuffle(algorithms)
            for alg in algorithms:
                cmd = shlex.split(args.launcher) + ['-n', str(args.ranks), str(Path(args.build)/'ohio_bench'),
                    '--algorithm', alg, '--bytes', str(m), '--iterations', str(args.iterations),
                    '--warmup', str(args.warmup), '--repeats', '1', '--test-ppn', str(args.test_ppn)]
                name = '%s-%d-%d' % (alg, m, rep)
                (dest/(name+'.command.json')).write_text(json.dumps(cmd))
                try:
                    out, err = run(cmd, args.timeout)
                except Exception as exc:
                    (dest/(name+'.failure.txt')).write_text(str(exc))
                    raise
                (dest/(name+'.stdout')).write_text(out)
                (dest/(name+'.stderr')).write_text(err)
                rows = list(csv.DictReader(io.StringIO('\n'.join(x for x in out.splitlines() if not x.startswith('#')))))
                if len(rows) != 1:
                    raise RuntimeError('Expected exactly one benchmark row')
                row = rows[0]
                if args.expect_nodes and int(row['nodes']) != args.expect_nodes:
                    raise RuntimeError('Unexpected physical node count: ' + str(row))
                if args.expect_ppn and int(row['ppn']) != args.expect_ppn:
                    raise RuntimeError('Unexpected processes per node: ' + str(row))
                row['repeat'] = rep
                if writer is None:
                    writer = csv.DictWriter(csvfile, fieldnames=list(row))
                    writer.writeheader()
                writer.writerow(row); csvfile.flush()
                print(name, 'max-rank us:', row['max_rank_us'], flush=True)


if __name__ == '__main__':
    main()
