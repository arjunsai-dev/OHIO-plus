#!/bin/bash
set -eu
umask 022
cd "$(dirname "$0")/.."
run=$(pwd -P)
mkdir -p job-work
suite=$(mktemp -d "$run/job-work/optimization.XXXXXXXX")
mkdir "$suite/source"
cp -R Makefile include src "$suite/source/"
mkdir "$suite/source/tests"
cp tests/test_mpi.c "$suite/source/tests/"
cp scripts/optimization_report.py "$suite/"
seed=230611
echo "$seed" > "$suite/seed"
python3 - "$seed" > "$suite/order" <<'PY'
import random, sys
rng = random.Random(int(sys.argv[1]))
for rep in range(5):
    sizes = [16,32,64,128,256,512,1024]
    rng.shuffle(sizes)
    for size in sizes:
        print(rep, size)
PY
chmod -R a+rX "$suite"
select=
for host in compute0{1..6}; do
    select="${select:+$select+}1:ncpus=10:mpiprocs=10:host=$host"
done
printf 'Suite: %s\nCombined report: python3 %q %q\n' "$suite" "$suite/optimization_report.py" "$suite"
for variant in mpi v3 v4 width3 all persistent recv-first dest-major capped; do
    # Routed jobs create their own writable directories under job-work.
    ln -s "../${suite##*/}-$variant" "$suite/$variant"
    job="$suite/$variant.pbs"
    {
        echo '#!/bin/bash'
        echo "#PBS -N opt-$variant"
        echo "#PBS -l select=$select"
        while IFS= read -r line; do
            if [[ $line == '# suite parameters' ]]; then
                printf 'suite=%q\nvariant=%q\n' "$suite" "$variant"
            else
                printf '%s\n' "$line"
            fi
        done < <(tail -n +2 scripts/optimization.pbs)
    } > "$job"
    qsub "$job"
done
