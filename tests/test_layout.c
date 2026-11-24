#include "layout.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned char value(int s,int d,size_t k,int epoch) {
    uint64_t x=(uint64_t)(s+1)*UINT64_C(0x9e3779b97f4a7c15) ^
        (uint64_t)(d+1)*UINT64_C(0xbf58476d1ce4e5b9) ^ (uint64_t)k ^ (uint64_t)epoch*37;
    x^=x>>30; x*=UINT64_C(0xbf58476d1ce4e5b9); x^=x>>27;
    return (unsigned char)(x^(x>>32));
}
int main(void) {
    size_t out;
    assert(!ohio_mul(SIZE_MAX,2,&out)); assert(ohio_mul(SIZE_MAX,1,&out)&&out==SIZE_MAX);
    assert(ohio_mul(0,SIZE_MAX,&out)&&out==0);
    const size_t sizes[]={0,1,3,8,63,64,127,1024};
    int cases=0;
    for(int n=1;n<=9;++n) for(int q=1;q<=7;++q) {
        int p=n*q; int *map=malloc((size_t)p*sizeof(int));
        for(int order=0;order<3;++order) {
            for(int node=0;node<n;++node) for(int l=0;l<q;++l)
                map[node*q+l]=order==0?node*q+l:order==1?p-1-(node*q+l):l*n+node;
            for(size_t z=0;z<sizeof sizes/sizeof sizes[0];++z) for(int v1=0;v1<2;++v1) {
                size_t m=sizes[z], block=(size_t)q*(size_t)q*m;
                size_t nodebytes=(size_t)n*block, rankbytes=(size_t)p*m;
                unsigned char *all=calloc((size_t)n*nodebytes+1,1);
                unsigned char *send=malloc(rankbytes+1),*recv=malloc(rankbytes+1);
                unsigned char *rb=malloc(block+1);
                for(int sn=0;sn<n;++sn) for(int sl=0;sl<q;++sl) {
                    int sr=map[sn*q+sl];
                    for(int d=0;d<p;++d) for(size_t k=0;k<m;++k)
                        send[(size_t)d*m+k]=value(sr,d,k,42);
                    ohio_pack(all+(size_t)sn*nodebytes,send,v1,n,q,m,sl,map);
                }
                for(int dn=0;dn<n;++dn) for(int dl=0;dl<q;++dl) {
                    memset(recv,0xa5,rankbytes); int dr=map[dn*q+dl];
                    unsigned char *seen=calloc((size_t)n,1);
                    for(int step=0;step<n;++step) {
                        int sn,dst,backsrc,backdst;
                        ohio_peer(n,dn,step,&sn,&dst);
                        ohio_peer(n,sn,step,&backsrc,&backdst);
                        assert(backdst==dn && !seen[sn]); seen[sn]=1;
                        for(int sl=0;sl<q;++sl)
                            memcpy(rb+(size_t)sl*(size_t)q*m,
                                all+(size_t)sn*nodebytes+ohio_send_offset(v1,n,q,m,sl,dn,0),(size_t)q*m);
                        ohio_unpack(recv,rb,q,m,dl,map+sn*q);
                    }
                    for(int sr=0;sr<p;++sr) for(size_t k=0;k<m;++k)
                        assert(recv[(size_t)sr*m+k]==value(sr,dr,k,42));
                    free(seen);
                }
                free(all); free(send); free(recv); free(rb); ++cases;
            }
        }
        free(map);
    }
    printf("PASS layout: %d topology/layout/size cases, independent byte oracle\n",cases);
    return 0;
}
