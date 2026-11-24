#!/usr/bin/env python3
import argparse
import json
import os
from pathlib import Path
import shlex
import time
from process import run


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--launcher', default=os.environ.get('MPIEXEC', 'mpiexec'))
    ap.add_argument('--build', default='build')
    ap.add_argument('--timeout', type=int, default=240)
    ap.add_argument('--output', default='results/local-tests.json')
    args = ap.parse_args()
    results = []
    # True MPI processes, but all logical-node tests remain on one physical host.
    fixtures = [(1, 0), (2, 0), (3, 0), (4, 0), (2, 1), (3, 1),
                (4, 2), (6, 2), (8, 2), (9, 3), (8, 4)]
    start = time.time()
    try:
        for ranks, q in fixtures:
            cmd = shlex.split(args.launcher) + ['-n', str(ranks), str(Path(args.build) / 'test_mpi'), str(q)]
            out, err = run(cmd, args.timeout)
            if 'PASS MPI' not in out:
                raise RuntimeError('Missing PASS marker: ' + out + err)
            print(out.strip(), flush=True)
            results.append(dict(command=cmd, stdout=out, stderr=err, status='pass'))
        for alg in ('mpi', 'pairwise', 'bruck', 'serial', 'v1', 'v2', 'v3', 'adaptive'):
            cmd = shlex.split(args.launcher) + ['-n', '6', str(Path(args.build) / 'transpose'), alg, '7', '3', '2']
            out, err = run(cmd, args.timeout)
            if 'PASS transpose' not in out:
                raise RuntimeError('Missing transpose PASS marker')
            print(out.strip(), flush=True)
            results.append(dict(command=cmd, stdout=out, stderr=err, status='pass'))
    except Exception as exc:
        results.append(dict(status='fail', error=str(exc)))
        raise
    finally:
        path = Path(args.output)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(dict(physical_scope='one host; logical nodes are not network validation',
                                       elapsed_seconds=time.time()-start, results=results), indent=2))


if __name__ == '__main__':
    main()
