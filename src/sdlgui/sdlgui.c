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

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>
#include <SDL3_image/SDL_image.h>
#include "sdlgui.h"
#include "layout.h"
#include "input.h"
#include "sdlgui_internal.h"
#include "sdlgui_i18n.h"
#include "fontlookup.h"
#include "CDS/confc.h"
#include <locale.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <memory.h>
#include <string.h>
#include <unistd.h>

#ifdef SDLGUI_FONT_BACKEND_FONTCONFIG
#include <fontconfig/fontconfig.h>
#endif

#include "CDS/darray.h"

#define TRUE  1
#define FALSE 0

/* ---- 路径工具：主题/资源搜索用 ---- */

static char *sdlgui_join_path(const char *left,const char *right){
    if(left==NULL){ left=""; }
    if(right==NULL){ right=""; }

    size_t left_size=strlen(left);
    size_t right_size=strlen(right);
    int slash=left_size>0&&left[left_size-1]!='/';

    char *result=malloc(left_size+(size_t)slash+right_size+1);
    if(result==NULL){
        return NULL;
    }

    memcpy(result,left,left_size);
    size_t pos=left_size;
    if(slash){
        result[pos++]='/';
    }
    memcpy(result+pos,right,right_size+1);
    return result;
}

static int sdlgui_path_readable(const char *path){
    return path!=NULL&&path[0]!='\0'&&access(path,R_OK)==0;
}

static char *sdlgui_strdup(const char *text){
    if(text==NULL){
        return NULL;
    }
    size_t size=strlen(text)+1;
    char *copy=malloc(size);
    if(copy!=NULL){
        memcpy(copy,text,size);
    }
    return copy;
}

/* 把一项追加到 ':' 分隔的搜索路径；失败返回 0，原指针保持有效 */
static int sdlgui_path_list_add(char **list,const char *entry){
    if(entry==NULL||entry[0]=='\0'){
        return 1;
    }

    size_t old_size=(*list!=NULL)?strlen(*list):0;
    size_t entry_size=strlen(entry);
    int colon=old_size>0;

    char *grown=realloc(*list,old_size+(size_t)colon+entry_size+1);
    if(grown==NULL){
        return 0;
    }
    size_t pos=old_size;
    if(colon){
#ifdef _WIN32
        grown[pos++]=';';
#else
        grown[pos++]=':';
#endif
    }
    memcpy(grown+pos,entry,entry_size+1);
    *list=grown;
    return 1;
}

/* 环境 locale 不可用（例如 LANG=C）时，只在 LC_CTYPE 上退回常见 UTF-8
 * locale。CDS/input 的 UTF-8 光标移动依赖 MB_CUR_MAX>1，而 LC_MESSAGES
 * 继续留在 C，避免内建主题意外启用了系统 messages 域的翻译。 */
static void sdlgui_setup_ctype(void){
    if(MB_CUR_MAX>1){
        return;
    }
    if(setlocale(LC_CTYPE,"")!=NULL&&MB_CUR_MAX>1){
        return;
    }

    static const char *const candidates[]={
        "C.UTF-8","C.utf8","en_US.UTF-8","en_US.utf8","UTF-8","zh_CN.UTF-8"
    };
    for(size_t i=0;i<sizeof(candidates)/sizeof(candidates[0]);i++){
        if(setlocale(LC_CTYPE,candidates[i])!=NULL&&MB_CUR_MAX>1){
            return;
        }
    }
}

/* 加载外部主题后按环境 locale 启用完整的本地化（含 LC_MESSAGES）。 */
static void sdlgui_setup_locale(void){
    if(setlocale(LC_ALL,"")==NULL){
        setlocale(LC_ALL,"C");
    }
    sdlgui_setup_ctype();
}

