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
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include "pacman_alpm.h"
#include "sdlgui_i18n.h"
#include <alpm.h>

static pacman_t alpm_backend;
static pacman_t *alpm_self(void);
static const char *alpm_aur_helper(void);
static void alpm_search_aur(const char *keyword);
static int alpm_check_aur_updates(void);
static int alpm_run_aur_action(package_t *pkg,int action);
static alpm_handle_t *alpm_handle=NULL;
/* 外部 pacman 事务不会更新本进程的 libalpm 本地数据库缓存；每次重新
 * 枚举前重建 handle，避免删除后还从缓存里读到旧包。递归 resync 期间
 * 不能重开 handle，否则外层遍历的 alpm_pkg_t 会失效。 */
static int alpm_listing_depth=0;
/* pacman -Qm 的缓存，用于查询本地包是否来自 AUR。 */
static char **alpm_foreign_names=NULL;
static size_t alpm_foreign_name_count=0;
static int alpm_foreign_unknown=0;

static char *alpm_strdup(const char *text){
    if(text==NULL){
        return NULL;
    }
    size_t length=strlen(text)+1;
    char *copy=malloc(length);
    if(copy!=NULL){
        memcpy(copy,text,length);
    }
    return copy;
}

/* 把 alpm 的许可证链表复制成以 NULL 结尾的字符串数组。
 * 没有许可证或分配失败时返回 NULL。 */
static char **alpm_copy_licenses(alpm_list_t *licenses){
    if(licenses==NULL){
        return NULL;
    }

    size_t count=0;
    for(alpm_list_t *i=licenses;i!=NULL;i=i->next){
        const char *text=(const char *)i->data;
        if(text!=NULL&&text[0]!='\0'){
            count++;
        }
    }
    if(count==0){
        return NULL;
    }

    char **result=calloc(count+1,sizeof(*result));
    if(result==NULL){
        return NULL;
    }

    size_t out=0;
    for(alpm_list_t *i=licenses;i!=NULL;i=i->next){
        const char *text=(const char *)i->data;
        if(text==NULL||text[0]=='\0'){
            continue;
        }
        result[out]=alpm_strdup(text);
        if(result[out]==NULL){
            for(size_t j=0;j<out;j++){
                free(result[j]);
            }
            free(result);
            return NULL;
        }
        out++;
    }
    result[out]=NULL;
    return result;
}

static void alpm_free_licenses(char **licenses){
    if(licenses==NULL){
        return;
    }
    for(char **i=licenses;*i!=NULL;i++){
        free(*i);
    }
    free(licenses);
}

int pacman_alpm_available(void){
    return access("/var/lib/pacman/local",R_OK)==0;
}

/* 打开本地数据库句柄；重复调用直接复用。pacman_quit_all() 负责释放。 */
static int alpm_open(void){
    if(alpm_handle!=NULL){
        return 1;
    }

    alpm_errno_t error=ALPM_ERR_OK;
    alpm_handle=alpm_initialize("/","/var/lib/pacman/",&error);
    if(alpm_handle==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "alpm: initialize failed: %s",alpm_strerror(error));
        return 0;
    }
    return 1;
}

/* 丢弃 libalpm 的本地数据库缓存，重新打开 handle。 */
static int alpm_reopen(void){
    if(alpm_handle!=NULL){
        alpm_release(alpm_handle);
        alpm_handle=NULL;
    }
    return alpm_open();
}

/* 读取一个 alpm 包并交给全局注册表，字段所有权同时转交 pkg_add()。
 * 安装原因与名称一起保留，供两页共用的筛选器查询。 */
static int alpm_append(alpm_pkg_t *source){
    package_t pkg;
    memset(&pkg,0,sizeof(pkg));

    pkg.from=alpm_self();
    pkg.meta_data="local";
    pkg.reason=alpm_pkg_get_reason(source)==ALPM_PKG_REASON_DEPEND?PKG_REASON_DEPENDENCY:PKG_REASON_EXPLICIT;
    pkg.name=alpm_strdup(alpm_pkg_get_name(source));
    pkg.version=alpm_strdup(alpm_pkg_get_version(source));
    pkg.description=alpm_strdup(alpm_pkg_get_desc(source));
    pkg.licenses=alpm_copy_licenses(alpm_pkg_get_licenses(source));
    pkg.submitter=alpm_strdup(alpm_pkg_get_packager(source));
    pkg.stat=PKG_STAT_INSTALLED;
    pkg.progress=0.0;

    off_t installed_size=alpm_pkg_get_isize(source);
    pkg.size=installed_size>=0?(unsigned long)installed_size:(unsigned long)-1;

    if(pkg.name==NULL||pkg.version==NULL){
        free(pkg.name);
        free(pkg.version);
        free(pkg.description);
        alpm_free_licenses(pkg.licenses);
        free(pkg.submitter);
        return 0;
    }

    pkg_add(&pkg);
    return 1;
}

/* ---- pacman CLI：官方仓库搜索、更新检查和包操作 ----
 * 本地数据库继续走 libalpm；同步数据库和事务交给 pacman 自己处理，
 * 这样不需要在 GUI 里重复解析 pacman.conf，也能沿用它的镜像/签名配置。 */

