#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
hosts=(compute01 compute02 compute03 compute04 compute05 compute06 compute00)

run_dir=$(pwd -P)
mkdir -p job-work
submission=$(mktemp -d "$run_dir/job-work/submit-phase.XXXXXXXX")
chmod 755 "$submission"
for n in 4 5 6 7; do
    select=
    for host in "${hosts[@]:0:n}"; do
        select="${select:+$select+}1:ncpus=10:mpiprocs=10:host=$host"
    done

    pbs_file="$submission/submit-phase${n}.pbs"
    {
        echo "#!/bin/bash"
        echo "#PBS -N ohio-phase$n"
        echo "#PBS -v NODES=$n"
        echo "#PBS -l select=$select"
        # The router changes PBS_O_WORKDIR. Embed the submission path in
        # the job body, after PBS has read every resource directive.
        while IFS= read -r line; do
            if [[ $line == '# OHIO submission directory' ]]; then
                printf 'OHIO_RUN_DIR=%q\n' "$run_dir"
            else
                printf '%s\n' "$line"
            fi
        done < <(tail -n +2 scripts/phase_sweep.pbs)
    } > "$pbs_file"

    chmod 644 "$pbs_file"
    qsub "$pbs_file"
done
