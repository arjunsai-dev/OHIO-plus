#!/usr/bin/env python3
"""Summarize measured CSV only. Standard library; optional matplotlib figures."""
import argparse
import csv
from collections import defaultdict
from pathlib import Path
import statistics


def summarize(paths):
    groups = defaultdict(list)
    for path in paths:
        with open(path, newline='') as f:
            for row in csv.DictReader(f):
                key = tuple(row[k] for k in ('logical_nodes', 'ranks', 'nodes', 'ppn', 'bytes', 'algorithm'))
                groups[key].append(row)
    medians = {k: statistics.median(float(r['max_rank_us']) for r in rows) for k, rows in groups.items()}
    result = []
    for k in sorted(groups, key=lambda x: tuple(map(int,x[:5]))+(x[5],)):
        rows=groups[k]
        values=[float(r['max_rank_us']) for r in rows]
        med=medians[k]
        base=medians.get(k[:-1]+('mpi',))
        result.append(dict(zip(('logical_nodes','ranks','nodes','ppn','bytes','algorithm'),k),
            samples=len(rows), median_max_rank_us=med, min_us=min(values), max_us=max(values),
            stdev_us=statistics.stdev(values) if len(values)>1 else 0,
            speedup_vs_mpi=base/med if base is not None and med>0 else '',
            latency_reduction_pct=100*(1-med/base) if base and base>0 else '',
            median_setup_us=statistics.median(float(r['setup_us']) for r in rows),
            median_calibration_us=statistics.median(float(r['calibration_us']) for r in rows),
            shared_send_bytes=max(int(r['shared_send_bytes']) for r in rows),
            shared_recv_bytes=max(int(r['shared_recv_bytes']) for r in rows),
            local_scratch_bytes=max(int(r.get('local_scratch_bytes',0)) for r in rows),
            selected='|'.join(sorted(set(r['selected'] for r in rows)))))
    return result


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('inputs',nargs='+')
    ap.add_argument('--output',required=True)
    ap.add_argument('--plot',action='store_true')
    a=ap.parse_args()
    rows=summarize(a.inputs)
    if not rows:
        ap.error('no benchmark rows')
    out=Path(a.output);out.mkdir(parents=True,exist_ok=True)
    with (out/'summary.csv').open('w',newline='') as f:
        writer=csv.DictWriter(f,fieldnames=list(rows[0]));writer.writeheader();writer.writerows(rows)
    lines=['# Measured results','',
           'Latency is the median across independent runs of the maximum rank-average batch latency.',
           'Ranges are observed run minima/maxima, not confidence intervals. No speedup is inferred from theory.','',
           '| Scope | Nodes × PPN | Bytes/peer | Algorithm | Runs | Median µs | Range µs | MPI speedup |',
           '|---|---|---:|---|---:|---:|---:|---:|']
    for r in rows:
        speed=r['speedup_vs_mpi']
        lines.append('| %s | %s × %s | %s | %s | %d | %.3f | %.3f–%.3f | %s |' % (
            'LOCAL LOGICAL' if r['logical_nodes']=='1' else 'physical placement',r['nodes'],r['ppn'],r['bytes'],r['algorithm'],
            r['samples'],r['median_max_rank_us'],r['min_us'],r['max_us'],('%.3fx'%speed) if speed!='' else 'n/a'))
    (out/'summary.md').write_text('\n'.join(lines)+'\n')
    if a.plot:
        import matplotlib
        matplotlib.use('Agg')
        import matplotlib.pyplot as plt
        groups=defaultdict(list)
        for r in rows:groups[(r['logical_nodes'],r['nodes'],r['ppn'])].append(r)
        for key, group in groups.items():
            fig,ax=plt.subplots(figsize=(8,5))
            for alg in sorted(set(r['algorithm'] for r in group)):
                points=sorted((r for r in group if r['algorithm']==alg),key=lambda r:int(r['bytes']))
                ax.plot([int(r['bytes']) for r in points],[r['median_max_rank_us'] for r in points],marker='o',label=alg)
            ax.set_xscale('symlog',linthresh=1);ax.set_yscale('log')
            ax.set_xlabel('Bytes per destination rank');ax.set_ylabel('Median max-rank latency (µs)')
            ax.set_title(('LOCAL LOGICAL NODES — ' if key[0]=='1' else '')+'%s nodes × %s ranks/node'%(key[1],key[2]))
            ax.legend();ax.grid(True,alpha=.2);fig.tight_layout()
            fig.savefig(out/('latency-%s-%s-%s.png'%key),dpi=180);plt.close(fig)
    print('Wrote',out/'summary.csv',out/'summary.md')


if __name__=='__main__':main()
