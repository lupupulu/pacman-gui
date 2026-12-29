/*
 * Copyright (C) 2026 Zhang Cw
 *
 * This file is part of pacman-gui.
 *
 * pacman-gui is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * pacman-gui is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with pacman-gui.  If not, see <https://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include <SDL3/SDL.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include "pacman.h"
#include "widget.h"
#include "sdlgui_i18n.h"
#include "CDS/darray.h"
#include "CDS/arena.h"
#ifdef HAVE_LIBALPM
#include "pacman_alpm.h"
#endif
#ifdef HAVE_HOMEBREW
#include "pacman_homebrew.h"
#endif

#if defined(__linux__)&&!defined(__ANDROID__)&&!defined(PACMAN_NO_LINUX_BACKENDS)
#include "pacman_linux.h"
#endif

#ifdef _WIN32
void pacman_register_windows(void);
#elif defined(__ANDROID__)
pacman_t *pacman_native(void);
#endif

static pacman_t **backends=NULL;
static size_t backend_count=0;
static int defaults_registered=0;

/* 所有后端共用的已安装包视图：按 package_t.name 升序排列。
 * 数组里存的是按后端分块分配的 package_t 指针，后端追加/排序时不会移动
 * package_t 本身；这样 UI 卡片可以放心持有指针，后台线程继续加载。 */
typedef struct {
    package_t **arr;
    size_t size;
    size_t real;
}package_array_t;

/* 两个注册表都可能被后台加载线程和主线程同时访问。锁只保护数组和
 * package_t 的增删；package_t 里的字段由 UI/搜索线程按各自流程更新。 */
static pthread_mutex_t registry_lock=PTHREAD_MUTEX_INITIALIZER;

static package_array_t pkg_installed;
static int pkg_registry_ready=0;
static int pkg_resyncing=0;
static SDL_AtomicInt installed_ready;
static SDL_AtomicInt installed_progress;

/* ---- 已安装包注册表 ---- */

/* 后端单独重扫时只回收该后端的数据；搜索结果使用另外一个池。 */
typedef struct pkg_pool_t {
    pacman_t *from;
    arena_t arena;
    size_t count;
    struct pkg_pool_t *next;
}pkg_pool_t;

static pkg_pool_t *installed_pools;
static arena_t available_arena;

static pkg_pool_t *pkg_pool_get(pacman_t *from){
    for(pkg_pool_t *pool=installed_pools;pool;pool=pool->next){
        if(pool->from==from){
            return pool;
        }
    }
    pkg_pool_t *pool=calloc(1,sizeof(*pool));
    if(pool){
        arena_init(&pool->arena,16384);
        pool->from=from;
        pool->next=installed_pools;
        installed_pools=pool;
    }
    return pool;
}

static void pkg_pool_clear(pacman_t *from,int all){
    pkg_pool_t **link=&installed_pools;
    while(*link){
        pkg_pool_t *pool=*link;
        if(all||pool->from==from){
            *link=pool->next;
            arena_clear(&pool->arena);
            free(pool);
        }else{
            link=&pool->next;
        }
    }
}

/* 首次登记的版本与记录共存；后续替换的版本必须能够单独释放。 */
void pacman_package_set_version(package_t *pkg,char *version){
    if(!pkg->version_in_arena){
        free(pkg->version);
    }
    pkg->version=version;
    pkg->version_in_arena=0;
}

static void pkg_release_dynamic(package_t *pkg){
    pacman_package_set_version(pkg,NULL);
    free(pkg->new_version);
}

static int pkg_copy_string(arena_t *arena,char **field){
    if(!*field){
        return 1;
    }
    *field=arena_strdup(arena,*field);
    return *field!=NULL;
}

static package_t *pkg_store(arena_t *arena,const package_t *source){
    package_t *copy=arena_alloc(arena,sizeof(*copy));
    if(!copy){
        return NULL;
    }
    *copy=*source;
    if(!pkg_copy_string(arena,&copy->name)||!pkg_copy_string(arena,&copy->version)||
        !pkg_copy_string(arena,&copy->description)||!pkg_copy_string(arena,&copy->submitter)||
        !pkg_copy_string(arena,&copy->variant)||
        (copy->owns_meta_data&&!pkg_copy_string(arena,&copy->meta_data))){
        return NULL;
    }
    copy->version_in_arena=1;
    if(source->licenses){
        size_t n=0;
        while(source->licenses[n]){
            n++;
        }
        copy->licenses=arena_calloc(arena,n+1,sizeof(*copy->licenses));
        if(!copy->licenses){
            return NULL;
        }
        for(size_t i=0;i<n;i++){
            copy->licenses[i]=arena_strdup(arena,source->licenses[i]);
            if(!copy->licenses[i]){
                return NULL;
            }
        }
    }
    if(source->new_version){
        size_t size=strlen(source->new_version)+1;
        copy->new_version=malloc(size);
        if(!copy->new_version){
            return NULL;
        }
        memcpy(copy->new_version,source->new_version,size);
    }
    return copy;
}

/* 释放由 pkg_add 接管的字符串字段。from 是后端指针，meta_data 默认借用后端的
 * 常量字符串，icon/data 也不归注册表所有，不能在这里释放。 */
static void pkg_free_fields(package_t *pkg){
    if(pkg==NULL){
        return;
    }
    if(pkg->owns_meta_data){
        free(pkg->meta_data);
    }
    free(pkg->variant);
    free(pkg->name);
    free(pkg->version);
    free(pkg->new_version);
    free(pkg->description);
    if(pkg->licenses!=NULL){
        for(char **i=pkg->licenses;*i!=NULL;i++){
            free(*i);
        }
        free(pkg->licenses);
    }
    free(pkg->submitter);
}

static void pkg_registry_ensure_locked(void){
    if(!pkg_registry_ready){
        da_init(&pkg_installed);
        pkg_registry_ready=1;
    }
}

static void pkg_registry_clear(void){
    pthread_mutex_lock(&registry_lock);
    if(pkg_registry_ready){
        for(size_t i=0;i<pkg_installed.size;i++){
            pkg_release_dynamic(pkg_installed.arr[i]);
        }
        pkg_pool_clear(NULL,1);
        da_clear(&pkg_installed);
        pkg_registry_ready=0;
    }
    pthread_mutex_unlock(&registry_lock);
}

static int pkg_str_equal(const char *a,const char *b){
    if(a==NULL||b==NULL){
        return a==b;
    }
    return strcmp(a,b)==0;
}

static int pkg_same(const package_t *a,const package_t *b){
    return a->from==b->from
        &&pkg_str_equal(a->name,b->name)
        &&pkg_str_equal(a->meta_data,b->meta_data)
        &&pkg_str_equal(a->variant,b->variant)
        &&pkg_str_equal(a->version,b->version);
}

/* 第一个 name 不小于 name 的下标；注册表和可用包注册表共用。
 * 调用方必须持有 registry_lock。 */
static size_t pkg_array_lower_bound(const package_array_t *array,const char *name){
    size_t low=0;
    size_t high=array->size;
    while(low<high){
        size_t mid=low+(high-low)/2;
        const char *mid_name=array->arr[mid]->name;
        if(mid_name==NULL||strcmp(mid_name,name)<0){
            low=mid+1;
        }else{
            high=mid;
        }
    }
    return low;
}

static size_t pkg_lower_bound(const char *name){
    return pkg_array_lower_bound(&pkg_installed,name);
}

static int pkg_find(const package_t *key,size_t *index){
    if(key==NULL||key->name==NULL){
        return 0;
    }

    size_t i=pkg_lower_bound(key->name);
    for(;i<pkg_installed.size;i++){
        package_t *item=pkg_installed.arr[i];
        if(!pkg_str_equal(item->name,key->name)){
            break;
        }
        if(pkg_same(item,key)){
            if(index!=NULL){
                *index=i;
            }
            return 1;
        }
    }
    return 0;
}

/* 注册表里没有这个包（或重复上报）时，以该管理器为准重建它的包列表。 */
static void pkg_resync(pacman_t *from){
    if(from==NULL||pkg_resyncing){
        return;
    }
    pkg_resyncing=1;
    pkg_del_from(from);
    if(from->list_installed!=NULL){
        from->list_installed();
    }
    pkg_resyncing=0;
}

