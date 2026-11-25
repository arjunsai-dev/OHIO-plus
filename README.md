# OHIO algorithm reproduction

C99 / MPI-3 implementation of the three OHIO designs in Tran et al., HOTI 2024,
DOI 10.1109/HOTI63208.2024.00019. This is an independent implementation from the
paper, not the authors' source or a patch to their MPI library.

## What is implemented

- Native MPI_Alltoall, explicit pairwise and Bruck baselines.
- A coalesced hierarchical control with overlap disabled (`serial`).
- V1: rank-major shared send buffer, multiple sends per remote node, pipelined copy/network work.
- V2: destination-node-major send buffer, one aggregated send per remote node, full receive buffer.
- V3: V2 send layout and two alternating receive blocks, with pipeline fill/drain.
- Adaptive extension: explicitly calibrate native MPI versus V3, then freeze selection.
- Independent byte oracle, native MPI oracle, guards, repeated messages, reordered ranks,
  subcommunicators, non-power-of-two schedules and collective argument rejection tests.
- Reproducible benchmark harness, raw CSV/log capture, summary/optional plots, PBS job template.
- Distributed transpose application kernel, including pack/unpack in its timing.

Read [paper mapping](docs/PAPER_MAPPING.md) and [validation](docs/VALIDATION.md)
before describing this as a reproduction. Local logical nodes do not validate RDMA.

## Build

Requires an installed MPI-3 C compiler and launcher, a C99 compiler, make, and
Python 3.6+ for scripts. Plotting optionally requires matplotlib. No Python library
is required for tests or CSV/Markdown analysis. A persistent context keeps window
allocation and communicator construction outside the measured operation.

```sh
make MPICC=mpicc CC=mpicc
make CC=cc test-layout
make CC=clang sanitize-layout
python3 -m unittest discover -s tests -p 'test_*.py'
python3 scripts/test_mpi.py --launcher mpiexec
```

`CC` and `MPICC` are explicit because shell environments may override the compiler.
With Open MPI, supply a suitable local launch command, e.g. `--launcher 'mpiexec --oversubscribe'`.
Oversubscription is acceptable for correctness tests only. Do not oversubscribe performance runs.

## Quick local benchmark (not cluster evidence)

```sh
python3 scripts/run_matrix.py --ranks 6 --test-ppn 2 \
  --iterations 20 --warmup 5 --repeats 2 --sizes 1,64,1024 \
  --output results/local-smoke
python3 scripts/analyze.py results/local-smoke/raw.csv --output results/local-smoke/analysis
```

The output folder must not exist. Each algorithm/size/repetition gets a fresh MPI
launch, saved command, stdout and stderr. Failures abort the matrix, retain evidence,
and never become a performance sample. Each executable validates before and after timing.
Five independent launches and 1000 measured iterations are defaults matching the
paper's small-message methodology; warmup is explicit. No barrier is inside the timed
batch; minimum, mean and maximum rank-average latency are all recorded. Analysis
uses maximum rank-average latency. This is not the mean of per-iteration maxima.

A message size is **bytes per destination rank**, not bytes per process or node.
Application send and receive buffers each require P × M bytes. All per-call packing,
local barriers, completion waits, copies and drain are timed. Construction and adaptive
calibration are timed separately. MPI library-internal scratch is not measured.

## Cluster procedure

No script logs into the cluster or submits a job automatically. Only use the authorized
`~/BT2024001/project` subtree on the cluster. Copy this `ohio/` folder there when authorized.
The PBS script enforces that path and requires a compute allocation.

1. Confirm available physical cores and PBS allocation syntax; do not infer cores from `ncpus` alone.
2. Edit `scripts/benchmark.pbs`: allocation defaults to 7 nodes (compute00 through compute06) × 8 slots and `PPN=8`.
3. Submit from the `ohio` directory: `qsub scripts/benchmark.pbs`.
4. Inspect environment and Intel MPI debug output to confirm RDMA, binding, node count and equal PPN.
   The template uses the documented Intel-2018 `shm:ofa` setting. If unsupported, verify a working
   RDMA provider with the administrator rather than silently accepting a TCP fallback.
5. Repeat for 2, 4 and 7 nodes and PPN 2, 4, 8, then higher verified physical-core counts.
6. Keep every raw run, job configuration and failed run. Use distinct output folders for each MPI
   library, build, fabric and configuration. Do not merge incompatible environments in analysis.

The script's 1-hour walltime is an initial request; adjust to queue policy and measured duration.
Start with a smaller smoke matrix if necessary. Never run performance jobs on the login node.

## C API

```c
ohio_context *ctx = NULL;
int err = ohio_create(MPI_COMM_WORLD, bytes_per_peer, OHIO_V3, 0, 0, &ctx);
/* Check err collectively; allocate P*bytes_per_peer disjoint send/receive buffers. */
ohio_exchange(ctx, send, recv);
ohio_destroy(ctx);
```

All ranks must call create/exchange/destroy in the same order, with matching parameters.
An intracommunicator with equal ranks per node is required. Rank order may be arbitrary.
`MPI_COMM_TYPE_SHARED` discovers physical shared-memory groups; global ranks are mapped
explicitly rather than assuming contiguous node placement. Input/output use MPI_Alltoall
rank ordering. Each context duplicates the communicator for message isolation.

The supported API is fixed-count, contiguous **bytes**, out of place. It is not a full MPI
replacement: no intercommunicators, MPI_IN_PLACE, MPI_BOTTOM, derived datatype semantics,
Alltoallv/w or nonblocking collective API. Callers can exchange contiguous numeric arrays
by specifying their byte size on homogeneous machines. The implementation limits aggregated
messages to INT_MAX bytes and checks allocation arithmetic. Buffers must be large enough
and disjoint; the hot path cannot validate arbitrary C pointers. Calls must be serialized.
Unexpected MPI runtime failures abort the job; rejected create parameters return MPI errors.

For testing only, `test_ppn` subdivides each real shared-memory domain into equal logical
nodes. `test_interleave=1` interleaves their ranks. It never creates shared windows across
physical nodes. Performance CSV marks this mode `logical_nodes=1`.

## Adaptive extension

Create with OHIO_ADAPTIVE and call `ohio_calibrate` before measurements. It tests native MPI
and V3 in alternating order over three rounds, uses median slowest-rank batch latency, and
chooses V3 only with a 5% advantage. Selection is identical on every rank and is frozen
for subsequent calls. Calibration and evaluation iterations are separate. This is an
online calibration prototype, not a proven novel research algorithm or an offline model.

The context keeps V3's shared allocation even when native MPI wins. Report that memory
and calibration cost. For K calls, compare `setup + calibration + K * latency`, not just
steady-state latency. Demonstrate benefits on repeated independent jobs and held-out
sizes/placements; tune rules only on designated development data. No speedup is promised.

## Application kernel

```sh
mpiexec -n 4 ./build/transpose v3 8 100
```

Arguments: algorithm, local row count/block width, repetitions, optional logical PPN.
The program transposes a distributed (P*b) × (P*b) matrix and checks every value.
This is an application kernel, not CPMD or a complete FFT. It does not reproduce Figure 12.

## Source provenance

Algorithm descriptions and figures: supplied OHIO paper, Section III, Figures 3–6,
Algorithm 1. Bruck follows the cyclic rotation / bit-index exchange / final permutation
algorithm (Bruck et al., 1994; cited by OHIO). This project's implementation is newly
written; no third-party source files were copied into it. MPI runtime and any OSU benchmark
download retain their own licenses. See docs/PAPER_MAPPING.md for primary references.