void sdlgui_i18n_init(void){
    sdlgui_setup_locale();
#ifdef SDLGUI_HAVE_GETTEXT
    /* 优先找可执行文件/应用包旁边的 locale，没有再退回编译时的 SDLGUI_LOCALEDIR */
    const char *locale_dir=SDLGUI_LOCALEDIR;
    char *from_base=NULL;
    char *from_parent=NULL;

    const char *base=SDL_GetBasePath();
    if(base!=NULL){
        from_base=sdlgui_join_path(base,"locale");
        if(!sdlgui_path_readable(from_base)){
            free(from_base);
            from_base=NULL;
            from_parent=sdlgui_join_path(base,"../locale");
            if(!sdlgui_path_readable(from_parent)){
                free(from_parent);
                from_parent=NULL;
                /* macOS 应用包：可执行文件在 Contents/MacOS，翻译在
                 * Contents/Resources/locale。 */
                from_parent=sdlgui_join_path(base,"../Resources/locale");
                if(!sdlgui_path_readable(from_parent)){
                    free(from_parent);
                    from_parent=NULL;
                }
            }
        }
    }
    if(from_base!=NULL){
        locale_dir=from_base;
    }else if(from_parent!=NULL){
        locale_dir=from_parent;
    }

    bindtextdomain(SDLGUI_TEXT_DOMAIN,locale_dir);
    bind_textdomain_codeset(SDLGUI_TEXT_DOMAIN,"UTF-8");
    textdomain(SDLGUI_TEXT_DOMAIN);

    free(from_base);
    free(from_parent);
#endif
}


static SDL_Window *window=NULL;
SDL_Renderer *renderer=NULL;

static float ui_scale=1.0f;   /* 逻辑点 -> 物理像素，启动时锁定 */
static int ui_scale_locked=0; /* 字体/纹理缓存按启动时的缩放栅格化 */
static int logical_width=0;   /* 当前逻辑呈现尺寸，0 表示还没设置 */
static int logical_height=0;

#ifdef SDLGUI_FONT_BACKEND_FONTCONFIG
static int fontconfig_ready=0;
#endif

float sdlgui_get_scale(void){
    return ui_scale;
}

/* 让逻辑坐标与窗口点一一对应，物理输出由 SDL 放大到 Retina 像素。
 * ui_scale 供字体栅格化使用，避免高分屏上文字只有一半大小。 */
void sdlgui_sync_render_geometry(void){
    if(window==NULL||renderer==NULL){
        return;
    }

    int w=0,h=0;
    int pixel_w=0,pixel_h=0;
    if(!SDL_GetWindowSize(window,&w,&h)||w<=0||h<=0){
        return;
    }

    if(SDL_GetWindowSizeInPixels(window,&pixel_w,&pixel_h)&&pixel_w>0&&pixel_h>0){
        float scale=(float)pixel_w/(float)w;
        /* 字体和文字纹理在启动时按当时的缩放栅格化；之后换显示器只调整
         * 逻辑呈现，避免纹理尺寸和坐标比例对不上（会裁掉一半文字）。 */
        if(scale>0.0f&&!ui_scale_locked){
            ui_scale=scale;
        }
    }

    if(w!=logical_width||h!=logical_height){
        if(SDL_SetRenderLogicalPresentation(renderer,w,h,SDL_LOGICAL_PRESENTATION_STRETCH)){
            logical_width=w;
            logical_height=h;
        }else{
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        _("SetRenderLogicalPresentation failed: %s"),SDL_GetError());
        }
    }
}


static float mouse_pos[]={0,0};   /* 鼠标在窗口内的位置 */
static int mouse_buttons[]={0,0,0,0,0};   /* 左 中 右 X1 X2，1=按下 0=未按下 */
static float mouse_wheel[]={0.0f,0.0f};   /* 两次 update 之间累积的滚动增量 */




void sdlgui_set_mouse_pos(float x,float y){
    mouse_pos[0]=x;
    mouse_pos[1]=y;
}
void sdlgui_set_mouse_wheel(float x,float y){
    mouse_wheel[0]+=x;
    mouse_wheel[1]+=y;
}
float sdlgui_get_mouse_x(void){
    return mouse_pos[0];
}
float sdlgui_get_mouse_y(void){
    return mouse_pos[1];
}
float sdlgui_get_mouse_wheel_x(void){
    return mouse_wheel[0];
}
float sdlgui_get_mouse_wheel_y(void){
    return mouse_wheel[1];
}

void sdlgui_consume_wheel(void){
    mouse_wheel[0]=0.0f;
    mouse_wheel[1]=0.0f;
}

