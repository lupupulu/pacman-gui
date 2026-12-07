#ifndef DARRAY_H
#define DARRAY_H

#include <stddef.h>

#define darray_t(Tp) \
struct{\
    Tp *arr;\
    size_t size,real;\
}

int da_init(void *array);
int da_add(size_t tp_size,void *array,const void *buf);
int da_add_range(size_t tp_size,void *array,const void *buf,size_t n);
int da_add_loc(size_t tp_size,void *array,const void *buf,size_t i);
int da_add_loc_range(size_t tp_size,void *array,const void *buf,size_t n,size_t i);
int da_del(size_t tp_size,void *array,size_t i);
int da_resize(size_t tp_size,void *array,size_t size);
int da_fake_pop(size_t tp_size,void *array);
int da_pop(size_t tp_size,void *array);
int da_fake_clear(void *array);
int da_clear(void *array);

#ifdef DARRAY_IMPLEMENTATION

#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#ifdef DARRAY_DEBUG_OUTPUT
#include <errno.h>
#define da_log_err(...) fprintf(stderr,__VA_ARGS__)
#else
#define da_log_err(...) ((void)0)
#endif

/* 动态数组头：darray_t(T) 与 da_generic_t 的字段布局一致，直接按通用头访问 */
typedef struct {
    void *arr;
    size_t size;
    size_t real;
} da_generic_t;

int da_init(void *array){
    memset(array,0,sizeof(da_generic_t));
    return 0;
}

int da_add(size_t tp_size,void *array,const void *buf){
    da_generic_t *a=array;
    if(a->size+1>=a->real){
        size_t real=a->real*3/2+1;
        void *p=realloc(a->arr,real*tp_size);
        if(!p){
            da_log_err("da_add: realloc %zu bytes failed: %s\n",real*tp_size,strerror(errno));
            return 127;
        }
        a->arr=p;
        a->real=real;
    }
    memcpy((char *)a->arr+a->size*tp_size,buf,tp_size);
    a->size++;
    return 0;
}

int da_add_range(size_t tp_size,void *array,const void *buf,size_t n){
    da_generic_t *a=array;
    if(n==0){
        return 0;
    }
    if(n>~(size_t)0-a->size){
        da_log_err("da_add_range: size overflow\n");
        return 127;
    }
    if(a->size+n>a->real){
        if(da_resize(tp_size,a,a->size+n)!=0){
            return 127;
        }
    }
    memcpy((char *)a->arr+a->size*tp_size,buf,n*tp_size);
    a->size+=n;
    return 0;
}

int da_add_loc(size_t tp_size,void *array,const void *buf,size_t i){
    da_generic_t *a=array;
    if(i>a->size){
        da_log_err("da_add_loc: index %zu > size %zu\n",i,a->size);
        return 127;
    }
    if(i==a->size){
        return da_add(tp_size,array,buf);
    }
    if(da_add(tp_size,array,buf)!=0){
        return 127;
    }
    memmove((char *)a->arr+tp_size*(i+1),(char *)a->arr+tp_size*i,tp_size*(a->size-i-1));
    memcpy((char *)a->arr+tp_size*i,buf,tp_size);
    return 0;
}

int da_add_loc_range(size_t tp_size,void *array,const void *buf,size_t n,size_t i){
    da_generic_t *a=array;
    if(i>a->size){
        da_log_err("da_add_loc_range: index %zu > size %zu\n",i,a->size);
        return 127;
    }
    if(n==0){
        return 0;
    }
    if(n>~(size_t)0-a->size){
        da_log_err("da_add_loc_range: size overflow\n");
        return 127;
    }
    if(i==a->size){
        return da_add_range(tp_size,array,buf,n);
    }
    if(a->size+n>a->real){
        if(da_resize(tp_size,a,a->size+n)!=0){
            return 127;
        }
    }
    memmove((char *)a->arr+tp_size*(i+n),(char *)a->arr+tp_size*i,tp_size*(a->size-i));
    memcpy((char *)a->arr+tp_size*i,buf,tp_size*n);
    a->size+=n;
    return 0;
}

int da_del(size_t tp_size,void *array,size_t i){
    da_generic_t *a=array;
    if(!a->size||i>=a->size){
        return 0;
    }else if(a->size-1==i){
        return da_pop(tp_size,array);
    }
    memmove((char *)a->arr+tp_size*i,(char *)a->arr+tp_size*(i+1),tp_size*(a->size-i-1));
    a->size--;
    return da_fake_pop(tp_size,array);
}

int da_resize(size_t tp_size,void *array,size_t size){
    da_generic_t *a=array;
    if(size==0){
        free(a->arr);
        memset(array,0,sizeof(da_generic_t));
        return 0;
    }
    void *p=realloc(a->arr,size*tp_size);
    if(!p){
        da_log_err("da_resize: realloc %zu bytes failed: %s\n",size*tp_size,strerror(errno));
        return 127;
    }
    a->arr=p;
    a->real=size;
    if(a->real<a->size){
        a->size=a->real;
    }
    return 0;
}

int da_fake_pop(size_t tp_size,void *array){
    da_generic_t *a=array;
    if(a->size<a->real/2){
        void *p=realloc(a->arr,a->real/2*tp_size);
        if(p){
            a->arr=p;
            a->real/=2;
        }else{
            da_log_err("da_fake_pop: realloc %zu bytes failed: %s\n",a->real/2*tp_size,strerror(errno));
        }
    }
    return 0;
}

int da_pop(size_t tp_size,void *array){
    da_generic_t *a=array;
    if(!a->size){
        return 0;
    }
    a->size--;
    return da_fake_pop(tp_size,array);
}

int da_fake_clear(void *array){
    da_generic_t *a=array;
    a->size=0;
    return 0;
}

int da_clear(void *array){
    da_generic_t *a=array;
    free(a->arr);
    memset(array,0,sizeof(da_generic_t));
    return 0;
}

#undef da_log_err

#endif

#endif