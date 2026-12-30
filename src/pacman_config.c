/* SPDX-License-Identifier: LGPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#if defined(__APPLE__)||(defined(__linux__)&&!defined(__ANDROID__))
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "pacman_config.h"
#include "sdlgui_app.h"

static char *pacman_config_path(const char *backend,int create){
    char *dir=sdlgui_app_get_dir(SDLGUI_APP_CONFIG,NULL,create);
    char *path=NULL;
    if(dir&&SDL_asprintf(&path,"%s/%s.ini",dir,backend)<0){
        path=NULL;
    }
    SDL_free(dir);
    return path;
}

/* 每次操作读取自己的快照，后台线程不借用设置页的指针。 */
ini_t pacman_config_load(const char *backend){
    char name[128];
    SDL_snprintf(name,sizeof(name),"%s.ini",backend);
    FILE *file=sdlgui_app_get_config(name,"rb");
    char *text=NULL;
    if(file){
        if(fseek(file,0,SEEK_END)==0){
            long length=ftell(file);
            if(length>=0&&fseek(file,0,SEEK_SET)==0){
                text=SDL_malloc((size_t)length+1);
                if(text){
                    size_t size=fread(text,1,(size_t)length,file);
                    if(size==(size_t)length){
                        text[size]='\0';
                    }else{
                        SDL_free(text);
                        text=NULL;
                    }
                }
            }
        }
        fclose(file);
    }
    ini_t doc=text?ini_load_from_memory(text):(ini_t){0};
    SDL_free(text);
    return doc;
}

int pacman_config_save(const char *backend,ini_t *doc){
    char *path=pacman_config_path(backend,1);
    char *text=ini_write_to_memory(doc);
    char *tmp=NULL;
    int ok=0;
    /* 环境变量可能含有凭据，临时文件只允许当前用户读取。 */
    if(path&&text&&SDL_asprintf(&tmp,"%s.XXXXXX",path)>=0){
        int fd=mkstemp(tmp);
        if(fd>=0){
            size_t size=strlen(text);
            ok=write(fd,text,size)==(ssize_t)size&&fsync(fd)==0;
            if(close(fd)!=0||!ok||rename(tmp,path)!=0){
                unlink(tmp);
                ok=0;
            }
        }
    }
    SDL_free(tmp);
    SDL_free(path);
    free(text);
    return ok;
}

int pacman_config_env_name(const char *key){
    if(!key||!*key||SDL_isdigit(*key)){
        return 0;
    }
    for(;*key;key++){
        if(!SDL_isalnum((unsigned char)*key)&&*key!='_'){
            return 0;
        }
    }
    return 1;
}

int pacman_config_valid(const char *key,const char *value){
    if(!value||!*value||strpbrk(value,"\r\n#")){
        return 0;
    }
    if(!strcmp(key,"InstallDebug")||!strcmp(key,"RemoveDebug")){
        return !strcmp(value,"0")||!strcmp(value,"1");
    }
    if(!strcmp(key,"Timeout")){
        return strlen(value)<=3&&strspn(value,"0123456789")==strlen(value)&&atoi(value)>0;
    }
    if(!strcmp(key,"SearchScope")||!strcmp(key,"UpdateScope")){
        return !strcmp(value,"both")||!strcmp(value,"user")||!strcmp(value,"system");
    }
    return !strncmp(value,"https://",8)&&value[8]&&value[8]!='/'&&!strpbrk(value," \t?");
}

const char *pacman_config_get(ini_t *doc,const char *key,const char *fallback){
    const char *value=ini_lookup(doc,"settings",key);
    return pacman_config_valid(key,value)?value:fallback;
}
#endif
