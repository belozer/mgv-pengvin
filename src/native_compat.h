#pragma once
#ifndef _WIN32
#include <pthread.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <errno.h>
#include <sched.h>
#include <string.h>
#include <stdio.h>

typedef uint32_t DWORD;
typedef void *HANDLE;
typedef void *LPVOID;
typedef DWORD (*LPTHREAD_START_ROUTINE)(LPVOID);
#define WINAPI
#define MAX_PATH 4096
#define INVALID_HANDLE_VALUE ((void *)(intptr_t)-1)
#define GENERIC_READ 1
#define GENERIC_WRITE 2
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define OPEN_EXISTING 3
#define CREATE_ALWAYS 4
#define FILE_FLAG_RANDOM_ACCESS 0
#define PAGE_READONLY 1
#define FILE_MAP_READ 1
#define MEM_RELEASE 0
#define MEM_COMMIT 1
#define MEM_RESERVE 2
#define PAGE_READWRITE 2
#define INFINITE 0xffffffffu
#define THREAD_PRIORITY_ABOVE_NORMAL 1
#define _TRUNCATE ((size_t)-1)
#define _snwprintf_s snprintf
#define YieldProcessor() sched_yield()
typedef struct { long long QuadPart; } LARGE_INTEGER;
typedef struct { uint32_t Offset, OffsetHigh; } OVERLAPPED;
typedef pthread_mutex_t SRWLOCK;
typedef pthread_cond_t CONDITION_VARIABLE;
#define SRWLOCK_INIT PTHREAD_MUTEX_INITIALIZER
#define CONDITION_VARIABLE_INIT PTHREAD_COND_INITIALIZER
static inline void AcquireSRWLockExclusive(SRWLOCK *m){ pthread_mutex_lock(m); }
static inline void ReleaseSRWLockExclusive(SRWLOCK *m){ pthread_mutex_unlock(m); }
static inline void WakeConditionVariable(CONDITION_VARIABLE *c){ pthread_cond_signal(c); }
static inline void WakeAllConditionVariable(CONDITION_VARIABLE *c){ pthread_cond_broadcast(c); }
static inline int SleepConditionVariableSRW(CONDITION_VARIABLE *c, SRWLOCK *m, DWORD ms, DWORD){
 if(ms==INFINITE) return pthread_cond_wait(c,m)==0;
 struct timespec t; clock_gettime(CLOCK_REALTIME,&t); t.tv_sec += ms/1000; t.tv_nsec += (long)(ms%1000)*1000000L; if(t.tv_nsec>=1000000000L){t.tv_sec++;t.tv_nsec-=1000000000L;} return pthread_cond_timedwait(c,m,&t)==0;
}
struct vh_handle { int kind; int fd; void *map; size_t map_len; pthread_t thread; };
static inline void *vh_fd_handle(int fd){ return (void *)(intptr_t)(fd+1); }
static inline int vh_fd_value(void *h){ return (int)(intptr_t)h-1; }
static inline void *CreateFileW(const char *p,DWORD access,DWORD,DWORD*,DWORD creation,DWORD,void*){
 int flags=(access&GENERIC_WRITE)?((access&GENERIC_READ)?O_RDWR:O_WRONLY):O_RDONLY; if(creation==CREATE_ALWAYS) flags|=O_CREAT|O_TRUNC; int fd=open(p,flags,0644); return fd<0?INVALID_HANDLE_VALUE:vh_fd_handle(fd);
}
static inline int ReadFile(void *h,void *dst,DWORD n,DWORD *rd,OVERLAPPED *ov){ ssize_t r=ov?pread(vh_fd_value(h),dst,n,((uint64_t)ov->OffsetHigh<<32)|ov->Offset):read(vh_fd_value(h),dst,n); if(r<0)return 0; if(rd)*rd=(DWORD)r; return 1; }
static inline int WriteFile(void *h,const void *src,DWORD n,DWORD *wr,void*){ ssize_t r=write(vh_fd_value(h),src,n); if(r<0)return 0; if(wr)*wr=(DWORD)r; return 1; }
static inline int CloseHandle(void *h){ if(!h||h==INVALID_HANDLE_VALUE)return 0; struct vh_handle *x=(struct vh_handle*)h; /* file handles are small tagged integer values */ if((uintptr_t)h<0x100000)return close(vh_fd_value(h))==0; if(x->kind==2){ if(x->map&&x->map_len)munmap(x->map,x->map_len); free(x); return 1;} if(x->kind==3){return 1;} return 0; }
static inline int GetFileSizeEx(void *h,LARGE_INTEGER *s){struct stat st;if(fstat(vh_fd_value(h),&st))return 0;s->QuadPart=st.st_size;return 1;}
static inline void *CreateFileMappingW(void *h,void*,DWORD,uint32_t,uint32_t,const char*){ LARGE_INTEGER s;if(!GetFileSizeEx(h,&s))return NULL; struct vh_handle*x=(struct vh_handle*)calloc(1,sizeof(*x));if(!x)return NULL;x->kind=2;x->fd=vh_fd_value(h);x->map_len=(size_t)s.QuadPart;return x; }
static inline void *MapViewOfFile(void *h,DWORD,uint32_t hi,uint32_t lo,size_t len){struct vh_handle*x=(struct vh_handle*)h;if(!x||x->kind!=2)return NULL;size_t off=((uint64_t)hi<<32)|lo;if(!len)len=x->map_len-off;x->map=mmap(NULL,len,PROT_READ,MAP_PRIVATE,x->fd,(off_t)off);if(x->map==MAP_FAILED){x->map=NULL;return NULL;}x->map_len=len;return x->map;}
static inline int UnmapViewOfFile(void *p){(void)p;return 1;}
static inline void *VirtualAlloc(void*,size_t n,DWORD,DWORD){void*p=NULL;return posix_memalign(&p,64,n)==0?memset(p,0,n):NULL;}
static inline int VirtualFree(void*p,size_t,DWORD){free(p);return 1;}
static inline void *vh_thread_start(void *p){struct vh_handle*x=(struct vh_handle*)p; LPTHREAD_START_ROUTINE fn=(LPTHREAD_START_ROUTINE)(uintptr_t)x->map; void *arg=(void*)(uintptr_t)x->map_len; fn(arg); return NULL;}
static inline void *CreateThread(void*,size_t stack,LPTHREAD_START_ROUTINE fn,void*arg,DWORD,DWORD*){struct vh_handle*x=(struct vh_handle*)calloc(1,sizeof(*x));if(!x)return NULL;x->kind=3;x->map=(void*)(uintptr_t)fn;x->map_len=(size_t)(uintptr_t)arg;pthread_attr_t a;pthread_attr_init(&a);if(stack)pthread_attr_setstacksize(&a,stack);if(pthread_create(&x->thread,&a,vh_thread_start,x)){pthread_attr_destroy(&a);free(x);return NULL;}pthread_attr_destroy(&a);pthread_detach(x->thread);return x;}
static inline int SetThreadPriority(void*,int){return 1;}
static inline void Sleep(DWORD ms){struct timespec t={(time_t)(ms/1000),(long)(ms%1000)*1000000L};nanosleep(&t,NULL);}
static inline DWORD GetLastError(void){return (DWORD)errno;}
static inline uint64_t vh_clock_us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000000u+(uint64_t)t.tv_nsec/1000u;}
static inline uint64_t GetTickCount64(void) {
    struct timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000ULL +
           (uint64_t)t.tv_nsec / 1000000ULL;
}

static inline HANDLE GetCurrentProcess(void) {
    return (HANDLE)(intptr_t)-1;
}

static inline void FlushInstructionCache(
    HANDLE process, const void *address, size_t size
) {
    (void)process;
    __builtin___clear_cache(
        (char *)address,
        (char *)address + size
    );
}
#endif

