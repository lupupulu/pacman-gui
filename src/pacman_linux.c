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

#if defined(__linux__)&&!defined(__ANDROID__)
#define _POSIX_C_SOURCE 200809L
#include "pacman_linux.h"
#include <dirent.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static pacman_t wine;
static pacman_t waydroid;
static char *wine_dir;
static char *android_list;
static char *desktop_dir;

static char *join_path(const char *dir,const char *file){
    if(dir==NULL||!*dir){
        return NULL;
    }
    size_t size=strlen(dir)+strlen(file)+2;
    char *path=malloc(size);
    if(path!=NULL){
        snprintf(path,size,"%s/%s",dir,file);
    }
    return path;
}

static void add_readonly(pacman_t *backend,const char *name,const char *version){
    if(name==NULL||!*name||pacman_installed_find(backend,name)!=NULL){
        return;
    }
    package_t pkg={
        .from=backend,.name=(char *)name,.version=(char *)(version&&*version?version:"-"),
        .stat=PKG_STAT_INSTALLED,.size=(unsigned long)-1
    };
    pkg_add_borrowed(&pkg);
}

/* 直接读取 Wine 持久化的卸载项，启动 wine reg 会初始化或更新前缀。 */
static char *wine_value(char *value){
    char *out=value;
    for(char *p=value;*p&&*p!='"';p++){
        if(*p=='\\'&&p[1]){
            p++;
            if(*p=='x'&&isxdigit((unsigned char)p[1])){
                Uint32 code=0;
                for(int i=0;i<4&&isxdigit((unsigned char)p[1]);i++){
                    unsigned char c=(unsigned char)*++p;
                    code=code*16+(isdigit(c)?c-'0':tolower(c)-'a'+10);
                }
                out=SDL_UCS4ToUTF8(code,out);
                continue;
            }
        }
        *out++=*p;
    }
    *out='\0';
    return strdup(value);
}

static void wine_registry(const char *file){
    char *path=join_path(wine_dir,file);
    FILE *fp=path?fopen(path,"r"):NULL;
    free(path);
    if(fp==NULL){
        return;
    }
    char *line=NULL,*name=NULL,*version=NULL;
    size_t size=0;
    int active=0,hidden=0;
    const char *key="\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\";
    while(getline(&line,&size,fp)>=0){
        if(line[0]=='['){
            if(!hidden){
                add_readonly(&wine,name,version);
            }
            free(name);
            free(version);
            name=version=NULL;
            hidden=0;
            const char *section=SDL_strcasestr(line,key);
            active=section!=NULL&&strchr(section+strlen(key),'\\')==NULL;
        }else if(active){
            if(strncmp(line,"\"DisplayName\"=\"",15)==0){
                free(name);
                name=wine_value(line+15);
            }else if(strncmp(line,"\"DisplayVersion\"=\"",18)==0){
                free(version);
                version=wine_value(line+18);
            }else if(strncmp(line,"\"SystemComponent\"=dword:00000001",32)==0){
                hidden=1;
            }
        }
    }
    if(!hidden){
        add_readonly(&wine,name,version);
    }
    free(name);
    free(version);
    free(line);
    fclose(fp);
}

static void wine_list(void){
    wine_registry("system.reg");
    wine_registry("user.reg");
}

static void wine_quit(void){
    free(wine_dir);
    wine_dir=NULL;
}

static pacman_t wine={.name="wine",.list_installed=wine_list,.quit=wine_quit};

/* waydroid app list 会解冻容器。优先使用 Android 的包清单，
 * 无读取权限时从 Waydroid 导出的桌面入口取得应用 ID。 */
static void waydroid_list(void){
    FILE *fp=android_list?fopen(android_list,"r"):NULL;
    if(fp!=NULL){
        char *line=NULL;
        size_t size=0;
        while(getline(&line,&size,fp)>=0){
            char *end=strpbrk(line," \t");
            if(end!=NULL){
                *end='\0';
                add_readonly(&waydroid,line,NULL);
            }
        }
        free(line);
        fclose(fp);
        return;
    }
    DIR *dir=desktop_dir?opendir(desktop_dir):NULL;
    if(dir==NULL){
        return;
    }
    struct dirent *entry;
    while((entry=readdir(dir))!=NULL){
        const char *file=entry->d_name;
        size_t n=strlen(file);
        if(n>17&&strncmp(file,"waydroid.",9)==0&&strcmp(file+n-8,".desktop")==0){
            char *id=strndup(file+9,n-17);
            add_readonly(&waydroid,id,NULL);
            free(id);
        }
    }
    closedir(dir);
}

static void waydroid_quit(void){
    free(android_list);
    free(desktop_dir);
    android_list=desktop_dir=NULL;
}

static pacman_t waydroid={.name="waydroid",.list_installed=waydroid_list,.quit=waydroid_quit};

static int has_command(const char *name){
    const char *env=getenv("PATH");
    char *paths=env?strdup(env):NULL;
    if(paths==NULL){
        return 0;
    }
    int found=0;
    char *save=NULL;
    for(char *dir=strtok_r(paths,":",&save);dir!=NULL;dir=strtok_r(NULL,":",&save)){
        char *path=join_path(dir,name);
        found=path!=NULL&&access(path,X_OK)==0;
        free(path);
        if(found){
            break;
        }
    }
    free(paths);
    return found;
}

void pacman_register_linux(void){
    if(has_command("flatpak")){
        pacman_register(pacman_flatpak());
    }
    const char *prefix=getenv("WINEPREFIX");
    wine_dir=prefix&&*prefix?strdup(prefix):join_path(getenv("HOME"),".wine");
    if(wine_dir&&access(wine_dir,R_OK)==0){
        pacman_register(&wine);
    }else{
        wine_quit();
    }

    const char *xdg=getenv("XDG_DATA_HOME");
    char *base=xdg&&*xdg?strdup(xdg):join_path(getenv("HOME"),".local/share");
    android_list=join_path(base,"waydroid/data/system/packages.list");
    desktop_dir=join_path(base,"applications");
    free(base);
    if((android_list&&access(android_list,R_OK)==0)||has_command("waydroid")){
        pacman_register(&waydroid);
    }else{
        waydroid_quit();
    }
}
#endif
