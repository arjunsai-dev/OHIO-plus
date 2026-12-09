#define _POSIX_C_SOURCE 200809L
#include "mpi.h"
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct model_comm {
    int n,*ranks,arrived,generation;
    void **inputs,**outputs;
    pthread_mutex_t lock;
    pthread_cond_t ready;
    struct model_comm *next;
};
struct model_window {
    MPI_Comm comm; void *memory; MPI_Aint *sizes; int *locked,model;
    struct model_window *next;
};
struct model_request {
    MPI_Comm comm; int src,dst,tag,send,done; size_t bytes; void *data;
    struct model_request *next;
    int persistent,active;
};
MPI_Comm model_world;
static _Thread_local int rank;
static MPI_Comm comms;
static MPI_Win windows;
static MPI_Request pending;
static pthread_mutex_t registry_lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t transport_lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t transport_ready=PTHREAD_COND_INITIALIZER;
static void *alloc(size_t n) { void *p=calloc(1,n?n:1);assert(p);return p; }
static size_t width(int t) {
    switch(t){case MPI_BYTE:return 1;case MPI_INT:return sizeof(int);case MPI_DOUBLE:return sizeof(double);case MPI_UNSIGNED_LONG_LONG:return sizeof(unsigned long long);default:abort();}
}
static int local(MPI_Comm c) { for(int i=0;i<c->n;++i)if(c->ranks[i]==rank)return i;abort(); }
static MPI_Comm new_comm(int n,const int *ranks) {
    MPI_Comm c=alloc(sizeof *c);c->n=n;c->ranks=alloc((size_t)n*sizeof(int));memcpy(c->ranks,ranks,(size_t)n*sizeof(int));
    c->inputs=alloc((size_t)n*sizeof(void*));c->outputs=alloc((size_t)n*sizeof(void*));
    pthread_mutex_init(&c->lock,NULL);pthread_cond_init(&c->ready,NULL);
    pthread_mutex_lock(&registry_lock);c->next=comms;comms=c;pthread_mutex_unlock(&registry_lock);return c;
}
typedef void (*action)(MPI_Comm);
static int collective(MPI_Comm c,void *in,void *out,action fn) {
    int r=local(c);pthread_mutex_lock(&c->lock);int gen=c->generation;
    c->inputs[r]=in;c->outputs[r]=out;
    if(++c->arrived==c->n) { if(fn)fn(c);c->arrived=0;++c->generation;pthread_cond_broadcast(&c->ready); }
    else while(c->generation==gen)pthread_cond_wait(&c->ready,&c->lock);
    pthread_mutex_unlock(&c->lock);return 0;
}
int MPI_Init(int *a,char ***v){(void)a;(void)v;return 0;}
int MPI_Finalize(void){return MPI_Barrier(model_world);}
int MPI_Abort(MPI_Comm c,int e){(void)c;fprintf(stderr,"MODEL abort rank=%d code=%d\n",rank,e);exit(e?e:1);}
int MPI_Comm_rank(MPI_Comm c,int *r){*r=local(c);return 0;}
int MPI_Comm_size(MPI_Comm c,int *n){*n=c->n;return 0;}
int MPI_Comm_test_inter(MPI_Comm c,int *v){(void)c;*v=0;return 0;}
static void duplicate(MPI_Comm c){MPI_Comm n=new_comm(c->n,c->ranks);for(int i=0;i<c->n;++i)*(MPI_Comm*)c->outputs[i]=n;}
int MPI_Comm_dup(MPI_Comm c,MPI_Comm *o){return collective(c,NULL,o,duplicate);}
struct split {int color,key;};
static void split_action(MPI_Comm c) {
    for(int i=0;i<c->n;++i)*(MPI_Comm*)c->outputs[i]=MPI_COMM_NULL;
    int *members=alloc((size_t)c->n*sizeof(int)),*indices=alloc((size_t)c->n*sizeof(int));
    for(int i=0;i<c->n;++i) {
        struct split *a=c->inputs[i];
        if(a->color==MPI_UNDEFINED || *(MPI_Comm*)c->outputs[i])continue;
        int n=0;
        for(int j=0;j<c->n;++j) {struct split *b=c->inputs[j];if(b->color==a->color)indices[n++]=j;}
        for(int j=1;j<n;++j) for(int k=j;k>0;--k) {
            struct split *x=c->inputs[indices[k-1]],*y=c->inputs[indices[k]];
            if(x->key<=y->key)break;int t=indices[k];indices[k]=indices[k-1];indices[k-1]=t;
        }
        for(int j=0;j<n;++j)members[j]=c->ranks[indices[j]];
        MPI_Comm nc=new_comm(n,members);
        for(int j=0;j<n;++j)*(MPI_Comm*)c->outputs[indices[j]]=nc;
    }
    free(members);free(indices);
}
int MPI_Comm_split(MPI_Comm c,int color,int key,MPI_Comm *o){struct split s={color,key};return collective(c,&s,o,split_action);}
int MPI_Comm_split_type(MPI_Comm c,int t,int k,MPI_Info i,MPI_Comm *o){(void)i;assert(t==MPI_COMM_TYPE_SHARED);return MPI_Comm_split(c,0,k,o);}
int MPI_Comm_free(MPI_Comm *c){MPI_Barrier(*c);*c=NULL;return 0;}
int MPI_Barrier(MPI_Comm c){return collective(c,NULL,NULL,NULL);}
struct reduction {const void *s;int count,type,op,root;};
#define REDUCE_TYPE(T) do {T *tmp=alloc((size_t)a->count*sizeof(T));memcpy(tmp,a->s,(size_t)a->count*sizeof(T)); \
 for(int j=1;j<c->n;++j){struct reduction *b=c->inputs[j];const T *s=b->s;for(int k=0;k<a->count;++k){ \
 if(a->op==MPI_SUM)tmp[k]+=s[k];else if((a->op==MPI_MIN&&s[k]<tmp[k])||(a->op==MPI_MAX&&s[k]>tmp[k]))tmp[k]=s[k];}} \
 for(int j=0;j<c->n;++j)if(a->root<0||j==a->root)memcpy(c->outputs[j],tmp,(size_t)a->count*sizeof(T));free(tmp);}while(0)