void sdlgui_set_mouse_button(int left,int mid,int right,int x1,int x2){
    mouse_buttons[0]=left?1:0;
    mouse_buttons[1]=mid?1:0;
    mouse_buttons[2]=right?1:0;
    mouse_buttons[3]=x1?1:0;
    mouse_buttons[4]=x2?1:0;
}
int sdlgui_get_mouse_left(void){
    return mouse_buttons[0];
}
int sdlgui_get_mouse_mid(void){
    return mouse_buttons[1];
}
int sdlgui_get_mouse_right(void){
    return mouse_buttons[2];
}
int sdlgui_get_mouse_x1(void){
    return mouse_buttons[3];
}
int sdlgui_get_mouse_x2(void){
    return mouse_buttons[4];
}


/* 在主题搜索路径中查找 <name>/config.toml，返回 malloc 路径 */
static char *sdlgui_find_theme_config(const char *theme_path,const char *name){
    size_t size=strlen(name)+sizeof("/config.toml");
    char *target=malloc(size);
    if(target==NULL){
        return NULL;
    }
    snprintf(target,size,"%s/config.toml",name);
    char *found=confc_find_path(theme_path,target);
    free(target);
    return found;
}

/* 运行时主题目录：可执行文件/应用包里的 assets、当前平台的用户/系统目录。
 * SDLGUI_THEME_PATH 环境变量会完全覆盖这份列表（见 load_theme_by_name）。 */
static char *sdlgui_build_theme_search_path(void){
    char *list=NULL;

    const char *base=SDL_GetBasePath();
    if(base!=NULL){
        static const char *subdirs[]={"assets","../assets","themes"};
        for(size_t i=0;i<sizeof(subdirs)/sizeof(subdirs[0]);i++){
            char *entry=sdlgui_join_path(base,subdirs[i]);
            if(entry!=NULL){
                sdlgui_path_list_add(&list,entry);
                free(entry);
            }
        }
    }

    sdlgui_path_list_add(&list,SDLGUI_THEME_PATH);
    return list;
}

/* 主题搜索路径：SDLGUI_THEME_PATH 完全覆盖，否则用内建列表。 */
static const char *sdlgui_theme_search_path(char **owned){
    *owned=NULL;
    const char *path=getenv("SDLGUI_THEME_PATH");
    if(path==NULL||path[0]=='\0'){
        *owned=sdlgui_build_theme_search_path();
        path=*owned!=NULL?*owned:SDLGUI_THEME_PATH;
    }
    return path;
}

/* theme.toml 里保存 theme 名到实际主题目录名的映射。 */
static char *sdlgui_theme_map_lookup(const char *theme_path,const char *key){
    char *file=confc_find_path(theme_path,"theme.toml");
    if(file==NULL){
        return NULL;
    }

    confc_t config=toml_load(file);
    const char *value=confc_take_string(confc_find(config.root,key));
    char *name=value!=NULL&&value[0]!='\0'?sdlgui_strdup(value):NULL;
    confc_unload(&config);
    free(file);
    return name;
}

static const char default_theme_name[]="default";

/* 根据 theme.toml 把传入值换算成主题名；NULL/空串从 default 键开始。 */
static char *sdlgui_resolve_theme_name(const char *theme_path,const char *theme){
    const char *key=(theme!=NULL&&theme[0]!='\0')?theme:default_theme_name;
    char *mapped=sdlgui_theme_map_lookup(theme_path,key);
    return mapped!=NULL?mapped:sdlgui_strdup(key);
}

static void sdlgui_load_theme_config(const char *theme_path,const char *name){
    char *found=sdlgui_find_theme_config(theme_path,name);
    if(found==NULL&&strcmp(name,default_theme_name)!=0){
        found=sdlgui_find_theme_config(theme_path,default_theme_name);
    }
    if(found==NULL){
        return;   /* 保持内置主题 */
    }

    if(found[0]=='/'){
        theme_set(NULL,found);
    }else{
        theme_set(".",found);
    }
    free(found);
}

/* 独立的主题加载：先查 theme.toml 映射，再按主题名加载配置并选择系统亮/暗。 */
void sdlgui_theme_init(const char *theme){
    char *owned=NULL;
    const char *theme_path=sdlgui_theme_search_path(&owned);

    char *name=sdlgui_resolve_theme_name(theme_path,theme);
    if(name!=NULL){
        sdlgui_load_theme_config(theme_path,name);
        free(name);
    }
    free(owned);

    /* 内置主题也跟随系统亮/暗；加载主题后 theme_set() 会再应用一次 */
    theme_select_system();
}

