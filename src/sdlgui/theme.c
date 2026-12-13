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
#include <SDL3_ttf/SDL_ttf.h>
#include <SDL3_image/SDL_image.h>
#include <stdlib.h>
#include <stdio.h>
#ifdef _WIN32
#include <windows.h>
#include <dwmapi.h>
#endif
#include <string.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include "sdlgui.h"
#include "sdlgui_internal.h"
#include "theme.h"
#include "sdlgui_i18n.h"
#include "fontlookup.h"
#include "CDS/darray.h"
#include "CDS/rbtree.h"
#include "CDS/confc.h"


typedef struct {
    confc_t doc;
    confc_cache_t cache;
}theme_config_t;

typedef struct {
    const char *name;   /* 借用主配置中的切片名 */
    theme_config_t config;
    int dark;
}theme_slice_t;

typedef struct {
    const char *name;   /* 借用主配置；NULL 表示使用内置主题 */
    int legacy;
    theme_config_t config;
    theme_slice_t *slices;
    theme_slice_t *now_slice;
    theme_slice_t *default_slice;
    int fixed_slice;
    int system_cover;
    unsigned system_colors[4];
    size_t slice_size;

    char **fonts;
    size_t font_size;
    confc_array_t *text_sizes;   /* 借用主配置的字号数组 */

    char *icon_path;
}theme_t;

static theme_t theme;
static theme_slice_t builtin_slices[]={
    {.name="light"},
    {.name="dark",.dark=1}
};

static const unsigned builtin_text_colors[][3]={
    {0x232629FF,0x4E5964FF,0x232629FF},
    {0xFCFCFCFF,0xC7CDD2FF,0xFCFCFCFF}
};
static const unsigned builtin_text_size[]={18,14,13};
static const char *const builtin_font_names[]={"sans-serif","sans-serif","sans-serif"};

enum {
    THEME_COLOR_BUILTIN=-3,  /* 缺失时按明暗切片使用内置配色 */
    THEME_COLOR_OPTIONAL=-2,
    THEME_COLOR_DIVIDER=-1
};

typedef struct {
    const char *key;
    int legacy_index;   /* 旧版 color[] 下标或上述特殊值 */
    unsigned light;
    unsigned dark;
}theme_color_rule_t;

static const theme_color_rule_t theme_color_rules[]={
    {.key="color.0",.legacy_index=0,.light=0xEFF0F1FF,.dark=0x202326FF},
    {.key="color.1",.legacy_index=1,.light=0xFFFFFFFF,.dark=0x1B1E20FF},
    {.key="color.2",.legacy_index=2,.light=0x3DAEE9FF,.dark=0x3DAEE9FF},
    {.key="color.3",.legacy_index=3,.light=0x2980B9FF,.dark=0x6CBBE8FF},
    {.key="divider",.legacy_index=THEME_COLOR_DIVIDER,.light=0xD5D8DCFF,.dark=0x33383DFF},
    {.key="button.normal",.legacy_index=2,.light=0xFCFCFCFF,.dark=0x292C30FF},
    {.key="button.confirm",.legacy_index=3,.light=0xA3D4FAFF,.dark=0x1E5774FF},
    {.key="button.highlight",.legacy_index=4,.light=0xD6ECF8FF,.dark=0x2D4655FF},
    {.key="checkbox.off",.legacy_index=THEME_COLOR_BUILTIN,.light=0x697681FF,.dark=0xA2AFBAFF},
    {.key="checkbox.on",.legacy_index=THEME_COLOR_BUILTIN,.light=0x216D9EFF,.dark=0x389FD6FF},
    {.key="checkbox.check",.legacy_index=THEME_COLOR_BUILTIN,.light=0xFFFFFFFF,.dark=0x102733FF},
    {.key="switch.off",.legacy_index=5,.light=0x707D8AFF,.dark=0x545C65FF},
    {.key="switch.on",.legacy_index=6,.light=0x2980B9FF,.dark=0x1D99F3FF},
    {.key="slider.normal",.legacy_index=7,.light=0x898B8DFF,.dark=0x8E9091FF},
    {.key="slider.highlight",.legacy_index=8,.light=0x2980B9FF,.dark=0x3DAEE9FF},
    {.key="button.border",.legacy_index=THEME_COLOR_OPTIONAL,.light=0xB7BDC3FF,.dark=0x3B4045FF},
    {.key="input.focus_border",.legacy_index=THEME_COLOR_OPTIONAL,.light=0x2980B9FF,.dark=0x3DAEE9FF},
    {.key="selector.track",.legacy_index=THEME_COLOR_OPTIONAL,.light=0xEFF0F1FF,.dark=0x202326FF},
    {.key="selector.selected",.legacy_index=THEME_COLOR_OPTIONAL,.light=0xC4E3F5FF,.dark=0x204C63FF},
    {.key="sidebar.hover",.legacy_index=THEME_COLOR_OPTIONAL,.light=0xE3E7EAFF,.dark=0x2A2E32FF},
    {.key="sidebar.selected",.legacy_index=THEME_COLOR_OPTIONAL,.light=0x3DAEE9FF,.dark=0x3DAEE9FF},
    {.key="message.background",.legacy_index=THEME_COLOR_BUILTIN,.light=0x232629EB,.dark=0xEFF0F1EB},
    {.key="message.text",.legacy_index=THEME_COLOR_BUILTIN,.light=0xFCFCFCFF,.dark=0x202326FF},
    {.key="sidebar.grip",.legacy_index=THEME_COLOR_OPTIONAL,.light=0x7B8792FF,.dark=0x929BA4FF}
};

typedef enum {
    THEME_SIZE,
    THEME_NONNEGATIVE_SIZE,
    THEME_RADIUS,
    THEME_TIME
}theme_number_kind_t;

typedef struct {
    const char *key;
    const char *legacy_key;
    double fallback;
    theme_number_kind_t kind;
}theme_number_rule_t;

