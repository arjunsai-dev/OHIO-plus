#!/bin/bash
# Run on the Mac with campus/VPN access. SSH handles credentials interactively.
set -eu
cd "$(dirname "$0")/.."
target=student4@172.16.201.12
run=ohio-run-$(date +%Y%m%d-%H%M%S)-$$
remote=BT2024001/project/$run
localdir="results/$run"
mkdir -p "$localdir"
sockdir=$(mktemp -d /tmp/ohio-ssh.XXXXXX)
ssh -M -S "$sockdir/s" -o ControlPersist=10m -fN "$target"
trap 'ssh -S "$sockdir/s" -O exit "$target" >/dev/null 2>&1 || true; rmdir "$sockdir" || true' EXIT
remote_cmd() { ssh -S "$sockdir/s" "$target" "$@"; }
remote_cmd "cd BT2024001/project && mkdir $run && mkdir $run/evidence"
set -o pipefail
tar -cf - Makefile include src tests/test_mpi.c scripts/rdma_smoke.pbs | remote_cmd "cd $remote && tar -xf -"
job=$(remote_cmd "cd $remote && qsub -o \$PWD/pbs.log scripts/rdma_smoke.pbs")
case "$job" in *[!a-zA-Z0-9._-]*|'') echo "Unexpected PBS response: $job"; exit 1;; esac
echo "Submitted $job. Local output: $localdir"
while remote_cmd "qstat $job >/dev/null 2>&1 && test ! -f $remote/evidence/exit-code"; do sleep 10; done
remote_cmd "cd $remote && tar -cf - evidence" > "$localdir/evidence.tar"
tar -xf "$localdir/evidence.tar" -C "$localdir"
test -s "$localdir/evidence/exit-code" || { echo "Job ended without a completion record. Remote files retained at $remote"; exit 1; }
remote_cmd "cd $remote && if test -f pbs.log; then cat pbs.log; fi" > "$localdir/pbs.log"
status=$(cat "$localdir/evidence/exit-code")
if [ "$status" = 0 ]; then
  python3 - "$localdir/evidence" <<'PY'
import pathlib,sys,csv
p=pathlib.Path(sys.argv[1])
def counters(name):
    out={}
    for line in (p/name).read_text().splitlines():
        fields=line.split()
        if len(fields)>=5 and fields[-3]=='ACTIVE':
            out[fields[0]]=tuple(int(v.split("=")[-1]) for v in fields[-2:])
    return out
a,b=counters('before'),counters('after')
assert len(a)==4 and a.keys()==b.keys() and all(all(y>x for x,y in zip(a[h],b[h])) for h in a), 'InfiniBand counter evidence incomplete'
assert 'PASS MPI' in (p/'correctness.log').read_text() and 'PASS transpose' in (p/'transpose.log').read_text()
for f in p.glob('*-[0-9]*.log'):
    lines=[l for l in f.read_text().splitlines() if l.startswith('algorithm,') or l.split(',')[0]==f.name.split('-')[0]]
    row,=csv.DictReader(lines)
    assert (row['nodes'],row['ppn'],row['logical_nodes'])==('4','20','0')
print('Physical placement, MPI oracle, transpose, and increasing IB counters verified. Inspect Intel MPI startup logs for selected OFA provider.')
PY
fi
# Only remove the uniquely named directory created above after retrieving evidence.
remote_cmd "cd BT2024001/project && rm -rf ./$run"
echo "Evidence saved under $localdir"
exit "$status"