/* 找资源文件：先按当前目录/绝对路径找，再找可执行文件旁边和上一级。
 * 应用包里的 assets 在 Contents/Resources/assets，开发时在仓库 assets。 */
static char *sdlgui_resolve_asset_path(const char *path){
    if(path==NULL||path[0]=='\0'){
        return NULL;
    }
    if(sdlgui_path_readable(path)){
        return sdlgui_strdup(path);
    }
    if(path[0]=='/'){
        return NULL;
    }

    const char *base=SDL_GetBasePath();
    if(base==NULL){
        return NULL;
    }

    char *result=NULL;
    char *candidate=sdlgui_join_path(base,path);
    if(sdlgui_path_readable(candidate)){
        result=candidate;
        candidate=NULL;
    }
    free(candidate);

    if(result==NULL){
        char *parent=sdlgui_join_path(base,"..");
        if(parent!=NULL){
            candidate=sdlgui_join_path(parent,path);
            if(sdlgui_path_readable(candidate)){
                result=candidate;
                candidate=NULL;
            }
            free(candidate);
            free(parent);
        }
    }

    return result;
}

void sdlgui_init(const char *title,int width,int height,const char *iconpath,const char *theme){
    /* 内建主题只使用 C locale；加载主题后再由 theme_set() 启用 gettext */
    setlocale(LC_ALL,"C");
    if(!SDL_Init(SDL_INIT_VIDEO)||!TTF_Init()){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("SDL_Init failed: %s"),SDL_GetError());
        exit(1);
    }

    if(!SDL_CreateWindowAndRenderer(title,width,height,
                                   SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY,
                                   &window,&renderer)){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Create window/renderer failed: %s"),SDL_GetError());
        TTF_Quit();
        SDL_Quit();
        exit(1);
    }

    SDL_SetRenderVSync(renderer,1);

    /* 先确定 Retina 缩放和逻辑坐标，后面字体按这个比例栅格化 */
    sdlgui_sync_render_geometry();

#ifdef SDLGUI_FONT_BACKEND_FONTCONFIG
    if(!FcInit()){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("FcInit failed"));
        sdlgui_quit();
        exit(1);
    }
    fontconfig_ready=1;
#endif

    if(!theme_init()){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to initialize the theme"));
        sdlgui_quit();
        exit(1);
    }

    /* 独立的主题加载：theme.toml 映射 + 配置加载 + 系统亮/暗选择 */
    sdlgui_theme_init(theme);

    ui_scale_locked=1;

    /* 内建主题只补 LC_CTYPE，LC_MESSAGES 保持 C（界面为英文）；
     * 外部主题已经在 theme_set() 里启用完整的 gettext 本地化。 */
    sdlgui_setup_ctype();

    if(iconpath!=NULL){
        /* macOS 上窗口图标无效，但开发时其他平台仍然需要 */
        char *resolved=sdlgui_resolve_asset_path(iconpath);
        SDL_Surface *icon=IMG_Load(resolved!=NULL?resolved:iconpath);
        free(resolved);
        if(!icon){
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,_("Icon load failed: %s"),SDL_GetError());
        }else{
            if(!SDL_SetWindowIcon(window,icon)){
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,_("Set icon failed: %s"),SDL_GetError());
            }
            SDL_DestroySurface(icon);
        }
    }


}
void sdlgui_quit(void){
    input_quit();
    layout_quit();
    theme_quit();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
#ifdef SDLGUI_FONT_BACKEND_FONTCONFIG
    if(fontconfig_ready){
        FcFini();
        fontconfig_ready=0;
    }
#endif
    TTF_Quit();
    SDL_Quit();
}


void sdlgui_message(const char *text){
    if(text==NULL){
        return;
    }

    size_t length=strlen(text);
    fputs(text,stdout);
    if(length==0||text[length-1]!='\n'){
        fputc('\n',stdout);
    }
    fflush(stdout);

    if(renderer!=NULL&&length>0){
        widget_message_create(text);
    }
}

void sdlgui_message_fmt(const char *format,...){
    if(format==NULL){
        return;
    }

    va_list args,copy;
    va_start(args,format);
    va_copy(copy,args);
    int length=vsnprintf(NULL,0,format,copy);
    va_end(copy);
    if(length>=0){
        size_t size=(size_t)length+1;
        char *text=malloc(size);
        if(text!=NULL){
            if(vsnprintf(text,size,format,args)==length){
                sdlgui_message(text);
            }
            free(text);
        }
    }
    va_end(args);
}