static const theme_number_rule_t theme_number_rules[]={
    {.key="item_height",.legacy_key="item_height",.fallback=40.0,.kind=THEME_SIZE},
    {.key="button.height",.legacy_key="button_height",.fallback=32.0,.kind=THEME_SIZE},
    {.key="button.animation_time",.legacy_key="button_animation_time",.fallback=150.0,.kind=THEME_TIME},
    {.key="button.rrect",.legacy_key="rect_round_corner",.fallback=5.0,.kind=THEME_RADIUS},
    {.key="switch.width",.legacy_key="switch_width",.fallback=44.0,.kind=THEME_SIZE},
    {.key="switch.icon_height",.legacy_key="switch_icon_height",.fallback=20.0,.kind=THEME_NONNEGATIVE_SIZE},
    {.key="switch.animation_time",.legacy_key="switch_animation_time",.fallback=150.0,.kind=THEME_TIME},
    {.key="switch.rrect",.legacy_key=NULL,.fallback=-1.0,.kind=THEME_RADIUS},
    {.key="checkbox.size",.legacy_key=NULL,.fallback=16.0,.kind=THEME_SIZE},
    {.key="checkbox.rrect",.legacy_key=NULL,.fallback=4.0,.kind=THEME_RADIUS},
    {.key="checkbox.animation_time",.legacy_key=NULL,.fallback=180.0,.kind=THEME_TIME},
    {.key="selector.item_width",.legacy_key="selector_item_width",.fallback=80.0,.kind=THEME_SIZE},
    {.key="selector.rrect",.legacy_key=NULL,.fallback=5.0,.kind=THEME_RADIUS},
    {.key="tab.animation_time",.legacy_key=NULL,.fallback=240.0,.kind=THEME_TIME},
    {.key="sidebar.width",.legacy_key=NULL,.fallback=192.0,.kind=THEME_SIZE},
    {.key="sidebar.animation_time",.legacy_key=NULL,.fallback=180.0,.kind=THEME_TIME},
    {.key="message.max_width_offset",.legacy_key=NULL,.fallback=0.9,.kind=THEME_SIZE},
    {.key="message.animation_time",.legacy_key=NULL,.fallback=100.0,.kind=THEME_TIME},
    {.key="message.rrect",.legacy_key=NULL,.fallback=12.0,.kind=THEME_RADIUS},
    {.key="message.last_time",.legacy_key=NULL,.fallback=1000.0,.kind=THEME_TIME},
    {.key="slider.width",.legacy_key="slider_width",.fallback=6.0,.kind=THEME_SIZE},
    {.key="slider.least_height",.legacy_key="slider_least_height",.fallback=32.0,.kind=THEME_NONNEGATIVE_SIZE},
    {.key="slider.animation_time",.legacy_key="slider_animation_time",.fallback=200.0,.kind=THEME_TIME},
    {.key="slider.vertical.animation_time",.legacy_key=NULL,.fallback=0.0,.kind=THEME_TIME},
    {.key="slider.rrect",.legacy_key="rect_round_corner",.fallback=-1.0,.kind=THEME_RADIUS}
};

/* 内嵌字体由 tools/ttf_to_c.py 生成到 build/pacman_pixel_font.c。 */
extern const unsigned char pacman_pixel_ttf[];
extern const size_t pacman_pixel_ttf_len;

/* 内置 lost 图标：由 tools/gen_lost_icon.py 生成到 build/lost_icon.c。
 * 64x64 RGBA，白色问号 + 透明背景，绘制时按主题文字色着色。 */
extern const unsigned char pacman_lost_icon[];
extern const size_t pacman_lost_icon_len;
extern const int pacman_lost_icon_w;
extern const int pacman_lost_icon_h;

static SDL_Texture *builtin_lost_texture=NULL;

static void theme_free(theme_t *th);
static void theme_release_font_cache(void);
static void theme_release_icon_cache(void);
static int theme_create_builtin_lost(void);

/* 复制字符串；源为 NULL 时返回 NULL */
static char *theme_dup_string(const char *s){
    if(s==NULL){
        return NULL;
    }
    size_t size=strlen(s)+1;
    char *copy=malloc(size);
    if(copy!=NULL){
        memcpy(copy,s,size);
    }
    return copy;
}

/* 拼目录和文件名；dir 末尾的 '/' 不会重复 */
static char *theme_join_path(const char *dir,const char *name){
    if(dir==NULL||dir[0]=='\0'){
        return theme_dup_string(name);
    }
    if(name==NULL||name[0]=='\0'){
        return theme_dup_string(dir);
    }

    size_t dir_size=strlen(dir);
    size_t name_size=strlen(name);
    int slash=dir[dir_size-1]!='/';
    char *path=malloc(dir_size+(size_t)slash+name_size+1);
    if(path==NULL){
        return NULL;
    }
    memcpy(path,dir,dir_size);
    size_t pos=dir_size;
    if(slash){
        path[pos++]='/';
    }
    memcpy(path+pos,name,name_size+1);
    return path;
}

/* 取路径的目录部分；没有 '/' 时返回 "." */
static char *theme_dirname(const char *path){
    if(path==NULL||path[0]=='\0'){
        return theme_dup_string(".");
    }
    const char *slash=strrchr(path,'/');
    if(slash==NULL){
        return theme_dup_string(".");
    }
    if(slash==path){
        return theme_dup_string("/");
    }
    size_t size=(size_t)(slash-path);
    char *dir=malloc(size+1);
    if(dir!=NULL){
        memcpy(dir,path,size);
        dir[size]='\0';
    }
    return dir;
}

/* 按指定像素尺寸打开内嵌字体，失败返回 NULL */
static TTF_Font *theme_create_embedded_font(float ptsize){
    if(!TTF_WasInit()){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_create_embedded_font: TTF is not initialized"));
        return NULL;
    }
    SDL_IOStream *io=SDL_IOFromConstMem(pacman_pixel_ttf,pacman_pixel_ttf_len);
    if(io==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_create_embedded_font: SDL_IOFromConstMem failed: %s"),SDL_GetError());
        return NULL;
    }
    TTF_Font *font=TTF_OpenFontIO(io,true,ptsize);
    if(font==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_create_embedded_font: TTF_OpenFontIO(%.0f) failed: %s"),ptsize,SDL_GetError());
    }else{
        TTF_SetFontHinting(font,TTF_HINTING_MONO);
    }
    return font;
}


/* 预热默认主题要用的内嵌字体；实际加载统一走 theme_obtain_font() */
int theme_load_default_font(void){
    float ptsize=theme_get_text_size(TEXT_TITLE);
    if(theme_obtain_font(NULL,ptsize)==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to obtain the embedded default font at %.0f pt"),ptsize);
        return 0;
    }
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,_("Loaded embedded default font at %.0f pt"),ptsize);
    return 1;
}

/* 统一的主题初始化：字体 + 内置占位图标。
 * 调用前 renderer 必须已经创建。 */
int theme_init(void){
    theme_release_icon_cache();
    theme_free(&theme);

    if(!theme_load_default_font()){
        return 0;
    }

    /* 内建主题也把所有字号预热，卡片首次出现时不再现场加载字体。 */
    for(size_t i=0;i<sizeof(builtin_text_size)/sizeof(builtin_text_size[0]);i++){
        for(size_t j=0;j<sizeof(builtin_font_names)/sizeof(builtin_font_names[0]);j++){
            theme_obtain_font(builtin_font_names[j],(float)builtin_text_size[i]);
        }
    }

    if(!theme_create_builtin_lost()){
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    _("theme_init: built-in lost icon is unavailable"));
    }
    return 1;
}

