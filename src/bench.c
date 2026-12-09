#ifdef OHIO_BINDING_PROBE
#define _GNU_SOURCE
#include <sched.h>
#include <unistd.h>
#endif
#include "ohio.h"
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void fail(const char *s) { fprintf(stderr,"ERROR: %s\n",s); MPI_Abort(MPI_COMM_WORLD,2); }
#ifdef OHIO_BINDING_PROBE
static int topology_id(int cpu,const char *field) {
    char path[160];
    snprintf(path,sizeof path,"/sys/devices/system/cpu/cpu%d/topology/%s",cpu,field);
    FILE *file=fopen(path,"r");
    int id;
    if(!file || fscanf(file,"%d",&id)!=1) fail("CPU topology unavailable");
    fclose(file);
    return id;
}
static void record_binding(int rank) {
    char host[128],path[64];
    cpu_set_t mask;
    if(gethostname(host,sizeof host) || sched_getaffinity(0,sizeof mask,&mask)) fail("CPU affinity unavailable");
    int running=sched_getcpu();
    snprintf(path,sizeof path,"binding-%d.tsv",rank);
    FILE *file=fopen(path,"w");
    if(!file || running<0) fail("cannot record binding");
    for(int cpu=0;cpu<CPU_SETSIZE;cpu++) if(CPU_ISSET(cpu,&mask))
        fprintf(file,"%s %d %d %d %d %d\n",host,rank,cpu,topology_id(cpu,"physical_package_id"),
                topology_id(cpu,"core_id"),running);
    if(fclose(file)) fail("binding write failed");
}
#endif
static int number(const char *s,int min) {
    errno=0; char *end; long x=strtol(s,&end,10);
    if(errno || !*s || *end || x<min || x>INT_MAX) fail("invalid numeric argument");
    return (int)x;
}
static unsigned char pattern(int src,int dst,size_t k) {
    uint64_t x=(uint64_t)(src+1)*UINT64_C(0x9e3779b97f4a7c15) ^
        (uint64_t)(dst+1)*UINT64_C(0xbf58476d1ce4e5b9) ^ (uint64_t)k;
    x^=x>>30; x*=UINT64_C(0xbf58476d1ce4e5b9); return (unsigned char)(x^(x>>27));
}
#ifdef OHIO_PHASE_PROFILE
extern double ohio_phase_seconds[5];
#endif
static void measure(ohio_algorithm a,int m,int iters,int warm,int reps,int q,int interleave,
                    int width,int budget,int configured,int rank,int p) {
    if((size_t)m>SIZE_MAX/(size_t)p) fail("buffer size overflow");
    size_t total=(size_t)p*(size_t)m;
    unsigned char *s=malloc(total?total:1),*r=malloc(total?total:1);
    if(!s||!r) fail("buffer allocation failed");
    for(int d=0;d<p;++d) for(size_t k=0;k<(size_t)m;++k) s[(size_t)d*(size_t)m+k]=pattern(rank,d,k);
    for(int i=0;i<warm;++i)
        if(MPI_Alltoall(s,m,MPI_BYTE,r,m,MPI_BYTE,MPI_COMM_WORLD)!=MPI_SUCCESS) fail("startup warmup failed");
    MPI_Barrier(MPI_COMM_WORLD); double start=MPI_Wtime(); ohio_context *c=NULL;
    int e=configured ? ohio_create_configured(MPI_COMM_WORLD,(size_t)m,a,q,interleave,width,budget,&c) : ohio_create(MPI_COMM_WORLD,(size_t)m,a,q,interleave,&c);
    if(e!=MPI_SUCCESS) fail("context creation failed: check equal ranks/node, counts, MPI shared windows");
    double setup_local=MPI_Wtime()-start,setup;
    MPI_Allreduce(&setup_local,&setup,1,MPI_DOUBLE,MPI_MAX,MPI_COMM_WORLD);
    double calibration=0;
    if(a==OHIO_ADAPTIVE) {
        MPI_Barrier(MPI_COMM_WORLD); start=MPI_Wtime();
        if(ohio_calibrate(c,s,r,warm,iters)!=MPI_SUCCESS) fail("calibration failed");
        double local=MPI_Wtime()-start;
        MPI_Allreduce(&local,&calibration,1,MPI_DOUBLE,MPI_MAX,MPI_COMM_WORLD);
    }
    ohio_info info; ohio_get_info(c,&info);
    ohio_exchange(c,s,r);
    for(int src=0;src<p;++src) for(size_t k=0;k<(size_t)m;++k)
        if(r[(size_t)src*(size_t)m+k]!=pattern(src,rank,k)) fail("pre-timing correctness failure");
    if(!rank) {
        char lib[MPI_MAX_LIBRARY_VERSION_STRING]; int len;
        MPI_Get_library_version(lib,&len);
        for(int i=0;i<len;++i) if(lib[i]=='\n'||lib[i]=='\r') lib[i]=' ';
        printf("# mpi_library=%.*s\n",len,lib);
        if(a==OHIO_MPI || a==OHIO_ADAPTIVE) {
            const char *setting=getenv("I_MPI_ADJUST_ALLTOALL");
            const char *mode="library-selected (internal algorithm unavailable)";
            if(strstr(lib,"Intel(R) MPI Library 2018") && setting && *setting) {
                if(!strcmp(setting,"1")) mode="Bruck (forced)";
                else if(!strcmp(setting,"2")) mode="Isend/Irecv + Waitall (forced)";
                else if(!strcmp(setting,"3")) mode="pairwise exchange (forced)";
                else if(!strcmp(setting,"4")) mode="Plum (forced)";
                else if(strcmp(setting,"0")) mode="custom Intel selection rule";
                printf("# I_MPI_ADJUST_ALLTOALL=%s\n",setting);
            }
            printf("# native_alltoall=%s\n",mode);
        }
        if(a==OHIO_ADAPTIVE) printf("# paired_selection bytes=%d median_mpi_minus_v3_us=%.4f v3_wins=%d/6 selected=%s calibration_us=%.2f\n",m,info.paired_gain_us,info.v3_wins,ohio_name(info.selected),calibration*1e6);
        printf("# timer_resolution_seconds=%.12g\n",MPI_Wtick());
        printf("# timing=mean local time per call in a batch; reduced across ranks; barriers outside timed batches\n");
        puts("algorithm,selected,ranks,nodes,ppn,logical_nodes,bytes,repeat,iterations,warmup,min_rank_us,mean_rank_us,max_rank_us,setup_us,calibration_us,shared_send_bytes,shared_recv_bytes,remote_sends_per_node,local_scratch_bytes");
    }
#ifdef OHIO_PHASE_PROFILE
    double clock_cost=0;
    for(int sample=0;sample<10000;++sample) {
        double before=MPI_Wtime();
        clock_cost+=MPI_Wtime()-before;
    }
    double worst_clock_cost;
    MPI_Reduce(&clock_cost,&worst_clock_cost,1,MPI_DOUBLE,MPI_MAX,0,MPI_COMM_WORLD);
    if(!rank) printf("# max_rank_mean_empty_interval_us=%.6f\n",worst_clock_cost*1e6/10000);
#endif
    for(int rep=0;rep<reps;++rep) {
        for(int i=0;i<warm;++i) ohio_exchange(c,s,r);
        #ifdef OHIO_PHASE_PROFILE
        memset(ohio_phase_seconds,0,sizeof ohio_phase_seconds);
#endif
        MPI_Barrier(MPI_COMM_WORLD); start=MPI_Wtime();
        for(int i=0;i<iters;++i) ohio_exchange(c,s,r);
        double us=(MPI_Wtime()-start)*1e6/iters,mn,sm,mx;
#ifdef OHIO_PHASE_PROFILE
        double *all=malloc((size_t)p*5*sizeof(double));
        if(!all) fail("profile allocation failed");
        MPI_Allgather(ohio_phase_seconds,5,MPI_DOUBLE,all,5,MPI_DOUBLE,MPI_COMM_WORLD);
        if(!rank) for(int n=0;n<p;++n) {
            printf("# phase_us rep=%d rank=%d pack sync post wait unpack",rep,n);
            for(int k=0;k<5;++k) printf(" %.6f",all[5*n+k]*1e6/iters);
            puts("");
        }
        free(all);
#endif
        MPI_Reduce(&us,&mn,1,MPI_DOUBLE,MPI_MIN,0,MPI_COMM_WORLD);
        MPI_Reduce(&us,&sm,1,MPI_DOUBLE,MPI_SUM,0,MPI_COMM_WORLD);
        MPI_Reduce(&us,&mx,1,MPI_DOUBLE,MPI_MAX,0,MPI_COMM_WORLD);
        for(int src=0;src<p;++src) for(size_t k=0;k<(size_t)m;++k)
            if(r[(size_t)src*(size_t)m+k]!=pattern(src,rank,k)) fail("post-timing correctness failure");
        if(!rank) printf("%s,%s,%d,%d,%d,%d,%d,%d,%d,%d,%.9g,%.9g,%.9g,%.9g,%.9g,%zu,%zu,%zu,%zu\n",
            ohio_name(a),ohio_name(info.selected),p,info.nodes,info.ppn,info.logical_nodes,m,rep,iters,warm,
            mn,sm/p,mx,setup*1e6,calibration*1e6,info.shared_send_bytes,info.shared_recv_bytes,info.remote_sends_per_node,info.local_scratch_bytes);
        if(!rank) fflush(stdout);
    }
    ohio_destroy(c); free(s);free(r);
}
int main(int argc,char **argv) {
    MPI_Init(&argc,&argv); int rank,p; MPI_Comm_rank(MPI_COMM_WORLD,&rank); MPI_Comm_size(MPI_COMM_WORLD,&p);
#ifdef OHIO_BINDING_PROBE
    record_binding(rank);
#endif
    ohio_algorithm a=OHIO_V3;
    int width=0,budget=0,configured=0;
    int sweep=0;
    int m=64,iters=1000,warm=100,reps=5,q=0,interleave=0;
    for(int i=1;i<argc;++i) {
        if(!strcmp(argv[i],"--help")) {
            if(!rank) puts("ohio_bench --algorithm mpi|pairwise|bruck|serial|v1|v2|v3|v4|width3|all|persistent|recv-first|dest-major|capped|adaptive --bytes N --iterations N --warmup N --repeats N [--test-ppn N] [--test-interleave 0|1]");
            MPI_Finalize(); return 0;
        }
        if(!strcmp(argv[i],"--final-sizes")) { sweep=2; continue; }
        if(!strcmp(argv[i],"--sweep-sizes")) { sweep=1; continue; }
        if(i+1==argc) fail("missing option value");
        const char *key=argv[i],*v=argv[++i];
        if(!strcmp(key,"--algorithm")) { if(!ohio_parse(v,&a)) fail("unknown algorithm"); }
        else if(!strcmp(key,"--v4-width")) {width=number(v,0); configured=1;}
        else if(!strcmp(key,"--v4-budget")) {budget=number(v,0); configured=1;}
        else if(!strcmp(key,"--bytes")) m=number(v,0);
        else if(!strcmp(key,"--iterations")) iters=number(v,1);
        else if(!strcmp(key,"--warmup")) warm=number(v,0);
        else if(!strcmp(key,"--repeats")) reps=number(v,1);
        else if(!strcmp(key,"--test-ppn")) q=number(v,0);
        else if(!strcmp(key,"--test-interleave")) interleave=number(v,0);
        else fail("unknown option");
    }
    const int sizes[]={16,32,64,128,256,512,1024};
    const int final_sizes[]={16,32,64,128,256,384,512,640,768,896,1024,2048};
    int count=sweep==2 ? 12 : (sweep ? 7 : 1);
    for(int i=0;i<count;++i) {
        int bytes=sweep==2 ? final_sizes[i] : (sweep ? sizes[i] : m);
        if(sweep && !rank) { printf("# starting bytes=%d\n",bytes); fflush(stdout); }
        measure(a,bytes,iters,warm,reps,q,interleave,width,budget,configured,rank,p);
    }
    MPI_Finalize();return 0;
}