int pkg_add_borrowed(const package_t *pkg){
    if(!pkg||!pkg->name){
        return 0;
    }
    pthread_mutex_lock(&registry_lock);
    pkg_registry_ensure_locked();
    if(pkg_find(pkg,NULL)){
        /* 后端回调可能重新进入注册表，解锁后再同步。 */
        pacman_t *from=pkg->from;
        pthread_mutex_unlock(&registry_lock);
        pkg_resync(from);
        return 1;
    }

    size_t index=pkg_lower_bound(pkg->name);
    pkg_pool_t *pool=pkg_pool_get(pkg->from);
    package_t *copy=pool?pkg_store(&pool->arena,pkg):NULL;
    int ok=0;
    if(copy){
        copy->need_warning=pacman_package_is_critical(copy)?1u:0u;
        if(da_add_loc(sizeof(copy),&pkg_installed,&copy,index)==0){
            pool->count++;
            ok=1;
        }else{
            free(copy->new_version);
        }
    }
    pthread_mutex_unlock(&registry_lock);
    return ok;
}

void pkg_add(package_t *pkg){
    if(pkg){
        pkg_add_borrowed(pkg);
        pkg_free_fields(pkg);
    }
}

void pkg_del(package_t *pkg){
    if(pkg==NULL){
        return;
    }

    pthread_mutex_lock(&registry_lock);
    pkg_registry_ensure_locked();
    size_t index=0;
    if(pkg_find(pkg,&index)){
        package_t *item=pkg_installed.arr[index];
        pkg_pool_t *pool=pkg_pool_get(item->from);
        pkg_release_dynamic(item);
        da_del(sizeof(*pkg_installed.arr),&pkg_installed,index);
        if(pool&&--pool->count==0){
            pkg_pool_clear(pool->from,0);
        }
        pthread_mutex_unlock(&registry_lock);
        return;
    }
    pthread_mutex_unlock(&registry_lock);

    /* 没找到说明注册表和后端不一致，按这个包的管理器重新同步 */
    pkg_resync(pkg->from);
}

void pkg_del_from(pacman_t *from){
    if(from==NULL){
        return;
    }

    pthread_mutex_lock(&registry_lock);
    pkg_registry_ensure_locked();
    for(size_t i=pkg_installed.size;i>0;i--){
        package_t *pkg=pkg_installed.arr[i-1];
        if(pkg->from==from){
            pkg_release_dynamic(pkg);
            da_del(sizeof(*pkg_installed.arr),&pkg_installed,i-1);
        }
    }
    pkg_pool_clear(from,0);
    pthread_mutex_unlock(&registry_lock);
}

size_t pacman_package_count(void){
    pthread_mutex_lock(&registry_lock);
    pkg_registry_ensure_locked();
    size_t count=pkg_installed.size;
    pthread_mutex_unlock(&registry_lock);
    return count;
}

package_t *pacman_package_at(size_t index){
    pthread_mutex_lock(&registry_lock);
    pkg_registry_ensure_locked();
    package_t *pkg=index<pkg_installed.size?pkg_installed.arr[index]:NULL;
    pthread_mutex_unlock(&registry_lock);
    return pkg;
}

/* 取当前已安装注册表的稳定指针副本。package_t 本身不会因为后续追加
 * 而移动；调用方只负责 free() 这个指针数组。 */
package_t **pacman_package_snapshot(size_t *count){
    if(count!=NULL){
        *count=0;
    }

    pthread_mutex_lock(&registry_lock);
    pkg_registry_ensure_locked();
    size_t size=pkg_installed.size;
    package_t **result=NULL;
    if(size>0){
        result=malloc(size*sizeof(*result));
        if(result!=NULL){
            for(size_t i=0;i<size;i++){
                result[i]=pkg_installed.arr[i];
            }
            if(count!=NULL){
                *count=size;
            }
        }
    }
    pthread_mutex_unlock(&registry_lock);
    return result;
}

/* 按 from+name 在已安装注册表里查找；找不到返回 NULL。
 * 供 packages 页把搜索结果标记成“已安装”。 */
package_t *pacman_installed_find_variant(const pacman_t *from,const char *name,const char *meta,const char *variant){
    if(name==NULL){
        return NULL;
    }

    pthread_mutex_lock(&registry_lock);
    pkg_registry_ensure_locked();
    package_t *found=NULL;
    size_t i=pkg_lower_bound(name);
    for(;i<pkg_installed.size;i++){
        package_t *item=pkg_installed.arr[i];
        if(!pkg_str_equal(item->name,name)){
            break;
        }
        if(item->from==from&&(meta==NULL||pkg_str_equal(item->meta_data,meta))&&
           (variant==NULL||pkg_str_equal(item->variant,variant))){
            found=item;
            break;
        }
    }
    pthread_mutex_unlock(&registry_lock);
    return found;
}

package_t *pacman_installed_find_kind(const pacman_t *from,const char *name,const char *meta){
    return pacman_installed_find_variant(from,name,meta,NULL);
}

package_t *pacman_installed_find(const pacman_t *from,const char *name){
    return pacman_installed_find_kind(from,name,NULL);
}

/* ---- 后端注册表 ---- */

static void register_default_backends(void){
    if(defaults_registered){
        return;
    }
    defaults_registered=1;
#ifdef _WIN32
    pacman_register_windows();
#elif defined(__ANDROID__)
    pacman_register(pacman_native());
#endif
#ifdef HAVE_LIBALPM
    if(pacman_alpm_available()){
        pacman_register(pacman_alpm());
        pacman_register(pacman_aur());
    }
#endif
#ifdef HAVE_HOMEBREW
    if(pacman_homebrew_available()){
        pacman_register(pacman_homebrew());
    }
#endif
#if defined(__linux__)&&!defined(__ANDROID__)&&!defined(PACMAN_NO_LINUX_BACKENDS)
    pacman_register_linux();
#endif
}

void pacman_register(pacman_t *m){
    if(m==NULL){
        return;
    }

    for(size_t i=0;i<backend_count;i++){
        if(backends[i]==m){
            return;
        }
    }

    pacman_t **next=realloc(backends,(backend_count+1)*sizeof(*next));
    if(next==NULL){
        return;
    }
    backends=next;
    backends[backend_count++]=m;
}

int pacman_init_all(void){
    register_default_backends();
    SDL_SetAtomicInt(&installed_ready,0);
    SDL_SetAtomicInt(&installed_progress,0);
    pkg_registry_clear();

    int initialized=0;
    for(size_t i=0;i<backend_count;i++){
        pacman_t *backend=backends[i];
        if(backend==NULL){
            continue;
        }
        if(backend->init==NULL||backend->init()){
            initialized++;
        }
    }
    return initialized;
}

/* 枚举所有已注册后端的已安装包。这个函数会写入 pkg_installed，
 * 调用期间 UI 不应并发读取包列表；常见用法是在后台线程列出，
 * 完成后由主线程重建卡片。 */
void pacman_list_installed_all(void){
    register_default_backends();
    SDL_SetAtomicInt(&installed_ready,0);
    SDL_SetAtomicInt(&installed_progress,0);
    for(size_t i=0;i<backend_count;i++){
        pacman_t *backend=backends[i];
        if(backend!=NULL&&backend->list_installed!=NULL){
            backend->list_installed();
        }
        /* 每个后端枚举完成后推进一次，主线程可以先把这一批画出来。 */
        SDL_AddAtomicInt(&installed_progress,1);
    }
    pthread_mutex_lock(&registry_lock);
    da_shrink_to_fit(sizeof(*pkg_installed.arr),&pkg_installed);
    pthread_mutex_unlock(&registry_lock);
    pacman_check_updates_all();
#ifdef __GLIBC__
    /* 数据库缓存和命令输出已释放，每轮枚举只归还一次空闲堆页。 */
    malloc_trim(0);
#endif
    SDL_SetAtomicInt(&installed_ready,1);
}