/* 缓存里的值借用配置树，主配置和每个切片分别缓存。 */
static confc_type_t *theme_find(theme_config_t *config,const char *key){
    if(config->doc.root==NULL||key==NULL){
        return NULL;
    }
    return toml_find_with_cache(&config->doc,&config->cache,key);
}

static void theme_free(theme_t *th){
    for(size_t i=0;i<th->slice_size;i++){
        theme_config_t *config=&th->slices[i].config;
        toml_free_cache(&config->cache);
        /* 旧版切片是主配置里的内联表。 */
        if(!th->legacy){
            confc_unload(&config->doc);
        }
    }
    free(th->slices);
    toml_free_cache(&th->config.cache);
    confc_unload(&th->config.doc);
    for(size_t i=0;i<th->font_size;i++){
        free(th->fonts[i]);
    }
    free(th->fonts);
    free(th->icon_path);
    *th=(theme_t){0};
}

static int theme_read_number(confc_type_t *node,double *out){
    if(node==NULL){
        return 0;
    }
    if(*node==CONFC_INTEGER){
        *out=(double)confc_take_integer(node);
        return 1;
    }
    if(*node==CONFC_FLOAT){
        *out=confc_take_float(node);
        return isfinite(*out);
    }
    return 0;
}

static int theme_read_color(confc_type_t *node,unsigned *out){
    if(node==NULL||*node!=CONFC_INTEGER){
        return 0;
    }
    int64_t value=confc_take_integer(node);
    if(value<0||value>UINT32_MAX){
        return 0;
    }
    *out=(unsigned)value;
    return 1;
}

static int theme_check_colors(theme_slice_t *slice,const char *key){
    confc_type_t *node=theme_find(&slice->config,key);
    if(node!=NULL&&*node==CONFC_ARRAY){
        confc_array_t *array=(confc_array_t *)node;
        if(array->size>0){
            for(size_t i=0;i<array->size;i++){
                unsigned color;
                if(!theme_read_color(array->items[i],&color)){
                    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                                 _("theme_set: %s.%s[%zu] must be an RGBA integer"),slice->name,key,i);
                    return 0;
                }
            }
            return 1;
        }
    }
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                 _("theme_set: %s.%s must be a non-empty array"),slice->name,key);
    return 0;
}

static int theme_check_color(theme_slice_t *slice,const char *key){
    confc_type_t *node=theme_find(&slice->config,key);
    unsigned color;
    if(node==NULL||theme_read_color(node,&color)){
        return 1;
    }
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                 _("theme_set: %s.%s must be an RGBA integer"),slice->name,key);
    return 0;
}

static int theme_check_sizes(theme_t *th){
    for(size_t i=0;i<sizeof(theme_number_rules)/sizeof(theme_number_rules[0]);i++){
        const theme_number_rule_t *rule=&theme_number_rules[i];
        const char *key=th->legacy?rule->legacy_key:rule->key;
        confc_type_t *node=theme_find(&th->config,key);
        if(node==NULL){
            continue;
        }
        double value;
        if(!theme_read_number(node,&value)||
            (rule->kind==THEME_TIME&&value!=0.0&&(value<1.0||value>=(double)ULONG_MAX))||
            (rule->kind!=THEME_TIME&&(value<-(double)FLT_MAX||value>(double)FLT_MAX))||
            (rule->kind==THEME_SIZE&&(float)value<=0.0f)||
            (rule->kind==THEME_NONNEGATIVE_SIZE&&value<0.0)){
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_set: invalid value for %s"),key);
            return 0;
        }
    }
    return 1;
}

/* 字号接受整数和浮点数，使用时四舍五入到整 pt。 */
static int theme_load_text_sizes(theme_t *th){
    confc_type_t *node=theme_find(&th->config,"text_size");
    if(node==NULL){
        return 1;
    }
    if(*node!=CONFC_ARRAY||((confc_array_t *)node)->size==0){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_set: text_size must be a non-empty array"));
        return 0;
    }

    confc_array_t *sizes=(confc_array_t *)node;
    for(size_t i=0;i<sizes->size;i++){
        double value;
        if(!theme_read_number(sizes->items[i],&value)||value<1.0||value>1000.0){
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         _("theme_set: text_size[%zu] must be between 1 and 1000 pt"),i);
            return 0;
        }
    }
    th->text_sizes=sizes;
    return 1;
}

/* 数组不足时沿用最后一项，数组在加载时已保证非空。 */
static size_t theme_index(size_t index,size_t count){
    return index<count?index:count-1;
}

static float theme_text_size(const theme_t *th,size_t index){
    if(th->text_sizes!=NULL){
        const confc_array_t *sizes=th->text_sizes;
        double value=0.0;
        theme_read_number(sizes->items[theme_index(index,sizes->size)],&value);
        return (float)(unsigned)(value+0.5);
    }
    return (float)builtin_text_size[theme_index(index,sizeof(builtin_text_size)/sizeof(builtin_text_size[0]))];
}

/* 保存字体族名并预热字体缓存。缺少 fonts 时沿用当前主题的字体族名。 */
static int theme_load_fonts(theme_t *th){
    confc_type_t *node=theme_find(&th->config,"fonts");
    confc_array_t *fonts=NULL;
    if(node!=NULL){
        if(*node!=CONFC_ARRAY||((confc_array_t *)node)->size==0){
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_set: fonts must be a non-empty array"));
            return 0;
        }
        fonts=(confc_array_t *)node;
    }

    size_t inherited_count=theme.fonts!=NULL?theme.font_size:
        sizeof(builtin_font_names)/sizeof(builtin_font_names[0]);
    size_t count=fonts!=NULL?fonts->size:inherited_count;
    th->fonts=calloc(count,sizeof(*th->fonts));
    if(th->fonts==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_set: failed to allocate font array"));
        return 0;
    }
    th->font_size=count;

    size_t size_count=th->text_sizes!=NULL?th->text_sizes->size:
        sizeof(builtin_text_size)/sizeof(builtin_text_size[0]);
    for(size_t i=0;i<count;i++){
        const char *family=fonts!=NULL?confc_take_string(fonts->items[i]):theme_get_font((theme_text_t)i);
        if(family==NULL||family[0]=='\0'){
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         _("theme_set: fonts[%zu] must be a non-empty string"),i);
            return 0;
        }
        th->fonts[i]=theme_dup_string(family);
        if(th->fonts[i]==NULL){
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         _("theme_set: failed to copy font name %s"),family);
            return 0;
        }
        if(fonts!=NULL){
            /* 预热各档字号，避免创建第一张软件包卡片时临时加载字体。 */
            for(size_t j=0;j<size_count;j++){
                if(theme_obtain_font(family,theme_text_size(th,j))==NULL){
                    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                                 _("theme_set: failed to obtain font %s"),family);
                    return 0;
                }
            }
        }
    }
    return 1;
}

