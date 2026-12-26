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

#define _POSIX_C_SOURCE 200809L
#include <SDL3/SDL.h>
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <limits.h>
#include <ctype.h>
#include "pacman_homebrew.h"
#include "init.h"
#include "pacman_config.h"

static pacman_t homebrew_backend;
static pacman_t *homebrew_self(void);

static char *homebrew_strdup(const char *text){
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

static int homebrew_append(const char *name,const char *version,const char *meta,pkg_reason_t reason){
    package_t pkg={
        .from=homebrew_self(),.reason=reason,.meta_data=(char *)meta,
        .name=(char *)name,.version=(char *)version,
        .stat=PKG_STAT_INSTALLED
    };
    return version&&pkg_add_borrowed(&pkg);
}

static SDL_Environment *homebrew_environment(void){
    SDL_Environment *env=SDL_CreateEnvironment(true);
    if(!env){
        return NULL;
    }
    ini_t doc=pacman_config_load("homebrew");
    ini_section_t *section=ini_lookup_section(&doc,"environment");
    /* 尚未保存配置时沿用禁止自动更新的默认值。保存后允许清空或删除该项。 */
    if(!section){
        SDL_SetEnvironmentVariable(env,"HOMEBREW_NO_AUTO_UPDATE","1",false);
    }
    for(size_t i=0;section&&i<section->pair_size;i++){
        ini_pair_t *pair=&section->pairs[i];
        if(*pair->value&&pacman_config_env_name(pair->key)&&
            !SDL_SetEnvironmentVariable(env,pair->key,pair->value,true)){
            SDL_DestroyEnvironment(env);
            env=NULL;
            break;
        }
    }
    ini_unload(&doc);
    return env;
}

static const char *homebrew_binary(SDL_Environment *env,char *path){
    const char *prefix=SDL_GetEnvironmentVariable(env,"HOMEBREW_PREFIX");
    if(prefix&&prefix[0]=='/'){
        if(snprintf(path,PATH_MAX,"%s/bin/brew",prefix)<PATH_MAX&&access(path,X_OK)==0){
            return path;
        }
    }

    static const char *candidates[]={
        "/opt/homebrew/bin/brew",
        "/usr/local/bin/brew",
        "/home/linuxbrew/.linuxbrew/bin/brew"
    };
    for(size_t i=0;i<sizeof(candidates)/sizeof(candidates[0]);i++){
        if(access(candidates[i],X_OK)==0){
            return candidates[i];
        }
    }

    const char *search=SDL_GetEnvironmentVariable(env,"PATH");
    if(search!=NULL){
        while(*search!='\0'){
            const char *end=strchr(search,':');
            size_t length=end!=NULL?(size_t)(end-search):strlen(search);
            if(length>0&&length+6<PATH_MAX){
                snprintf(path,PATH_MAX,"%.*s/brew",(int)length,search);
                if(access(path,X_OK)==0){
                    return path;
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

int pacman_homebrew_available(void){
    SDL_Environment *env=homebrew_environment();
    char path[PATH_MAX];
    int available=env&&homebrew_binary(env,path);
    SDL_DestroyEnvironment(env);
    return available;
}

/* 搜索和安装可能并发。每次启动都用独立环境和参数数组，避免污染其他后端。 */
static FILE *homebrew_open(pid_t *pid,const char *verb,const char *flag,const char *name){
    SDL_Environment *env=homebrew_environment();
    if(!env){
        return NULL;
    }
    char path[PATH_MAX];
    const char *binary=homebrew_binary(env,path);
    char **vars=SDL_GetEnvironmentVariables(env);
    char *args[]={(char *)binary,(char *)verb,(char *)flag,(char *)name,NULL};
    int fds[2];
    FILE *stream=NULL;
    if(binary&&vars&&pipe(fds)==0){
        posix_spawn_file_actions_t actions;
        if(posix_spawn_file_actions_init(&actions)==0){
            if(fcntl(fds[0],F_SETFD,FD_CLOEXEC)==0&&fcntl(fds[1],F_SETFD,FD_CLOEXEC)==0&&
                posix_spawn_file_actions_adddup2(&actions,fds[1],STDOUT_FILENO)==0){
                stream=fdopen(fds[0],"r");
                if(stream&&posix_spawn(pid,binary,&actions,NULL,args,vars)!=0){
                    fclose(stream);
                    stream=NULL;
                    fds[0]=-1;
                }
            }
            posix_spawn_file_actions_destroy(&actions);
        }
        close(fds[1]);
        if(!stream&&fds[0]>=0){
            close(fds[0]);
        }
    }
    SDL_free(vars);
    SDL_DestroyEnvironment(env);
    return stream;
}

static int homebrew_close(FILE *stream,pid_t pid){
    int status=0;
    fclose(stream);
    while(waitpid(pid,&status,0)<0){
        if(errno!=EINTR){
            return -1;
        }
    }
    return WIFEXITED(status)?WEXITSTATUS(status):-1;
}

/* formula 和 cask 的安装收据分别在版本目录和 .metadata 目录下。 */
static pkg_reason_t homebrew_reason(const char *root,const char *name,const char *dir){
    char receipt[PATH_MAX];
    if(root==NULL||root[0]=='\0'||snprintf(receipt,sizeof(receipt),"%s/%s/%s/INSTALL_RECEIPT.json",
        root,name,dir)>=(int)sizeof(receipt)||access(receipt,R_OK)!=0){
        return PKG_REASON_UNKNOWN;
    }
    json_t doc=json_load(receipt);
    confc_type_t *requested=confc_find(doc.root,"installed_on_request");
    pkg_reason_t reason=PKG_REASON_UNKNOWN;
    if(requested!=NULL&&*requested==CONFC_BOOLEAN){
        reason=confc_take_boolean(requested)?PKG_REASON_EXPLICIT:PKG_REASON_DEPENDENCY;
    }else{
        confc_type_t *dep=confc_find(doc.root,"installed_as_dependency");
        if(confc_take_boolean(dep)==1){
            reason=PKG_REASON_DEPENDENCY;
        }
    }
    confc_unload(&doc);
    return reason;
}

/* 读取 `brew list --versions --formula/--cask` 的文本输出。
 * 每行格式：name version [version ...]，取最后一个版本。 */
static int homebrew_list(const char *flag,const char *meta){
    pid_t pid;
    int cask=strcmp(meta,"cask")==0;
    FILE *directory=homebrew_open(&pid,cask?"--caskroom":"--cellar",NULL,NULL);
    char buffer[PATH_MAX];
    const char *root=NULL;
    if(directory){
        int read_ok=fgets(buffer,sizeof(buffer),directory)!=NULL;
        if(homebrew_close(directory,pid)==0&&read_ok){
            buffer[strcspn(buffer,"\r\n")]='\0';
            root=buffer;
        }
    }
    FILE *pipe=homebrew_open(&pid,"list","--versions",flag);
    if(!pipe){
        return 0;
    }

    char line[1024];
    int ok=1;
    while(fgets(line,sizeof(line),pipe)!=NULL){
        size_t length=strlen(line);
        while(length>0&&(line[length-1]=='\n'||line[length-1]=='\r')){
            line[--length]='\0';
        }
        if(line[0]=='\0'){
            continue;
        }

        char *name=line;
        while(*name==' '||*name=='\t'){
            name++;
        }
        char *cursor=name;
        while(*cursor!='\0'&&*cursor!=' '&&*cursor!='\t'){
            cursor++;
        }
        if(*cursor!='\0'){
            *cursor++='\0';
        }
        while(*cursor==' '||*cursor=='\t'){
            cursor++;
        }

        char *end=cursor+strlen(cursor);
        while(end>cursor&&(end[-1]==' '||end[-1]=='\t')){
            *--end='\0';
        }

        const char *version=cursor;
        char *last=cursor;
        for(char *p=cursor;*p!='\0';){
            while(*p==' '||*p=='\t'){
                p++;
            }
            if(*p=='\0'){
                break;
            }
            last=p;
            while(*p!='\0'&&*p!=' '&&*p!='\t'){
                p++;
            }
        }
        version=last;

        const char *token=strrchr(name,'/');
        pkg_reason_t reason=homebrew_reason(root,token!=NULL?token+1:name,cask?".metadata":version);
        if(name[0]!='\0'&&!homebrew_append(name,version,meta,reason)){
            ok=0;
            break;
        }
    }

    int status=homebrew_close(pipe,pid);
    if(status!=0){
        ok=0;
    }
    return ok;
}

static int homebrew_init(void){
    return pacman_homebrew_available()?1:0;
}

static void homebrew_list_installed(void){
    if(!pacman_homebrew_available()){
        return;
    }
    homebrew_list("--formula","formula");
    homebrew_list("--cask","cask");
}

/* 保留 Homebrew 软件包名称允许的搜索字符。 */
static void homebrew_keyword_filter(const char *keyword,char *out,size_t size){
    if(out==NULL||size==0){
        return;
    }
    out[0]='\0';
    if(keyword==NULL){
        return;
    }

    size_t used=0;
    for(size_t i=0;keyword[i]!='\0'&&used+1<size;i++){
        unsigned char c=(unsigned char)keyword[i];
        int ok=(c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||
               c=='@'||c=='.'||c=='_'||c=='+'||c=='-'||c=='/';
        if(ok){
            out[used++]=(char)c;
        }
    }
    out[used]='\0';
}

/* 读取 `brew search <flag> <keyword>`：每行一个包名，跳过 "==> Formulae"
 * 这类表头和空行。结果通过 pkg_available_add() 进入 packages 栏目。 */
static int homebrew_search_flag(const char *flag,const char *meta,const char *keyword){
    pid_t pid;
    FILE *pipe=homebrew_open(&pid,"search",flag,keyword);
    if(!pipe){
        return 0;
    }

    char line[1024];
    while(fgets(line,sizeof(line),pipe)!=NULL){
        size_t length=strlen(line);
        while(length>0&&(line[length-1]=='\n'||line[length-1]=='\r')){
            line[--length]='\0';
        }

        char *name=line;
        while(*name==' '||*name=='\t'){
            name++;
        }
        if(name[0]=='\0'||name[0]=='='||name[0]=='>'){
            continue;
        }

        /* brew search 的名字是单 token；出现空白说明是提示信息，跳过 */
        char *cursor=name;
        while(*cursor!='\0'&&*cursor!=' '&&*cursor!='\t'){
            cursor++;
        }
        if(*cursor!='\0'){
            continue;
        }

        package_t pkg={
            .from=homebrew_self(),.meta_data=(char *)meta,.name=name,
            .version="unknown",.stat=PKG_STAT_NULL
        };
        pkg_available_add_borrowed(&pkg);
    }

    int status=homebrew_close(pipe,pid);
    return status==0?1:0;
}

static void homebrew_search(const char *keyword){
    if(!pacman_homebrew_available()||pacman_search_is_cancelled()){
        return;
    }

    char filtered[128];
    homebrew_keyword_filter(keyword,filtered,sizeof(filtered));
    if(filtered[0]=='\0'||filtered[0]=='-'){
        return;
    }

    homebrew_search_flag("--formula","formula",filtered);
    if(pacman_search_is_cancelled()){
        return;
    }
    pacman_search_commit();
    homebrew_search_flag("--cask","cask",filtered);
    if(pacman_search_is_cancelled()){
        return;
    }
    pacman_search_commit();
}

/* 避免把包名解释成 brew 的命令行选项。 */
static int homebrew_name_valid(const char *name){
    if(name==NULL||name[0]=='\0'||name[0]=='-'){
        return 0;
    }
    for(size_t i=0;name[i]!='\0';i++){
        unsigned char c=(unsigned char)name[i];
        int ok=(c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||
               c=='@'||c=='.'||c=='_'||c=='+'||c=='-'||c=='/';
        if(!ok){
            return 0;
        }
    }
    return 1;
}

/* 运行一条 brew 命令并保留最后几行输出：失败时把尾部日志打出来。 */
static int homebrew_run(const char *verb,const char *flag,const char *name){
    pacman_action_output(NULL,0);
    pid_t pid;
    FILE *pipe=homebrew_open(&pid,verb,flag,name);
    if(!pipe){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"homebrew: failed to run %s",verb);
        return 0;
    }

    enum {TAIL_LINES=10,TAIL_SIZE=512};
    char tail[TAIL_LINES][TAIL_SIZE];
    size_t tail_count=0;
    size_t tail_next=0;

    char line[TAIL_SIZE];
    /* 下载进度通常用回车覆盖当前行，不能一直等到换行才刷新。 */
    for(;;){
        size_t length=0;
        int c=EOF;
        while(length+1<sizeof(line)&&(c=fgetc(pipe))!=EOF){
            line[length++]=(char)c;
            if(c=='\r'||c=='\n'){
                break;
            }
        }
        if(!length){
            break;
        }
        pacman_action_output(line,length);
        if(c=='\r'||c=='\n'){
            length--;
        }
        line[length]='\0';
        if(length==0){
            continue;
        }
        snprintf(tail[tail_next],TAIL_SIZE,"%s",line);
        tail_next=(tail_next+1)%TAIL_LINES;
        if(tail_count<TAIL_LINES){
            tail_count++;
        }
    }

    int status=homebrew_close(pipe,pid);
    if(status!=0){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "homebrew: command failed (%d): %s",status,verb);
        for(size_t i=0;i<tail_count;i++){
            size_t index=(tail_next+TAIL_LINES-tail_count+i)%TAIL_LINES;
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"  %s",tail[index]);
        }
        return 0;
    }
    return 1;
}

/* 清空本后端的更新标记，再由 brew outdated 重新填。 */
static int homebrew_check_updates(void){
    if(!pacman_homebrew_available()){
        return 0;
    }

    for(size_t i=0;i<pacman_package_count();i++){
        package_t *pkg=pacman_package_at(i);
        if(pkg!=NULL&&pkg->from==homebrew_self()){
            free(pkg->new_version);
            pkg->new_version=NULL;
            pkg->update_available=0;
        }
    }

    pid_t pid;
    FILE *pipe=homebrew_open(&pid,"outdated","--verbose",NULL);
    if(!pipe){
        return 0;
    }

    char line[1024];
    int found=0;
    while(fgets(line,sizeof(line),pipe)!=NULL){
        size_t length=strlen(line);
        while(length>0&&(line[length-1]=='\n'||line[length-1]=='\r')){
            line[--length]='\0';
        }
        char *name=line;
        while(*name==' '||*name=='\t'){
            name++;
        }
        if(*name=='\0'||*name=='='||*name=='>'){
            continue;
        }

        char *space=strchr(name,' ');
        if(space==NULL){
            continue;   /* 没有版本信息，跳过 */
        }
        *space='\0';

        char *arrow=strstr(space+1," < ");
        if(arrow==NULL){
            arrow=strstr(space+1," != ");
        }
        if(arrow==NULL){
            continue;
        }
        char *new_version=arrow+3;
        while(*new_version==' '||*new_version=='\t'){
            new_version++;
        }
        char *end=new_version;
        while(*end!='\0'&&*end!=' '&&*end!='\t'){
            end++;
        }
        *end='\0';
        if(!homebrew_name_valid(name)||new_version[0]=='\0'){
            continue;
        }

        package_t *pkg=pacman_installed_find(homebrew_self(),name);
        if(pkg==NULL){
            continue;
        }
        char *copy=homebrew_strdup(new_version);
        if(copy==NULL){
            continue;
        }
        free(pkg->new_version);
        pkg->new_version=copy;
        pkg->update_available=1;
        found++;
    }

    int status=homebrew_close(pipe,pid);
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "homebrew: %d update(s) available",found);
    return status==0?1:0;
}

static int homebrew_query_installed(package_t *pkg){
    if(pkg==NULL||pkg->name==NULL){
        return 0;
    }
    package_t *installed=pacman_installed_find_kind(homebrew_self(),pkg->name,pkg->meta_data);
    if(installed==NULL){
        return 0;
    }

    char *version=homebrew_strdup(installed->version);
    if(version==NULL){
        return 0;
    }
    pacman_package_set_version(pkg,version);
    free(pkg->new_version);
    pkg->new_version=NULL;
    pkg->update_available=0;
    pkg->reason=installed->reason;
    pkg->stat=PKG_STAT_INSTALLED;
    pkg->foreign=0;
    return 1;
}

static int homebrew_action(package_t *pkg,const char *verb){
    if(!pkg||!homebrew_name_valid(pkg->name)){
        return 0;
    }
    const char *flag=pkg->meta_data&&!strcmp(pkg->meta_data,"cask")?"--cask":"--formula";
    return homebrew_run(verb,flag,pkg->name);
}

static int homebrew_install_package(package_t *pkg){
    return homebrew_action(pkg,"install");
}

static int homebrew_update_package(package_t *pkg){
    return homebrew_action(pkg,"upgrade");
}

static int homebrew_uninstall_package(package_t *pkg){
    return homebrew_action(pkg,"uninstall");
}

static int homebrew_update(void){
    return homebrew_run("update",NULL,NULL);
}

static int homebrew_update_all(void){
    return homebrew_update()&&homebrew_run("upgrade",NULL,NULL);
}

static int homebrew_refresh(void){
    if(!pacman_homebrew_available()){
        return 0;
    }
    pkg_del_from(homebrew_self());
    homebrew_list_installed();
    return 1;
}

static pacman_t *homebrew_self(void){
    return &homebrew_backend;
}

static pacman_t homebrew_backend={
    .name="homebrew",
    .official=1,
    .init=homebrew_init,
    .init_settings=init_ui_homebrew_settings,
    .settings_title="Homebrew settings",
    .refresh=homebrew_refresh,
    .update=homebrew_update,
    .update_all=homebrew_update_all,
    .check_updates=homebrew_check_updates,
    .list_installed=homebrew_list_installed,
    .search=homebrew_search,
    .query_installed=homebrew_query_installed,
    .install_package=homebrew_install_package,
    .update_package=homebrew_update_package,
    .uninstall_package=homebrew_uninstall_package
};

pacman_t *pacman_homebrew(void){
    return &homebrew_backend;
}