#define ALPM_OUTPUT_LIMIT (1024*1024)

static const char *alpm_find_tool(const char *name){
    if(strcmp(name,"pacman")==0){
        const char *override=getenv("PACMAN_GUI_PACMAN");
        if(override!=NULL&&override[0]!='\0'){
            return override;
        }
    }

    static const char *paths[][4]={
        {"pacman","/usr/bin/pacman","/bin/pacman",NULL},
        {"pkexec","/usr/bin/pkexec","/usr/sbin/pkexec","/bin/pkexec"},
        {"sudo","/usr/bin/sudo","/bin/sudo",NULL}
    };
    for(size_t i=0;i<sizeof(paths)/sizeof(paths[0]);i++){
        if(strcmp(paths[i][0],name)!=0){
            continue;
        }
        for(size_t j=1;j<sizeof(paths[i])/sizeof(paths[i][0]);j++){
            if(paths[i][j]!=NULL&&access(paths[i][j],X_OK)==0){
                return paths[i][j];
            }
        }
        return NULL;
    }
    return NULL;
}

/* AUR helper：优先用 PACMAN_GUI_AUR_HELPER，其次在常见目录和 PATH 里找
 * yay/paru/pikaur。找到后 alpm 后端就能把 foreign 包交给它处理。 */
static const char *alpm_aur_helper(void){
    static int checked=0;
    static char path[PATH_MAX];
    static const char *cached=NULL;
    if(checked){
        return cached;
    }
    checked=1;

    const char *override=getenv("PACMAN_GUI_AUR_HELPER");
    if(override!=NULL&&override[0]!='\0'&&access(override,X_OK)==0){
        cached=override;
        return cached;
    }

    static const char *names[]={"yay","paru","pikaur"};
    static const char *dirs[]={"/usr/bin","/usr/sbin","/usr/local/bin","/bin"};
    for(size_t i=0;i<sizeof(names)/sizeof(names[0]);i++){
        for(size_t j=0;j<sizeof(dirs)/sizeof(dirs[0]);j++){
            int written=snprintf(path,sizeof(path),"%s/%s",dirs[j],names[i]);
            if(written>0&&(size_t)written<sizeof(path)&&access(path,X_OK)==0){
                cached=path;
                return cached;
            }
        }
    }

    const char *search=getenv("PATH");
    if(search!=NULL){
        while(*search!='\0'){
            const char *end=strchr(search,':');
            size_t length=end!=NULL?(size_t)(end-search):strlen(search);
            for(size_t i=0;i<sizeof(names)/sizeof(names[0]);i++){
                int written=snprintf(path,sizeof(path),"%.*s/%s",
                    (int)length,search,names[i]);
                if(length>0&&written>0&&(size_t)written<sizeof(path)&&
                   access(path,X_OK)==0){
                    cached=path;
                    return cached;
                }
            }
            if(end==NULL){
                break;
            }
            search=end+1;
        }
    }
    return NULL;
}

/* 运行命令并可选捕获 stdout/stderr；返回退出码，-1 表示 fork/exec 失败。
 * 不经过 shell，包名和关键词都作为独立参数传入。 */
static int alpm_run_cancelable(char *const argv[],char **output,SDL_AtomicInt *stop){
    if(output!=NULL){
        *output=NULL;
    }
    int fds[2];
    if(pipe(fds)!=0){
        return -1;
    }

    pid_t pid=fork();
    if(pid<0){
        close(fds[0]);
        close(fds[1]);
        return -1;
    }
    if(pid==0){
        close(fds[0]);
        if(output!=NULL){
            dup2(fds[1],STDOUT_FILENO);
            dup2(fds[1],STDERR_FILENO);
        }
        close(fds[1]);
        execvp(argv[0],argv);
        _exit(127);
    }

    close(fds[1]);
    char *buffer=NULL;
    size_t used=0;
    size_t capacity=0;
    char chunk[4096];
    int cancelled=0;
    for(;;){
        /* 窗口关闭时搜索线程要能打断 pacman/yay，不能一直卡在 read()。 */
        if(stop?SDL_GetAtomicInt(stop):pacman_search_is_cancelled()){
            cancelled=1;
            break;
        }

        struct pollfd pfd={
            .fd=fds[0],
            .events=POLLIN,
            .revents=0
        };
        int ready=poll(&pfd,1,100);
        if(ready<0){
            if(errno==EINTR){
                continue;
            }
            break;
        }
        if(ready==0){
            continue;
        }

        ssize_t got=read(fds[0],chunk,sizeof(chunk));
        if(got<0&&(errno==EINTR||errno==EAGAIN)){
            continue;
        }
        if(got<=0){
            break;
        }
        if(output==NULL||used>ALPM_OUTPUT_LIMIT){
            continue;
        }
        size_t take=(size_t)got;
        if(take>ALPM_OUTPUT_LIMIT-used){
            take=ALPM_OUTPUT_LIMIT-used;
        }
        if(used+take+1>capacity){
            size_t next=capacity>0?capacity*2:4096;
            while(next<used+take+1){
                next*=2;
            }
            char *next_buffer=realloc(buffer,next);
            if(next_buffer==NULL){
                break;
            }
            buffer=next_buffer;
            capacity=next;
        }
        memcpy(buffer+used,chunk,take);
        used+=take;
    }
    if(cancelled){
        kill(pid,SIGKILL);
    }
    close(fds[0]);

    int status=0;
    while(waitpid(pid,&status,0)<0&&errno==EINTR){
    }

    if(cancelled){
        free(buffer);
        return -1;
    }

    if(output!=NULL){
        if(buffer==NULL){
            buffer=malloc(1);
            if(buffer!=NULL){
                used=0;
            }
        }
        if(buffer!=NULL){
            buffer[used]='\0';
        }
        *output=buffer;
    }else{
        free(buffer);
    }

    if(WIFEXITED(status)){
        return WEXITSTATUS(status);
    }
    return -1;
}

