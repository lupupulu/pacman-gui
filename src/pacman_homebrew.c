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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <limits.h>
#include <ctype.h>
#include "pacman_homebrew.h"
#include "CDS/confc.h"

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

/* 读取一个 brew 条目并交给全局注册表，字段所有权同时转交 pkg_add()。 */
static int homebrew_append(const char *name,const char *version,const char *meta,pkg_reason_t reason){
    package_t pkg;
    memset(&pkg,0,sizeof(pkg));

    pkg.reason=reason;
    pkg.from=homebrew_self();
    pkg.meta_data=(char *)meta;
    pkg.name=homebrew_strdup(name);
    pkg.version=homebrew_strdup(version);
    pkg.stat=PKG_STAT_INSTALLED;
    pkg.size=(unsigned long)-1;

    if(pkg.name==NULL||pkg.version==NULL){
        free(pkg.name);
        free(pkg.version);
        return 0;
    }

    pkg_add(&pkg);
    return 1;
}

static const char *homebrew_binary(void){
    const char *prefix=getenv("HOMEBREW_PREFIX");
    static char path[PATH_MAX];

    if(prefix!=NULL&&prefix[0]!='\0'){
        snprintf(path,sizeof(path),"%s/bin/brew",prefix);
        if(access(path,X_OK)==0){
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

    const char *search=getenv("PATH");
    if(search!=NULL){
        while(*search!='\0'){
            const char *end=strchr(search,':');
            size_t length=end!=NULL?(size_t)(end-search):strlen(search);
            if(length>0&&length+6<sizeof(path)){
                snprintf(path,sizeof(path),"%.*s/brew",(int)length,search);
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
    return homebrew_binary()!=NULL;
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
    const char *binary=homebrew_binary();
    if(binary==NULL){
        return 0;
    }

    char command[PATH_MAX+64];
    int cask=strcmp(meta,"cask")==0;
    const char *args[]={binary,cask?"--caskroom":"--cellar",NULL};
    char *root=NULL;
    SDL_Process *process=SDL_CreateProcess(args,true);
    if(process!=NULL){
        int status=0;
        root=SDL_ReadProcess(process,NULL,&status);
        SDL_DestroyProcess(process);
        if(root!=NULL){
            root[status==0?strcspn(root,"\r\n"):0]='\0';
        }
    }
    snprintf(command,sizeof(command),"\"%s\" list --versions %s",binary,flag);

    FILE *pipe=popen(command,"r");
    if(pipe==NULL){
        SDL_free(root);
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "homebrew: failed to run %s",command);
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

    int status=pclose(pipe);
    if(status!=0){
        ok=0;
    }
    SDL_free(root);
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

/* 只保留能被 shell 安全引用的搜索字符：brew search 的关键词只会是包名，
 * 过滤掉空格、引号、分号等，避免用户输入被拼进命令。 */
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
    const char *binary=homebrew_binary();
    if(binary==NULL){
        return 0;
    }

    char command[PATH_MAX+128];
    snprintf(command,sizeof(command),
        "HOMEBREW_NO_AUTO_UPDATE=1 \"%s\" search %s \"%s\"",binary,flag,keyword);

    FILE *pipe=popen(command,"r");
    if(pipe==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "homebrew: failed to run %s",command);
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

        package_t pkg;
        memset(&pkg,0,sizeof(pkg));
        pkg.from=homebrew_self();
        pkg.meta_data=(char *)meta;
        pkg.name=homebrew_strdup(name);
        pkg.version=homebrew_strdup("unknown");
        pkg.stat=PKG_STAT_NULL;
        pkg.size=(unsigned long)-1;
        if(pkg.name==NULL||pkg.version==NULL){
            free(pkg.name);
            free(pkg.version);
            continue;
        }
        pkg_available_add(&pkg);
    }

    int status=pclose(pipe);
    return status==0?1:0;
}

static void homebrew_search(const char *keyword){
    if(!pacman_homebrew_available()||pacman_search_is_cancelled()){
        return;
    }

    char filtered[128];
    homebrew_keyword_filter(keyword,filtered,sizeof(filtered));
    if(filtered[0]=='\0'){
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

/* 包名只允许 brew 能识别的字符；所有拼进 shell 的名字都先过一遍。 */
static int homebrew_name_valid(const char *name){
    if(name==NULL||name[0]=='\0'){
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
static int homebrew_run(const char *command){
    pacman_action_output(NULL,0);
    FILE *pipe=popen(command,"r");
    if(pipe==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "homebrew: failed to run %s",command);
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

    int status=pclose(pipe);
    if(status!=0){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "homebrew: command failed (%d): %s",status,command);
        for(size_t i=0;i<tail_count;i++){
            size_t index=(tail_next+TAIL_LINES-tail_count+i)%TAIL_LINES;
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"  %s",tail[index]);
        }
        return 0;
    }
    return 1;
}

/* 组装 `brew <verb> --formula/--cask <name>`；cask 由 meta_data 决定。 */
static int homebrew_build_action(const char *verb,const char *name,const char *meta,
    char *command,size_t size){
    const char *binary=homebrew_binary();
    if(binary==NULL||!homebrew_name_valid(name)){
        return 0;
    }
    const char *flag=(meta!=NULL&&strcmp(meta,"cask")==0)?"--cask":"--formula";
    snprintf(command,size,"HOMEBREW_NO_AUTO_UPDATE=1 \"%s\" %s %s \"%s\"",
        binary,verb,flag,name);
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

    const char *binary=homebrew_binary();
    char command[PATH_MAX+64];
    snprintf(command,sizeof(command),
        "HOMEBREW_NO_AUTO_UPDATE=1 \"%s\" outdated --verbose",binary);

    FILE *pipe=popen(command,"r");
    if(pipe==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "homebrew: failed to run %s",command);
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

    int status=pclose(pipe);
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
    free(pkg->version);
    pkg->version=version;
    free(pkg->new_version);
    pkg->new_version=NULL;
    pkg->update_available=0;
    pkg->reason=installed->reason;
    pkg->stat=PKG_STAT_INSTALLED;
    pkg->foreign=0;
    return 1;
}

static int homebrew_install_package(package_t *pkg){
    if(pkg==NULL){
        return 0;
    }
    char command[PATH_MAX+256];
    if(!homebrew_build_action("install",pkg->name,pkg->meta_data,command,sizeof(command))){
        return 0;
    }
    return homebrew_run(command);
}

static int homebrew_update_package(package_t *pkg){
    if(pkg==NULL){
        return 0;
    }
    char command[PATH_MAX+256];
    if(!homebrew_build_action("upgrade",pkg->name,pkg->meta_data,command,sizeof(command))){
        return 0;
    }
    return homebrew_run(command);
}

static int homebrew_uninstall_package(package_t *pkg){
    if(pkg==NULL){
        return 0;
    }
    char command[PATH_MAX+256];
    if(!homebrew_build_action("uninstall",pkg->name,pkg->meta_data,command,sizeof(command))){
        return 0;
    }
    return homebrew_run(command);
}

static int homebrew_update(void){
    if(!pacman_homebrew_available()){
        return 0;
    }
    const char *binary=homebrew_binary();
    char command[PATH_MAX+64];
    snprintf(command,sizeof(command),"HOMEBREW_NO_AUTO_UPDATE=1 \"%s\" update",binary);
    return homebrew_run(command);
}

static int homebrew_update_all(void){
    if(!homebrew_update()){
        return 0;
    }
    const char *binary=homebrew_binary();
    char command[PATH_MAX+64];
    snprintf(command,sizeof(command),"HOMEBREW_NO_AUTO_UPDATE=1 \"%s\" upgrade",binary);
    return homebrew_run(command);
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
