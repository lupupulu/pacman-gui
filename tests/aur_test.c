#define _GNU_SOURCE
#include "pacman_aur.h"
#include "sdlgui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* 链接时替换进程入口，所有命令都交给测试替身。 */
SDL_Process *__real_SDL_CreateProcess(const char *const *args,bool pipe_stdio);
SDL_Process *__wrap_SDL_CreateProcess(const char *const *args,bool pipe_stdio){
    const char *mock[64]={"/usr/bin/python3","tests/package_helper_test.py","mock"};
    size_t i=0;
    for(;args[i];i++){
        if(i>=60){
            abort();
        }
        mock[i+3]=args[i];
    }
    return __real_SDL_CreateProcess(mock,pipe_stdio);
}

int alpm_run_cancelable(char *const args[],char **output,SDL_AtomicInt *stop){
    (void)stop;
    if(getenv("OFFLINE")){
        abort();
    }
    if(!strcmp(args[0],"/usr/bin/pacman")){
        *output=strdup("demo 1\nextra 1\n");
    }else if(strstr(args[10],"/cgit/")){
        *output=strdup("# Author: Ana\n# Contributor: Bea\npkgname=demo\n# Author: ignored");
    }else{
        *output=strdup(getenv("RPC"));
    }
    return 0;
}

uid_t __wrap_geteuid(void){
    return getenv("MOCK_ROOT")?0:1000;
}

int alpm_name_valid(const char *name){
    return name&&*name&&*name!='-'&&!strchr(name,'/');
}

/* 在离屏渲染的帧之间模拟按下、松开及关闭事件。 */
static const char *choice;
bool __real_SDL_RenderPresent(SDL_Renderer *renderer);
bool __wrap_SDL_RenderPresent(SDL_Renderer *renderer){
    static int frame;
    frame++;
    if(frame==3&&!strcmp(choice,"close")){
        SDL_Event event={.type=SDL_EVENT_WINDOW_CLOSE_REQUESTED};
        SDL_PushEvent(&event);
    }else if(frame==1||frame==3||frame==6){
        sdlgui_set_mouse_pos(!strcmp(choice,"install")?830:680,686);
        sdlgui_set_mouse_button(frame==3,0,0,0,0);
    }
    if(frame>120){
        abort();
    }
    return __real_SDL_RenderPresent(renderer);
}

int main(int argc,char **argv){
    if(argc==3){
        choice=argv[1];
        return pacman_aur_review(argv[2]);
    }
    if(argc==2&&!strcmp(argv[1],"details")){
        char *script=NULL;
        char *details=pacman_aur_details("demo",NULL,&script);
        if(getenv("OFFLINE")){
            if(details&&script){
                puts(details);
                puts(script);
            }
            int local=script&&details;
            free(details);
            free(script);
            return local;
        }
        int valid=!script&&details&&strstr(details,"Author: Ana")&&strstr(details,"Contributors: Bea")&&
            !strstr(details,"ignored")&&strstr(details,"Version: 2");
        free(details);
        return valid;
    }
    return pacman_aur_install(argc==2?argv[1]:NULL);
}