static int alpm_run(char *const argv[],char **output){
    return alpm_run_cancelable(argv,output,NULL);
}

static int alpm_name_valid(const char *name){
    if(name==NULL||name[0]=='\0'||name[0]=='-'){
        return 0;
    }
    for(size_t i=0;name[i]!='\0';i++){
        unsigned char c=(unsigned char)name[i];
        int ok=(c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||
               c=='@'||c=='.'||c=='_'||c=='+'||c=='-';
        if(!ok){
            return 0;
        }
    }
    return 1;
}

static int alpm_available_has_name(const char *name){
    size_t count=pacman_available_count();
    for(size_t i=0;i<count;i++){
        package_t *pkg=pacman_available_at(i);
        if(pkg!=NULL&&pkg->name!=NULL&&strcmp(pkg->name,name)==0){
            return 1;
        }
    }
    return 0;
}

/* 搜索结果中的缩进行也可作为本地数据库没有详情时的摘要。 */
static char *alpm_search_description(const char *line){
    if(!line||(*line!=' '&&*line!='\t')){
        return NULL;
    }
    line+=strspn(line," \t");
    size_t length=strcspn(line,"\r\n");
    char *copy=malloc(length+1);
    if(copy){
        memcpy(copy,line,length);
        copy[length]='\0';
    }
    return copy;
}

/* 用 AUR helper 的 `-Ss --aur` 搜索。helper 输出每两行一个包：
 *   aur/name version (+votes popularity) [age]
 *       description
 * 已经有同名官方结果时跳过，避免同一张卡片
 * 出现两个来源。 */
static void alpm_search_aur(const char *keyword){
    if(pacman_search_is_cancelled()){
        return;
    }
    const char *helper=alpm_aur_helper();
    if(helper==NULL||keyword==NULL||keyword[0]=='\0'){
        return;
    }

    char *argv[]={(char *)helper,"-Ss","--aur","--color","never","--",
                  (char *)keyword,NULL};
    char *text=NULL;
    int status=alpm_run(argv,&text);
    if(text==NULL){
        if(!pacman_search_is_cancelled()){
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         "alpm: AUR search failed (%d)",status);
        }
        return;
    }

    char *cursor=text;
    while(cursor!=NULL&&*cursor!='\0'){
        char *line=cursor;
        char *newline=strchr(cursor,'\n');
        if(newline!=NULL){
            *newline='\0';
            cursor=newline+1;
        }else{
            cursor=NULL;
        }

        if(line[0]=='\0'||line[0]==' '||line[0]=='\t'||line[0]==':'){
            continue;
        }
        char *space=strchr(line,' ');
        if(space==NULL){
            continue;
        }
        *space='\0';
        char *name=line;
        char *slash=strrchr(name,'/');
        if(slash==NULL){
            continue;   /* AUR 结果必须带仓库前缀，过滤日志行 */
        }
        name=slash+1;

        char *version=space+1;
        while(*version==' '||*version=='\t'){
            version++;
        }
        char *version_end=version;
        while(*version_end!='\0'&&*version_end!=' '&&*version_end!='\t'){
            version_end++;
        }
        *version_end='\0';

        if(!alpm_name_valid(name)||version[0]=='\0'||
           alpm_available_has_name(name)){
            continue;
        }

        package_t pkg;
        memset(&pkg,0,sizeof(pkg));
        pkg.from=alpm_self();
        pkg.meta_data="aur";
        pkg.name=alpm_strdup(name);
        pkg.version=alpm_strdup(version);
        pkg.stat=PKG_STAT_NULL;
        pkg.foreign=1;
        pkg.size=(unsigned long)-1;
        if(pkg.name==NULL||pkg.version==NULL){
            free(pkg.name);
            free(pkg.version);
            continue;
        }
        pkg.description=alpm_search_description(cursor);
        pkg_available_add(&pkg);
    }
    free(text);
}

