/* Distributed dense matrix transpose kernel. This is NOT the paper's CPMD.
 * Input is row-block distributed; output is row-block distributed A^T.
 * Pack/unpack and computation are included in measured kernel time. */
#include "ohio.h"
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void die(const char *m) { fprintf(stderr,"%s\n",m); MPI_Abort(MPI_COMM_WORLD,2); }
static int positive(const char *s) { char *e; long v=strtol(s,&e,10); if(!*s||*e||v<1||v>4096) die("integer must be 1..4096"); return (int)v; }
int main(int argc,char **argv) {
    MPI_Init(&argc,&argv); int rank,p; MPI_Comm_rank(MPI_COMM_WORLD,&rank); MPI_Comm_size(MPI_COMM_WORLD,&p);
    ohio_algorithm a=OHIO_V3;
    if(argc>1&&!ohio_parse(argv[1],&a)) die("unknown algorithm");
    int b=argc>2?positive(argv[2]):8,iters=argc>3?positive(argv[3]):100;
    int q=argc>4?positive(argv[4]):0;
    size_t n=(size_t)p*(size_t)b, len=(size_t)b*n;
    if(n && (len/n!=(size_t)b || len>SIZE_MAX/sizeof(double))) die("size overflow");
    double *in=malloc(len*sizeof(double)),*out=malloc(len*sizeof(double));
    double *send=malloc(len*sizeof(double)),*recv=malloc(len*sizeof(double));
    if(!in||!out||!send||!recv) die("allocation failed");
    for(int i=0;i<b;++i) for(size_t j=0;j<n;++j) in[(size_t)i*n+j]=(double)(((size_t)rank*(size_t)b+(size_t)i)*n+j);
    MPI_Barrier(MPI_COMM_WORLD); double start=MPI_Wtime();
    ohio_context *c=NULL;
    if(ohio_create(MPI_COMM_WORLD,(size_t)b*(size_t)b*sizeof(double),a,q,0,&c)!=MPI_SUCCESS) die("context failed");
    double elapsed=(MPI_Wtime()-start)*1e6,setup;
    MPI_Reduce(&elapsed,&setup,1,MPI_DOUBLE,MPI_MAX,0,MPI_COMM_WORLD);
    ohio_info info; ohio_get_info(c,&info);
    memset(send,0,len*sizeof(double));
    double calibration=0;
    if(a==OHIO_ADAPTIVE) { double t=MPI_Wtime(); ohio_calibrate(c,send,recv,100,100); calibration=MPI_Wtime()-t; }
    double t=0;
    for(int it=-100;it<iters;++it) {
        if(it==0) { MPI_Barrier(MPI_COMM_WORLD); t=MPI_Wtime(); }
        for(int d=0;d<p;++d) for(int i=0;i<b;++i)
            memcpy(send+((size_t)d*(size_t)b+(size_t)i)*(size_t)b,
                   in+(size_t)i*n+(size_t)d*(size_t)b,(size_t)b*sizeof(double));
        ohio_exchange(c,send,recv);
        for(int src=0;src<p;++src) for(int i=0;i<b;++i) for(int j=0;j<b;++j)
            out[(size_t)j*n+(size_t)src*(size_t)b+(size_t)i]=recv[((size_t)src*(size_t)b+(size_t)i)*(size_t)b+(size_t)j];
    }
    double local=(MPI_Wtime()-t)*1e6/iters,max;
    MPI_Reduce(&local,&max,1,MPI_DOUBLE,MPI_MAX,0,MPI_COMM_WORLD);
    for(int i=0;i<b;++i) for(size_t j=0;j<n;++j)
        if(out[(size_t)i*n+j]!=(double)(j*n+(size_t)rank*(size_t)b+(size_t)i)) die("transpose incorrect");
    double cm; MPI_Reduce(&calibration,&cm,1,MPI_DOUBLE,MPI_MAX,0,MPI_COMM_WORLD);
    if(!rank) printf("PASS transpose algorithm=%s dimension=%zu ranks=%d bytes_per_peer=%zu max_kernel_us=%.9g calibration_us=%.9g logical_ppn=%d selected=%s setup_us=%.6f\n",ohio_name(a),n,p,(size_t)b*(size_t)b*sizeof(double),max,cm*1e6,q,ohio_name(info.selected),setup);
    ohio_destroy(c);free(in);free(out);free(send);free(recv);MPI_Finalize();return 0;
}
