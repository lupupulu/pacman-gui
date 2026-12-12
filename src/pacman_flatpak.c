/*
 * Copyright (C) 2026 Zhang Cw and pacman-gui contributors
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

#ifdef __linux__
#define _POSIX_C_SOURCE 200809L
#include "pacman_linux.h"
#include "sdlgui_i18n.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static pacman_t flatpak;
static const char *scopes[]={"--user","--system"};

/* 仓库索引可能大于管道容量，边读边检查取消，避免关闭窗口时等网络。 */
static char *flatpak_output(const char *const *args){
    SDL_Process *process=SDL_CreateProcess(args,true);
    if(process==NULL){
        return NULL;
    }
    SDL_IOStream *stream=SDL_GetProcessOutput(process);
    char *data=NULL;
    size_t size=0,capacity=0;
    int status=-1;
    Uint64 start=SDL_GetTicks();
    while(stream&&!pacman_search_is_cancelled()&&SDL_GetTicks()-start<30000){
        if(capacity-size<8192){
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

/* 空版本列也占一个字段，不能用会跳过连续制表符的 strtok。 */
static char *take_field(char **line,char separator){
    char *value=*line;
    char *end=value?strchr(value,separator):NULL;
    if(end){
        *end='\0';
        *line=end+1;
    }else{
        *line=NULL;
    }
    return value;
}

static int valid_part(const char *part){
    return part&&*part&&*part!='-'&&strpbrk(part,"/ \t\r\n")==NULL;
}

typedef enum { LIST_INSTALLED,LIST_AVAILABLE,LIST_UPDATES }flatpak_mode_t;

static void read_rows(char *data,const char *scope,flatpak_mode_t mode,const char *keyword){
    char *save=NULL;
    for(char *line=strtok_r(data,"\r\n",&save);line;line=strtok_r(NULL,"\r\n",&save)){
        if(pacman_search_is_cancelled()){
            break;
        }
        char *ref=take_field(&line,'\t');
        char *origin=take_field(&line,'\t');
        char *version=take_field(&line,'\t');
        if(strncmp(ref,"app/",4)==0){
            ref+=4;
        }
        char *id=take_field(&ref,'/');
        char *arch=take_field(&ref,'/');
        char *branch=ref;
        if(!valid_part(id)||!valid_part(origin)||!valid_part(arch)||!valid_part(branch)){
            continue;
        }
        if(keyword&&!SDL_strcasestr(id,keyword)&&(!line||!SDL_strcasestr(line,keyword))){
            continue;
        }

        /* 相同 ID 可以跨范围、仓库、架构、分支共存。操作时从这一份
         * 标识还原完整 ref，不让 flatpak 自动选择同名目标。 */
        const char *dot=strrchr(id,'.');
        const char *name=dot&&dot[1]?dot+1:id;
        char variant[1024];
        int n=snprintf(variant,sizeof(variant),"%s/%s/%s/%s",scope+2,origin,arch,branch);
        if(n<0||(size_t)n>=sizeof(variant)){
            continue;
        }
        if(mode==LIST_UPDATES){
            package_t *pkg=pacman_installed_find_variant(&flatpak,name,id,variant);
            if(pkg!=NULL){
                pkg->update_available=1;
                if(version&&*version){
                    free(pkg->new_version);
                    pkg->new_version=strdup(version);
                }
            }
            continue;
        }
        package_t pkg={
            .from=&flatpak,.name=strdup(name),.meta_data=strdup(id),.owns_meta_data=1,
            .variant=strdup(variant),
            .version=strdup(version&&*version?version:"-"),
            .description=line?strdup(line):NULL,.size=(unsigned long)-1,
            .stat=mode==LIST_INSTALLED?PKG_STAT_INSTALLED:PKG_STAT_NULL
        };
        if(!pkg.meta_data||!pkg.variant){
            free(pkg.meta_data);
            free(pkg.variant);
            free(pkg.name);
            free(pkg.version);
            free(pkg.description);
        }else if(mode==LIST_INSTALLED){
            pkg_add(&pkg);
        }else{
            pkg_available_add(&pkg);
        }
    }
}

static void flatpak_list(void){
    for(size_t i=0;i<2;i++){
        const char *args[]={"flatpak","list",scopes[i],"--app","--columns=ref,origin,version",NULL};
        char *data=flatpak_output(args);
        if(data){
            read_rows(data,scopes[i],LIST_INSTALLED,NULL);
            free(data);
        }
    }
}

static int flatpak_remotes(const char *keyword){
    int ok=1;
    for(size_t i=0;i<2&&!pacman_search_is_cancelled();i++){
        const char *args[]={"flatpak","remotes",scopes[i],"--columns=name,options",NULL};
        char *remotes=flatpak_output(args);
        if(!remotes){
            ok=0;
            continue;
        }
        char *save=NULL;
        for(char *row=strtok_r(remotes,"\r\n",&save);row;row=strtok_r(NULL,"\r\n",&save)){
            char *remote=take_field(&row,'\t');
            if(!valid_part(remote)||(row&&(strstr(row,"no-enumerate")||strstr(row,"disabled")))){
                continue;
            }
            if(pacman_search_is_cancelled()){
                break;
            }
            const char *columns="--columns=ref,origin,version,name";
            const char *search[]={"flatpak","remote-ls",scopes[i],"--app",columns,"--cached","--",remote,NULL};
            const char *updates[]={"flatpak","remote-ls",scopes[i],"--app",columns,"--cached","--updates","--",remote,NULL};
            char *data=flatpak_output(keyword?search:updates);
            /* 启动时仅检查现有缓存，主动搜索才允许补取缺失的索引。 */
            if(!data&&keyword&&!pacman_search_is_cancelled()){
                const char *fetch[]={"flatpak","remote-ls",scopes[i],"--app",columns,"--",remote,NULL};
                data=flatpak_output(fetch);
            }
            if(data){
                read_rows(data,scopes[i],keyword?LIST_AVAILABLE:LIST_UPDATES,keyword);
                free(data);
            }else{
                ok=0;
            }
        }
        free(remotes);
    }
    return ok;
}

static void flatpak_search(const char *keyword){
    flatpak_remotes(keyword);
}

static int flatpak_updates(void){
    return flatpak_remotes(NULL);
}

static int flatpak_query(package_t *pkg){
    package_t *installed=pacman_installed_find_variant(&flatpak,pkg->name,pkg->meta_data,pkg->variant);
    if(!installed||!installed->version){
        return 0;
    }
    char *copy=strdup(installed->version);
    if(!copy){
        return 0;
    }
    free(pkg->version);
    pkg->version=copy;
    pkg->stat=PKG_STAT_INSTALLED;
    pkg->foreign=0;
    pkg->update_available=0;
    free(pkg->new_version);
    pkg->new_version=NULL;
    return 1;
}

static int flatpak_action(package_t *pkg,const char *action){
    if(!pkg||!valid_part(pkg->meta_data)||!pkg->variant||strlen(pkg->variant)>=1024){
        return 0;
    }
    char variant[1024];
    strcpy(variant,pkg->variant);
    char *part=variant;
    char *scope=take_field(&part,'/');
    char *remote=take_field(&part,'/');
    char *arch=take_field(&part,'/');
    if((strcmp(scope,"user")&&strcmp(scope,"system"))||!valid_part(remote)||
       !valid_part(arch)||!valid_part(part)){
        return 0;
    }
    char ref[1536];
    int n=snprintf(ref,sizeof(ref),"app/%s/%s/%s",pkg->meta_data,arch,part);
    if(n<0||(size_t)n>=sizeof(ref)){
        return 0;
    }
    const char *args[]={"flatpak",action,strcmp(scope,"user")==0?"--user":"--system",
        "--app","--noninteractive","--",ref,NULL,NULL};
    if(strcmp(action,"install")==0){
        args[6]=remote;
        args[7]=ref;
    }
    SDL_Process *process=SDL_CreateProcess(args,false);
    if(!process){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to start Flatpak: %s"),SDL_GetError());
        return 0;
    }
    int status=-1;
    SDL_WaitProcess(process,true,&status);
    SDL_DestroyProcess(process);
    return status==0;
}

static int flatpak_install(package_t *pkg){
    return flatpak_action(pkg,"install");
}

static int flatpak_update(package_t *pkg){
    return flatpak_action(pkg,"update");
}

static int flatpak_remove(package_t *pkg){
    return flatpak_action(pkg,"uninstall");
}

static pacman_t flatpak={
    .name="flatpak",.official=1,.update_only=1,.list_installed=flatpak_list,
    .query_installed=flatpak_query,.search=flatpak_search,.check_updates=flatpak_updates,.install_package=flatpak_install,
    .update_package=flatpak_update,.uninstall_package=flatpak_remove
};

pacman_t *pacman_flatpak(void){
    return &flatpak;
}
#endif