static void reduce_action(MPI_Comm c){struct reduction *a=c->inputs[0];switch(a->type){case MPI_INT:REDUCE_TYPE(int);break;case MPI_DOUBLE:REDUCE_TYPE(double);break;case MPI_UNSIGNED_LONG_LONG:REDUCE_TYPE(unsigned long long);break;default:abort();}}
int MPI_Allreduce(const void*s,void*r,int n,int t,int op,MPI_Comm c){struct reduction a={s,n,t,op,-1};return collective(c,&a,r,reduce_action);}
int MPI_Reduce(const void*s,void*r,int n,int t,int op,int root,MPI_Comm c){struct reduction a={s,n,t,op,root};return collective(c,&a,r,reduce_action);}
struct data {const void*s;int count,type,root;};
static void bcast_action(MPI_Comm c){struct data *a=c->inputs[0],*source=c->inputs[a->root];for(int j=0;j<c->n;++j)if(j!=a->root)memcpy(c->outputs[j],source->s,(size_t)a->count*width(a->type));}
int MPI_Bcast(void*r,int n,int t,int root,MPI_Comm c){struct data a={r,n,t,root};return collective(c,&a,r,bcast_action);}
static void gather_action(MPI_Comm c){for(int j=0;j<c->n;++j)for(int k=0;k<c->n;++k){struct data *a=c->inputs[k];size_t n=(size_t)a->count*width(a->type);memcpy((char*)c->outputs[j]+(size_t)k*n,a->s,n);}}
int MPI_Allgather(const void*s,int n,int t,void*r,int rn,int rt,MPI_Comm c){assert((size_t)n*width(t)==(size_t)rn*width(rt));struct data a={s,n,t,0};return collective(c,&a,r,gather_action);}
static void alltoall_action(MPI_Comm c){for(int j=0;j<c->n;++j)for(int k=0;k<c->n;++k){struct data *a=c->inputs[k];size_t n=(size_t)a->count*width(a->type);memcpy((char*)c->outputs[j]+(size_t)k*n,(const char*)a->s+(size_t)j*n,n);}}
int MPI_Alltoall(const void*s,int n,int t,void*r,int rn,int rt,MPI_Comm c){assert((size_t)n*width(t)==(size_t)rn*width(rt));struct data a={s,n,t,0};return collective(c,&a,r,alltoall_action);}
struct winarg {MPI_Aint size;void *base;MPI_Win *win;};
static void win_action(MPI_Comm c){
    MPI_Win w=alloc(sizeof *w);w->comm=c;w->model=MPI_WIN_UNIFIED;
    w->sizes=alloc((size_t)c->n*sizeof(MPI_Aint));w->locked=alloc((size_t)c->n*sizeof(int));size_t total=0;
    for(int j=0;j<c->n;++j){struct winarg *a=c->inputs[j];w->sizes[j]=a->size;total+=(size_t)a->size;}
    w->memory=alloc(total);size_t off=0;
    for(int j=0;j<c->n;++j){struct winarg *a=c->inputs[j];*(void**)a->base=(char*)w->memory+off;*a->win=w;off+=(size_t)a->size;}
    pthread_mutex_lock(&registry_lock);w->next=windows;windows=w;pthread_mutex_unlock(&registry_lock);
}
int MPI_Win_allocate_shared(MPI_Aint n,int unit,MPI_Info info,MPI_Comm c,void*b,MPI_Win*w){(void)info;assert(unit==1);struct winarg a={n,b,w};return collective(c,&a,NULL,win_action);}
int MPI_Win_shared_query(MPI_Win w,int r,MPI_Aint*n,int*u,void*b){*n=w->sizes[r];*u=1;size_t off=0;for(int i=0;i<r;++i)off+=(size_t)w->sizes[i];*(void**)b=(char*)w->memory+off;return 0;}
int MPI_Win_get_attr(MPI_Win w,int key,void*p,int*f){assert(key==MPI_WIN_MODEL);*(int**)p=&w->model;*f=1;return 0;}
int MPI_Win_lock_all(int flags,MPI_Win w){(void)flags;int l=local(w->comm);assert(!w->locked[l]);w->locked[l]=1;return 0;}
int MPI_Win_unlock_all(MPI_Win w){int l=local(w->comm);assert(w->locked[l]);w->locked[l]=0;return 0;}
int MPI_Win_sync(MPI_Win w){assert(w->locked[local(w->comm)]);atomic_thread_fence(memory_order_seq_cst);return 0;}
static void free_window_memory(MPI_Comm c){MPI_Win w=c->inputs[0];free(w->memory);w->memory=NULL;}
int MPI_Win_free(MPI_Win*w){collective((*w)->comm,*w,NULL,free_window_memory);*w=NULL;return 0;}
static int init_request(void *data,int count,int type,int peer,int tag,MPI_Comm c,int sending,MPI_Request *out){
    MPI_Request q=alloc(sizeof *q);q->comm=c;q->src=sending?local(c):peer;q->dst=sending?peer:local(c);q->tag=tag;q->send=sending;q->data=data;q->bytes=(size_t)count*width(type);
    *out=q;
    return 0;
}
int MPI_Start(MPI_Request *out){
    MPI_Request q=*out;
    assert(!q->active);
    q->active=1; q->done=0;
    MPI_Comm c=q->comm; int sending=q->send;
    pthread_mutex_lock(&transport_lock);MPI_Request *link=&pending;
    while(*link){MPI_Request p=*link;
        if(p->comm==c&&p->src==q->src&&p->dst==q->dst&&p->tag==q->tag&&p->send!=q->send){
            assert(p->bytes==q->bytes);memcpy(sending?p->data:q->data,sending?q->data:p->data,q->bytes);
            p->done=q->done=1;*link=p->next;pthread_cond_broadcast(&transport_ready);break;
        }
        link=&p->next;
    }
    if(!q->done){*link=q;q->next=NULL;} /* FIFO preserves MPI same-source/tag ordering */
    *out=q;pthread_mutex_unlock(&transport_lock);return 0;
}
static int post(void *data,int count,int type,int peer,int tag,MPI_Comm c,int sending,MPI_Request *out){
    init_request(data,count,type,peer,tag,c,sending,out);
    return MPI_Start(out);
}
int MPI_Send_init(const void*s,int n,int t,int d,int tag,MPI_Comm c,MPI_Request*r){
    init_request((void*)s,n,t,d,tag,c,1,r); (*r)->persistent=1; return 0;
}
int MPI_Recv_init(void*s,int n,int t,int d,int tag,MPI_Comm c,MPI_Request*r){
    init_request(s,n,t,d,tag,c,0,r); (*r)->persistent=1; return 0;
}
int MPI_Request_free(MPI_Request*r){assert(!(*r)->active);free(*r);*r=NULL;return 0;}
int MPI_Isend(const void*s,int n,int t,int d,int tag,MPI_Comm c,MPI_Request*r){return post((void*)s,n,t,d,tag,c,1,r);}
int MPI_Irecv(void*r,int n,int t,int s,int tag,MPI_Comm c,MPI_Request*q){return post(r,n,t,s,tag,c,0,q);}
int MPI_Waitall(int n,MPI_Request*r,MPI_Status*s){(void)s;pthread_mutex_lock(&transport_lock);for(int i=0;i<n;++i)while(!r[i]->done)pthread_cond_wait(&transport_ready,&transport_lock);for(int i=0;i<n;++i){r[i]->active=0;if(!r[i]->persistent){free(r[i]);r[i]=NULL;}}pthread_mutex_unlock(&transport_lock);return 0;}
int MPI_Sendrecv(const void*s,int n,int t,int d,int tag,void*r,int rn,int rt,int src,int rtag,MPI_Comm c,MPI_Status*st){MPI_Request q[2];MPI_Irecv(r,rn,rt,src,rtag,c,&q[0]);MPI_Isend(s,n,t,d,tag,c,&q[1]);return MPI_Waitall(2,q,st);}
double MPI_Wtime(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (double)t.tv_sec+(double)t.tv_nsec*1e-9;}
double MPI_Wtick(void){return 1e-9;}
int MPI_Get_library_version(char*s,int*n){strcpy(s,"TEST MODEL: pthread rendezvous, not MPI");*n=(int)strlen(s);return 0;}
int ohio_test_main(int,char**);
struct job{int rank;char *q;};
static void *worker(void *arg){struct job*j=arg;rank=j->rank;char *argv[]={"test_model",j->q,NULL};int rc=ohio_test_main(2,argv);assert(!rc);return NULL;}
int main(int argc,char**argv){
    int n=argc>1?atoi(argv[1]):4;char *q=argc>2?argv[2]:"2";assert(n>0&&n<=320);
    int *ranks=alloc((size_t)n*sizeof(int));for(int i=0;i<n;++i)ranks[i]=i;model_world=new_comm(n,ranks);free(ranks);
    pthread_t *threads=alloc((size_t)n*sizeof(pthread_t));struct job *jobs=alloc((size_t)n*sizeof *jobs);
    for(int i=0;i<n;++i){jobs[i].rank=i;jobs[i].q=q;assert(!pthread_create(&threads[i],NULL,worker,&jobs[i]));}
    for(int i=0;i<n;++i)assert(!pthread_join(threads[i],NULL));assert(!pending);
    while(windows){MPI_Win w=windows;windows=w->next;free(w->memory);free(w->sizes);free(w->locked);free(w);}
    while(comms){MPI_Comm c=comms;comms=c->next;pthread_mutex_destroy(&c->lock);pthread_cond_destroy(&c->ready);free(c->ranks);free(c->inputs);free(c->outputs);free(c);}
    free(threads);free(jobs);printf("MODEL ONLY: passed %d concurrent logical ranks, ppn=%s; not real MPI/network validation\n",n,q);return 0;
}
