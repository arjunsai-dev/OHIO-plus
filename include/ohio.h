#ifndef OHIO_H
#define OHIO_H
#include <mpi.h>
#include <stddef.h>
/* All operations are collective over comm. Fixed bytes per peer, out of place.
 * Equal ranks per physical node. Arbitrary communicator rank ordering supported.
 * test_ppn > 0 creates logical nodes INSIDE physical shared-memory domains only;
 * NEVER use it to claim multi-node performance. No concurrent use of a context. */
typedef enum { OHIO_MPI, OHIO_PAIRWISE, OHIO_BRUCK, OHIO_SERIAL, OHIO_V1,
               OHIO_V2, OHIO_V3, OHIO_ADAPTIVE, OHIO_V4, OHIO_WIDTH3, OHIO_ALL, OHIO_PERSIST, OHIO_RECV_FIRST,
               OHIO_DEST, OHIO_CAPPED, OHIO_V4_NATIVE, OHIO_GATHER, OHIO_MATRIX } ohio_algorithm;
typedef struct ohio_context ohio_context;
typedef struct {
    int ranks, nodes, ppn, logical_nodes;
    size_t bytes_per_peer, shared_send_bytes, shared_recv_bytes, local_scratch_bytes;
    size_t remote_sends_per_node; /* algorithmic messages, NOT measured QPs */
    ohio_algorithm selected;
    double paired_gain_us; /* median MPI minus V3 calibration latency */
    int v3_wins;
} ohio_info;
int ohio_create(MPI_Comm comm, size_t bytes, ohio_algorithm algorithm,
                int test_ppn, int test_interleave, ohio_context **out);
/* V4 width 0 selects the size policy. Budget 0 disables the payload cap. */
int ohio_create_configured(MPI_Comm comm,size_t bytes,ohio_algorithm algorithm,int test_ppn,
                           int interleave,int width,int budget,ohio_context **out);
int ohio_exchange(ohio_context *ctx, const void *send, void *recv);
/* Explicit collective calibration, then frozen selection; caller owns buffers.
 * Includes warmups. Caller must measure/report calibration overhead separately. */
int ohio_calibrate(ohio_context *ctx, const void *send, void *recv,
                   int warmups, int iterations);
void ohio_get_info(const ohio_context *ctx, ohio_info *info);
void ohio_destroy(ohio_context *ctx);
const char *ohio_name(ohio_algorithm algorithm);
int ohio_parse(const char *name, ohio_algorithm *algorithm);
#endif
