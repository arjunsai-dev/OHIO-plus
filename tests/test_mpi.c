#include "ohio.h"
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"FAIL rank %d line %d: %s\n",rank,__LINE__,#x); MPI_Abort(MPI_COMM_WORLD,1); } } while(0)
static unsigned char pattern(int src,int dst,size_t k,int epoch) {
    uint64_t x=((uint64_t)src<<32) ^ (uint64_t)dst*UINT64_C(0x9e3779b97f4a7c15) ^
        (uint64_t)k*UINT64_C(0xbf58476d1ce4e5b9) ^ (uint64_t)epoch*UINT64_C(0x94d049bb133111eb);
    x^=x>>30; x*=UINT64_C(0xbf58476d1ce4e5b9); x^=x>>27; return (unsigned char)(x^(x>>32));
}
/* Exercise the production local-only path on each physical shared domain.
 * Every peer supplies a different value on each call, including back-to-back
 * exchanges with no reference collective between them. */
static int check_shared_domain(int rank) {
    MPI_Comm local;
    CHECK(MPI_Comm_split_type(MPI_COMM_WORLD,MPI_COMM_TYPE_SHARED,rank,MPI_INFO_NULL,&local)==MPI_SUCCESS);
    int me,peers;
    MPI_Comm_rank(local,&me);
    MPI_Comm_size(local,&peers);
    ohio_context *ctx=NULL;
    CHECK(ohio_create(local,sizeof(int),OHIO_V3,0,0,&ctx)==MPI_SUCCESS);
    ohio_info info;
    ohio_get_info(ctx,&info);
    CHECK(info.nodes==1 && info.ppn==peers && info.remote_sends_per_node==0);
    int *send=malloc((size_t)peers*sizeof(int)), *recv=malloc((size_t)peers*sizeof(int));
    CHECK(send && recv);
    for(int epoch=0;epoch<8;++epoch) {
        for(int d=0;d<peers;++d) send[d]=epoch+8*(me*peers+d);
        CHECK(ohio_exchange(ctx,send,recv)==MPI_SUCCESS);
        for(int src=0;src<peers;++src) CHECK(recv[src]==epoch+8*(src*peers+me));
    }
    if(me==0) printf("PASS V3 shared window: leader world rank=%d peers=%d epochs=8 remote sends=0\n",rank,peers);
    free(send); free(recv);
    ohio_destroy(ctx);
    MPI_Comm_free(&local);
    return me;
}
int main(int argc,char **argv) {
    MPI_Init(&argc,&argv); int rank,p; MPI_Comm_rank(MPI_COMM_WORLD,&rank); MPI_Comm_size(MPI_COMM_WORLD,&p);
#if defined(__linux__) && !defined(OHIO_TEST_MODEL)
    char host[MPI_MAX_PROCESSOR_NAME],line[512];
    int host_length;
    MPI_Get_processor_name(host,&host_length);
    FILE *status=fopen("/proc/self/status","r");
    if(status) {
        while(fgets(line,sizeof line,status))
            if(strncmp(line,"Cpus_allowed_list:",18)==0)
                printf("binding %.*s %s",host_length,host,line+18);
        fclose(status);
    }
#endif
    int q=argc>1?atoi(argv[1]):0;
    int quick=argc>2?atoi(argv[2]):0;
    ohio_algorithm only=OHIO_MPI;
    if(argc>3) CHECK(ohio_parse(argv[3],&only));
    const size_t sizes[]={0,1,2,3,7,8,31,63,64,127,128,255,256,511,512,1024,4097,65536};
    int local_rank=check_shared_domain(rank);
    long cases=0;
    for(int order=0;order<3;++order) {
        MPI_Comm comm;
        /* Reverse rank ordering; independent subcommunicators exercise isolation. */
        MPI_Comm_split(MPI_COMM_WORLD,order==2 && q==0?local_rank%2:0,order==0?rank:p-rank,&comm);
        int r,sz; MPI_Comm_rank(comm,&r); MPI_Comm_size(comm,&sz);
        for(int ai=0;ai<=OHIO_MATRIX;++ai) {
            if(ai==OHIO_V4_NATIVE) continue; /* selector has a separate threshold test */
#ifdef OHIO_TEST_MODEL
            if(ai==OHIO_GATHER) continue; /* model has no derived datatype engine */
#endif
            if(argc>3 && ai!=(int)only) continue;
            for(size_t z=0;z<sizeof sizes/sizeof sizes[0];++z) {
                size_t m=sizes[z]; if(quick && m>1024) continue;
                size_t len=(size_t)sz*m;
                unsigned char *sb=malloc(len+128),*rb=malloc(len+128),*ref=malloc(len?len:1),*copy=malloc(len?len:1);
                CHECK(sb&&rb&&ref&&copy);
                memset(sb,0xd3,len+128); memset(rb,0xe7,len+128);
                unsigned char *s=sb+64,*v=rb+64;
                ohio_context *c=NULL;
                CHECK(ohio_create(comm,m,(ohio_algorithm)ai,q,order==1,&c)==MPI_SUCCESS);
                ohio_info info; ohio_get_info(c,&info);
                size_t block=(size_t)info.ppn*(size_t)info.ppn*m;
                if(ai>=OHIO_SERIAL) {
                    CHECK(info.shared_send_bytes==(size_t)info.nodes*block);
                    int slots=info.nodes>4?2:info.nodes-1;
#ifdef OHIO_PIPELINE_ONLY
                    if(slots>2) slots=2;
#endif
                    if(ai>=OHIO_V4 && ai<=OHIO_CAPPED) {
                        slots=ai==OHIO_WIDTH3 ? 3 : 2;
#ifndef OHIO_V4_CONTROL
                        if(ai==OHIO_V4) slots=m<=128 ? info.nodes-1 : (m<=512 ? 3 : 2);
#endif
                        if(ai==OHIO_ALL || (ai==OHIO_CAPPED && !block)) slots=info.nodes-1;
                        else if(ai==OHIO_CAPPED) slots=block>65536 ? 1 : (int)(65536/block);
                        if(slots>=info.nodes) slots=info.nodes-1;
                    }
                    CHECK(info.shared_recv_bytes==(size_t)(ai>=OHIO_V3 && ai<=OHIO_CAPPED?slots:info.nodes)*block);
                }
                for(int epoch=0;epoch<4;++epoch) {
                    for(int d=0;d<sz;++d) for(size_t k=0;k<m;++k) s[(size_t)d*m+k]=pattern(r,d,k,epoch);
                    memcpy(copy,s,len); memset(v,0x91,len);
                    MPI_Alltoall(s,(int)m,MPI_BYTE,ref,(int)m,MPI_BYTE,comm);
                    if(ai==OHIO_ADAPTIVE && epoch==0) CHECK(ohio_calibrate(c,s,v,1,2)==MPI_SUCCESS);
                    /* Perturb arrivals to expose assumptions about simultaneous entry. */
                    if(r==epoch%sz) { double end=MPI_Wtime()+0.0001; while(MPI_Wtime()<end) {} }
                    CHECK(ohio_exchange(c,s,v)==MPI_SUCCESS);
                    CHECK(memcmp(v,ref,len)==0 && memcmp(s,copy,len)==0);
                    for(int src=0;src<sz;++src) for(size_t k=0;k<m;++k)
                        CHECK(v[(size_t)src*m+k]==pattern(src,r,k,epoch));
                    for(int k=0;k<64;++k) CHECK(sb[k]==0xd3 && sb[len+64+(size_t)k]==0xd3 && rb[k]==0xe7 && rb[len+64+(size_t)k]==0xe7);
                    ++cases;
                }
                ohio_destroy(c); free(sb);free(rb);free(ref);free(copy);
            }
        }
        /* Invalid and inconsistent collective arguments must fail coherently. */
        ohio_context *c=NULL;
        CHECK(ohio_create(comm,(size_t)INT_MAX+1,OHIO_V3,0,0,&c)!=MPI_SUCCESS && c==NULL);
        CHECK(ohio_create(comm,1,(ohio_algorithm)99,0,0,&c)!=MPI_SUCCESS);
        if(sz>1) {
            CHECK(ohio_create(comm,(size_t)(r+1),OHIO_V3,0,0,&c)!=MPI_SUCCESS);
            CHECK(ohio_create(comm,8,r==0?OHIO_V2:OHIO_V3,0,0,&c)!=MPI_SUCCESS);
        }
        MPI_Comm_free(&comm);
    }
#ifdef OHIO_TEST_MODEL
    const char *kind="MODEL";
#else
    const char *kind="MPI";
#endif
    if(rank==0) printf("PASS %s ranks=%d logical_ppn=%d: %ld exchanges per rank; all algorithms, byte oracle, native oracle, guards, reordered/subcommunicators\n",kind,p,q,cases);
    MPI_Finalize(); return 0;
}