static int theme_load_slices(theme_t *th,const char *dir){
    confc_type_t *node=th->legacy?th->config.doc.root:theme_find(&th->config,"slices");
    if(node==NULL||*node!=CONFC_TABLE||((confc_table_t *)node)->size==0){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_set: no theme slices configured"));
        return 0;
    }

    confc_table_t *table=(confc_table_t *)node;
    th->slices=calloc(table->size,sizeof(*th->slices));
    if(th->slices==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_set: failed to allocate theme slices"));
        return 0;
    }

    for(size_t i=0;i<table->size;i++){
        const confc_pair_t *pair=&table->pairs[i];
        if(th->legacy&&(pair->value==NULL||*pair->value!=CONFC_TABLE)){
            continue;
        }

        theme_slice_t *slice=&th->slices[th->slice_size++];
        slice->name=pair->key;
        slice->dark=strcmp(slice->name,th->legacy?"Dark":"dark")==0;
        toml_init_cache(&slice->config.cache,64,0);
        if(th->legacy){
            slice->config.doc.root=pair->value;
        }else{
            const char *file=confc_take_string(pair->value);
            if(slice->name[0]=='\0'||file==NULL||file[0]=='\0'){
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                             _("theme_set: slices.%s must map to a TOML file"),slice->name);
                return 0;
            }
            char *path=file[0]=='/'?theme_dup_string(file):theme_join_path(dir,file);
            if(path!=NULL){
                slice->config.doc=toml_load(path);
                free(path);
            }
            if(slice->config.doc.root==NULL){
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                             _("theme_set: cannot load slice %s from %s"),slice->name,file);
                return 0;
            }
        }

        if(!theme_check_colors(slice,"color")||
            !theme_check_colors(slice,th->legacy?"text_color":"text")){
            return 0;
        }
        if(th->legacy){
            if(!theme_check_color(slice,"divider_color")){
                return 0;
            }
        }else{
            for(size_t j=0;j<sizeof(theme_color_rules)/sizeof(theme_color_rules[0]);j++){
                if(!theme_check_color(slice,theme_color_rules[j].key)){
                    return 0;
                }
            }
        }
    }
    if(th->slice_size==0){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_set: no theme slices configured"));
        return 0;
    }
    return 1;
}

static theme_slice_t *theme_find_slice(theme_slice_t *slices,size_t count,const char *name){
    if(name!=NULL){
        for(size_t i=0;i<count;i++){
            if(strcmp(slices[i].name,name)==0){
                return &slices[i];
            }
        }
    }
    return NULL;
}

void theme_set(const char *path,const char *file){
    char *found=sdlgui_find_file_in_path(path,file);
    if(found==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     _("theme_set: cannot find %s under %s"),file?file:"(null)",path?path:"(null)");
        return;
    }

    /* 校验整套配置后再替换当前主题；失败时只回收新配置。 */
    theme_t tmp={0};
    char *dir=theme_dirname(found);
    tmp.config.doc=toml_load(found);
    free(found);
    toml_init_cache(&tmp.config.cache,64,0);
    if(dir==NULL||tmp.config.doc.root==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_set: failed to load %s"),file);
        goto fail;
    }

    const char *version=confc_take_string(theme_find(&tmp.config,"version"));
    if(version==NULL||(strcmp(version,"0.0.1")!=0&&strcmp(version,"0.0.2")!=0)){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     _("theme_set: missing or unsupported configuration version in %s"),file);
        goto fail;
    }
    tmp.legacy=strcmp(version,"0.0.1")==0;
    tmp.name=confc_take_string(theme_find(&tmp.config,"name"));
    if(tmp.name==NULL||tmp.name[0]=='\0'){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     _("theme_set: %s is missing a theme name"),file);
        goto fail;
    }

    confc_type_t *node=theme_find(&tmp.config,"icon_path");
    const char *icon_path=node!=NULL?confc_take_string(node):"icon";
    if(icon_path==NULL||icon_path[0]=='\0'){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     _("theme_set: icon_path must be a non-empty string"));
        goto fail;
    }
    tmp.icon_path=icon_path[0]=='/'?theme_dup_string(icon_path):theme_join_path(dir,icon_path);
    if(tmp.icon_path==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_set: failed to allocate icon path"));
        goto fail;
    }

    if(!theme_check_sizes(&tmp)||!theme_load_slices(&tmp,dir)){
        goto fail;
    }

    node=theme_find(&tmp.config,"default");
    tmp.now_slice=node==NULL?&tmp.slices[0]:
        theme_find_slice(tmp.slices,tmp.slice_size,confc_take_string(node));
    tmp.default_slice=tmp.now_slice;
    if(tmp.now_slice==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     _("theme_set: default must name a configured slice"));
        goto fail;
    }

    if(!theme_load_text_sizes(&tmp)||!theme_load_fonts(&tmp)){
        goto fail;
    }

    free(dir);
    theme_release_icon_cache();
    theme_free(&theme);
    theme=tmp;
    sdlgui_i18n_init();
    theme_select_system();

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                _("theme_set: loaded theme %s from %s (%zu slices, %zu fonts)"),
                theme.name,file,theme.slice_size,theme.font_size);
    return;

fail:
    free(dir);
    theme_free(&tmp);
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                 _("theme_set: %s failed validation; keeping the current theme"),file);
}

static void theme_system_colors(void){
    unsigned *colors=theme.system_colors;
    memset(colors,0,sizeof(theme.system_colors));
    if(!theme.system_cover){
        return;
    }
#ifdef _WIN32
    /* 传统系统背景色在深色模式下仍为白色，仅在亮色模式或高对比度下采用。 */
    HIGHCONTRASTW contrast={.cbSize=sizeof(contrast)};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(contrast),&contrast,0);
    int keys[]={COLOR_BTNFACE,COLOR_WINDOW,COLOR_HIGHLIGHT,COLOR_HOTLIGHT};
    int first=SDL_GetSystemTheme()==SDL_SYSTEM_THEME_DARK&&!(contrast.dwFlags&HCF_HIGHCONTRASTON)?2:0;
    for(int i=first;i<4;i++){
        DWORD c=GetSysColor(keys[i]);
        colors[i]=((unsigned)GetRValue(c)<<24)|(GetGValue(c)<<16)|(GetBValue(c)<<8)|255u;
    }
    DWORD accent;
    BOOL opaque;
    if(!(contrast.dwFlags&HCF_HIGHCONTRASTON)&&SUCCEEDED(DwmGetColorizationColor(&accent,&opaque))){
        colors[2]=(accent<<8)|255u;
    }