void sdlgui_set_window(SDL_Window *w){
    window=w;
}
SDL_Window *sdlgui_get_window(void){
    return window;
}
void sdlgui_set_renderer(SDL_Renderer *r){
    renderer=r;
}
SDL_Renderer *sdlgui_get_renderer(void){
    return renderer;
}



/* ---- 统一事件处理 ---- */

int sdlgui_handle_event(const SDL_Event *event){
    if(event==NULL){
        return 1;
    }

    /* 焦点输入框优先处理文本和编辑键 */
    if(layout_input_event(event)){
        return 1;
    }

    SDL_Window *w=sdlgui_get_window();

    switch(event->type){
    case SDL_EVENT_QUIT:
        return 0;
    case SDL_EVENT_KEY_DOWN:
        if(event->key.key==SDLK_ESCAPE){
            return 0;
        }
        break;
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        layout_root_update();
        break;
    case SDL_EVENT_SYSTEM_THEME_CHANGED:
        theme_select_system();
        break;
    case SDL_EVENT_MOUSE_MOTION:
        if(w!=NULL&&event->motion.windowID==SDL_GetWindowID(w)){
            sdlgui_set_mouse_pos(event->motion.x,event->motion.y);
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if(w!=NULL&&event->button.windowID==SDL_GetWindowID(w)){
            sdlgui_set_mouse_pos(event->button.x,event->button.y);
            SDL_MouseButtonFlags buttons=SDL_GetMouseState(NULL,NULL);
            sdlgui_set_mouse_button((buttons&SDL_BUTTON_LMASK)!=0,
                (buttons&SDL_BUTTON_MMASK)!=0,
                (buttons&SDL_BUTTON_RMASK)!=0,
                (buttons&SDL_BUTTON_X1MASK)!=0,
                (buttons&SDL_BUTTON_X2MASK)!=0);
        }
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        if(w!=NULL&&event->wheel.windowID==SDL_GetWindowID(w)){
            sdlgui_set_mouse_pos(event->wheel.mouse_x,event->wheel.mouse_y);
            sdlgui_set_mouse_wheel(event->wheel.x,event->wheel.y);
        }
        break;
    default:
        break;
    }

    return 1;
}

void sdlgui_render_frame(void){
    static int rendering=0;
    if(renderer==NULL||rendering){
        return;
    }
    rendering=1;

    /* 先同步窗口尺寸和逻辑呈现，再清屏/绘制。缩放窗口时如果先清屏、
     * 后更新逻辑尺寸，这一帧会按旧尺寸绘制，下一帧才恢复，看起来像
     * 旧画面留下的虚影。 */
    layout_root_update();

    unsigned background=theme_get_color("color.0");
    SDL_SetRenderDrawColor(renderer,
        (background>>24)&0xFF,(background>>16)&0xFF,
        (background>>8)&0xFF,background&0xFF);
    SDL_RenderClear(renderer);

    layout_root_draw();

    SDL_RenderPresent(renderer);
    rendering=0;
}

/* live resize 时主循环要等事件处理完才渲染，窗口尺寸变化到下一帧之间
 * 合成器会把旧 buffer 拉伸到新尺寸，表现为拖影/虚影。这里在尺寸事件
 * 到达时立刻重绘，EXPOSED 仍然保留（macOS 拖动边缘时主要靠它）。 */
static bool SDLCALL sdlgui_live_resize_watch(void *userdata,SDL_Event *event){
    (void)userdata;
    switch(event->type){
    case SDL_EVENT_WINDOW_EXPOSED:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        break;
    default:
        return true;
    }

    SDL_Window *w=sdlgui_get_window();
    if(w!=NULL&&event->window.windowID==SDL_GetWindowID(w)){
        sdlgui_render_frame();
    }
    return true;
}

void sdlgui_enable_live_resize(void){
    SDL_AddEventWatch(sdlgui_live_resize_watch,NULL);
}

void sdlgui_disable_live_resize(void){
    SDL_RemoveEventWatch(sdlgui_live_resize_watch,NULL);
}
