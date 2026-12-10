#include "ohio.h"
#include "layout.h"
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef OHIO_PIPELINE_ONLY
#define concurrent_peers(n) 0
#else
#define concurrent_peers(n) ((n)==3 || (n)==4)
#endif

#ifdef OHIO_PHASE_PROFILE
/* Per process, used only by the single-threaded profiling benchmark. */
double ohio_phase_seconds[5];
#define PHASE(index, action) do { double begin=MPI_Wtime(); action; ohio_phase_seconds[index]+=MPI_Wtime()-begin; } while(0)
#else
#define PHASE(index, action) do { action; } while(0)
#endif

struct ohio_context {
    MPI_Comm world, local, leaders;
    MPI_Win window;
    int rank, size, local_rank, ppn, nodes, node, logical;
    int *ranks;
    int contiguous_nodes, width;
#ifndef OHIO_TEST_MODEL
    MPI_Datatype gathered, scattered, rank_order;
    int types_ready;
#endif
    MPI_Request *persistent;
    size_t bytes, block, send_size, recv_size;
    unsigned char *send_shared, *recv_shared;
    MPI_Request *requests;
    unsigned char *bruck_temp, *bruck_send, *bruck_recv;
    double paired_gain_us;
    int v3_wins;
    ohio_algorithm algorithm, selected;
};
#define MPI_OK(call) do { int e_=(call); if(e_!=MPI_SUCCESS) { \
    MPI_Abort(c->world,e_); return e_; } } while(0)