#elif defined(__linux__)
    const char *dir=SDL_getenv("XDG_CONFIG_HOME");
    char *path=theme_join_path(dir&&*dir?dir:SDL_GetUserFolder(SDL_FOLDER_HOME),
        dir&&*dir?"kdeglobals":".config/kdeglobals");
    FILE *file=path!=NULL?fopen(path,"r"):NULL;
    free(path);
    if(file==NULL){
        return;
    }
    const char *groups[]={"[Colors:Window]","[Colors:View]","[Colors:Selection]","[Colors:Window]"};
    char line[512];
    char group[512]="";
    while(fgets(line,sizeof(line),file)){
        if(line[0]=='['){
            line[strcspn(line,"\r\n")]='\0';
            SDL_strlcpy(group,line,sizeof(group));
            continue;
        }
        unsigned r,g,b;
        char key[64];
        if(sscanf(line,"%63[^=]=%u,%u,%u",key,&r,&g,&b)!=4||r>255||g>255||b>255){
            continue;
        }
        for(int i=0;i<4;i++){
            if(strcmp(group,groups[i])==0&&strcmp(key,i==3?"ForegroundLink":"BackgroundNormal")==0){
                colors[i]=(r<<24)|(g<<16)|(b<<8)|255u;
            }
        }
    }
    fclose(file);
#endif
}

#ifdef _WIN32
#include "theme_win32.h"
#else
static void theme_update_frame(void){}
#endif

void theme_apply_preferences(const char *name,int cover){
    theme.system_cover=cover;
    theme.fixed_slice=name!=NULL;
    theme.now_slice=theme.default_slice;
    if(name==NULL){
        theme_select_system();
    }else{
        theme_system_colors();
        if(!theme_select_slice(name)){
            theme_update_frame();
        }
    }
}

int theme_select_slice(const char *name){
    theme_slice_t *slice=theme.slices!=NULL?
        theme_find_slice(theme.slices,theme.slice_size,name):
        theme_find_slice(builtin_slices,sizeof(builtin_slices)/sizeof(builtin_slices[0]),name);
    if(slice==NULL){
        return 0;
    }
    theme.now_slice=slice;
    theme_update_frame();
    return 1;
}

int theme_select_system(void){
    theme_system_colors();
    if(!theme.fixed_slice){
        SDL_SystemTheme mode=SDL_GetSystemTheme();
        if(mode==SDL_SYSTEM_THEME_DARK&&theme_select_slice(theme.legacy?"Dark":"dark")){
            return 1;
        }
        if(mode==SDL_SYSTEM_THEME_LIGHT&&theme_select_slice(theme.legacy?"Bright":"light")){
            return 1;
        }
        theme.now_slice=theme.default_slice;
    }
    theme_update_frame();
    return 0;
}

static theme_slice_t *theme_current_slice(void){
    return theme.now_slice!=NULL?theme.now_slice:&builtin_slices[0];
}

static int theme_read_array_color(theme_slice_t *slice,const char *key,size_t index,unsigned *out){
    confc_type_t *node=theme_find(&slice->config,key);
    if(node==NULL){
        return 0;
    }
    confc_array_t *array=(confc_array_t *)node;
    return theme_read_color(array->items[theme_index(index,array->size)],out);
}

unsigned theme_color_or(const char *key,unsigned fallback){
    if(key==NULL){
        return fallback;
    }

    theme_slice_t *slice=theme_current_slice();
    unsigned color;
    if(theme.system_cover&&strncmp(key,"color.",6)==0&&key[6]>='0'&&key[6]<='3'&&key[7]=='\0'){
        color=theme.system_colors[key[6]-'0'];
        if(color!=0){
            return color;
        }
    }
    if(!theme.legacy&&theme_read_color(theme_find(&slice->config,key),&color)){
        return color;
    }
    for(size_t i=0;i<sizeof(theme_color_rules)/sizeof(theme_color_rules[0]);i++){
        const theme_color_rule_t *rule=&theme_color_rules[i];
        if(strcmp(key,rule->key)!=0){
            continue;
        }
        if(theme.slices!=NULL&&rule->legacy_index==THEME_COLOR_OPTIONAL){
            return fallback;
        }
        if(theme.slices!=NULL&&rule->legacy_index==THEME_COLOR_DIVIDER){
            if(theme.legacy&&theme_read_color(theme_find(&slice->config,"divider_color"),&color)){
                return color;
            }
            return theme_get_color("color.1");
        }
        if(rule->legacy_index>=0&&(theme.legacy||strncmp(key,"color.",6)==0)&&
            theme_read_array_color(slice,"color",(size_t)rule->legacy_index,&color)){
            return color;
        }
        return slice->dark?rule->dark:rule->light;
    }
    return fallback;
}

unsigned theme_get_color(const char *key){
    return theme_color_or(key,0);
}

unsigned theme_get_text_color(theme_text_t index){
    theme_slice_t *slice=theme_current_slice();
    unsigned color;
    if(theme_read_array_color(slice,theme.legacy?"text_color":"text",(size_t)index,&color)){
        return color;
    }
    return builtin_text_colors[slice->dark][theme_index((size_t)index,3)];
}

static const theme_number_rule_t *theme_number_rule(const char *key){
    for(size_t i=0;i<sizeof(theme_number_rules)/sizeof(theme_number_rules[0]);i++){
        if(strcmp(key,theme_number_rules[i].key)==0){
            return &theme_number_rules[i];
        }
    }
    return NULL;
}

static double theme_get_number(const char *key){
    if(key==NULL){
        return 0.0;
    }
    const theme_number_rule_t *rule=theme.legacy?theme_number_rule(key):NULL;
    const char *lookup=rule!=NULL?rule->legacy_key:key;
    double value;
    if(theme_read_number(theme_find(&theme.config,lookup),&value)){
        return value;
    }
    if(rule==NULL){
        rule=theme_number_rule(key);
    }
    return rule!=NULL?rule->fallback:0.0;
}

float theme_get_size(const char *key){
    double value=theme_get_number(key);
    if(key!=NULL&&strcmp(key,"button.height")==0){
        double item_height=theme_get_number("item_height");
        if(value>item_height){
            value=item_height;
        }
    }
    return value>=-(double)FLT_MAX&&value<=(double)FLT_MAX?(float)value:0.0f;
}