void pacman_check_updates_all(void){
    register_default_backends();
    for(size_t i=0;i<backend_count;i++){
        pacman_t *backend=backends[i];
        if(backend!=NULL&&backend->check_updates!=NULL){
            backend->check_updates();
        }
    }
}

void pacman_clear_installed(void){
    SDL_SetAtomicInt(&installed_ready,0);
    SDL_SetAtomicInt(&installed_progress,0);
    pkg_registry_clear();
}

void pacman_reload_installed_all(void){
    pacman_clear_installed();
    pacman_list_installed_all();
}

int pacman_installed_ready(void){
    return SDL_GetAtomicInt(&installed_ready);
}

int pacman_installed_progress(void){
    return SDL_GetAtomicInt(&installed_progress);
}

int pacman_query_installed(package_t *pkg){
    if(pkg==NULL||pkg->from==NULL||pkg->from->query_installed==NULL){
        return 0;
    }
    return pkg->from->query_installed(pkg);
}

/* 仓库索引可能大于管道容量，边读边检查取消，避免关闭窗口时等网络。 */
char *pacman_read_command(const char *const *args,SDL_AtomicInt *stop){
    SDL_Process *process=SDL_CreateProcess(args,true);
    if(process==NULL){
        return NULL;
    }
    SDL_IOStream *stream=SDL_GetProcessOutput(process);
    char *data=NULL;
    size_t size=0,capacity=0;
    int status=-1;
    Uint64 start=SDL_GetTicks();
    while(stream&&!(stop?SDL_GetAtomicInt(stop):pacman_search_is_cancelled())&&SDL_GetTicks()-start<30000){
        if(capacity-size<8192){
            if(capacity>=64*1024*1024){
                break;
            }
            size_t next=capacity?capacity*2:16384;
            char *grown=realloc(data,next);
            if(grown==NULL){
                break;
            }
            data=grown;
            capacity=next;
        }
        size_t n=SDL_ReadIO(stream,data+size,capacity-size-1);
        size+=n;
        if(n>0){
            continue;
        }
        if(SDL_GetIOStatus(stream)==SDL_IO_STATUS_EOF&&SDL_WaitProcess(process,false,&status)){
            break;
        }
        if(SDL_GetIOStatus(stream)==SDL_IO_STATUS_ERROR){
            break;
        }
        SDL_Delay(5);
    }
    if(status==-1){
        SDL_KillProcess(process,true);
        SDL_WaitProcess(process,true,NULL);
    }
    SDL_DestroyProcess(process);
    if(status!=0||data==NULL){
        free(data);
        return NULL;
    }
    data[size]='\0';
    return data;
}

/* ---- 后台安装/更新/删除 ---- */

typedef struct {
    package_t pkg;
    char name[256];
    char meta_data[1024];
    char variant[1024];
    char version[128];
    pacman_t *backend;
    pacman_action_t action;
    int result;
    char *file;
    int bundle;
    char diagnostic[512];
    int (*maintenance)(void);
    int all;
    int digits;
    int percent;
    int fraction;
    int line_progress;
    int line_text;
}action_job_t;

static action_job_t action_job;
static pthread_t action_thread;
static SDL_AtomicInt action_done;
static int action_running=0;
static SDL_AtomicInt action_progress;
static unsigned action_id;
static package_t action_display;

int pacman_action_progress(void){
    return action_running?SDL_GetAtomicInt(&action_progress):-1;
}

/* 输出可能按任意字节拆分，回车刷新也不一定带换行。只接受 0 到 100 的百分数。 */
void pacman_action_output(const char *data,size_t size){
    if(!data){
        SDL_SetAtomicInt(&action_progress,-1);
        action_job.digits=action_job.percent=action_job.fraction=0;
        action_job.line_progress=action_job.line_text=0;
        return;
    }
    for(size_t i=0;i<size;i++){
        char c=data[i];
        if(c=='\n'||c=='\r'){
            if(action_job.line_text&&!action_job.line_progress){
                SDL_SetAtomicInt(&action_progress,-1);
            }
            action_job.line_progress=action_job.line_text=0;
        }else if(!isspace((unsigned char)c)){
            action_job.line_text=1;
        }
        if(c>='0'&&c<='9'){
            if(!action_job.fraction&&action_job.percent<=100){
                action_job.percent=action_job.percent*10+c-'0';
            }
            action_job.digits=1;
        }else if(c=='.'&&action_job.digits&&!action_job.fraction){
            action_job.fraction=1;
        }else{
            if(c=='%'&&action_job.digits&&action_job.percent<=100){
                action_job.line_progress=1;
                SDL_SetAtomicInt(&action_progress,action_job.percent);
            }
            action_job.digits=action_job.percent=action_job.fraction=0;
        }
    }
}

/* hook 可能继承输出管道。只轮询直接子进程，绝不等待所有写端关闭。 */
int pacman_action_execute(const char *const *args){
    pacman_action_output(NULL,0);
    SDL_PropertiesID props=SDL_CreateProperties();
    if(!props){
        return 0;
    }
    SDL_Process *process=NULL;
    int bundle=action_job.bundle;
    if(SDL_SetPointerProperty(props,SDL_PROP_PROCESS_CREATE_ARGS_POINTER,(void *)args)&&
        (!bundle||SDL_SetBooleanProperty(props,SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN,true))&&
        SDL_SetNumberProperty(props,SDL_PROP_PROCESS_CREATE_STDIN_NUMBER,
            bundle?SDL_PROCESS_STDIO_NULL:SDL_PROCESS_STDIO_INHERITED)&&
        SDL_SetNumberProperty(props,SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER,SDL_PROCESS_STDIO_APP)){
        process=SDL_CreateProcessWithProperties(props);
    }
    SDL_DestroyProperties(props);
    if(!process){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to start %s: %s"),args[0],SDL_GetError());
        return 0;
    }
    SDL_IOStream *stream=SDL_GetProcessOutput(process);
    char buffer[4096];
    size_t length=0;
    int status=-1;
    for(;;){
        int done=SDL_WaitProcess(process,false,&status);
        size_t n=stream?SDL_ReadIO(stream,buffer,sizeof(buffer)):0;
        if(n&&bundle){
            /* 非交互安装输出的是分阶段消息，保留最后一条诊断供主线程显示。 */
            for(size_t i=0;i<n;i++){
                if(buffer[i]=='\n'||buffer[i]=='\r'){
                    length=0;
                }else if(length+1<sizeof(action_job.diagnostic)){
                    action_job.diagnostic[length++]=buffer[i];
                    action_job.diagnostic[length]=0;
                }
            }
        }else if(n){
            pacman_action_output(buffer,n);
        }
        if(done){
            break;
        }
        if(!n){
            SDL_Delay(15);
        }
    }
    SDL_DestroyProcess(process);
    if(status!=0&&!bundle){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("%s exited with status %d"),args[0],status);
    }
    return status==0;
}

unsigned pacman_action_pin(package_t **package){
    int pin=action_running&&!action_job.maintenance&&action_job.action!=PACMAN_ACTION_UNINSTALL;
    if(package){
        *package=pin?&action_display:NULL;
    }
    return pin?action_id:0;
}

int pacman_action_matches(const package_t *package){
    if(!action_running||action_job.maintenance||!package||package->from!=action_job.backend||
        !pkg_str_equal(package->name,action_display.name)||!pkg_str_equal(package->variant,action_display.variant)){
        return 0;
    }
    /* ALPM 搜索结果和本地记录的来源标记不同，包名在本地数据库中唯一。 */
    return pkg_str_equal(package->from->name,"alpm")||pkg_str_equal(package->meta_data,action_display.meta_data);
}

