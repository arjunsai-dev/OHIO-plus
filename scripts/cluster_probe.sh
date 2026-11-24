#!/usr/bin/env bash
# Run only after an authorized PBS allocation, from the project directory.
set -euo pipefail
required_root="$HOME/BT2024001/project"
case "$(pwd -P)/" in "$required_root/"*) ;; *) echo "Run inside $required_root" >&2; exit 2;; esac
: "${PBS_JOBID:?Run this probe in a PBS compute allocation}"
: "${PBS_NODEFILE:?PBS nodefile missing}"
printf 'UTC: '; date -u
hostname
uname -a
command -v mpicc
mpicc -show
mpiexec -version
sort "$PBS_NODEFILE" | uniq -c
lscpu
# Read only user-accessible device/link details. No sudo or privileged counters.
if command -v ibv_devinfo >/dev/null 2>&1; then ibv_devinfo; fi
printf '\nMPI environment\n'
env | sort | awk '/^(I_MPI_|OMPI_|MPICH_|UCX_|FI_|PBS_)/ {print}'