unsigned long theme_get_time(const char *key){
    double value=theme_get_number(key);
    return value>=1.0&&value<(double)ULONG_MAX?(unsigned long)value:0;
}

const char *theme_get_font(theme_text_t index){
    if(theme.fonts!=NULL){
        return theme.fonts[theme_index((size_t)index,theme.font_size)];
    }
    return builtin_font_names[theme_index((size_t)index,sizeof(builtin_font_names)/sizeof(builtin_font_names[0]))];
}

float theme_get_text_size(theme_text_t index){
    return theme_text_size(&theme,(size_t)index);
}

/* lost 图标是占位图，统一乘上当前文字色，深色/浅色主题都能看清。
 * 主题自带的 lost.svg/lost.png 也走这里；其他图标保持原色。 */
static void theme_tint_icon(SDL_Texture *texture){
    if(texture==NULL){
        return;
    }
    unsigned color=theme_get_text_color(TEXT_CONTEXT);
    SDL_SetTextureColorMod(texture,
                           (Uint8)((color>>24)&0xFF),
                           (Uint8)((color>>16)&0xFF),
                           (Uint8)((color>>8)&0xFF));
    SDL_SetTextureAlphaMod(texture,(Uint8)(color&0xFF));
}

void theme_quit(void){
    theme_release_icon_cache();
    theme_free(&theme);
    if(builtin_lost_texture!=NULL){
        SDL_DestroyTexture(builtin_lost_texture);
        builtin_lost_texture=NULL;
    }
    theme_release_font_cache();
}


static TTF_Font *theme_open_font_file(const char *name,const char *path,int index,float ptsize){
    if(path==NULL){
        return NULL;
    }

    SDL_PropertiesID props=SDL_CreateProperties();
    if(props==0){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_create_font: failed to create font properties: %s"),SDL_GetError());
        return NULL;
    }

    TTF_Font *font=NULL;
    if(SDL_SetStringProperty(props,TTF_PROP_FONT_CREATE_FILENAME_STRING,path)&&
       SDL_SetFloatProperty(props,TTF_PROP_FONT_CREATE_SIZE_FLOAT,ptsize)&&
       SDL_SetNumberProperty(props,TTF_PROP_FONT_CREATE_FACE_NUMBER,(Sint64)index)){
        font=TTF_OpenFontWithProperties(props);
    }else{
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_create_font: failed to set font properties: %s"),SDL_GetError());
    }
    SDL_DestroyProperties(props);

    if(font==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_create_font: failed to open font %s (index %d): %s"),path,index,SDL_GetError());
    }else{
        TTF_SetFontHinting(font,TTF_HINTING_MONO);
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,_("theme_create_font: %s -> %s (index %d, %.0f px)"),name,path,index,ptsize);
    }
    return font;
}

/* 通过平台字体后端解析字体名，返回新字体以及解析出的路径/index（路径由调用方释放）。
 * ptsize 是物理像素尺寸（调用方已经乘过 UI 缩放）。 */
static TTF_Font *theme_create_font(const char *name,float ptsize,char **path_out,int *index_out){
    if(path_out!=NULL){
        *path_out=NULL;
    }
    if(index_out!=NULL){
        *index_out=0;
    }
    if(name==NULL||name[0]=='\0'){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_create_font: font name must not be empty"));
        return NULL;
    }
    if(!TTF_WasInit()){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_create_font: TTF is not initialized"));
        return NULL;
    }

    /* 把 "字体族[:style=...]" 解析成具体字体文件：macOS 走 CoreText，其他平台走 fontconfig */
    int index=0;
    char *path=sdlgui_font_lookup(name,&index);
    if(path==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_create_font: could not find font %s"),name);
        return NULL;
    }

    TTF_Font *font=theme_open_font_file(name,path,index,ptsize);
    if(font==NULL){
        free(path);
        return NULL;
    }

    if(path_out!=NULL){
        *path_out=path;
    }else{
        free(path);
    }
    if(index_out!=NULL){
        *index_out=index;
    }
    return font;
}

typedef struct {
    char *name;    /* NULL 表示内嵌字体 */
    float ptsize;  /* 逻辑字号，缓存键 */

    char *path;    /* 平台字体后端解析出的字体文件；内嵌/回退字体为 NULL */
    int index;     /* .ttc/.otc 的 face index */
    TTF_Font *font;
}font_pair;

static darray_t(font_pair) font_cache;

/* NULL 字体名排在最前，其余按字符串比较 */
static int theme_font_cache_name_cmp(const char *a,const char *b){
    if(a==NULL){
        return b==NULL?0:-1;
    }
    if(b==NULL){
        return 1;
    }
    return strcmp(a,b);
}

static int theme_font_pair_cmp(const font_pair *a,const font_pair *b){
    int name_cmp=theme_font_cache_name_cmp(a->name,b->name);
    if(name_cmp!=0){
        return name_cmp;
    }
    if(a->ptsize<b->ptsize){
        return -1;
    }
    if(a->ptsize>b->ptsize){
        return 1;
    }
    return 0;
}

/* 缓存按 (name, ptsize) 升序排列，返回第一个不小于 key 的位置 */
static size_t theme_font_cache_lower_bound(const font_pair *key){
    size_t lo=0;
    size_t hi=font_cache.size;
    while(lo<hi){
        size_t mid=lo+(hi-lo)/2;
        if(theme_font_pair_cmp(&font_cache.arr[mid],key)<0){
            lo=mid+1;
        }else{
            hi=mid;
        }
    }
    return lo;
}

/* 精确查找 (name, ptsize) */
static font_pair *theme_font_cache_find(const char *name,float ptsize){
    font_pair key={.name=(char *)name,.ptsize=ptsize};
    size_t i=theme_font_cache_lower_bound(&key);
    if(i<font_cache.size&&theme_font_pair_cmp(&font_cache.arr[i],&key)==0){
        return &font_cache.arr[i];
    }
    return NULL;
}

/* 查找同名且已经记录文件路径的项，用于换字号时跳过字体查找 */
static font_pair *theme_font_cache_find_named(const char *name){
    font_pair key={.name=(char *)name,.ptsize=0.0f};
    size_t i=theme_font_cache_lower_bound(&key);
    while(i<font_cache.size&&theme_font_cache_name_cmp(font_cache.arr[i].name,name)==0){
        if(font_cache.arr[i].path!=NULL){
            return &font_cache.arr[i];
        }
        i++;
    }
    return NULL;
}

