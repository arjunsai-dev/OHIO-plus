#include "layout.h"
#include <stdint.h>
#include <string.h>
int ohio_mul(size_t a, size_t b, size_t *out) {
    if (a && b > SIZE_MAX / a) return 0;
    *out = a * b; return 1;
}
void ohio_peer(int n, int node, int step, int *src, int *dst) {
    if ((n & (n - 1)) == 0) *src = *dst = node ^ step;
    else { *src = (node - step + n) % n; *dst = (node + step) % n; }
}
size_t ohio_send_offset(int v1, int n, int q, size_t m, int s, int d, int l) {
    return (v1 ? ((size_t)s * (size_t)n + (size_t)d) * (size_t)q + (size_t)l
               : ((size_t)d * (size_t)q + (size_t)s) * (size_t)q + (size_t)l) * m;
}
void ohio_pack(unsigned char *sh, const unsigned char *send, int v1,
               int n, int q, size_t m, int local, const int *ranks) {
    if (!m) return;
    for (int d=0; d<n; ++d) {
        int contiguous=1;
        for (int l=1; l<q; ++l)
            if (ranks[d*q+l] != ranks[d*q]+l) contiguous=0;
        size_t off=ohio_send_offset(v1,n,q,m,local,d,0);
        if (contiguous) memcpy(sh+off, send+(size_t)ranks[d*q]*m, (size_t)q*m);
        else for (int l=0; l<q; ++l)
            memcpy(sh+off+(size_t)l*m,send+(size_t)ranks[d*q+l]*m,m);
    }
}
void ohio_unpack(unsigned char *recv, const unsigned char *block, int q,
                 size_t m, int local, const int *ranks) {
    if (!m) return;
    for (int s=0; s<q; ++s)
        memcpy(recv+(size_t)ranks[s]*m,
               block+((size_t)s*(size_t)q+(size_t)local)*m,m);
}
