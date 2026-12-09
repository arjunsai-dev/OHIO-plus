#!/bin/bash
set -eu
umask 022
if ! command -v qsub >/dev/null 2>&1; then
    cat >&2 <<'EOF'
PBS qsub is unavailable in this shell. Run the submitter from the cluster login shell:
  ssh student4@172.16.201.12
  cd /home/student4/BT2024001/project/ohio-run-20261123-104956-87494
  bash scripts/submit_comparison.sh
EOF
    exit 127
fi
cd "$(dirname "$0")/.."
mkdir -p job-work
suite=$(mktemp -d "$PWD/job-work/comparison.XXXXXXXX")
mkdir "$suite/source"
cp -R Makefile include src "$suite/source"
cp scripts/comparison.awk "$suite/"
chmod -R a+rX "$suite"
for mode in physical7 logical32; do
    select=
    for h in compute0{0..6}; do
        cores=10
        if [[ $mode == logical32 ]]; then
            cores=20
            [[ $h == compute00 || $h == compute05 ]] && cores=40
        fi
        select="${select:+$select+}1:host=$h:ncpus=$cores:mpiprocs=$cores"
    done
    job="$suite/$mode.pbs"
    {
        echo '#!/bin/bash'
        echo "#PBS -N ohio-$mode"
        echo "#PBS -l select=$select"
        while IFS= read -r line; do
            if [[ $line == '# suite parameters' ]]; then
                printf 'suite=%q\nmode=%q\n' "$suite" "$mode"
            else printf '%s\n' "$line"; fi
        done < <(tail -n +2 scripts/comparison.pbs)
    } > "$job"
    qsub "$job"
done