/* 二分插入，保持缓存按 (name, ptsize) 有序 */
static int theme_font_cache_insert(font_pair *entry){
    font_pair key={.name=entry->name,.ptsize=entry->ptsize};
    size_t pos=theme_font_cache_lower_bound(&key);
    return da_add_loc(sizeof(*entry),&font_cache,entry,pos);
}

/* 关闭缓存里的所有字体；必须在 TTF_Quit() 之前调用 */
static void theme_release_font_cache(void){
    for(size_t i=0;i<font_cache.size;i++){
        if(font_cache.arr[i].font!=NULL){
            TTF_CloseFont(font_cache.arr[i].font);
        }
        free(font_cache.arr[i].name);
        free(font_cache.arr[i].path);
    }
    da_clear(&font_cache);
}

TTF_Font *theme_obtain_font(const char *name,float ptsize){
    if(name!=NULL&&name[0]=='\0'){
        name=NULL;
    }
    if(!isfinite(ptsize)||ptsize<=0.0f){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_obtain_font: invalid point size %.1f"),(double)ptsize);
        return NULL;
    }

    font_pair *hit=theme_font_cache_find(name,ptsize);
    if(hit!=NULL){
        return hit->font;
    }

    /* 缓存键用逻辑字号；实际栅格化按 Retina 缩放放大 */
    float pixel_size=ptsize*sdlgui_get_scale();

    TTF_Font *font=NULL;
    char *path=NULL;
    int index=0;

    /* 同名不同字号：已有文件路径就直接按路径打开，不再查字体后端 */
    font_pair *named=(name!=NULL)?theme_font_cache_find_named(name):NULL;
    if(named!=NULL){
        font=theme_open_font_file(name,named->path,named->index,pixel_size);
        if(font!=NULL){
            path=theme_dup_string(named->path);
            index=named->index;
            if(path==NULL){
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_obtain_font: failed to copy font path"));
                TTF_CloseFont(font);
                return NULL;
            }
        }
    }

    /* 没有记录过路径时才走字体后端 */
    if(font==NULL&&name!=NULL&&named==NULL){
        font=theme_create_font(name,pixel_size,&path,&index);
    }

    if(font==NULL){
        font=theme_create_embedded_font(pixel_size);
        if(font==NULL){
            free(path);
            return NULL;
        }
        if(name!=NULL){
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        _("theme_obtain_font: font %s not found; using the embedded font"),name);
        }
        free(path);
        path=NULL;
        index=0;
    }

    char *name_copy=theme_dup_string(name);
    if(name!=NULL&&name_copy==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_obtain_font: failed to copy font name"));
        free(path);
        TTF_CloseFont(font);
        return NULL;
    }

    font_pair entry={
        .name=name_copy,
        .ptsize=ptsize,
        .path=path,
        .index=index,
        .font=font
    };
    if(theme_font_cache_insert(&entry)!=0){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_obtain_font: failed to grow the font cache"));
        free(entry.name);
        free(entry.path);
        TTF_CloseFont(entry.font);
        return NULL;
    }
    return font;
}


/* ---- 图标 ---- */

/* 内置 lost 图标的 RGBA 数据 -> surface；数据是静态的，surface 不拥有像素 */
static SDL_Surface *theme_builtin_lost_surface(void){
    if(pacman_lost_icon_w<=0||pacman_lost_icon_h<=0){
        return NULL;
    }
    size_t expected=(size_t)pacman_lost_icon_w*(size_t)pacman_lost_icon_h*4u;
    if(pacman_lost_icon_len<expected){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     _("theme: built-in lost icon has %zu bytes, expected %zu"),
                     pacman_lost_icon_len,expected);
        return NULL;
    }
    return SDL_CreateSurfaceFrom(pacman_lost_icon_w,pacman_lost_icon_h,
                                 SDL_PIXELFORMAT_RGBA32,(void *)pacman_lost_icon,
                                 pacman_lost_icon_w*4);
}

static SDL_Texture *theme_texture_from_surface(SDL_Surface *surface){
    if(surface==NULL){
        return NULL;
    }

    SDL_Renderer *icon_renderer=sdlgui_get_renderer();
    if(icon_renderer==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_obtain_icon: renderer is not available"));
        SDL_DestroySurface(surface);
        return NULL;
    }

    SDL_Texture *texture=SDL_CreateTextureFromSurface(icon_renderer,surface);
    SDL_DestroySurface(surface);
    if(texture==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     _("theme_obtain_icon: SDL_CreateTextureFromSurface failed: %s"),SDL_GetError());
        return NULL;
    }
    /* SVG/PNG 主题图标会缩放到不同控件尺寸，线性采样避免最近邻闪烁。 */
    SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_LINEAR);
    SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);
    return texture;
}

static int theme_create_builtin_lost(void){
    if(builtin_lost_texture!=NULL){
        return 1;
    }
    builtin_lost_texture=theme_texture_from_surface(theme_builtin_lost_surface());
    if(builtin_lost_texture==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     _("theme_init: failed to create the built-in lost icon"));
        return 0;
    }
    SDL_SetTextureScaleMode(builtin_lost_texture,SDL_SCALEMODE_NEAREST);
    return 1;
}

typedef struct {
    char *file;
    float size;          /* 逻辑边长，缓存键 */
    char *path;          /* 实际加载的 SVG/PNG；回退到 lost 时为 NULL */
    SDL_Texture *texture;
    unsigned owns_texture:1;
}icon_pair_t;

static darray_t(icon_pair_t) icon_cache;

static int theme_icon_pair_cmp(const icon_pair_t *a,const icon_pair_t *b){
    int file_cmp=strcmp(a->file,b->file);
    if(file_cmp!=0){
        return file_cmp;
    }
    if(a->size<b->size){
        return -1;
    }
    if(a->size>b->size){
        return 1;
    }
    return 0;
}

/* 缓存按 (file, size) 升序排列，返回第一个不小于 key 的位置 */
static size_t theme_icon_cache_lower_bound(const icon_pair_t *key){
    size_t lo=0;
    size_t hi=icon_cache.size;
    while(lo<hi){
        size_t mid=lo+(hi-lo)/2;
        if(theme_icon_pair_cmp(&icon_cache.arr[mid],key)<0){
            lo=mid+1;
        }else{
            hi=mid;
        }
    }
    return lo;
}

static icon_pair_t *theme_icon_cache_find(const char *file,float size){
    icon_pair_t key={.file=(char *)file,.size=size};
    size_t pos=theme_icon_cache_lower_bound(&key);
    if(pos<icon_cache.size&&theme_icon_pair_cmp(&icon_cache.arr[pos],&key)==0){
        return &icon_cache.arr[pos];
    }
    return NULL;
}

