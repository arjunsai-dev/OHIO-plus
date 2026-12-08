/* TEST DOUBLE ONLY. In-process pthread rendezvous model, NOT an MPI runtime.
 * Compiles the unmodified production algorithm for deterministic data-path tests.
 * No network, process isolation, RDMA or true MPI memory-model validation. */
#ifndef OHIO_MPI_MODEL_H
#define OHIO_MPI_MODEL_H
#define OHIO_TEST_MODEL 1
#include <stddef.h>
#include <stdint.h>
typedef struct model_comm *MPI_Comm;
typedef struct model_window *MPI_Win;
typedef struct model_request *MPI_Request;
typedef ptrdiff_t MPI_Aint;
typedef int MPI_Info;
typedef int MPI_Datatype;
typedef int MPI_Op;
typedef int MPI_Status;
extern MPI_Comm model_world;
#define MPI_COMM_WORLD model_world
#define MPI_COMM_NULL ((MPI_Comm)0)
#define MPI_WIN_NULL ((MPI_Win)0)
#define MPI_INFO_NULL 0
#define MPI_COMM_TYPE_SHARED 1
#define MPI_UNDEFINED -1
#define MPI_BYTE 1
#define MPI_INT 2
#define MPI_DOUBLE 3
#define MPI_UNSIGNED_LONG_LONG 4
#define MPI_MIN 1
#define MPI_MAX 2
#define MPI_SUM 3
#define MPI_WIN_MODEL 1
#define MPI_WIN_UNIFIED 1
#define MPI_SUCCESS 0
#define MPI_ERR_ARG 1
#define MPI_ERR_COMM 2
#define MPI_ERR_NO_MEM 3
#define MPI_ERR_DIMS 4
#define MPI_ERR_TOPOLOGY 5
#define MPI_ERR_COUNT 6
#define MPI_ERR_WIN 7
#define MPI_MAX_LIBRARY_VERSION_STRING 128
#define MPI_STATUS_IGNORE ((MPI_Status*)0)
#define MPI_STATUSES_IGNORE ((MPI_Status*)0)
int MPI_Init(int*,char***);
int MPI_Finalize(void);
int MPI_Abort(MPI_Comm,int);
int MPI_Comm_rank(MPI_Comm,int*);
int MPI_Comm_size(MPI_Comm,int*);
int MPI_Comm_test_inter(MPI_Comm,int*);
int MPI_Comm_dup(MPI_Comm,MPI_Comm*);
int MPI_Comm_split(MPI_Comm,int,int,MPI_Comm*);
int MPI_Comm_split_type(MPI_Comm,int,int,MPI_Info,MPI_Comm*);
int MPI_Comm_free(MPI_Comm*);
int MPI_Barrier(MPI_Comm);
int MPI_Allreduce(const void*,void*,int,MPI_Datatype,MPI_Op,MPI_Comm);
int MPI_Reduce(const void*,void*,int,MPI_Datatype,MPI_Op,int,MPI_Comm);
int MPI_Bcast(void*,int,MPI_Datatype,int,MPI_Comm);
int MPI_Allgather(const void*,int,MPI_Datatype,void*,int,MPI_Datatype,MPI_Comm);
int MPI_Alltoall(const void*,int,MPI_Datatype,void*,int,MPI_Datatype,MPI_Comm);
int MPI_Win_allocate_shared(MPI_Aint,int,MPI_Info,MPI_Comm,void*,MPI_Win*);
int MPI_Win_shared_query(MPI_Win,int,MPI_Aint*,int*,void*);
int MPI_Win_get_attr(MPI_Win,int,void*,int*);
int MPI_Win_lock_all(int,MPI_Win);
int MPI_Win_unlock_all(MPI_Win);
int MPI_Win_sync(MPI_Win);
int MPI_Win_free(MPI_Win*);
int MPI_Send_init(const void*,int,MPI_Datatype,int,int,MPI_Comm,MPI_Request*);
int MPI_Recv_init(void*,int,MPI_Datatype,int,int,MPI_Comm,MPI_Request*);
int MPI_Start(MPI_Request*);
int MPI_Request_free(MPI_Request*);
int MPI_Isend(const void*,int,MPI_Datatype,int,int,MPI_Comm,MPI_Request*);
int MPI_Irecv(void*,int,MPI_Datatype,int,int,MPI_Comm,MPI_Request*);
int MPI_Waitall(int,MPI_Request*,MPI_Status*);
int MPI_Sendrecv(const void*,int,MPI_Datatype,int,int,void*,int,MPI_Datatype,int,int,MPI_Comm,MPI_Status*);
double MPI_Wtime(void);
double MPI_Wtick(void);
int MPI_Get_library_version(char*,int*);
#endif