static void *required(ohio_context *c, size_t n) {
    void *p=calloc(1,n?n:1);
    if(!p) MPI_Abort(c->world,MPI_ERR_NO_MEM);
    return p;
}
static int agree(MPI_Comm comm, int bad) {
    int any=0; MPI_Allreduce(&bad,&any,1,MPI_INT,MPI_MAX,comm); return any;
}
const char *ohio_name(ohio_algorithm a) {
    static const char *names[]={"mpi","pairwise","bruck","serial","v1","v2","v3","adaptive","v4","width3","all","persistent","recv-first","dest-major","capped","v4-native","gather-dtype","matrix-block"};
    return a>=OHIO_MPI && a<=OHIO_MATRIX ? names[a] : "invalid";
}
int ohio_parse(const char *s, ohio_algorithm *a) {
    for(int i=0;i<=OHIO_MATRIX;++i) if(!strcmp(s,ohio_name((ohio_algorithm)i))) {
        *a=(ohio_algorithm)i; return 1;
    }
    return 0;
}
static int shared_fence(ohio_context *c) {
    /* Lock-all epoch spans the context lifetime. Sync publishes local stores;
     * barrier orders peers, second sync makes their writes visible. */
    MPI_OK(MPI_Win_sync(c->window));
    MPI_OK(MPI_Barrier(c->local));
    MPI_OK(MPI_Win_sync(c->window));
    return MPI_SUCCESS;
}
int ohio_create(MPI_Comm comm,size_t bytes,ohio_algorithm a,
                int test_ppn,int interleave,ohio_context **out) {
#ifdef OHIO_V4_CONTROL
    int default_width=2;
#else
    int default_width=0;
#endif
    return ohio_create_configured(comm,bytes,a,test_ppn,interleave,default_width,0,out);
}
int ohio_create_configured(MPI_Comm comm,size_t bytes,ohio_algorithm a,
                           int test_ppn,int interleave,int requested_width,int budget,
                           ohio_context **out) {
    *out=NULL;
    int inter=0; MPI_Comm_test_inter(comm,&inter);
    if(inter) return MPI_ERR_COMM;
    long threshold=0;
    if(a==OHIO_V4_NATIVE) {
        const char *value=getenv("OHIO_NATIVE_THRESHOLD");
        char *end=NULL;
        if(value) threshold=strtol(value,&end,10);
        if(!value || *end || threshold<1 || threshold>INT_MAX) threshold=-1;
    }
    unsigned long long args[7]={(unsigned long long)bytes,(unsigned long long)a,
        (unsigned long long)test_ppn,(unsigned long long)interleave,(unsigned long long)requested_width,(unsigned long long)budget,(unsigned long long)threshold}, lo[7], hi[7];
    MPI_Allreduce(args,lo,7,MPI_UNSIGNED_LONG_LONG,MPI_MIN,comm);
    MPI_Allreduce(args,hi,7,MPI_UNSIGNED_LONG_LONG,MPI_MAX,comm);
    if(memcmp(lo,hi,sizeof lo) || a<OHIO_MPI || a>OHIO_MATRIX ||
       threshold<0 || requested_width<0 || budget<0 || test_ppn<0 || (interleave!=0 && interleave!=1) || bytes>INT_MAX)
        return MPI_ERR_ARG;
#ifdef OHIO_TEST_MODEL
    if(a==OHIO_GATHER) return MPI_ERR_ARG;
#endif
    if(a==OHIO_V4_NATIVE) a=bytes>=(size_t)threshold ? OHIO_MPI : OHIO_V4;
    ohio_context *c=calloc(1,sizeof *c);
    if(agree(comm,c==NULL)) { free(c); return MPI_ERR_NO_MEM; }
    c->world=c->local=c->leaders=MPI_COMM_NULL; c->window=MPI_WIN_NULL;
    MPI_Comm_dup(comm,&c->world);
    MPI_Comm_rank(c->world,&c->rank); MPI_Comm_size(c->world,&c->size);
    c->bytes=bytes; c->algorithm=a; c->selected=a==OHIO_ADAPTIVE?OHIO_V3:a;
    c->logical=test_ppn>0;
    MPI_Comm physical;
    MPI_OK(MPI_Comm_split_type(c->world,MPI_COMM_TYPE_SHARED,c->rank,MPI_INFO_NULL,&physical));
    int pr,ps; MPI_Comm_rank(physical,&pr); MPI_Comm_size(physical,&ps);
    if(agree(c->world,test_ppn>0 && ps%test_ppn!=0)) {
        MPI_Comm_free(&physical); ohio_destroy(c); return MPI_ERR_DIMS;
    }
    if(test_ppn>0) {
        int color=interleave?pr%(ps/test_ppn):pr/test_ppn;
        MPI_Comm_split(physical,color,c->rank,&c->local); MPI_Comm_free(&physical);
    } else c->local=physical;
    MPI_Comm_rank(c->local,&c->local_rank); MPI_Comm_size(c->local,&c->ppn);
    int qmin,qmax; MPI_Allreduce(&c->ppn,&qmin,1,MPI_INT,MPI_MIN,c->world);
    MPI_Allreduce(&c->ppn,&qmax,1,MPI_INT,MPI_MAX,c->world);
    if(qmin!=qmax) { ohio_destroy(c); return MPI_ERR_DIMS; }
    c->nodes=c->size/c->ppn;
    int leader=c->rank;
    MPI_Bcast(&leader,1,MPI_INT,0,c->local);
    int *leader_by_rank=required(c,(size_t)c->size*sizeof(int));
    MPI_Allgather(&leader,1,MPI_INT,leader_by_rank,1,MPI_INT,c->world);
    int *ids=required(c,(size_t)c->nodes*sizeof(int)); int ni=0;
    for(int r=0;r<c->size;++r) if(leader_by_rank[r]==r) ids[ni++]=r;
    if(ni!=c->nodes) MPI_Abort(c->world,MPI_ERR_TOPOLOGY);
    for(int n=0;n<c->nodes;++n) if(ids[n]==leader) c->node=n;
    c->ranks=required(c,(size_t)c->size*sizeof(int));
    for(int n=0;n<c->nodes;++n) {
        int l=0;
        for(int r=0;r<c->size;++r) if(leader_by_rank[r]==ids[n]) c->ranks[n*c->ppn+l++]=r;
    }
    c->contiguous_nodes=1;
    for(int i=0;i<c->size;++i)
        if(c->ranks[i]!=c->ranks[(i/c->ppn)*c->ppn]+i%c->ppn) c->contiguous_nodes=0;
    free(ids); free(leader_by_rank);
    MPI_Comm_split(c->world,c->local_rank==0?0:MPI_UNDEFINED,c->node,&c->leaders);
    size_t qq,total;
    int bad=!ohio_mul((size_t)c->ppn,(size_t)c->ppn,&qq) ||
        !ohio_mul(qq,bytes,&c->block) || c->block>INT_MAX ||
        !ohio_mul((size_t)c->nodes,c->block,&c->send_size);
    if(agree(c->world,bad)) { ohio_destroy(c); return MPI_ERR_COUNT; }
    int double_buffer=a>=OHIO_V3 && a<=OHIO_CAPPED;
    int remote_slots=concurrent_peers(c->nodes) || c->nodes<3 ? c->nodes-1 : 2;
    if(a>=OHIO_V4 && a<=OHIO_CAPPED) {
        int peers=c->nodes-1;
        int width=a==OHIO_WIDTH3 ? 3 : 2;
        if(a==OHIO_ALL || (a==OHIO_CAPPED && !c->block)) width=peers;
        else if(a==OHIO_CAPPED) {
            width=(int)(65536/c->block);
            if(!width) width=1;
        }
        if(a==OHIO_V4) {
            width=requested_width;
            /* Preserve the measured small-message widths through seven nodes
             * and bound the number of outstanding exchanges on larger jobs. */
            if(!width) width=bytes<=128 ? 6 : (bytes<=512 ? 3 : 2);
            if(budget && c->block) {
                int limit=(int)((size_t)budget/c->block);
                if(width>limit) width=limit ? limit : 1;
            }
        }
        remote_slots=c->width=width<peers ? width : peers;
        if(c->width>INT_MAX/2) { ohio_destroy(c); return MPI_ERR_COUNT; }
    }
    if(!ohio_mul((size_t)(double_buffer?remote_slots:c->nodes),c->block,&c->recv_size) ||
       c->send_size>SIZE_MAX-c->recv_size) { ohio_destroy(c); return MPI_ERR_COUNT; }
    total=c->send_size+c->recv_size;
    if(total>(size_t)PTRDIFF_MAX || c->ppn>INT_MAX/2) {
        ohio_destroy(c); return MPI_ERR_COUNT;
    }
    if(a==OHIO_MPI || a==OHIO_PAIRWISE || a==OHIO_BRUCK) c->send_size=c->recv_size=0;
    else {
        void *base=NULL; MPI_Aint alloc=c->local_rank==0?(MPI_Aint)(total?total:1):0;
        MPI_OK(MPI_Win_allocate_shared(alloc,1,MPI_INFO_NULL,c->local,&base,&c->window));
        MPI_Aint actual; int unit;
        MPI_OK(MPI_Win_shared_query(c->window,0,&actual,&unit,&base));
        int *model=NULL,flag=0;
        MPI_Win_get_attr(c->window,MPI_WIN_MODEL,&model,&flag);
        if(agree(c->world,!base || actual<(MPI_Aint)total || unit!=1 || !flag || !model || *model!=MPI_WIN_UNIFIED)) {
            MPI_Win_free(&c->window); ohio_destroy(c); return MPI_ERR_WIN;
        }
        c->send_shared=base; c->recv_shared=c->send_shared+c->send_size;
        MPI_OK(MPI_Win_lock_all(0,c->window));
    }
#ifndef OHIO_TEST_MODEL
    if(a==OHIO_GATHER) {
        /* Local gather writes one row per source into each destination-node block.
         * Local scatter reads one destination column across all source blocks. */
        MPI_Datatype vector;
        int row=(int)(bytes*c->ppn);
        MPI_OK(MPI_Type_vector(c->nodes,row,(int)c->block,MPI_BYTE,&vector));
        MPI_OK(MPI_Type_create_resized(vector,0,row,&c->gathered));
        MPI_OK(MPI_Type_free(&vector));
        MPI_OK(MPI_Type_vector(c->size,(int)bytes,row,MPI_BYTE,&vector));
        MPI_OK(MPI_Type_create_resized(vector,0,(MPI_Aint)bytes,&c->scattered));
        MPI_OK(MPI_Type_free(&vector));
        MPI_Aint *offsets=required(c,(size_t)c->size*sizeof(*offsets));
        for(int i=0;i<c->size;i++) offsets[i]=(MPI_Aint)(bytes*c->ranks[i]);
        MPI_OK(MPI_Type_create_hindexed_block(c->size,(int)bytes,offsets,MPI_BYTE,&c->rank_order));
        free(offsets);
        MPI_OK(MPI_Type_commit(&c->rank_order));
        MPI_OK(MPI_Type_commit(&c->gathered));
        MPI_OK(MPI_Type_commit(&c->scattered));
        c->types_ready=1;
    }
#endif
    if(a==OHIO_BRUCK) {
        size_t rankbytes=(size_t)c->size*bytes;
        if(rankbytes>INT_MAX) { ohio_destroy(c); return MPI_ERR_COUNT; }
        c->bruck_temp=required(c,rankbytes); c->bruck_send=required(c,rankbytes);
        c->bruck_recv=required(c,rankbytes);
    }
    c->requests=required(c,(size_t)2*(size_t)(c->ppn<3?3:c->ppn)*sizeof(MPI_Request));
    if(c->width>c->ppn && c->width>3) {
        free(c->requests);
        c->requests=required(c,(size_t)c->width*2*sizeof(MPI_Request));
    }
    if(a==OHIO_PERSIST && !c->local_rank) {
        c->persistent=required(c,(size_t)(c->nodes-1)*2*sizeof(MPI_Request));
        for(int i=1;i<c->nodes;++i) {
            int src,dst;
            ohio_peer(c->nodes,c->node,i,&src,&dst);
            MPI_Request *pair=c->persistent+2*(size_t)(i-1);
            MPI_OK(MPI_Recv_init(c->recv_shared+(i-1)%c->width*c->block,(int)c->block,
                                 MPI_BYTE,src,0,c->leaders,pair));
            MPI_OK(MPI_Send_init(c->send_shared+dst*c->block,(int)c->block,
                                 MPI_BYTE,dst,0,c->leaders,pair+1));
        }
    }
    *out=c; return MPI_SUCCESS;
}
static unsigned char *receive_block(ohio_context *c,int step,int src) {
    if(c->algorithm==OHIO_V4 && c->width==2) return c->recv_shared+(size_t)((step-1)%2)*c->block;
    if(c->algorithm>=OHIO_V4) return c->recv_shared+(size_t)((step-1)%c->width)*c->block;
    int dbl=c->algorithm==OHIO_V3 || c->algorithm==OHIO_ADAPTIVE;
    return c->recv_shared+(size_t)(dbl?(concurrent_peers(c->nodes) ? step-1 : (step-1)%2):src)*c->block;
}
static int post(ohio_context *c,int step,int src,int dst,int *count) {
    if(c->local_rank!=0) return MPI_SUCCESS;
    unsigned char *r=receive_block(c,step,src);
    int v1=c->algorithm==OHIO_V1;
    if(src==c->node && dst==c->node) {
        for(int j=0;j<c->ppn;++j)
            memcpy(r+(size_t)j*(size_t)c->ppn*c->bytes,
                   c->send_shared+ohio_send_offset(v1,c->nodes,c->ppn,c->bytes,j,dst,0),
                   (size_t)c->ppn*c->bytes);
    } else if(v1) {
        int len=(int)((size_t)c->ppn*c->bytes);
        /* Same source/tag and ordered posting match rows; no ppn-sized tag range. */
        for(int j=0;j<c->ppn;++j) {
            MPI_OK(MPI_Irecv(r+(size_t)j*(size_t)len,len,MPI_BYTE,src,0,c->leaders,&c->requests[(*count)++]));
            MPI_OK(MPI_Isend(c->send_shared+ohio_send_offset(1,c->nodes,c->ppn,c->bytes,j,dst,0),
                len,MPI_BYTE,dst,0,c->leaders,&c->requests[(*count)++]));
        }
    } else {
        MPI_OK(MPI_Irecv(r,(int)c->block,MPI_BYTE,src,0,c->leaders,&c->requests[(*count)++]));
        MPI_OK(MPI_Isend(c->send_shared+(size_t)dst*c->block,(int)c->block,MPI_BYTE,dst,0,
                        c->leaders,&c->requests[(*count)++]));
    }
    return MPI_SUCCESS;
}
static void unpack_v4(ohio_context *c,void *out,unsigned char *block,int node) {
    int *ranks=c->ranks+node*c->ppn;
    if(c->selected!=OHIO_DEST) {
        ohio_unpack(out,block,c->ppn,c->bytes,c->local_rank,ranks);
        return;
    }
    unsigned char *row=block+(size_t)c->local_rank*c->ppn*c->bytes;
    if(c->contiguous_nodes)
        memcpy((unsigned char*)out+(size_t)ranks[0]*c->bytes,row,c->ppn*c->bytes);
    else for(int j=0;j<c->ppn;++j)
        memcpy((unsigned char*)out+(size_t)ranks[j]*c->bytes,row+j*c->bytes,c->bytes);
}
int ohio_exchange(ohio_context *c,const void *s,void *r) {
    /* Buffers must hold size*bytes, be disjoint and valid. No in-place/datatype API. */
#ifndef OHIO_TEST_MODEL
    if(c->selected==OHIO_GATHER) {
        /* Direct local gather/scatter avoids the Intel 2018 tree collective's
         * temporary buffers for noncontiguous types with a resized extent. */
        if(!c->bytes) return MPI_SUCCESS;
        int pending=0;
        if(!c->local_rank) {
            for(int j=0;j<c->ppn;++j)
                MPI_OK(MPI_Irecv(c->send_shared+(size_t)j*c->ppn*c->bytes,1,c->gathered,
                                 j,0,c->local,&c->requests[pending++]));
        }
        MPI_OK(MPI_Isend(s,1,c->rank_order,0,0,c->local,&c->requests[pending++]));
        MPI_OK(MPI_Waitall(pending,c->requests,MPI_STATUSES_IGNORE));
        if(!c->local_rank) MPI_OK(MPI_Alltoall(c->send_shared,(int)c->block,MPI_BYTE,
                                c->recv_shared,(int)c->block,MPI_BYTE,c->leaders));
        pending=0;
        MPI_OK(MPI_Irecv(r,1,c->rank_order,0,1,c->local,&c->requests[pending++]));
        if(!c->local_rank) {
            for(int j=0;j<c->ppn;++j)
                MPI_OK(MPI_Isend(c->recv_shared+(size_t)j*c->bytes,1,c->scattered,
                                 j,1,c->local,&c->requests[pending++]));
        }
        MPI_OK(MPI_Waitall(pending,c->requests,MPI_STATUSES_IGNORE));
        return MPI_SUCCESS;
    }
#endif
    if(c->selected==OHIO_MATRIX) {
        ohio_pack(c->send_shared,s,0,c->nodes,c->ppn,c->bytes,c->local_rank,c->ranks);
        MPI_OK(shared_fence(c));
        if(!c->local_rank) MPI_OK(MPI_Alltoall(c->send_shared,(int)c->block,MPI_BYTE,
                                c->recv_shared,(int)c->block,MPI_BYTE,c->leaders));
        MPI_OK(shared_fence(c));
        for(int src=0;src<c->nodes;src++)
            ohio_unpack(r,c->recv_shared+src*c->block,c->ppn,c->bytes,c->local_rank,c->ranks+src*c->ppn);
        return MPI_SUCCESS;
    }
    if(c->selected==OHIO_MPI) {
        MPI_OK(MPI_Alltoall(s,(int)c->bytes,MPI_BYTE,r,(int)c->bytes,MPI_BYTE,c->world));
        return MPI_SUCCESS;
    }
    if(c->selected==OHIO_PAIRWISE) {
        for(int i=0;i<c->size;++i) {
            int src,dst; ohio_peer(c->size,c->rank,i,&src,&dst);
            MPI_OK(MPI_Sendrecv((const unsigned char*)s+(size_t)dst*c->bytes,(int)c->bytes,MPI_BYTE,dst,0,
                (unsigned char*)r+(size_t)src*c->bytes,(int)c->bytes,MPI_BYTE,src,0,c->world,MPI_STATUS_IGNORE));
        }
        return MPI_SUCCESS;
    }
    if(c->selected==OHIO_BRUCK) {
        for(int i=0;i<c->size;++i)
            memcpy(c->bruck_temp+(size_t)i*c->bytes,
                   (const unsigned char*)s+(size_t)((c->rank+i)%c->size)*c->bytes,c->bytes);
        for(size_t step=1;step<(size_t)c->size;step*=2) {
            size_t count=0;
            for(int i=0;i<c->size;++i) if((size_t)i & step) {
                memcpy(c->bruck_send+count*c->bytes,c->bruck_temp+(size_t)i*c->bytes,c->bytes); ++count;
            }
            int dst=(int)(((size_t)c->rank+step)%(size_t)c->size);
            int src=(int)(((size_t)c->rank+(size_t)c->size-step)%(size_t)c->size);
            MPI_OK(MPI_Sendrecv(c->bruck_send,(int)(count*c->bytes),MPI_BYTE,dst,0,
                c->bruck_recv,(int)(count*c->bytes),MPI_BYTE,src,0,c->world,MPI_STATUS_IGNORE));
            count=0;
            for(int i=0;i<c->size;++i) if((size_t)i & step) {
                memcpy(c->bruck_temp+(size_t)i*c->bytes,c->bruck_recv+count*c->bytes,c->bytes); ++count;
            }
        }
        for(int i=0;i<c->size;++i)
            memcpy((unsigned char*)r+(size_t)((c->rank-i+c->size)%c->size)*c->bytes,
                   c->bruck_temp+(size_t)i*c->bytes,c->bytes);
        return MPI_SUCCESS;
    }
    if(c->selected==OHIO_V3 || c->selected>=OHIO_V4) {
        /* Each rank owns one row of every destination-node block. */
        PHASE(0, if(c->selected==OHIO_DEST) {
            for(int d=0;d<c->nodes;++d) for(int j=0;j<c->ppn;++j)
                memcpy(c->send_shared+d*c->block+((size_t)j*c->ppn+c->local_rank)*c->bytes,
                       (const unsigned char*)s+(size_t)c->ranks[d*c->ppn+j]*c->bytes,c->bytes);
        } else if(c->contiguous_nodes) {
            size_t row=(size_t)c->ppn*c->bytes;
            for(int d=0;d<c->nodes;++d)
                memcpy(c->send_shared+(size_t)d*c->block+(size_t)c->local_rank*row,
                       (const unsigned char *)s+(size_t)c->ranks[d*c->ppn]*c->bytes,row);
        } else {
            ohio_pack(c->send_shared,s,0,c->nodes,c->ppn,c->bytes,c->local_rank,c->ranks);
        });
        PHASE(1, MPI_OK(shared_fence(c)));
        /* The local block is ready in the send window. Read it directly while
         * the first remote exchange is in flight, then alternate receive slots. */
        int previous=c->node;
        unsigned char *ready=c->send_shared+(size_t)c->node*c->block;
        if(c->selected==OHIO_V4 && c->width==2 && c->nodes>1) {
            for(int first=1;first<c->nodes;first+=2) {
                int count=0, sources[2];
                int width=c->nodes-first>=2 ? 2 : 1;
                for(int j=0;j<width;++j) {
                    int dst;
                    ohio_peer(c->nodes,c->node,first+j,&sources[j],&dst);
                    PHASE(2, MPI_OK(post(c,first+j,sources[j],dst,&count)));
                }
                if(first==1)
                    PHASE(4, ohio_unpack(r,ready,c->ppn,c->bytes,c->local_rank,c->ranks+c->node*c->ppn));
                if(c->local_rank==0) PHASE(3, MPI_OK(MPI_Waitall(count,c->requests,MPI_STATUSES_IGNORE)));
                PHASE(1, MPI_OK(shared_fence(c)));
                for(int j=0;j<width;++j) {
                    int src=sources[j];
                    PHASE(4, ohio_unpack(r,receive_block(c,first+j,src),c->ppn,c->bytes,c->local_rank,c->ranks+src*c->ppn));
                }
                /* Protect both slots before reuse. Across calls the pack fence suffices. */
                if(first+width<c->nodes) PHASE(1, MPI_OK(shared_fence(c)));
            }
            return MPI_SUCCESS;
        }
        if(c->selected>=OHIO_V4 && c->nodes>1) {
            int width;
            for(int first=1;first<c->nodes;first+=width) {
                int count=0, sources[c->width];
                width=c->nodes-first<c->width ? c->nodes-first : c->width;
                MPI_Request *batch=c->requests;
                if(c->persistent) batch=c->persistent+2*(size_t)(first-1);
                for(int j=0;j<width;++j) {
                    int dst;
                    ohio_peer(c->nodes,c->node,first+j,&sources[j],&dst);
                    if(c->selected==OHIO_PERSIST) {
                        if(!c->local_rank) PHASE(2, {
                            MPI_OK(MPI_Start(&batch[count++]));
                            MPI_OK(MPI_Start(&batch[count++]));
                        });
                    } else if(c->selected==OHIO_RECV_FIRST) {
                        if(!c->local_rank) PHASE(2, MPI_OK(MPI_Irecv(receive_block(c,first+j,sources[j]),
                            (int)c->block,MPI_BYTE,sources[j],0,c->leaders,&batch[count++])));
                    } else PHASE(2, MPI_OK(post(c,first+j,sources[j],dst,&count)));
                }
                if(c->selected==OHIO_RECV_FIRST && !c->local_rank)
                    for(int j=0;j<width;++j) {
                        int src,dst;
                        ohio_peer(c->nodes,c->node,first+j,&src,&dst);
                        PHASE(2, MPI_OK(MPI_Isend(c->send_shared+dst*c->block,(int)c->block,
                            MPI_BYTE,dst,0,c->leaders,&batch[count++])));
                    }
                if(first==1)
                    PHASE(4, unpack_v4(c,r,ready,c->node));
                if(c->local_rank==0) PHASE(3, MPI_OK(MPI_Waitall(count,batch,MPI_STATUSES_IGNORE)));
                PHASE(1, MPI_OK(shared_fence(c)));
                for(int j=0;j<width;++j) {
                    int src=sources[j];
                    PHASE(4, unpack_v4(c,r,receive_block(c,first+j,src),src));
                }
                /* Protect both slots before reuse. Across calls the pack fence suffices. */
                if(first+width<c->nodes) PHASE(1, MPI_OK(shared_fence(c)));
            }
            return MPI_SUCCESS;
        }
        if(c->selected==OHIO_DEST && c->nodes==1) {
            PHASE(4, unpack_v4(c,r,ready,c->node));
            MPI_OK(shared_fence(c)); return MPI_SUCCESS;
        }
        if(concurrent_peers(c->nodes)) {
            /* Each remote partner owns a slot until the next pack fence. */
            int count=0;
            int sources[3];
            for(int step=1;step<c->nodes;++step) {
                int dst;
                ohio_peer(c->nodes,c->node,step,&sources[step-1],&dst);
                PHASE(2, MPI_OK(post(c,step,sources[step-1],dst,&count)));
            }
            PHASE(4, ohio_unpack(r,ready,c->ppn,c->bytes,c->local_rank,c->ranks+c->node*c->ppn));
            if(c->local_rank==0) PHASE(3, MPI_OK(MPI_Waitall(count,c->requests,MPI_STATUSES_IGNORE)));
            PHASE(1, MPI_OK(shared_fence(c)));
            for(int step=1;step<c->nodes;++step) {
                int src=sources[step-1];
                PHASE(4, ohio_unpack(r,receive_block(c,step,src),c->ppn,c->bytes,c->local_rank,c->ranks+src*c->ppn));
            }
            return MPI_SUCCESS;
        }
        for(int step=1;step<c->nodes;++step) {
            int src,dst,count=0;
            ohio_peer(c->nodes,c->node,step,&src,&dst);
            PHASE(2, MPI_OK(post(c,step,src,dst,&count)));
            PHASE(4, ohio_unpack(r,ready,c->ppn,c->bytes,c->local_rank,c->ranks+previous*c->ppn));
            if(c->local_rank==0) PHASE(3, MPI_OK(MPI_Waitall(count,c->requests,MPI_STATUSES_IGNORE)));
            PHASE(1, MPI_OK(shared_fence(c)));
            ready=receive_block(c,step,src);
            previous=src;
        }
        PHASE(4, ohio_unpack(r,ready,c->ppn,c->bytes,c->local_rank,c->ranks+previous*c->ppn));
        /* Only a one-node call drains from the send window. Remote receive
         * slots remain untouched until all peers reach the next pack fence. */
        if(c->nodes==1) PHASE(1, MPI_OK(shared_fence(c)));
        return MPI_SUCCESS;
    }
    ohio_pack(c->send_shared,s,c->algorithm==OHIO_V1,c->nodes,c->ppn,c->bytes,c->local_rank,c->ranks);
    MPI_OK(shared_fence(c));
    int prev=-1;
    for(int i=0;i<c->nodes;++i) {
        int src,dst,count=0; ohio_peer(c->nodes,c->node,i,&src,&dst);
        MPI_OK(post(c,i,src,dst,&count));
        if(c->selected!=OHIO_SERIAL && i>0)
            ohio_unpack(r,receive_block(c,i-1,prev),c->ppn,c->bytes,c->local_rank,c->ranks+prev*c->ppn);
        if(c->local_rank==0) MPI_OK(MPI_Waitall(count,c->requests,MPI_STATUSES_IGNORE));
        MPI_OK(shared_fence(c)); /* publish completion AND finish all previous readers */
        if(c->selected==OHIO_SERIAL) {
            ohio_unpack(r,receive_block(c,i,src),c->ppn,c->bytes,c->local_rank,c->ranks+src*c->ppn);
            MPI_OK(shared_fence(c));
        }
        prev=src;
    }
    if(c->selected!=OHIO_SERIAL) {
        ohio_unpack(r,receive_block(c,c->nodes-1,prev),c->ppn,c->bytes,c->local_rank,c->ranks+prev*c->ppn);
        MPI_OK(shared_fence(c)); /* drain before next call can overwrite shared data */
    }
    return MPI_SUCCESS;
}
static int compare_time(const void *left, const void *right) {
    double a=*(const double *)left, b=*(const double *)right;
    return (a>b)-(a<b);
}
int ohio_calibrate(ohio_context *c,const void *s,void *r,int warm,int iters) {
    if(c->algorithm!=OHIO_ADAPTIVE) return MPI_ERR_ARG;
    int args[2]={warm,iters},lo[2],hi[2];
    MPI_Allreduce(args,lo,2,MPI_INT,MPI_MIN,c->world);
    MPI_Allreduce(args,hi,2,MPI_INT,MPI_MAX,c->world);
    if(warm<0 || iters<1 || memcmp(lo,hi,sizeof lo)) return MPI_ERR_ARG;
    enum { rounds=6 };
    double times[2][rounds], gains[rounds];
    for(int candidate=0;candidate<2;++candidate) {
        c->selected=candidate?OHIO_V3:OHIO_MPI;
        for(int i=0;i<warm;++i) MPI_OK(ohio_exchange(c,s,r));
    }
    for(int round=0;round<rounds;++round) for(int order=0;order<2;++order) {
        int candidate=(order+round)%2;
        c->selected=candidate?OHIO_V3:OHIO_MPI;
        for(int i=0;i<warm;++i) MPI_OK(ohio_exchange(c,s,r));
        MPI_OK(MPI_Barrier(c->world)); double t=MPI_Wtime();
        for(int i=0;i<iters;++i) MPI_OK(ohio_exchange(c,s,r));
        t=(MPI_Wtime()-t)/iters;
        MPI_OK(MPI_Allreduce(&t,&times[candidate][round],1,MPI_DOUBLE,MPI_MAX,c->world));
    }
    c->v3_wins=0;
    for(int i=0;i<rounds;++i) {
        gains[i]=times[0][i]-times[1][i];
        if(gains[i]>0) ++c->v3_wins;
    }
    qsort(gains,rounds,sizeof gains[0],compare_time);
    c->paired_gain_us=(gains[2]+gains[3])*0.5e6;
    c->selected=c->paired_gain_us>0 ? OHIO_V3 : OHIO_MPI;
    return MPI_SUCCESS;
}
void ohio_get_info(const ohio_context *c,ohio_info *i) {
    i->ranks=c->size; i->nodes=c->nodes; i->ppn=c->ppn; i->logical_nodes=c->logical;
    i->bytes_per_peer=c->bytes; i->shared_send_bytes=c->send_size; i->shared_recv_bytes=c->recv_size;
    i->selected=c->selected;
    i->paired_gain_us=c->paired_gain_us; i->v3_wins=c->v3_wins;
    i->local_scratch_bytes=c->algorithm==OHIO_BRUCK?3*(size_t)c->size*c->bytes:0;
    i->remote_sends_per_node=(size_t)(c->nodes-1)*(size_t)(c->algorithm==OHIO_V1?c->ppn:1);
    if(c->selected==OHIO_MPI || c->selected==OHIO_BRUCK) i->remote_sends_per_node=0; /* library-dependent */
    if(c->selected==OHIO_PAIRWISE) i->remote_sends_per_node=(size_t)(c->nodes-1)*(size_t)c->ppn*(size_t)c->ppn;
}
void ohio_destroy(ohio_context *c) {
    if(!c) return;
#ifndef OHIO_TEST_MODEL
    if(c->types_ready) {
        MPI_Type_free(&c->rank_order);
        MPI_Type_free(&c->gathered);
        MPI_Type_free(&c->scattered);
    }
#endif
    if(c->persistent) {
        for(size_t j=0;j<2*(size_t)(c->nodes-1);++j) MPI_Request_free(&c->persistent[j]);
        free(c->persistent);
    }
    if(c->window!=MPI_WIN_NULL) { MPI_Win_unlock_all(c->window); MPI_Win_free(&c->window); }
    if(c->leaders!=MPI_COMM_NULL) MPI_Comm_free(&c->leaders);
    if(c->local!=MPI_COMM_NULL) MPI_Comm_free(&c->local);
    if(c->world!=MPI_COMM_NULL) MPI_Comm_free(&c->world);
    free(c->requests); free(c->ranks);
    free(c->bruck_temp); free(c->bruck_send); free(c->bruck_recv); free(c);
}