/* 由 pacman 输出“仓库/包名 版本”和下一行的摘要。 */
static void alpm_search(const char *keyword){
    if(keyword==NULL||keyword[0]=='\0'){
        return;
    }
    const char *pacman=alpm_find_tool("pacman");
    if(pacman==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"alpm: pacman binary not found");
        if(!pacman_search_is_cancelled()){
            alpm_search_aur(keyword);
        }
        return;
    }

    char *argv[]={(char *)pacman,"-Ss","--color","never","--",(char *)keyword,NULL};
    char *text=NULL;
    int status=alpm_run(argv,&text);
    if(text==NULL){
        if(!pacman_search_is_cancelled()){
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         "alpm: pacman -Ss failed (%d)",status);
            alpm_search_aur(keyword);
        }
        return;
    }

    char *cursor=text;
    while(cursor!=NULL&&*cursor!='\0'){
        char *line=cursor;
        char *newline=strchr(cursor,'\n');
        if(newline!=NULL){
            *newline='\0';
            cursor=newline+1;
        }else{
            cursor=NULL;
        }

        if(line[0]=='\0'||line[0]==' '||line[0]=='\t'||line[0]=='='||line[0]=='>'){
            continue;
        }
        char *space=strchr(line,' ');
        if(space==NULL){
            continue;
        }
        *space='\0';
        char *name=line;
        char *slash=strrchr(name,'/');
        if(slash!=NULL){
            name=slash+1;
        }
        char *version=space+1;
        while(*version==' '||*version=='\t'){
            version++;
        }
        char *version_end=version;
        while(*version_end!='\0'&&*version_end!=' '&&*version_end!='\t'){
            version_end++;
        }
        *version_end='\0';

        if(!alpm_name_valid(name)||version[0]=='\0'){
            continue;
        }

        package_t pkg;
        memset(&pkg,0,sizeof(pkg));
        pkg.from=alpm_self();
        pkg.name=alpm_strdup(name);
        pkg.version=alpm_strdup(version);
        pkg.stat=PKG_STAT_NULL;
        pkg.size=(unsigned long)-1;
        if(pkg.name==NULL||pkg.version==NULL){
            free(pkg.name);
            free(pkg.version);
            continue;
        }
        pkg.description=alpm_search_description(cursor);
        pkg_available_add(&pkg);
    }
    free(text);
    if(pacman_search_is_cancelled()){
        return;
    }
    /* 官方仓库结果先交给 UI；AUR 网络搜索可能较慢，不必等它一起结束。 */
    pacman_search_commit();
    alpm_search_aur(keyword);
}

static void alpm_clear_updates(void){
    pacman_t *backend=alpm_self();
    size_t count=pacman_package_count();
    for(size_t i=0;i<count;i++){
        package_t *pkg=pacman_package_at(i);
        if(pkg==NULL||pkg->from!=backend){
            continue;
        }
        free(pkg->new_version);
        pkg->new_version=NULL;
        pkg->update_available=0;
    }
}

/* AUR helper 的 `-Qu --aur` 输出与 pacman -Qu 类似：
 *   name old -> new [age]
 * 只更新已经由 alpm 枚举出来的 foreign 包。 */
static int alpm_check_aur_updates(void){
    const char *helper=alpm_aur_helper();
    if(helper==NULL){
        return 0;
    }

    char *argv[]={(char *)helper,"-Qu","--aur","--color","never",NULL};
    char *text=NULL;
    int status=alpm_run(argv,&text);
    if(text==NULL){
        return 0;
    }

    char *cursor=text;
    while(cursor!=NULL&&*cursor!='\0'){
        char *line=cursor;
        char *newline=strchr(cursor,'\n');
        if(newline!=NULL){
            *newline='\0';
            cursor=newline+1;
        }else{
            cursor=NULL;
        }

        char *space=strchr(line,' ');
        if(space==NULL){
            continue;
        }
        *space='\0';
        char *name=line;
        char *arrow=strstr(space+1," -> ");
        if(arrow==NULL){
            continue;
        }
        char *new_version=arrow+4;
        while(*new_version==' '||*new_version=='\t'){
            new_version++;
        }
        char *end=new_version;
        while(*end!='\0'&&*end!=' '&&*end!='\t'){
            end++;
        }
        *end='\0';
        if(!alpm_name_valid(name)||new_version[0]=='\0'){
            continue;
        }

        package_t *pkg=pacman_installed_find(alpm_self(),name);
        if(pkg==NULL||!pkg->foreign){
            continue;
        }
        char *copy=alpm_strdup(new_version);
        if(copy==NULL){
            continue;
        }
        free(pkg->new_version);
        pkg->new_version=copy;
        pkg->update_available=1;
    }
    free(text);
    return status==0?1:0;
}

/* 用 pacman -Qu 取可升级包。同步数据库的刷新仍由 pacman -Sy 负责，
 * 这里只读当前同步数据库，不需要 root。 */
static int alpm_check_updates(void){
    alpm_clear_updates();

    const char *pacman=alpm_find_tool("pacman");
    if(pacman==NULL){
        return 0;
    }

    char *argv[]={(char *)pacman,"-Qu","--color","never",NULL};
    char *text=NULL;
    int status=alpm_run(argv,&text);
    if(text==NULL){
        return 0;
    }

    char *cursor=text;
    while(cursor!=NULL&&*cursor!='\0'){
        char *line=cursor;
        char *newline=strchr(cursor,'\n');
        if(newline!=NULL){
            *newline='\0';
            cursor=newline+1;
        }else{
            cursor=NULL;
        }

        char *space=strchr(line,' ');
        if(space==NULL){
            continue;
        }
        *space='\0';
        char *name=line;
        char *arrow=strstr(space+1," -> ");
        if(arrow==NULL){
            continue;
        }
        char *new_version=arrow+4;
        while(*new_version==' '||*new_version=='\t'){
            new_version++;
        }
        char *end=new_version;
        while(*end!='\0'&&*end!=' '&&*end!='\t'){
            end++;
        }
        *end='\0';
        if(!alpm_name_valid(name)||new_version[0]=='\0'){
            continue;
        }

        package_t *pkg=pacman_installed_find(alpm_self(),name);
        if(pkg==NULL||pkg->foreign){
            continue;
        }
        char *copy=alpm_strdup(new_version);
        if(copy==NULL){
            continue;
        }
        free(pkg->new_version);
        pkg->new_version=copy;
        pkg->update_available=1;
    }
    free(text);
    alpm_check_aur_updates();
    return status==0?1:0;
}

