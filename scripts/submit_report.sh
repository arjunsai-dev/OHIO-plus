#!/bin/bash
set -eu
umask 022
cd "$(dirname "$0")/.."
node_counts=(4 5 7)
template=report
if [[ ${1:-} == --nodes ]]; then
    case ${2:-} in 4|5|7) node_counts=("$2"); shift 2;; *) exit 2;; esac
elif [[ ${1:-} == --pilot20 ]]; then
    [[ $# == 1 ]] || exit 2
    template=pilot20
    node_counts=(7)
    set -- 20
fi
if (( $# == 0 )); then set -- 10; fi
seen=" "
for ppn in "$@"; do
    case "$ppn" in 5|10|20) ;; *) echo "Supported PPN: 5 10 20" >&2; exit 2;; esac
    [[ $seen != *" $ppn "* ]] || exit 2
    seen+="$ppn "
done
command -v qsub >/dev/null
mkdir -p job-work
suite=$(mktemp -d "$PWD/job-work/$template.XXXXXXXX")
mkdir "$suite/source" "$suite/source/tests"
cp -R Makefile src include "$suite/source/"
cp tests/test_mpi.c "$suite/source/tests/"
cp scripts/report.awk "$suite/"
chmod -R a+rX "$suite"
for ppn in "$@"; do
    for nodes in "${node_counts[@]}"; do
        select=
        for ((i=1;i<=nodes;i++)); do
            host=compute0$((i%7))
            select="${select:+$select+}1:host=$host:ncpus=$ppn:mpiprocs=$ppn"
        done
        file="$suite/n$nodes-p$ppn.pbs"
        {
            echo '#!/bin/bash'
            echo "#PBS -N $template${nodes}p$ppn"
            echo "#PBS -l select=$select"
            while IFS= read -r line; do
                if [[ $template == report && $ppn == 20 && $line == '#PBS -l walltime='* ]]; then echo '#PBS -l walltime=12:00:00'
                elif [[ $line == '# configuration' ]]; then printf 'suite=%q\nnodes=%d\nppn=%d\n' "$suite" "$nodes" "$ppn"
                else printf '%s\n' "$line"; fi
            done < <(tail -n +2 "scripts/$template.pbs")
        } > "$file"
        echo "Results: $suite-n$nodes-p$ppn"
        qsub "$file"
    done
done