static void *pacman_action_thread(void *data){
    action_job_t *job=data;
    int result=0;

    if(job->backend!=NULL){
        if(job->file){
            result=job->backend->install_file(job->file);
            SDL_free(job->file);
            job->file=NULL;
        }else if(job->maintenance){
            result=job->maintenance();
        }else if(job->action==PACMAN_ACTION_INSTALL&&job->backend->install_package!=NULL){
            result=job->backend->install_package(&job->pkg);
        }else if(job->action==PACMAN_ACTION_UPDATE&&job->backend->update_package!=NULL){
            result=job->backend->update_package(&job->pkg);
        }else if(job->action==PACMAN_ACTION_UNINSTALL&&
                 job->backend->uninstall_package!=NULL){
            result=job->backend->uninstall_package(&job->pkg);
        }
    }

    job->result=result;
    if(result==1){
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "package action %d on %s succeeded",(int)job->action,job->name);
    }else if(!result){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "package action %d on %s failed",(int)job->action,job->name);
    }
    SDL_SetAtomicInt(&action_done,1);
    return NULL;
}

static void pacman_action_wait(void){
    if(action_running){
        pthread_join(action_thread,NULL);
        action_running=0;
    }
}

int pacman_action_busy(void){
    return action_running;
}

static int action_launch(void){
    SDL_SetAtomicInt(&action_done,0);
    SDL_SetAtomicInt(&action_progress,-1);
    if(++action_id==0){
        action_id=1;
    }
    action_running=1;
    if(pthread_create(&action_thread,NULL,pacman_action_thread,&action_job)!=0){
        action_running=0;
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "Failed to create package action thread");
        return 0;
    }
    return 1;
}

int pacman_maintenance_start(pacman_t *backend,int all){
    if(!backend||action_running||!pacman_installed_ready()){
        return 0;
    }
    int (*run)(void)=all?backend->update_all:backend->update;
    if(!run){
        return 0;
    }
    memset(&action_job,0,sizeof(action_job));
    action_job.backend=backend;
    action_job.maintenance=run;
    action_job.all=all;
    snprintf(action_job.name,sizeof(action_job.name),"%s",backend->name);
    return action_launch();
}

int pacman_file_start(pacman_t *backend,const char *name,const char *path){
    if(!backend||!backend->install_file||!path||!name||strlen(name)>=sizeof(action_job.name)||
        action_running||!pacman_installed_ready()){
        return 0;
    }
    memset(&action_job,0,sizeof(action_job));
    action_job.backend=backend;
    action_job.action=PACMAN_ACTION_INSTALL;
    SDL_strlcpy(action_job.name,name,sizeof(action_job.name));
    action_job.file=SDL_strdup(path);
    action_job.bundle=!strcmp(backend->name,"flatpak");
    action_display=(package_t){.from=backend,.name=action_job.name};
    if(!action_job.file||!action_launch()){
        SDL_free(action_job.file);
        action_job.file=NULL;
        return 0;
    }
    return 1;
}

int pacman_action_start(package_t *pkg,pacman_action_t action){
    if(pkg==NULL||pkg->from==NULL||pkg->name==NULL){
        return 0;
    }
    if(!pacman_installed_ready()){
        return 0;
    }
    if(action<0||action>PACMAN_ACTION_UNINSTALL){
        return 0;
    }
    if(!pkg->from->official||(pkg->foreign&&!pkg->from->foreign_manageable)){
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "package %s is not manageable by its backend",pkg->name);
        return 0;
    }

    pacman_t *backend=pkg->from;
    if((action==PACMAN_ACTION_INSTALL&&backend->install_package==NULL)||
       (action==PACMAN_ACTION_UPDATE&&backend->update_package==NULL)||
       (action==PACMAN_ACTION_UNINSTALL&&backend->uninstall_package==NULL)){
        return 0;
    }
    if(action_running||strlen(pkg->name)>=sizeof(action_job.name)||
       (pkg->variant!=NULL&&strlen(pkg->variant)>=sizeof(action_job.variant))||
       (pkg->meta_data!=NULL&&strlen(pkg->meta_data)>=sizeof(action_job.meta_data))){
        return 0;
    }

    memset(&action_job,0,sizeof(action_job));
    action_job.pkg=*pkg;
    action_job.pkg.owns_meta_data=0;
    if(pkg->variant!=NULL){
        snprintf(action_job.variant,sizeof(action_job.variant),"%s",pkg->variant);
        action_job.pkg.variant=action_job.variant;
    }
    snprintf(action_job.name,sizeof(action_job.name),"%s",pkg->name);
    action_job.pkg.name=action_job.name;
    if(pkg->meta_data!=NULL){
        snprintf(action_job.meta_data,sizeof(action_job.meta_data),"%s",pkg->meta_data);
        action_job.pkg.meta_data=action_job.meta_data;
    }else{
        action_job.pkg.meta_data=NULL;
    }
    if(pkg->version!=NULL){
        snprintf(action_job.version,sizeof(action_job.version),"%s",pkg->version);
        action_job.pkg.version=action_job.version;
    }else{
        action_job.pkg.version=NULL;
    }
    action_job.pkg.licenses=NULL;
    action_job.pkg.new_version=NULL;
    action_job.pkg.description=NULL;
    action_job.pkg.submitter=NULL;
    /* 搜索结果可在操作中重建，卡片只使用已复制的标识和版本。 */
    action_display=action_job.pkg;
    action_job.backend=backend;
    action_job.action=action;

    return action_launch();
}

int pacman_action_poll(void){
    if(!action_running||!SDL_GetAtomicInt(&action_done)){
        return 0;
    }
    pthread_join(action_thread,NULL);
    action_running=0;
    if(action_job.result==PACMAN_CANCELLED){
        sdlgui_message_fmt(_("Operation cancelled"));
        /* 批量更新取消时，前面通过审核的包可能已安装。 */
        return action_job.maintenance!=NULL;
    }else if(action_job.result==PACMAN_DEFERRED){
        sdlgui_message_fmt(_("Continue in the system installer"));
    }else if(action_job.maintenance){
        sdlgui_message_fmt(action_job.result?_("%s update completed"):_("%s update failed"),action_job.name);
    }else if(action_job.action==PACMAN_ACTION_INSTALL){
        if(action_job.result){
            sdlgui_message_fmt(_("Installed %s successfully"),action_job.name);
        }else if(action_job.diagnostic[0]){
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"%s",action_job.diagnostic);
            sdlgui_message_fmt("%s",action_job.diagnostic);
        }else{
            sdlgui_message_fmt(_("Failed to install %s"),action_job.name);
        }
    }else if(!action_job.result){
        sdlgui_message_fmt(_("Package operation failed for %s"),action_job.name);
    }
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "package action finished; refreshing registry");
    return 1;
}

void pacman_quit_all(void){
    pacman_action_wait();
    SDL_SetAtomicInt(&installed_ready,0);
    for(size_t i=0;i<backend_count;i++){
        pacman_t *backend=backends[i];
        if(backend!=NULL&&backend->quit!=NULL){
            backend->quit();
        }
    }
    pacman_available_clear();
    pkg_registry_clear();
}

size_t pacman_backend_count(void){
    register_default_backends();
    return backend_count;
}

pacman_t *pacman_backend_at(size_t index){
    register_default_backends();
    if(index>=backend_count){
        return NULL;
    }
    return backends[index];
}

pacman_t *pacman_backend_find(char *name){
    if(name==NULL){
        return NULL;
    }
    register_default_backends();

    for(size_t i=0;i<backend_count;i++){
        pacman_t *backend=backends[i];
        if(backend!=NULL&&backend->name!=NULL&&strcmp(backend->name,name)==0){
            return backend;
        }
    }
    return NULL;
}

/* ---- 可安装包（packages 栏目）注册表 ----
 * 与已安装注册表分开：这里存后端搜索出来的“可安装”包，stat 通常为
 * PKG_STAT_NULL。搜索在后台线程写，每个检查点排序并推进 progress；
 * 主线程通过 pacman_available_snapshot() 取稳定快照。 */
static package_array_t pkg_available;
static int pkg_available_ready=0;
static char available_keyword[128];
static SDL_AtomicInt search_progress;
static SDL_AtomicInt search_done;
static SDL_AtomicInt search_cancel;

static void pkg_available_ensure_locked(void){
    if(!pkg_available_ready){
        da_init(&pkg_available);
        arena_init(&available_arena,8192);
        pkg_available_ready=1;
    }
}

