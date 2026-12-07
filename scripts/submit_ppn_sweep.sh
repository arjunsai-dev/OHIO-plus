#!/bin/bash
# Submit from the active ohio-run directory on the PBS login host.
set -eu
for ppn in 10 20; do
    selection="select=1:ncpus=$ppn:mpiprocs=$ppn:host=compute01+1:ncpus=$ppn:mpiprocs=$ppn:host=compute02+1:ncpus=$ppn:mpiprocs=$ppn:host=compute03+1:ncpus=$ppn:mpiprocs=$ppn:host=compute04"
    echo "Submitting 4 nodes x $ppn ranks"
    qsub -N "ohio-p$ppn" -l "$selection" scripts/rdma_routed.pbs
done
