#define _GNU_SOURCE
#include "pacman_aur.h"
#include "sdlgui.h"
#include "widget.h"
#include <pthread.h>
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
    if(!strcmp(args[0],"/usr/bin/curl")&&strstr(args[10],"%2D%64%65%62%75%67")){
        abort();
    }
    if(getenv("TEST_AUR_CONFIG")&&!strcmp(args[0],"/usr/bin/curl")&&
        (strcmp(args[4],"37")||strncmp(args[10],"https://api.invalid/",strlen("https://api.invalid/"))||
        strstr(args[10],"invalid//"))){
        abort();
    }
    if(!strcmp(args[0],"/usr/bin/pacman")){
        *output=strdup("demo 1\ndemo-debug 1\nextra 1\n");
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
    if(sdlgui_window_current()==sdlgui_window_main()){
        return __real_SDL_RenderPresent(renderer);
    }
    frame++;
    SDL_WindowID id=SDL_GetWindowID(sdlgui_get_window());
    if(frame==1){
        widget_textbox_t *box=(widget_textbox_t *)layout_find((layout_t *)layout_root_get(),"aur-script");
        if(!layout_is(box,WIDGET_TEXTBOX)||!strstr(widget_textbox_text(box),"pkgname=demo")||
            !strstr(widget_textbox_text(box),".SRCINFO")){
            abort();
        }
        if(getenv("CHANGE")){
            char path[4096];
            snprintf(path,sizeof(path),"%s/.cache/pacman-gui/demo/PKGBUILD",getenv("HOME"));
            FILE *file=fopen(path,"w");
            if(!file){
                abort();
            }
            fputs("changed",file);
            fclose(file);
        }
    }
    if(frame==3&&!strcmp(choice,"close")){
        SDL_Event event={.window={.type=SDL_EVENT_WINDOW_CLOSE_REQUESTED,.windowID=id}};
        SDL_PushEvent(&event);
    }else if(frame==3&&!strcmp(choice,"escape")){
        SDL_Event event={.key={.type=SDL_EVENT_KEY_DOWN,.windowID=id,.key=SDLK_ESCAPE}};
        SDL_PushEvent(&event);
    }else if(frame==3&&!strcmp(choice,"quit")){
        SDL_Event event={.type=SDL_EVENT_QUIT};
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

static SDL_AtomicInt finished;
static int result;

static void *install_thread(void *name){
    result=getenv("LOCAL_BUILD")?pacman_aur_install_file(name):pacman_aur_install(name);
    SDL_SetAtomicInt(&finished,1);
    return NULL;
}

int main(int argc,char **argv){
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
    choice=getenv("CHOICE");
    if(!choice){
        choice="install";
    }
    sdlgui_init("test",400,300,NULL,NULL,"pacman-gui");
    pthread_t thread;
    if(pthread_create(&thread,NULL,install_thread,argc==2?argv[1]:NULL)){
        abort();
    }
    while(!SDL_GetAtomicInt(&finished)){
        SDL_Event event;
        while(SDL_PollEvent(&event)){
            if(!pacman_aur_review_event(&event)&&!sdlgui_handle_event(&event)){
                if(strcmp(choice,"quit")){
                    abort();
                }
                pacman_aur_review_stop();
            }
        }
        pacman_aur_review_poll();
        sdlgui_render_frame();
        if(sdlgui_window_current()!=sdlgui_window_main()){
            abort();
        }
        SDL_Delay(2);
    }
    pthread_join(thread,NULL);
    pacman_aur_review_stop();
    sdlgui_quit();
    return result;
}