/* AUR helper 操作：必须由普通用户运行，helper 自己负责提权。
 * install 用 --needed；update/reinstall 用 --rebuild，让本地已经是
 * 最新版的包也能重新构建。 */
static int alpm_run_aur_action(package_t *pkg,int action){
    if(pkg==NULL||!alpm_name_valid(pkg->name)){
        return 0;
    }
    const char *helper=alpm_aur_helper();
    if(helper==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "alpm: no AUR helper found (yay/paru/pikaur)");
        return 0;
    }
    if(geteuid()==0){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "alpm: AUR helper must run as the desktop user, not root");
        return 0;
    }

    char *argv[8];
    size_t used=0;
    argv[used++]=(char *)helper;
    argv[used++]="-S";
    if(action==0){
        argv[used++]="--needed";
    }else{
        argv[used++]="--rebuild";
    }
    argv[used++]="--noconfirm";
    argv[used++]=(char *)pkg->name;
    argv[used]=NULL;

    if(getenv("PACMAN_GUI_DRY_RUN")!=NULL){
        char command[512];
        size_t offset=0;
        command[0]='\0';
        for(size_t i=0;argv[i]!=NULL&&offset+1<sizeof(command);i++){
            int written=snprintf(command+offset,sizeof(command)-offset,
                "%s%s",i>0?" ":"",argv[i]);
            if(written<0||(size_t)written>=sizeof(command)-offset){
                break;
            }
            offset+=(size_t)written;
        }
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "alpm: dry-run AUR command: %s",command);
        return 1;
    }

    int status=alpm_run(argv,NULL);
    if(status!=0){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "alpm: AUR operation on %s failed (%d)",pkg->name,status);
    }
    return status==0;
}

/* 非 AUR 官方仓库的包操作。需要 root，优先使用 pkexec 触发 polkit；
 * 没有图形认证代理时退回到无交互 sudo -n。 */
static int alpm_run_package_action(package_t *pkg,int action){
    if(pkg==NULL||!alpm_name_valid(pkg->name)){
        return 0;
    }
    if(pkg->foreign&&action!=2){
        return alpm_run_aur_action(pkg,action);
    }

    const char *pacman=alpm_find_tool("pacman");
    if(pacman==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"alpm: pacman binary not found");
        return 0;
    }

    const char *operation[4];
    size_t operation_count=0;
    if(action==0){
        /* 显式安装动作不使用 --needed：目标已经作为依赖安装过时，
         * pacman -S 会重装，--asexplicit 将安装原因标为显式安装。 */
        operation[operation_count++]="-S";
        operation[operation_count++]="--asexplicit";
        operation[operation_count++]="--noconfirm";
    }else if(action==1){
        /* 用户手动更新或重装时沿用显式安装语义。 */
        operation[operation_count++]="-S";
        operation[operation_count++]="--asexplicit";
        operation[operation_count++]="--noconfirm";
    }else{
        operation[operation_count++]="-R";
        operation[operation_count++]="--noconfirm";
    }

    char *argv[12];
    size_t used=0;
    if(geteuid()==0){
        argv[used++]=(char *)pacman;
    }else{
        const char *pkexec=alpm_find_tool("pkexec");
        const char *sudo=alpm_find_tool("sudo");
        if(pkexec!=NULL){
            argv[used++]=(char *)pkexec;
            argv[used++]=(char *)pacman;
        }else if(sudo!=NULL){
            argv[used++]=(char *)sudo;
            argv[used++]="-n";
            argv[used++]=(char *)pacman;
        }else{
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         "alpm: no pkexec/sudo available for package operation");
            return 0;
        }
    }
    for(size_t i=0;i<operation_count&&used+3<sizeof(argv)/sizeof(argv[0]);i++){
        argv[used++]=(char *)operation[i];
    }
    argv[used++]="--";
    argv[used++]=(char *)pkg->name;
    argv[used]=NULL;

    if(getenv("PACMAN_GUI_DRY_RUN")!=NULL){
        char command[512];
        size_t offset=0;
        command[0]='\0';
        for(size_t i=0;argv[i]!=NULL&&offset+1<sizeof(command);i++){
            int written=snprintf(command+offset,sizeof(command)-offset,
                "%s%s",i>0?" ":"",argv[i]);
            if(written<0||(size_t)written>=sizeof(command)-offset){
                break;
            }
            offset+=(size_t)written;
        }
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "alpm: dry-run command: %s",command);
        return 1;
    }

    /* 不要捕获 pacman 的输出：pkexec/hook 可能 fork 出继承 stdout 的
     * 子进程，父进程等 pipe EOF 会一直卡住，表现为包已经删掉但操作线程
     * 永远不结束，UI 也就不会刷新。动作只关心退出码。 */
    int status=alpm_run(argv,NULL);
    int ok=status==0;
    if(!ok){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "alpm: operation on %s failed (%d)",pkg->name,status);
    }
    return ok;
}