void pacman_available_clear(void){
    pthread_mutex_lock(&registry_lock);
    if(pkg_available_ready){
        for(size_t i=0;i<pkg_available.size;i++){
            pkg_release_dynamic(pkg_available.arr[i]);
        }
        arena_clear(&available_arena);
        da_clear(&pkg_available);
        pkg_available_ready=0;
    }
    pthread_mutex_unlock(&registry_lock);
}

/* 大小写不敏感的子串查找；找到时把位置写入 pos。 */
static int pkg_find_text(const char *text,const char *needle,size_t *pos){
    if(text==NULL||needle==NULL||needle[0]=='\0'){
        return 0;
    }
    for(size_t i=0;text[i]!='\0';i++){
        size_t j=0;
        while(needle[j]!='\0'&&text[i+j]!='\0'&&
              tolower((unsigned char)text[i+j])==
              tolower((unsigned char)needle[j])){
            j++;
        }
        if(needle[j]=='\0'){
            if(pos!=NULL){
                *pos=i;
            }
            return 1;
        }
    }
    return 0;
}

/* 越小越相关：完全匹配 > 名称前缀 > 名称子串 > 来源/描述命中。 */
static int pkg_relevance_score(const package_t *pkg){
    const char *keyword=available_keyword;
    const char *name=pkg!=NULL&&pkg->name!=NULL?pkg->name:"";
    if(keyword[0]=='\0'){
        return 0;
    }

    size_t keyword_size=strlen(keyword);
    size_t name_size=strlen(name);
    if(SDL_strcasecmp(name,keyword)==0){
        return 0;
    }
    if(SDL_strncasecmp(name,keyword,keyword_size)==0){
        return 10+(int)(name_size-keyword_size);
    }

    size_t position=0;
    if(pkg_find_text(name,keyword,&position)){
        return 100+(int)position*2+(int)(name_size-keyword_size);
    }
    if(pkg_find_text(pkg->meta_data,keyword,&position)){
        return 300+(int)position;
    }
    if(pkg_find_text(pkg->description,keyword,&position)){
        return 400+(int)position;
    }
    return 1000;
}

static int pkg_available_compare(const void *left,const void *right){
    const package_t *a=*(package_t *const *)left;
    const package_t *b=*(package_t *const *)right;
    int score_a=pkg_relevance_score(a);
    int score_b=pkg_relevance_score(b);
    if(score_a!=score_b){
        return score_a<score_b?-1:1;
    }

    int name_cmp=SDL_strcasecmp(a->name!=NULL?a->name:"",b->name!=NULL?b->name:"");
    if(name_cmp!=0){
        return name_cmp;
    }
    int aur_a=pkg_str_equal(a->meta_data,"aur");
    int aur_b=pkg_str_equal(b->meta_data,"aur");
    if(aur_a!=aur_b){
        return aur_a-aur_b;
    }
    const char *from_a=a->from!=NULL&&a->from->name!=NULL?a->from->name:"";
    const char *from_b=b->from!=NULL&&b->from->name!=NULL?b->from->name:"";
    int from_cmp=strcmp(from_a,from_b);
    if(from_cmp!=0){
        return from_cmp;
    }
    int meta_cmp=strcmp(a->meta_data?a->meta_data:"",b->meta_data?b->meta_data:"");
    return meta_cmp?meta_cmp:strcmp(a->variant?a->variant:"",b->variant?b->variant:"");
}

static void pkg_available_sort_locked(void){
    if(pkg_available.size>1){
        qsort(pkg_available.arr,pkg_available.size,sizeof(*pkg_available.arr),
              pkg_available_compare);
    }
}

/* 接管 pkg 的字符串字段；按 from+name+meta_data+variant 去重（不触发 resync，
 * 避免在搜索线程里回头写已安装注册表）。重复时负责释放入参。
 * 新条目先追加，后端搜索结束后由 pkg_available_sort_locked() 按相关性排序。 */
void pkg_available_add(package_t *pkg){
    if(pkg){
        pkg_available_add_borrowed(pkg);
        pkg_free_fields(pkg);
    }
}

void pkg_available_add_borrowed(const package_t *pkg){
    if(!pkg||!pkg->name){
        return;
    }
    pthread_mutex_lock(&registry_lock);
    pkg_available_ensure_locked();
    for(size_t i=0;i<pkg_available.size;i++){
        package_t *item=pkg_available.arr[i];
        if(pkg_str_equal(item->name,pkg->name)&&item->from==pkg->from&&
            pkg_str_equal(item->meta_data,pkg->meta_data)&&pkg_str_equal(item->variant,pkg->variant)){
            pthread_mutex_unlock(&registry_lock);
            return;
        }
    }
    package_t *copy=pkg_store(&available_arena,pkg);
    if(copy){
        copy->need_warning=pacman_package_is_critical(copy)?1u:0u;
        if(da_add(sizeof(copy),&pkg_available,&copy)){
            pkg_release_dynamic(copy);
        }
    }
    pthread_mutex_unlock(&registry_lock);
}

size_t pacman_available_count(void){
    pthread_mutex_lock(&registry_lock);
    pkg_available_ensure_locked();
    size_t count=pkg_available.size;
    pthread_mutex_unlock(&registry_lock);
    return count;
}

package_t *pacman_available_at(size_t index){
    pthread_mutex_lock(&registry_lock);
    pkg_available_ensure_locked();
    package_t *pkg=index<pkg_available.size?pkg_available.arr[index]:NULL;
    pthread_mutex_unlock(&registry_lock);
    return pkg;
}

/* 取当前搜索结果的有序稳定指针副本；调用方只 free() 数组。 */
package_t **pacman_available_snapshot(size_t *count){
    if(count!=NULL){
        *count=0;
    }

    pthread_mutex_lock(&registry_lock);
    pkg_available_ensure_locked();
    size_t size=pkg_available.size;
    package_t **result=NULL;
    if(size>0){
        result=malloc(size*sizeof(*result));
        if(result!=NULL){
            for(size_t i=0;i<size;i++){
                result[i]=pkg_available.arr[i];
            }
            if(count!=NULL){
                *count=size;
            }
        }
    }
    pthread_mutex_unlock(&registry_lock);
    return result;
}

void pacman_search_commit(void){
    pthread_mutex_lock(&registry_lock);
    pkg_available_ensure_locked();
    pkg_available_sort_locked();
    pthread_mutex_unlock(&registry_lock);
    SDL_AddAtomicInt(&search_progress,1);
}

int pacman_search_progress(void){
    return SDL_GetAtomicInt(&search_progress);
}

int pacman_search_done(void){
    return SDL_GetAtomicInt(&search_done);
}

void pacman_search_cancel(void){
    SDL_SetAtomicInt(&search_cancel,1);
}

int pacman_search_is_cancelled(void){
    return SDL_GetAtomicInt(&search_cancel);
}

/* 在 UI 线程清空旧搜索。旧卡片/快照必须先由页面释放，否则搜索线程
 * 清空注册表时会留下悬空 package_t 指针。 */
void pacman_search_begin(const char *keyword){
    register_default_backends();
    pacman_available_clear();
    SDL_SetAtomicInt(&search_progress,0);
    SDL_SetAtomicInt(&search_done,0);
    SDL_SetAtomicInt(&search_cancel,0);

    if(keyword==NULL||keyword[0]=='\0'){
        available_keyword[0]='\0';
        SDL_SetAtomicInt(&search_done,1);
        return;
    }
    snprintf(available_keyword,sizeof(available_keyword),"%s",keyword);
}

/* 后台搜索主体：按可用包注册表追加结果，每批 commit 一次。
 * 关键词已经由 pacman_search_begin() 写入。 */
void pacman_search_run(void){
    if(available_keyword[0]=='\0'){
        SDL_SetAtomicInt(&search_done,1);
        return;
    }

    for(size_t i=0;i<backend_count;i++){
        if(pacman_search_is_cancelled()){
            break;
        }
        pacman_t *backend=backends[i];
        if(backend!=NULL&&backend->search!=NULL){
            backend->search(available_keyword);
        }
        if(pacman_search_is_cancelled()){
            break;
        }
        pacman_search_commit();
    }
    SDL_SetAtomicInt(&search_done,1);
}

