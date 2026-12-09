#ifndef OHIO_LAYOUT_H
#define OHIO_LAYOUT_H
#include <stddef.h>
int ohio_mul(size_t a, size_t b, size_t *out);
void ohio_peer(int nodes, int node, int step, int *src, int *dst);
size_t ohio_send_offset(int v1, int nodes, int ppn, size_t bytes,
                        int src_local, int dst_node, int dst_local);
void ohio_pack(unsigned char *shared, const unsigned char *send, int v1,
               int nodes, int ppn, size_t bytes, int local, const int *ranks);
void ohio_unpack(unsigned char *recv, const unsigned char *block, int ppn,
                 size_t bytes, int local, const int *source_ranks);
#endif