static int alpm_install_package(package_t *pkg){
    return alpm_run_package_action(pkg,0);
}

static int alpm_update_package(package_t *pkg){
    return alpm_run_package_action(pkg,1);
}

static int alpm_uninstall_package(package_t *pkg){
    return alpm_run_package_action(pkg,2);
}

static void alpm_foreign_clear(void){
    for(size_t i=0;i<alpm_foreign_name_count;i++){
        free(alpm_foreign_names[i]);
    }
    free(alpm_foreign_names);
    alpm_foreign_names=NULL;
    alpm_foreign_name_count=0;
    alpm_foreign_unknown=0;
}

static void alpm_foreign_add(const char *name){
    char **next=realloc(alpm_foreign_names,
        (alpm_foreign_name_count+1)*sizeof(*next));
    if(next==NULL){
        alpm_foreign_unknown=1;
        return;
    }
    alpm_foreign_names=next;
    char *copy=alpm_strdup(name);
    if(copy==NULL){
        alpm_foreign_unknown=1;
        return;
    }
    alpm_foreign_names[alpm_foreign_name_count++]=copy;
}

static int alpm_is_foreign_name(const char *name){
    if(alpm_foreign_unknown){
        return 1;
    }
    if(name==NULL){
        return 0;
    }
    for(size_t i=0;i<alpm_foreign_name_count;i++){
        if(strcmp(alpm_foreign_names[i],name)==0){
            return 1;
        }
    }
    return 0;
}

/* 供 packages 页识别本地包及其安装原因。 */
static int alpm_query_installed(package_t *pkg){
    if(pkg==NULL||pkg->name==NULL||!alpm_open()){
        return 0;
    }

    alpm_db_t *local=alpm_get_localdb(alpm_handle);
    if(local==NULL){
        return 0;
    }
    alpm_pkg_t *source=alpm_db_get_pkg(local,pkg->name);
    if(source==NULL){
        return 0;
    }

    char *version=alpm_strdup(alpm_pkg_get_version(source));
    if(version==NULL){
        return 0;
    }

    free(pkg->version);
    pkg->version=version;
    free(pkg->new_version);
    pkg->new_version=NULL;
    pkg->update_available=0;
    pkg->stat=PKG_STAT_INSTALLED;
    pkg->reason=alpm_pkg_get_reason(source)==ALPM_PKG_REASON_DEPEND?PKG_REASON_DEPENDENCY:PKG_REASON_EXPLICIT;
    pkg->foreign=alpm_is_foreign_name(pkg->name)?1u:0u;
    return 1;
}

/* pacman -Qm 列出不在官方同步仓库里的已安装包（AUR/手动安装）。
 * 这些包不能假设 pacman -S 能找到同名官方包，因此 UI 不给它们操作按钮。
 * 如果 Qm 本身失败，保守地把所有 alpm 包标成 foreign，避免误操作。 */
static void alpm_mark_foreign(void){
    alpm_foreign_clear();
    size_t count=pacman_package_count();
    for(size_t i=0;i<count;i++){
        package_t *pkg=pacman_package_at(i);
        if(pkg!=NULL&&pkg->from==alpm_self()){
            pkg->foreign=0;
        }
    }

    const char *pacman=alpm_find_tool("pacman");
    if(pacman==NULL){
        alpm_foreign_unknown=1;
        for(size_t i=0;i<count;i++){
            package_t *pkg=pacman_package_at(i);
            if(pkg!=NULL&&pkg->from==alpm_self()){
                pkg->foreign=1;
            }
        }
        return;
    }

    char *argv[]={(char *)pacman,"-Qm","--color","never",NULL};
    char *text=NULL;
    int status=alpm_run(argv,&text);
    if(text==NULL||status!=0){
        free(text);
        alpm_foreign_unknown=1;
        for(size_t i=0;i<count;i++){
            package_t *pkg=pacman_package_at(i);
            if(pkg!=NULL&&pkg->from==alpm_self()){
                pkg->foreign=1;
            }
        }
        return;
    }

    char *cursor=text;
    while(cursor!=NULL&&*cursor!='\0'){
        char *line=cursor;
        char *newline=strchr(cursor,'\n');
        if(newline!=NULL){
            *newline='\0';
            cursor=newline+1;
        }else{
            cursor=NULL;
        }
        char *space=strchr(line,' ');
        if(space!=NULL){
            *space='\0';
        }
        if(!alpm_name_valid(line)){
            continue;
        }
        alpm_foreign_add(line);
        package_t *pkg=pacman_installed_find(alpm_self(),line);
        if(pkg!=NULL){
            pkg->foreign=1;
        }
    }
    free(text);
}