/* 同步入口：begin + run。 */
void pacman_search_all(const char *keyword){
    pacman_search_begin(keyword);
    pacman_search_run();
}

/* ---- 软件包卡片（原 pacman_gui.c，迁移至此） ---- */

#define PACKAGE_MARGIN 16.0f
#define PACKAGE_BUTTON_GAP 8.0f
#define PACKAGE_PRIMARY_WIDTH 120.0f
#define PACKAGE_SOURCE_WIDTH 150.0f

typedef struct {
    layout_rect_t rect;
    package_t *package;
    pacman_t *manager;
    widget_progress_t *progress;
    layout_label_t *status;

    layout_label_t *name;
    layout_label_t *version;
    layout_label_t *source;
    layout_label_t *submitter;
    layout_label_t *license;

    widget_button_t *primary;
    widget_button_t *secondary;

    char primary_text[160];   /* 按钮原始文字，确认后恢复/拼接用 */
    char remove_text[64];

    unsigned primary_warned:1;
    unsigned remove_warned:1;
}layout_package_t;

const char *pacman_package_source_name(const package_t *package){
    if(package==NULL||package->from==NULL||package->from->name==NULL){
        return "-";
    }

    /* alpm 只是本地数据库的访问层，用户看到的是 pacman；不在官方同步
     * 仓库里的包（AUR/手动安装）单独标成 aur。 */
    if(strcmp(package->from->name,"alpm")==0){
        return package->foreign?"aur":"pacman";
    }
    return package->from->name;
}

/* 关键包规则：按名字前缀匹配，要求前缀后是字符串结尾或 '-'，
 * 这样 linux-firmware / linux-zen 都能命中，普通名字不会误判。 */
static const struct {
    const char *prefix;
    const char *reason;
}package_critical_rules[]={
    {"linux","内核/内核模块"},
    {"nvidia","显卡驱动"},
    {"xf86-video","显卡驱动"},
    {"mesa","图形驱动"},
    {"amdgpu","显卡驱动"},
    {"intel-media-driver","显卡驱动"},
    {"dkms","内核模块"},
    {"systemd","系统核心组件"},
    {"glibc","系统 C 库"},
    {"gcc-libs","系统运行库"},
    {"grub","引导器"},
    {"refind","引导器"},
    {"zfs","文件系统内核模块"},
    {"virtualbox-host-modules","内核模块"},
    {"pacman","包管理器"},
    {"filesystem","基础文件系统"},
    {"pam","认证库"},
    {"openssl","加密库"},
    {"dbus","系统总线"},
    {"mkinitcpio","initramfs 生成器"},
    {"dracut","initramfs 生成器"},
    {"plymouth","启动画面"},
    {"sudo","权限提升工具"},
    {"bash","系统 shell"},
    {"coreutils","基础工具"}
};

int pacman_package_is_critical(const package_t *package){
    if(package==NULL||package->name==NULL){
        return 0;
    }

    for(size_t i=0;i<sizeof(package_critical_rules)/sizeof(package_critical_rules[0]);i++){
        const char *prefix=package_critical_rules[i].prefix;
        size_t length=strlen(prefix);
        if(strncmp(package->name,prefix,length)==0&&
           (package->name[length]=='\0'||package->name[length]=='-')){
            return 1;
        }
    }
    return 0;
}

static int package_has_submitter(const package_t *package){
    return package&&package->submitter&&package->submitter[0]!='\0';
}

float layout_package_height(const package_t *package){
    return PACKAGE_CARD_HEIGHT+(package_has_submitter(package)?22.0f:0.0f);
}

static void package_set_box(layout_t *l,float x,float y,float w,float h){
    if(l==NULL){
        return;
    }
    l->x=x;
    l->y=y;
    l->width=w;
    l->height=h;
}

static void package_draw(void *p){
    layout_package_t *card=p;
    if(card==NULL){
        return;
    }

    layout_rect_draw(&card->rect);

    draft_line_t line={
        .align_pos=ALIGN_POS_FREE,
        .align_size=ALIGN_SIZE_FIXED,
        .x=card->rect.l.x+PACKAGE_MARGIN,
        .y=card->rect.l.y+card->rect.l.height-1.0f,
        .width=card->rect.l.width-2.0f*PACKAGE_MARGIN,
        .color=theme_get_color("divider")
    };
    draft_draw_line(&line);
}

static const char *package_action_text(layout_package_t *card){
    if(!action_running){
        return NULL;
    }
    if(action_job.maintenance){
        if(card->manager!=action_job.backend){
            return NULL;
        }
        return action_job.all?_("Updating all…"):_("Updating sources…");
    }
    if(!pacman_action_matches(card->package)){
        return NULL;
    }
    if(action_job.action==PACMAN_ACTION_UNINSTALL){
        return _("Removing…");
    }
    if(action_job.action==PACMAN_ACTION_INSTALL){
        return _("Installing…");
    }
    return action_display.update_available||action_job.backend->update_only?
        _("Updating…"):_("Reinstalling…");
}

/* 仅为正在执行操作的卡片创建进度控件，避免为整份已安装列表分配纹理。 */
static void package_update_progress(layout_package_t *card,float x,float center){
    const char *action=package_action_text(card);
    if(!action&&(!card->status||!card->status->l.enable)&&(!card->progress||!card->progress->l.enable)){
        return;
    }
    if(!card->progress){
        card->progress=widget_progress_create(
            card,PACKAGE_PRIMARY_WIDTH,ALIGN_POS_FREE,ALIGN_SIZE_FIXED,0.0f
        );
        if(!card->progress){
            return;
        }
    }
    int running=action!=NULL;
    int text_only=action_job.bundle&&!action_job.maintenance;
    card->progress->l.enable=running&&!text_only;
    if(card->status){
        card->status->l.enable=running;
    }
    if(card->primary){
        layout_base(card->primary)->active=layout_base(card->primary)->enable=!running;
    }
    if(card->secondary){
        layout_base(card->secondary)->active=layout_base(card->secondary)->enable=!running;
    }
    if(!running){
        widget_progress_set_busy(card->progress,0);
        return;
    }

    int percent=pacman_action_progress();
    widget_progress_set_value(card->progress,percent<0?1.0f:percent/100.0f);
    widget_progress_set_busy(card->progress,!text_only&&(percent<0||percent==100));
    package_set_box(&card->progress->l,x,center+12.0f,PACKAGE_PRIMARY_WIDTH,card->progress->l.height);

    char text[160];
    if(percent<0||percent==100){
        snprintf(text,sizeof(text),"%s",action);
    }else{
        snprintf(text,sizeof(text),"%s %d%%",action,percent);
    }
    if(!card->status){
        card->status=layout_label_create(
            card,PACKAGE_PRIMARY_WIDTH,38.0f,ALIGN_POS_FREE,ALIGN_SIZE_FIXED,ALIGN_POS_CENTER,
            theme_obtain_font(theme_get_font(TEXT_CONTEXT),theme_get_text_size(TEXT_CONTEXT)),
            text,theme_get_text_color(TEXT_CONTEXT)
        );
    }else if(strcmp(card->status->text.context,text)!=0){
        draft_text_t *label=&card->status->text;
        char *copy=malloc(strlen(text)+1);
        if(copy){
            draft_text_clear(label);
            free(label->context);
            label->context=strcpy(copy,text);
        }
    }
    if(card->status){
        package_set_box(&card->status->l,x,center-(text_only?19.0f:30.0f),PACKAGE_PRIMARY_WIDTH,38.0f);
    }
}

