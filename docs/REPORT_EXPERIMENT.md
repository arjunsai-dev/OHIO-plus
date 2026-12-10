# Final report experiment

## Introduction and questions

How much does changing batch width improve OHIO over the paper's two-buffer pipeline? How does standalone V4 compare with flat Bruck and non-overlapping hierarchical communication? Does the previously frozen 640-byte V4/native selector preserve small-message gains and avoid large-message regressions?

## Design and attribution

| Measured name | Meaning in the report |
|---|---|
| v1, v2, v3 | Local implementations of the OHIO stages. The report build forces paper-style pipelined V3 at four nodes as well as five and seven. |
| bruck | Local flat Bruck implementation. |
| gather-dtype | Local Träff–Rougier-inspired baseline. MPI derived datatypes place a local gather into destination-node blocks, leaders exchange blocks with MPI_Alltoall, and a datatype scatter delivers the result. |
| matrix-block | Local Chochia-inspired matrix-block aggregation baseline. Local ranks pack blocks into a shared window, leaders exchange one aggregated payload per peer using MPI_Alltoall, and ranks unpack after synchronization. |
| mpi | Automatic Intel MPI_Alltoall on the installed runtime. |
| width2 | Original width-two V4 control. |
| v4 | Standalone merged V4. Attribute its speedup over V3 to this implementation. |
| v4-native | Frozen selector using native MPI from 640 bytes per destination. Report its selected path separately. |

The two external hierarchical baselines are independent design-level comparisons. Their names describe the operations actually timed. Their authors' original implementations, tuning choices, and exact Figure 7 latencies have not been reproduced. The authors' MPI versions, hardware, and ranks per node differ from this experiment.

## Evaluation

The following runs supplied the report figures and tables for the collective comparison. Their samples and summaries are archived under `all-evidence/job-work/` in the parent workspace.

| Physical nodes | Completed run at 10 ranks/node | V3 at 64 B (µs) | V4 at 64 B (µs) | Paired speedup |
|---|---|---:|---:|---:|
| 4 | `report.uFsNzjWJ-n4-p10` | 27.8 | 15.2 | 1.77× |
| 5 | `report.4om83ISL-n5-p10` | 38.4 | 18.5 | 2.07× |
| 7 | `report.uFsNzjWJ-n7-p10` | 57.9 | 26.8 | 2.16× |

Each placement covered ten variants and twelve message sizes from 16 to 2,048 B per destination. Each launch measured 1,000 calls after 100 warmups. The observation was the slowest rank’s average time per call. Latencies are medians over five launches. Speedups are medians of the five within-round V3/V4 ratios. Variant order rotated each round. The [figure data](../report/figures/latency.csv) include the median, range and launch count for every cell.

The measured V4 used all remote peers through 128 B, up to three through 512 B, and up to two above 512 B. The current six-peer cap at small sizes preserves every measured width. Its effect beyond seven physical nodes remains unmeasured.

The separate seven-node transpose experiment checked every output element and included packing and local transposition. At 32 B per destination, V4 took 18.7 µs versus 41.5 µs for native MPI. At 3,200 B, standalone V4 took 1,618.1 µs and the selector took 619.3 µs. Each cell used one launch with 100 warmups and 100 timed transposes.

## Additional runs

| Configuration | Status in the saved evidence |
|---|---|
| 5 ranks/node | Four-, five- and seven-node summaries in `report.uFsNzjWJ` record completion. |
| 20 ranks/node | The seven-node pilot completed. The full sweep has completed four- and five-node summaries in `report.mOLxY64T`. The submission transcript records seven-node job 35465. Its final summary is absent from the local archive. Earlier seven-node full attempts are marked partial. |
| 32 logical nodes | `comparison.a1MOsyJg-logical32` records a completed comparison using logical peer groups. |

To reproduce the headline suite, run `bash scripts/submit_report.sh` from the active run directory on the PBS login host. The full 20-rank suite uses separate launches per size, five warmups and 20 timed calls. Interpret these measurements separately from the ten-rank report results.

## References

- Tran et al., OHIO, HOTI 2024, Figure 7 and Section IV. DOI 10.1109/HOTI63208.2024.00019.
- Träff and Rougier, MPI Collectives and Datatypes for Hierarchical All-to-all Communication, EuroMPI 2014. DOI 10.1145/2642769.2642770.
- Chochia, Solt, and Hursey, Applying on Node Aggregation Methods to MPI Alltoall Collectives: Matrix Block Aggregation Algorithm, EuroMPI 2022. DOI 10.1145/3555819.3555821.