static void alpm_list_installed(void){
    if(alpm_listing_depth==0){
        if(!alpm_reopen()){
            return;
        }
    }else if(!alpm_open()){
        return;
    }
    alpm_listing_depth++;

    alpm_db_t *local=alpm_get_localdb(alpm_handle);
    if(local==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "alpm: local database unavailable: %s",
                     alpm_strerror(alpm_errno(alpm_handle)));
        alpm_listing_depth--;
        return;
    }

    for(alpm_list_t *i=alpm_db_get_pkgcache(local);i!=NULL;i=i->next){
        alpm_pkg_t *source=(alpm_pkg_t *)i->data;
        if(!alpm_append(source)){
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         "alpm: failed to add package %s",
                         alpm_pkg_get_name(source));
        }
    }
    alpm_mark_foreign();
    alpm_listing_depth--;
}

static int alpm_init(void){
    if(!pacman_alpm_available()){
        return 0;
    }
    if(!alpm_open()){
        return 0;
    }
    alpm_self()->foreign_manageable=alpm_aur_helper()!=NULL?1u:0u;
    return 1;
}

static void alpm_quit(void){
    alpm_foreign_clear();
    if(alpm_handle!=NULL){
        alpm_release(alpm_handle);
        alpm_handle=NULL;
    }
}

static pacman_t *alpm_self(void){
    return &alpm_backend;
}

typedef struct {
    layout_t l;
    layout_tab_t *scroll;
    SDL_Thread *thread;
    SDL_AtomicInt done,stop;
    int blocks,more;
    char *name,*version,*description;
    char *local,*sync,*files;
    int installed,foreign;
    float width,scale;
}alpm_description_t;

static char *description_query(alpm_description_t *page,char *option){
    const char *tool=alpm_find_tool("pacman");
    if(!tool||SDL_GetAtomicInt(&page->stop)){
        return NULL;
    }
    char *args[]={"/usr/bin/env","LC_ALL=C",(char *)tool,option,"--color","never","--",page->name,NULL};
    char *text=NULL;
    if(alpm_run_cancelable(args,&text,&page->stop)!=0){
        free(text);
        return NULL;
    }
    return text;
}

static int SDLCALL description_load(void *p){
    alpm_description_t *page=p;
    if(!page->foreign){
        page->sync=description_query(page,"-Si");
    }
    if(page->installed){
        page->local=description_query(page,"-Qi");
        page->files=description_query(page,"-Qlq");
    }
    SDL_SetAtomicInt(&page->done,1);
    return 0;
}

static void description_clear(void *p){
    alpm_description_t *page=p;
    if(page->thread){
        SDL_SetAtomicInt(&page->stop,1);
        SDL_WaitThread(page->thread,NULL);
    }
    free(page->name);
    free(page->version);
    free(page->description);
    free(page->local);
    free(page->sync);
    free(page->files);
}

/* pacman 将较长的依赖列表折到缩进行，保留每一项。 */
static char *description_field(const char *text,const char *key){
    size_t n=strlen(key);
    for(const char *line=text;line&&*line;){
        const char *next=strchr(line,'\n');
        if(strncmp(line,key,n)==0){
            const char *value=line+n;
            value+=strspn(value," ");
            if(*value==':'){
                value++;
                value+=strspn(value," ");
                while(next&&next[1]==' '){
                    next=strchr(next+1,'\n');
                }
                size_t len=next?(size_t)(next-value):strlen(value);
                char *copy=malloc(len+1);
                if(copy){
                    size_t out=0;
                    for(size_t i=0;i<len;i++){
                        if(value[i]=='\n'){
                            i+=strspn(value+i+1," ");
                            copy[out++]=' ';
                        }else{
                            copy[out++]=value[i];
                        }
                    }
                    copy[out]='\0';
                }
                return copy;
            }
        }
        line=next?next+1:NULL;
    }
    return NULL;
}

static float description_text(alpm_description_t *page,float x,float y,float width,
    const char *text,theme_text_t style){
    TTF_Font *font=theme_obtain_font(theme_get_font(style),theme_get_text_size(style));
    int w=0,h=0;
    if(!font||width<1||!TTF_GetStringSizeWrapped(font,text,0,SDL_max(1,(int)(width*page->scale)),&w,&h)){
        return 0;
    }
    float height=SDL_ceilf(h/page->scale)+4;
    layout_label_create(
        &page->scroll->to_draw,width,height,ALIGN_POS(ALIGN_START,ALIGN_START,x,y),
        ALIGN_SIZE_FIXED,ALIGN_POS_TOP_LEFT,font,text,theme_get_text_color(style)
    );
    return height;
}

static void description_more(int status,void *data){
    alpm_description_t *page=data;
    if(status==BUTTON_STATUS_TRIGGER){
        /* 鼠标遍历结束后再重建，避免提前释放触发点击的按钮。 */
        page->more=1;
    }
}