static void package_update(void *p){
    layout_package_t *card=p;
    if(card==NULL){
        return;
    }

    layout_update(&card->rect.l);
    float width=card->rect.l.width;
    float height=card->rect.l.height;
    if(width<=0.0f||height<=0.0f){
        return;
    }

    int paired=card->primary!=NULL&&card->secondary!=NULL;
    float info_width=width-PACKAGE_MARGIN*2.0f-PACKAGE_PRIMARY_WIDTH-PACKAGE_MARGIN;
    if(info_width<40.0f){
        info_width=40.0f;
    }

    float left=card->rect.l.x+PACKAGE_MARGIN;
    float top=card->rect.l.y;
    int wide=card->source!=NULL&&info_width>PACKAGE_SOURCE_WIDTH+160.0f;
    float name_width=wide?info_width-PACKAGE_SOURCE_WIDTH-PACKAGE_MARGIN:info_width;
    float details_y=top+(wide?32.0f:54.0f);
    /* 窄窗口把来源移到独立的一行，不和长包名挤在一起。 */
    float name_y=card->version?top+8.0f:top+(height-22.0f)/2.0f;
    package_set_box(&card->name->l,left,name_y,name_width,22.0f);
    if(card->source!=NULL){
        float source_width=wide?PACKAGE_SOURCE_WIDTH:info_width;
        card->source->text.align_pos=wide?ALIGN_POS_RIGHT:ALIGN_POS_TOP_LEFT;
        package_set_box(&card->source->l,wide?left+info_width-source_width:left,
            top+(wide?8.0f:32.0f),source_width,20.0f);
    }
    if(card->version){
        package_set_box(&card->version->l,left,details_y,info_width,20.0f);
    }
    if(card->submitter!=NULL){
        package_set_box(&card->submitter->l,left,details_y+22.0f,info_width,20.0f);
        if(card->license!=NULL){
            package_set_box(&card->license->l,left,details_y+44.0f,info_width,20.0f);
        }
    }else if(card->license!=NULL){
        package_set_box(&card->license->l,left,details_y+22.0f,info_width,20.0f);
    }

    float button_height=theme_get_size("button.height");
    float button_x=card->rect.l.x+width-PACKAGE_MARGIN-PACKAGE_PRIMARY_WIDTH;
    package_update_progress(card,button_x,top+height/2.0f);
    float step=paired?button_height+PACKAGE_BUTTON_GAP:0.0f;
    float button_y=top+(height-button_height-step)/2.0f;
    if(card->primary){
        package_set_box(layout_base(card->primary),button_x,button_y,PACKAGE_PRIMARY_WIDTH,button_height);
    }
    if(card->secondary){
        package_set_box(layout_base(card->secondary),button_x,button_y+step,PACKAGE_PRIMARY_WIDTH,button_height);
    }
}

static layout_label_t *package_label(layout_t *card,TTF_Font *font,
    const char *text,unsigned color){
    layout_label_t *label=layout_label_create(
        card,
        120.0f,
        18.0f,
        ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
        ALIGN_POS_TOP_LEFT,
        font,
        text,
        color
    );
    if(label!=NULL){
        label->fade_end=1;
        label->text.can_enter=0;
    }
    return label;
}

/* 关键包第一次点击只把按钮文字换成 \warning + 原操作，第二次点击才
 * 真正把操作交给后台线程。 */
static int package_button_warn(widget_button_t *button,const char *original){
    if(button==NULL||original==NULL){
        return 0;
    }

    char text[224];
    snprintf(text,sizeof(text),"\\warning %s",original);
    if(!widget_button_set_text(button,text)){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "Failed to update the package warning button");
        return 0;
    }
    return 1;
}

static void package_restore_button(widget_button_t *button,const char *original){
    if(button!=NULL&&original!=NULL){
        widget_button_set_text(button,original);
    }
}

/* 卡片按钮只把操作交给后台线程；真正的 pacman 事务在 pacman.c 的
 * action job 里运行，完成后主循环重建列表。 */
static void package_primary_click(int status,void *data){
    layout_package_t *card=data;
    if(status!=BUTTON_STATUS_TRIGGER||card==NULL||card->package==NULL){
        return;
    }

    if(card->package->need_warning&&!card->primary_warned){
        if(package_button_warn(card->primary,card->primary_text)){
            card->primary_warned=1;
        }
        return;
    }

    pacman_action_t action=card->package->stat==PKG_STAT_NULL?
        PACMAN_ACTION_INSTALL:PACMAN_ACTION_UPDATE;
    if(!pacman_action_start(card->package,action)){
        if(action==PACMAN_ACTION_INSTALL){
            sdlgui_message_fmt(_("Could not start installation of %s"),
                card->package->name!=NULL?card->package->name:"-");
        }
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "package action rejected for %s",
                    card->package->name!=NULL?card->package->name:"-");
        if(card->primary_warned){
            card->primary_warned=0;
            package_restore_button(card->primary,card->primary_text);
        }
    }
}

static void package_remove_click(int status,void *data){
    layout_package_t *card=data;
    if(status!=BUTTON_STATUS_TRIGGER||card==NULL||card->package==NULL){
        return;
    }

    if(card->package->need_warning&&!card->remove_warned){
        if(package_button_warn(card->secondary,card->remove_text)){
            card->remove_warned=1;
        }
        return;
    }

    if(!pacman_action_start(card->package,PACMAN_ACTION_UNINSTALL)){
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "package action rejected for %s",
                    card->package->name!=NULL?card->package->name:"-");
        if(card->remove_warned){
            card->remove_warned=0;
            package_restore_button(card->secondary,card->remove_text);
        }
    }
}

void package_detail_text(layout_label_t *label){
    if(!label){
        return;
    }
    draft_text_t *text=&label->text;
    text->selectable=1;
    /* 远程包元数据只能打开网页，避免把本地文件地址交给系统。 */
    if((SDL_strcasestr(text->context,"https://")||SDL_strcasestr(text->context,"http://"))&&
        !SDL_strcasestr(text->context,"file:///")){
        text->url_highlight=1;
        text->url_jump=1;
        text->url_ctrl_jump=1;
    }
}

static void package_back(int status,void *data){
    if(status==BUTTON_STATUS_TRIGGER){
        layout_subwindow_disable(data);
    }
}

static void package_open(int status,void *data){
    layout_package_t *card=data;
    package_t *pkg=card->package;
    card->rect.color=theme_get_color(status==BUTTON_STATUS_HOVER?"button.highlight":"color.1");
    if(status!=BUTTON_STATUS_TRIGGER){
        return;
    }
    /* 列表只临时挂接可见卡片，详情页由窗口的顶层布局持有。 */
    layout_t *host=&card->rect.l;
    while(host->parent&&host->parent!=(sublayout_t *)layout_root_get()){
        host=(layout_t *)host->parent;
    }
    if(host==&card->rect.l){
        host=(layout_t *)layout_root_get();
    }
    if(host->overlay){
        return;
    }
    layout_subwindow_t *tab=layout_subwindow_create(
        host,
        LAYOUT_SUBWINDOW_ENTER_RIGHT,
        LAYOUT_SUBWINDOW_DISMISS_NONE,
        240,
        host->width,
        host->height,
        ALIGN_POS_TOP_LEFT,
        ALIGN_SIZE_FILL
    );
    if(!tab){
        return;
    }
    layout_t *page=layout_subwindow_get_content(tab);
    if(!page){
        goto fail;
    }
    layout_rect_t *background=layout_rect_create(
        page,
        host->width,
        host->height,
        ALIGN_POS_TOP_LEFT,
        ALIGN_SIZE_FILL,
        theme_get_color("color.1")
    );
    if(!background){
        goto fail;
    }
    layout_t *body=NULL;
    const char *name=NULL;
    if(pkg&&pkg->from&&pkg->from->create_description){
        body=pkg->from->create_description(pkg);
        name=pkg->name;
    }else if(card->manager&&card->manager->init_settings){
        pacman_t *manager=card->manager;
        name=manager->settings_title?_(manager->settings_title):manager->name;
        body=manager->init_settings();
    }
    if(!body||!layout_attach(body,page)){
        if(body){
            layout_delete(body);
        }
        goto fail;
    }
    body->align_pos=ALIGN_POS(ALIGN_START,ALIGN_START,0,56);
    body->align_size=ALIGN_SIZE_OFFSET(0,-56);
    if(!widget_button_create(page,36,ALIGN_POS(ALIGN_START,ALIGN_START,14,10),
        ALIGN_SIZE_FIXED,"\\back",package_back,tab)){
        goto fail;
    }
    TTF_Font *font=theme_obtain_font(theme_get_font(TEXT_TITLE),theme_get_text_size(TEXT_TITLE));
    layout_label_t *title=layout_label_create(
        page,1,36,ALIGN_POS(ALIGN_START,ALIGN_START,64,10),
        ALIGN_SIZE(ALIGN_OFFSET,ALIGN_FIXED,-80,0),ALIGN_POS_LEFT,
        font,name,theme_get_text_color(TEXT_TITLE)
    );
    if(!title){
        goto fail;
    }
    title->fade_end=1;
    package_detail_text(title);
    tab->delete_on_close=1;
    layout_subwindow_enable(tab);
    return;

fail:
    layout_detach(&tab->l.l);
    layout_delete(&tab->l.l);
}