static int theme_icon_cache_insert(icon_pair_t *entry){
    icon_pair_t key={.file=entry->file,.size=entry->size};
    return da_add_loc(sizeof(*entry),&icon_cache,entry,theme_icon_cache_lower_bound(&key));
}

static void theme_release_icon_cache(void){
    for(size_t i=0;i<icon_cache.size;i++){
        icon_pair_t *entry=&icon_cache.arr[i];
        if(entry->owns_texture&&entry->texture!=NULL){
            SDL_DestroyTexture(entry->texture);
        }
        free(entry->file);
        free(entry->path);
    }
    da_clear(&icon_cache);
}

static int theme_ends_with(const char *name,const char *extension){
    size_t name_size=strlen(name);
    size_t ext_size=strlen(extension);
    if(name_size<ext_size){
        return 0;
    }
    return SDL_strcasecmp(name+name_size-ext_size,extension)==0;
}

static char *theme_icon_filename(const char *name,const char *extension){
    size_t name_size=strlen(name);
    size_t ext_size=strlen(extension);
    char *filename=malloc(name_size+ext_size+1);
    if(filename!=NULL){
        memcpy(filename,name,name_size);
        memcpy(filename+name_size,extension,ext_size+1);
    }
    return filename;
}

/* 按请求的物理边长加载图标：SVG 直接按尺寸栅格化，PNG 缩放到同一尺寸。 */
static SDL_Surface *theme_load_icon_surface(const char *file,int size){
    if(theme_ends_with(file,".svg")){
        SDL_IOStream *io=SDL_IOFromFile(file,"rb");
        if(io==NULL){
            SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION,
                         _("theme_obtain_icon: cannot open %s: %s"),file,SDL_GetError());
            return NULL;
        }
        SDL_Surface *surface=IMG_LoadSizedSVG_IO(io,size,size);
        SDL_CloseIO(io);
        if(surface==NULL){
            SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION,
                         _("theme_obtain_icon: cannot load %s: %s"),file,SDL_GetError());
        }
        return surface;
    }

    SDL_Surface *surface=IMG_Load(file);
    if(surface==NULL){
        SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION,
                     _("theme_obtain_icon: cannot load %s: %s"),file,SDL_GetError());
        return NULL;
    }
    if(surface->w==size&&surface->h==size){
        return surface;
    }
    SDL_Surface *scaled=SDL_ScaleSurface(surface,size,size,SDL_SCALEMODE_LINEAR);
    SDL_DestroySurface(surface);
    return scaled;
}

/* 查找并加载主题图标：无扩展名时 SVG 优先，PNG 作为兼容回退。
 * 带目录的路径直接使用，否则相对主题的 icon_path 解析。 */
static SDL_Texture *theme_load_icon(const char *file,int pixel_size,char **path_out){
    *path_out=NULL;
    int has_dir=file[0]=='/'||strchr(file,'/')!=NULL;
    if(!has_dir&&theme.icon_path==NULL){
        return NULL;
    }

    int explicit_extension=theme_ends_with(file,".svg")||theme_ends_with(file,".png");
    const char *extensions[]={".svg",".png"};
    size_t count=explicit_extension?1:2;
    for(size_t i=0;i<count;i++){
        char *filename=explicit_extension?theme_dup_string(file):
            theme_icon_filename(file,extensions[i]);
        if(filename==NULL){
            continue;
        }
        char *path=has_dir?filename:theme_join_path(theme.icon_path,filename);
        if(path!=filename){
            free(filename);
        }
        if(path==NULL){
            continue;
        }

        SDL_Surface *surface=theme_load_icon_surface(path,pixel_size);
        if(surface!=NULL){
            SDL_Texture *texture=theme_texture_from_surface(surface);
            if(texture!=NULL){
                *path_out=path;
                return texture;
            }
        }
        free(path);
    }
    return NULL;
}

/* 取路径的文件名部分（不含目录），用于识别旋钮图标。 */
static const char *theme_icon_basename(const char *file){
    const char *slash=strrchr(file,'/');
    return slash!=NULL?slash+1:file;
}

static int theme_icon_file_is_knob(const char *file){
    const char *base=theme_icon_basename(file);
    size_t size=strlen(base);
    if(theme_ends_with(base,".svg")||theme_ends_with(base,".png")){
        size-=4;
    }
    return size==4&&strncmp(base,"knob",4)==0;
}

/* 除真实旋钮外，主题图标都跟随文字色；旋钮缺失而回退到 lost 时也要着色。 */
static void theme_tint_obtained_icon(const char *file,const char *path,SDL_Texture *texture){
    if(texture!=NULL&&(!theme_icon_file_is_knob(file)||path==NULL)){
        theme_tint_icon(texture);
    }
}

SDL_Texture *theme_obtain_icon(const char *file,float size){
    if(file==NULL||file[0]=='\0'){
        file="lost";
    }
    if(!isfinite(size)||size<=0.0f){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_obtain_icon: invalid icon size %.1f"),(double)size);
        return NULL;
    }

    icon_pair_t *hit=theme_icon_cache_find(file,size);
    if(hit!=NULL){
        theme_tint_obtained_icon(file,hit->path,hit->texture);
        return hit->texture;
    }

    /* 缓存键用逻辑尺寸；实际栅格化按 Retina 缩放放大 */
    float pixel_size=SDL_ceilf(size*sdlgui_get_scale());
    if(pixel_size<1.0f){
        pixel_size=1.0f;
    }

    char *path=NULL;
    SDL_Texture *texture=theme_load_icon(file,(int)pixel_size,&path);
    unsigned owns_texture=texture!=NULL;
    if(texture==NULL){
        if(!theme_create_builtin_lost()){
            free(path);
            return NULL;
        }
        texture=builtin_lost_texture;
        if(!theme_icon_file_is_knob(file)){
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        _("theme_obtain_icon: icon %s not found; using the embedded lost icon"),file);
        }
    }

    char *file_copy=theme_dup_string(file);
    if(file_copy==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_obtain_icon: failed to copy icon file"));
        free(path);
        if(owns_texture){
            SDL_DestroyTexture(texture);
        }
        return NULL;
    }

    icon_pair_t entry={
        .file=file_copy,
        .size=size,
        .path=path,
        .texture=texture,
        .owns_texture=owns_texture
    };
    if(theme_icon_cache_insert(&entry)!=0){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_obtain_icon: failed to grow the icon cache"));
        free(entry.file);
        free(entry.path);
        if(entry.owns_texture){
            SDL_DestroyTexture(entry.texture);
        }
        return NULL;
    }
    theme_tint_obtained_icon(file,entry.path,entry.texture);
    return texture;
}
