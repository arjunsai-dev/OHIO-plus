#!/bin/bash
# Submit from the active ohio-run directory on the PBS login host.
set -eu
for ppn in 10 20 30 40; do
    selection="select=1:ncpus=$ppn:mpiprocs=$ppn:host=compute00+1:ncpus=$ppn:mpiprocs=$ppn:host=compute05"
    echo "Submitting 2 nodes x $ppn ranks"
    qsub -N "ohio-p$ppn" -l "$selection" scripts/rdma_routed.pbs
done
