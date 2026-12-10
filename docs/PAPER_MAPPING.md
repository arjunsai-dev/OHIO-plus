# Paper-to-code audit and reproduction boundaries

Reference: Tran et al., “OHIO: Improving RDMA Network Scalability in MPI_Alltoall
through Optimized Hierarchical and Intra/Inter-Node Communication Overlap Design”,
HOTI 2024, pp. 47–56. DOI: https://doi.org/10.1109/HOTI63208.2024.00019

N = nodes, Q = processes per node (PPN), M = bytes per destination rank.

| Paper feature | Implementation | Validation/evidence |
|---|---|---|
| One local leader per node | shared communicator rank 0; private leader communicator | topology/rank permutation tests |
| V1 send buffer layout, Fig. 4 | `layout.c`: `[local source][destination node][destination local rank]` | full-byte independent oracle |
| V1 multiple requests | Q rows, each Q*M bytes, per remote leader | explicit `post` loop; not hardware WQE measurement |
| V2 layout, Fig. 5 | `[destination node][local source][destination local rank]` | full-byte oracle and V1/V2 comparison |
| V2 coalescing | one Q²*M-byte MPI send per remote leader | explicit request count |
| Pairwise schedule | XOR for powers of two; cyclic left receive/right send otherwise | 1–9-node schedule checks and MPI fixtures |
| Intra/inter-node overlap | post next exchange, unpack previous completed block, wait, publish, barrier | enabled/disabled control; real RDMA benefit still needs hardware evidence |
| V3 two receive blocks, Fig. 6 | alternate step parity; both buffers protected until all local readers finish | repeated changing data, sanitizer, MPI tests |
| Fill/drain and synchronization | self block at step 0, no read before arrival, final copy and fence | explicit completion and local synchronization |
| Reusable memory | MPI shared window and context reused across calls | setup excluded and separately reported |
| Bruck comparator, Fig. 7 | independent classic Bruck implementation | same oracle and harness |
| Traff and Chochia comparators, Fig. 7 | independent design-level baselines in the report suite: gather-dtype and matrix-block | see REPORT_EXPERIMENT.md for attribution, physical validation, and reproduction limits |
| MPI library comparisons | benchmark native MPI under the same runtime as OHIO | only runtimes actually tested can be claimed |
| OMB 7.1 measurements | custom documented harness; not an OMB-derived executable | comparable sizes/repeats; not byte-for-byte OMB methodology |
| PCIe transactions, Fig. 8 | NOT measured | root-access counters unavailable; never infer cache misses from latency |
| 16–128 nodes / up to 7168 ranks, Figs. 9–11 | cannot reproduce on the 8-compute-node college cluster | report available scale separately |
| RC/DC/UD and Omni-Path comparisons | NOT yet run | require supported transports/hardware, not just an environment string |
| CPMD Carbon-120-inp2, Fig. 12 | NOT reproduced | transpose kernel is supplemental, not a replacement claim |
| Application-transparent MPI-library integration | NOT implemented | explicit C API; no interception or Fortran CPMD bindings |
| Additional innovation | size-dependent V4 peer batching and fixed V4/native selector, alongside the adaptive native/V3 prototype | physical V4 and selector comparisons in the report suite |

## Memory accounting and a paper ambiguity

V1/V2 shared send = N*Q²*M; shared receive = N*Q²*M.
R is N−1 for up to four nodes and two otherwise. On three and four nodes the optimized variant posts all remote partners concurrently.
V3 shared send = N*Q²*M; shared receive = R*Q²*M.
Thus V3 total shared payload allocation = (N+R)*Q²*M bytes.

Table III prints `(M+2)*N*PPN²` for V3. That expression is inconsistent with
Section III-C's two-block receive buffer and the definition of M as message bytes.
V3 reads its local block directly from the send window and reserves receive slots only for remote partners.
Accounting excludes allocator metadata, communicator bookkeeping, request arrays and
MPI internal buffers. Zero-byte operation may allocate a one-byte sentinel.

Algorithm 1 does not explicitly show waits or all buffer-lifetime conditions. The code
adds MPI_Waitall, an MPI_Win_lock_all epoch, MPI_Win_sync before/after local barriers,
and final drain. It requires the unified shared-window model. These make the intended
pipeline safe; they are not an assertion that the authors used the identical mechanism.

## Overlap and QP claims

MPI nonblocking calls permit overlap but do not guarantee autonomous network progress.
On RDMA hardware transfers may progress while the CPU copies; on another transport they
may depend on MPI polling. Compare V2 against serial (same layout/full receive memory),
and V3 against V2 (receive-memory optimization). Timing differences alone do not measure
NIC cache behaviour. Do not introduce a progress thread without treating it as an extension.

Per-node remote sends are algorithmic MPI message counts: V1 (N-1)*Q, V2/V3 (N-1),
pairwise (N-1)*Q². The CSV uses 0 for unknown native/Bruck counts, as well as genuine
zero for a single-node run; consult algorithm/topology before interpreting the column.
These are not observed QPs: MPI can multiplex connections, use UD or split messages.

## Primary technical references

- MPI shared allocation/query and unified-model requirements:
  https://www.mpi-forum.org/docs/mpi-3.1/mpi31-report/node263.htm
- MPI window memory synchronization:
  https://www.mpich.org/static/docs/latest/www3/MPI_Win_sync.html
- Official OSU benchmark description/download entry:
  https://mvapich.cse.ohio-state.edu/benchmarks/

## Measured scale

The report build forces paper-style two-buffer V3 across four, five and seven physical nodes. The original V4 control batches two peers. Current V4 reserves one receive block per active batch slot. A separate 32-logical-node experiment exercises larger peer schedules. The [experiment record](REPORT_EXPERIMENT.md) identifies the runs and the compiler and timing choices relevant to each comparison.