static void description_build(alpm_description_t *page){
    layout_tab_clear(page->scroll);
    float width=page->width-48;
    float y=12;
    if(page->thread){
        description_text(page,24,y,width,_("Loading package information…"),TEXT_CONTEXT);
        return;
    }
    const struct {
        const char *key,*title,*fallback;
    }fields[]={
        {"Version",_("Version"),page->version},
        {"Architecture",_("Architecture"),NULL},
        {"Repository",_("Repository"),page->foreign?_("Foreign"):NULL},
        {"Description",_("Description"),page->description},
        {"URL",_("Upstream URL"),NULL},
        {"Licenses",_("Licenses"),NULL},
        {"Groups",_("Groups"),NULL},
        {"Provides",_("Provides"),NULL},
        {"Download Size",_("Download Size"),NULL},
        {"Installed Size",_("Installed Size"),NULL},
        {"Packager",_("Packager"),NULL},
        {"Build Date",_("Build Date"),NULL},
        {"Install Date",_("Install Date"),NULL},
        {"Depends On",_("Dependencies"),NULL},
        {"Optional Deps",_("Optional Dependencies"),NULL},
        {"Required By",_("Required By"),NULL},
        {"Conflicts With",_("Conflicts With"),NULL},
        {"Replaces",_("Replaces"),NULL}
    };
    for(size_t i=0;i<SDL_arraysize(fields);i++){
        char *value=description_field(page->local,fields[i].key);
        if(!value){
            value=description_field(page->sync,fields[i].key);
        }
        const char *text=value?value:fields[i].fallback;
        if(text&&*text&&strcmp(text,"None")!=0){
            float column=width>=460?210:0;
            float title=description_text(page,24,y,column?column-12:width,fields[i].title,TEXT_SUBTITLE);
            if(!column){
                y+=title;
            }
            float body=description_text(page,24+column,y,width-column,text,TEXT_CONTEXT);
            y+=(column?SDL_max(title,body):body)+10;
        }
        free(value);
    }
    if(!page->local&&!page->sync){
        description_text(page,24,y,width,_("Additional package information unavailable"),TEXT_CONTEXT);
    }
    if(page->files&&*page->files){
        y+=description_text(page,24,y,width,_("Installed files"),TEXT_SUBTITLE)+6;
        /* 按小段生成纹理，避免文件列表超过渲染器的纹理高度。 */
        char *line=page->files;
        for(int block=0;*line&&block<page->blocks;block++){
            char *end=line;
            for(int i=0;i<16&&*end;i++){
                end+=strcspn(end,"\n");
                if(*end){
                    end++;
                }
            }
            char *last=end[-1]=='\n'?end-1:end;
            char saved=*last;
            *last='\0';
            y+=description_text(page,24,y,width,line,TEXT_CONTEXT);
            *last=saved;
            line=end;
        }
        if(*line){
            widget_button_create(
                &page->scroll->to_draw,180,ALIGN_POS(ALIGN_START,ALIGN_START,24,y+8),
                ALIGN_SIZE_FIXED,_("Show more files"),description_more,page
            );
        }
    }
}

static void description_update(void *p){
    alpm_description_t *page=p;
    layout_update(&page->l);
    int ready=page->thread&&SDL_GetAtomicInt(&page->done);
    if(ready){
        SDL_WaitThread(page->thread,NULL);
        page->thread=NULL;
    }
    if(page->more||ready||page->width!=page->l.width||page->scale!=sdlgui_get_scale()){
        page->width=page->l.width;
        page->scale=sdlgui_get_scale();
        float offset=page->scroll->now;
        if(page->more){
            page->blocks+=8;
            page->more=0;
        }
        description_build(page);
        page->scroll->now=offset;
    }
}

static int description_event(void *p,layout_event_t ev,...){
    switch(ev){
    case LAYOUT_EV_UPDATE: description_update(p);return 0;
    case LAYOUT_EV_CLEAR: description_clear(p);return 0;
    default: return LAYOUT_EVENT_UNHANDLED;
    }
}

static layout_t *alpm_create_description(package_t *pkg){
    if(!pkg||!alpm_name_valid(pkg->name)){
        return NULL;
    }
    alpm_description_t *page=layout_create(
        sizeof(*page),NULL,1,1,description_event,
        ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL
    );
    if(!page){
        return NULL;
    }
    /* 搜索和安装均可能替换注册表中的软件包，页面只使用自己的快照。 */
    page->name=alpm_strdup(pkg->name);
    page->version=alpm_strdup(pkg->version);
    page->description=alpm_strdup(pkg->description);
    page->installed=pkg->stat==PKG_STAT_INSTALLED;
    page->foreign=pkg->foreign;
    page->scroll=layout_tab_create(page,1,1,ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL,0.0,NULL);
    if(!page->name||!page->scroll){
        layout_delete(&page->l);
        return NULL;
    }
    page->blocks=8;
    page->scroll->back_offset=24;
    page->thread=SDL_CreateThread(description_load,"package-info",page);
    return &page->l;
}

static pacman_t alpm_backend={
    .create_description=alpm_create_description,
    .name="alpm",
    .official=1,
    .init=alpm_init,
    .check_updates=alpm_check_updates,
    .list_installed=alpm_list_installed,
    .search=alpm_search,
    .query_installed=alpm_query_installed,
    .install_package=alpm_install_package,
    .update_package=alpm_update_package,
    .uninstall_package=alpm_uninstall_package,
    .quit=alpm_quit
};

pacman_t *pacman_alpm(void){
    return &alpm_backend;
}
