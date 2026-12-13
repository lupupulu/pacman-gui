/* MSVC 兼容层：项目使用 POSIX pthread API，MSVC 没有 pthread.h。 */
#ifndef PACMAN_COMPAT_PTHREAD_H
#define PACMAN_COMPAT_PTHREAD_H
#include <windows.h>
#include <process.h>
#include <stdlib.h>

typedef HANDLE pthread_t;
typedef SRWLOCK pthread_mutex_t;
#define PTHREAD_MUTEX_INITIALIZER SRWLOCK_INIT

static int pthread_mutex_lock(pthread_mutex_t *m){
    AcquireSRWLockExclusive(m);
    return 0;
}

static int pthread_mutex_unlock(pthread_mutex_t *m){
    ReleaseSRWLockExclusive(m);
    return 0;
}

typedef void *(*pthread_fn_t)(void *);

typedef struct{
    pthread_fn_t fn;
    void *arg;
}pthread_shim_ctx_t;

static unsigned __stdcall pthread_shim_tramp(void *p){
    pthread_shim_ctx_t *ctx=(pthread_shim_ctx_t *)p;
    void *result=ctx->fn(ctx->arg);
    free(ctx);
    return (unsigned)(size_t)result;
}

static int pthread_create(pthread_t *thread,const void *attr,pthread_fn_t fn,void *arg){
    pthread_shim_ctx_t *ctx;
    (void)attr;
    ctx=(pthread_shim_ctx_t *)malloc(sizeof(*ctx));
    if(ctx==NULL){
        return 1;
    }
    ctx->fn=fn;
    ctx->arg=arg;
    *thread=(pthread_t)_beginthreadex(NULL,0,pthread_shim_tramp,ctx,0,NULL);
    if(*thread==NULL){
        free(ctx);
        return 1;
    }
    return 0;
}

static int pthread_join(pthread_t thread,void **retval){
    WaitForSingleObject(thread,INFINITE);
    if(retval!=NULL){
        *retval=NULL;
    }
    CloseHandle(thread);
    return 0;
}
#endif
