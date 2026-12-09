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

Submit with bash scripts/submit_report.sh from the active run on master. The submitter prints three result paths and takes one common source snapshot. Each job checks its physical allocation, runs the two new baselines through changing-data, communicator-reordering, guard-byte, and native-reference tests, and then benchmarks all ten variants in the same allocation. Each launch also checks its output against a deterministic byte pattern before and after timing.

Use the 64, 128, 256, 512, and 1024 byte columns for the Figure 7-style comparison. Report all five sizes even where V4 loses. The extended sweep and 2048-byte endpoint show the crossover. Each point has five independent MPI launches at ten pinned ranks per physical node; variant order rotates each round. Sizes run in ascending order within each launch. Each rank averages 1000 calls following 100 warmups, and the maximum rank time is the launch observation. The harness additionally warms the MPI runtime before context creation. The 1000 measured calls are repeated calls within one launch.

Use samples.csv for plots and tables: median latency and min–max across launches. The speedup column of summary.txt is the median of the five within-round comparator/V4 latency ratios; values above one favor V4. Plot a panel per physical node count, with bytes per destination on the horizontal axis and latency in microseconds on the vertical axis. Keep raw rank maxima, context setup, per-node shared payload allocation, selected path, runtime metadata and launch logs with the submission. Include sample counts and disclose any partial job.

## Conclusion and limitations

Use this suite for collective comparisons. Use the completed final suite's exact-output transpose measurements for application evidence, labeling them as a separate experiment. Discuss placement count, fixed PPN, one allocation per placement, MPI runtime, ordering, and run-to-run spread. Shared payload bytes describe software allocation; they do not measure NIC queue pairs or PCIe transactions.

## References

- Tran et al., OHIO, HOTI 2024, Figure 7 and Section IV. DOI 10.1109/HOTI63208.2024.00019.
- Träff and Rougier, MPI Collectives and Datatypes for Hierarchical All-to-all Communication, EuroMPI 2014. DOI 10.1145/2642769.2642770.
- Chochia, Solt, and Hursey, Applying on Node Aggregation Methods to MPI Alltoall Collectives: Matrix Block Aggregation Algorithm, EuroMPI 2022. DOI 10.1145/3555819.3555821.