static int package_event(void *p,layout_event_t ev,...){
    switch(ev){
    case LAYOUT_EV_DRAW: package_draw(p);return 0;
    case LAYOUT_EV_UPDATE: package_update(p);return 0;
    default: return LAYOUT_EVENT_UNHANDLED;
    }
}

static layout_package_t *package_card_create(const char *name){
    layout_package_t *card=layout_create(
        sizeof(*card),
        NULL,
        0.0f,
        PACKAGE_CARD_HEIGHT,
        package_event,
        ALIGN_POS_FREE,ALIGN_SIZE_FILL_WIDTH
    );
    if(card==NULL){
        return NULL;
    }

    card->rect.color=theme_get_color("color.1");

    TTF_Font *subtitle=theme_obtain_font(theme_get_font(TEXT_SUBTITLE),theme_get_text_size(TEXT_SUBTITLE));
    if(subtitle){
        card->name=package_label((layout_t *)card,subtitle,name,theme_get_text_color(TEXT_TITLE));
    }
    if(!card->name){
        layout_delete((layout_t *)card);
        return NULL;
    }

    return card;
}

static void package_open_area(layout_package_t *card){
    float reserve=card->primary||card->secondary?PACKAGE_PRIMARY_WIDTH+PACKAGE_MARGIN:0;
    bbox_rrect_t *area=bbox_create_rrect(ALIGN_POS_CENTER,ALIGN_SIZE_FILL,1,1,0);
    layout_button_t *open=layout_button_create(
        card,1,1,ALIGN_POS_TOP_LEFT,ALIGN_SIZE_OFFSET(-reserve,0),
        package_open,card,area,NULL
    );
    if(open){
        open->need_bounce=2;
    }else{
        free(area);
    }
}

layout_rect_t *layout_manager_create(pacman_t *backend,const char *name,
    button_callback_func sources,button_callback_func upgrade){
    if(!backend||(!backend->update&&!backend->update_all&&!backend->init_settings)){
        return NULL;
    }
    layout_package_t *card=package_card_create(name);
    if(!card){
        return NULL;
    }
    card->manager=backend;
    if(backend->update){
        card->primary=widget_button_create(
            card,PACKAGE_PRIMARY_WIDTH,ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
            _("Update sources"),sources,backend
        );
    }
    if(backend->update_all){
        card->secondary=widget_button_create(
            card,PACKAGE_PRIMARY_WIDTH,ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
            _("Update all"),upgrade,backend
        );
    }
    if((backend->update&&!card->primary)||(backend->update_all&&!card->secondary)){
        layout_delete((layout_t *)card);
        return NULL;
    }
    if(backend->init_settings){
        package_open_area(card);
    }
    package_update(card);
    return &card->rect;
}

layout_rect_t *layout_package_create(package_t *package){
    if(package==NULL){
        return NULL;
    }

    layout_package_t *card=package_card_create(package->name?package->name:"-");
    if(!card){
        return NULL;
    }
    card->package=package;
    TTF_Font *context=theme_obtain_font(theme_get_font(TEXT_CONTEXT),theme_get_text_size(TEXT_CONTEXT));
    if(!context){
        layout_delete((layout_t *)card);
        return NULL;
    }
    const char *version=package->version!=NULL?package->version:"-";
    char **licenses=package->licenses;

    char source_text[256];
    snprintf(source_text,sizeof(source_text),_("Source: %s"),
        pacman_package_source_name(package));
    card->source=package_label((layout_t *)card,context,source_text,theme_get_text_color(TEXT_SUBTITLE));

    char version_text[512];
    if(package->update_available&&package->new_version!=NULL&&
       package->new_version[0]!='\0'){
        snprintf(version_text,sizeof(version_text),_("Version: %s -> %s"),
                 version,package->new_version);
    }else{
        snprintf(version_text,sizeof(version_text),_("Version: %s"),version);
    }
    if(package->variant!=NULL){
        size_t used=strlen(version_text);
        snprintf(version_text+used,sizeof(version_text)-used,"    %s",package->variant);
    }
    card->version=package_label((layout_t *)card,context,version_text,theme_get_text_color(TEXT_SUBTITLE));

    if(package_has_submitter(package)){
        char submitter_text[256];
        snprintf(submitter_text,sizeof(submitter_text),_("Submitter: %s"),package->submitter);
        card->submitter=package_label((layout_t *)card,context,submitter_text,
            theme_get_text_color(TEXT_SUBTITLE));
        if(card->submitter==NULL){
            layout_delete((layout_t *)card);
            return NULL;
        }
    }

    int has_license=0;
    if(licenses!=NULL){
        for(size_t i=0;licenses[i]!=NULL;i++){
            if(licenses[i][0]!='\0'){
                has_license=1;
                break;
            }
        }
    }
    if(has_license){
        char license_text[512];
        size_t used=(size_t)snprintf(license_text,sizeof(license_text),_("License: "));
        if(used>=sizeof(license_text)){
            used=sizeof(license_text)-1;
        }
        int first=1;
        for(size_t i=0;licenses[i]!=NULL;i++){
            const char *item=licenses[i];
            if(item==NULL||item[0]=='\0'){
                continue;
            }
            int written=snprintf(license_text+used,sizeof(license_text)-used,
                "%s%s",first?"":", ",item);
            if(written<0||(size_t)written>=sizeof(license_text)-used){
                break;
            }
            used+=(size_t)written;
            first=0;
        }
        card->license=package_label((layout_t *)card,context,license_text,
            theme_get_text_color(TEXT_CONTEXT));
    }

    if(card->version==NULL||card->source==NULL||
       (has_license&&card->license==NULL)){
        layout_delete((layout_t *)card);
        return NULL;
    }

    /* 只有实现了安装/更新/删除的后端才显示操作按钮；alpm 通过 AUR
     * helper 也能管理 foreign（AUR）包，其他不支持的后端只显示信息。 */
    int manageable=package->from!=NULL&&package->from->official&&
        (!package->foreign||package->from->foreign_manageable);

    const char *primary_text=_("\\install Install");
    if(package->stat!=PKG_STAT_NULL){
        primary_text=(package->update_available||(package->from!=NULL&&package->from->update_only))?
            _("\\update Update"):_("\\install Reinstall");
    }
    snprintf(card->primary_text,sizeof(card->primary_text),"%s",primary_text);
    snprintf(card->remove_text,sizeof(card->remove_text),"%s",_("\\delete Remove"));
    if(manageable&&package!=&action_display){
        card->primary=widget_button_create(
            card,
            PACKAGE_PRIMARY_WIDTH,
            ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
            card->primary_text,
            package_primary_click,
            card
        );
        if(card->primary!=NULL){
            layout_base(card->primary)->align_pos=ALIGN_POS_FREE;
            layout_base(card->primary)->align_size=ALIGN_SIZE_FIXED;
        }

        if(package->stat!=PKG_STAT_NULL){
            card->secondary=widget_button_create(
                card,
                PACKAGE_PRIMARY_WIDTH,
                ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
                card->remove_text,
                package_remove_click,
                card
            );
            if(card->secondary!=NULL){
                layout_base(card->secondary)->align_pos=ALIGN_POS_FREE;
                layout_base(card->secondary)->align_size=ALIGN_SIZE_FIXED;
            }
        }
    }

    if(package!=&action_display&&package->from&&package->from->create_description){
        package_open_area(card);
    }

    /* 行高在创建时确定，窗口缩放时未进入视口的行也有准确的滚动长度。 */
    card->rect.l.height=layout_package_height(package);
    package_update(card);
    return &card->rect;
}
