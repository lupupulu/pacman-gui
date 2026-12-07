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
#include <stdlib.h>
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
    size_t slice_size;

    char **fonts;
    size_t font_size;
    confc_array_t *text_sizes;   /* 借用主配置的字号数组 */

    char *icon_path;
    SDL_Texture **icons;
    size_t icon_size;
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
static const unsigned builtin_text_size[]={20,14,13};
static const char *const builtin_font_names[]={"sans-serif","sans-serif","sans-serif"};

enum {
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
    {.key="color.0",.legacy_index=0,.light=0xEFF0F1FF,.dark=0x2A2E32FF},
    {.key="color.1",.legacy_index=1,.light=0xFFFFFFFF,.dark=0x1B1E20FF},
    {.key="color.2",.legacy_index=2,.light=0x3DAEE9FF,.dark=0x3DAEE9FF},
    {.key="color.3",.legacy_index=THEME_COLOR_DIVIDER,.light=0xD5D8DCFF,.dark=0x454A4FFF},
    {.key="button.normal",.legacy_index=2,.light=0xFCFCFCFF,.dark=0x292C30FF},
    {.key="button.confirm",.legacy_index=3,.light=0xA3D4FAFF,.dark=0x1E5774FF},
    {.key="button.highlight",.legacy_index=4,.light=0xD6ECF8FF,.dark=0x2D4655FF},
    {.key="switch.off",.legacy_index=5,.light=0x707D8AFF,.dark=0x545C65FF},
    {.key="switch.on",.legacy_index=6,.light=0x2980B9FF,.dark=0x1D99F3FF},
    {.key="slider.normal",.legacy_index=7,.light=0x898B8DFF,.dark=0x8E9091FF},
    {.key="slider.highlight",.legacy_index=8,.light=0x2980B9FF,.dark=0x3DAEE9FF},
    {.key="button.border",.legacy_index=THEME_COLOR_OPTIONAL,.light=0xB7BDC3FF,.dark=0x60666CFF},
    {.key="input.focus_border",.legacy_index=THEME_COLOR_OPTIONAL,.light=0x2980B9FF,.dark=0x3DAEE9FF},
    {.key="selector.track",.legacy_index=THEME_COLOR_OPTIONAL,.light=0xEFF0F1FF,.dark=0x2A2E32FF},
    {.key="selector.selected",.legacy_index=THEME_COLOR_OPTIONAL,.light=0xC4E3F5FF,.dark=0x204C63FF},
    {.key="sidebar.hover",.legacy_index=THEME_COLOR_OPTIONAL,.light=0xE3E7EAFF,.dark=0x353C42FF},
    {.key="sidebar.selected",.legacy_index=THEME_COLOR_OPTIONAL,.light=0xD1E8F6FF,.dark=0x204C63FF},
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
    {.key="button.rrect",.legacy_key="rect_round_corner",.fallback=3.0,.kind=THEME_RADIUS},
    {.key="switch.width",.legacy_key="switch_width",.fallback=44.0,.kind=THEME_SIZE},
    {.key="switch.icon_height",.legacy_key="switch_icon_height",.fallback=20.0,.kind=THEME_NONNEGATIVE_SIZE},
    {.key="switch.animation_time",.legacy_key="switch_animation_time",.fallback=150.0,.kind=THEME_TIME},
    {.key="switch.rrect",.legacy_key=NULL,.fallback=-1.0,.kind=THEME_RADIUS},
    {.key="selector.item_width",.legacy_key="selector_item_width",.fallback=80.0,.kind=THEME_SIZE},
    {.key="selector.rrect",.legacy_key=NULL,.fallback=3.0,.kind=THEME_RADIUS},
    {.key="sidebar.width",.legacy_key=NULL,.fallback=192.0,.kind=THEME_SIZE},
    {.key="slider.width",.legacy_key="slider_width",.fallback=6.0,.kind=THEME_SIZE},
    {.key="slider.least_height",.legacy_key="slider_least_height",.fallback=32.0,.kind=THEME_NONNEGATIVE_SIZE},
    {.key="slider.animation_time",.legacy_key="slider_animation_time",.fallback=200.0,.kind=THEME_TIME},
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

typedef struct {
    char *name;          /* 规则名；icon_rules 按 name 升序排列 */
    unsigned long index;
}icon_pair_t;

static const icon_pair_t icon_default_rules[]={
    {.name="lost",.index=ICON_LOST},
    {.name="knob",.index=ICON_KNOB},
    {.name="settings",.index=ICON_SETTINGS},
    {.name="package",.index=ICON_PACKAGE},
    {.name="installed",.index=ICON_INSTALLED},
    {.name="install",.index=ICON_INSTALL},
    {.name="update",.index=ICON_UPDATE},
    {.name="delete",.index=ICON_DELETE},
    {.name="warning",.index=ICON_WARNING}
};

static darray_t(icon_pair_t) icon_rules;
static size_t icon_index_max=0;       /* 下一个可分配的图标下标 */
static SDL_Texture *builtin_lost_texture=NULL;

static void theme_free(theme_t *th);
static void release_font_cache(void);
static void release_icon_rules(void);
static void theme_load_icons(void);
static int theme_ensure_icon_slots(void);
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

/* 图标名补 .png 后缀；已经带 .png（大小写不敏感）就不重复添加 */
static int theme_ends_with_png(const char *name){
    size_t size=strlen(name);
    if(size<4){
        return 0;
    }
    return name[size-4]=='.' &&
           (name[size-3]=='p'||name[size-3]=='P') &&
           (name[size-2]=='n'||name[size-2]=='N') &&
           (name[size-1]=='g'||name[size-1]=='G');
}

static char *theme_icon_filename(const char *name){
    if(name==NULL||name[0]=='\0'){
        return NULL;
    }
    if(theme_ends_with_png(name)){
        return theme_dup_string(name);
    }
    size_t size=strlen(name);
    char *filename=malloc(size+sizeof(".png"));
    if(filename!=NULL){
        memcpy(filename,name,size);
        memcpy(filename+size,".png",sizeof(".png"));
    }
    return filename;
}

/* 按指定像素尺寸打开内嵌字体，失败返回 NULL */
static TTF_Font *create_embedded_font(float ptsize){
    if(!TTF_WasInit()){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("create_embedded_font: TTF is not initialized"));
        return NULL;
    }
    SDL_IOStream *io=SDL_IOFromConstMem(pacman_pixel_ttf,pacman_pixel_ttf_len);
    if(io==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("create_embedded_font: SDL_IOFromConstMem failed: %s"),SDL_GetError());
        return NULL;
    }
    TTF_Font *font=TTF_OpenFontIO(io,true,ptsize);
    if(font==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("create_embedded_font: TTF_OpenFontIO(%.0f) failed: %s"),ptsize,SDL_GetError());
    }else{
        TTF_SetFontHinting(font,TTF_HINTING_MONO);
    }
    return font;
}


/* 预热默认主题要用的内嵌字体；实际加载统一走 obtain_font() */
int theme_load_default_font(void){
    float ptsize=get_text_size(TEXT_TITLE);
    if(obtain_font(NULL,ptsize)==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to obtain the embedded default font at %.0f pt"),ptsize);
        return 0;
    }
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,_("Loaded embedded default font at %.0f pt"),ptsize);
    return 1;
}

/* 统一的主题初始化：字体 + icon_default_rules。
 * 调用前 renderer 必须已经创建；icon_rules 会先清空再按默认规则建立。 */
int theme_init(void){
    theme_free(&theme);
    release_icon_rules();
    icon_index_max=0;

    for(size_t i=0;i<sizeof(icon_default_rules)/sizeof(icon_default_rules[0]);i++){
        if(add_icon_rule(icon_default_rules[i].name,(long)icon_default_rules[i].index)<0){
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         _("theme_init: failed to add default icon rule %s"),
                         icon_default_rules[i].name);
            return 0;
        }
    }

    if(!theme_load_default_font()){
        return 0;
    }

    /* 内建主题也把所有字号预热，卡片首次出现时不再现场加载字体。 */
    for(size_t i=0;i<sizeof(builtin_text_size)/sizeof(builtin_text_size[0]);i++){
        for(size_t j=0;j<sizeof(builtin_font_names)/sizeof(builtin_font_names[0]);j++){
            obtain_font(builtin_font_names[j],(float)builtin_text_size[i]);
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
    for(size_t i=0;i<th->icon_size;i++){
        if(th->icons[i]!=NULL){
            SDL_DestroyTexture(th->icons[i]);
        }
    }
    free(th->fonts);
    free(th->icons);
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
    long value=confc_take_integer(node);
    if(value<0||(unsigned long)value>0xFFFFFFFFUL){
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
            (rule->kind==THEME_TIME&&(value<1.0||value>=(double)ULONG_MAX))||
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
        const char *family=fonts!=NULL?confc_take_string(fonts->items[i]):get_font((theme_text_t)i);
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
                if(obtain_font(family,theme_text_size(th,j))==NULL){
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
    char *found=confc_find_path(path,file);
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
    if(tmp.now_slice==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     _("theme_set: default must name a configured slice"));
        goto fail;
    }

    if(!theme_load_text_sizes(&tmp)||!theme_load_fonts(&tmp)){
        goto fail;
    }

    size_t icon_count=icon_index_max>0?icon_index_max:1;
    tmp.icons=calloc(icon_count,sizeof(*tmp.icons));
    if(tmp.icons==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme_set: failed to allocate icon slots"));
        goto fail;
    }
    tmp.icon_size=icon_count;

    free(dir);
    theme_free(&theme);
    theme=tmp;
    theme_load_icons();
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

int theme_select_slice(const char *name){
    theme_slice_t *slice=theme.slices!=NULL?
        theme_find_slice(theme.slices,theme.slice_size,name):
        theme_find_slice(builtin_slices,sizeof(builtin_slices)/sizeof(builtin_slices[0]),name);
    if(slice==NULL){
        return 0;
    }
    theme.now_slice=slice;
    return 1;
}

int theme_select_system(void){
    SDL_SystemTheme system_theme=SDL_GetSystemTheme();
    if(system_theme==SDL_SYSTEM_THEME_DARK){
        return theme_select_slice(theme.legacy?"Dark":"dark");
    }
    if(system_theme==SDL_SYSTEM_THEME_LIGHT){
        return theme_select_slice(theme.legacy?"Bright":"light");
    }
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
            return get_color("color.1");
        }
        if(rule->legacy_index>=0&&(theme.legacy||strncmp(key,"color.",6)==0)&&
            theme_read_array_color(slice,"color",(size_t)rule->legacy_index,&color)){
            return color;
        }
        return slice->dark?rule->dark:rule->light;
    }
    return fallback;
}

unsigned get_color(const char *key){
    return theme_color_or(key,0);
}

unsigned get_text_color(theme_text_t index){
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

float get_theme_size(const char *key){
    double value=theme_get_number(key);
    if(key!=NULL&&strcmp(key,"button.height")==0){
        double item_height=theme_get_number("item_height");
        if(value>item_height){
            value=item_height;
        }
    }
    return value>=-(double)FLT_MAX&&value<=(double)FLT_MAX?(float)value:0.0f;
}

unsigned long get_theme_time(const char *key){
    double value=theme_get_number(key);
    return value>=1.0&&value<(double)ULONG_MAX?(unsigned long)value:0;
}

const char *get_font(theme_text_t index){
    if(theme.fonts!=NULL){
        return theme.fonts[theme_index((size_t)index,theme.font_size)];
    }
    return builtin_font_names[theme_index((size_t)index,sizeof(builtin_font_names)/sizeof(builtin_font_names[0]))];
}

float get_text_size(theme_text_t index){
    return theme_text_size(&theme,(size_t)index);
}

/* lost 图标是占位图，统一乘上当前文字色，深色/浅色主题都能看清。
 * 主题自带的 lost.png 也走这里；其他图标保持原色。 */
static void theme_tint_icon(SDL_Texture *texture){
    if(texture==NULL){
        return;
    }
    unsigned color=get_text_color(TEXT_CONTEXT);
    SDL_SetTextureColorMod(texture,
                           (Uint8)((color>>24)&0xFF),
                           (Uint8)((color>>16)&0xFF),
                           (Uint8)((color>>8)&0xFF));
    SDL_SetTextureAlphaMod(texture,(Uint8)(color&0xFF));
}

SDL_Texture *get_icon(theme_icon_t index){
    size_t slot=(size_t)index;
    if(theme.name!=NULL&&theme.icons!=NULL&&slot<theme.icon_size&&theme.icons[slot]!=NULL){
        if(index!=ICON_KNOB){
            theme_tint_icon(theme.icons[slot]);
        }
        return theme.icons[slot];
    }

    /* 旋钮只从主题加载，不提供内置或 lost 回退 */
    if(index==ICON_KNOB){
        return NULL;
    }

    /* 外部主题可能自己带了 lost.png，缺失的图标先回退到它 */
    if(theme.name!=NULL&&theme.icons!=NULL&&(size_t)ICON_LOST<theme.icon_size&&
       theme.icons[ICON_LOST]!=NULL){
        theme_tint_icon(theme.icons[ICON_LOST]);
        return theme.icons[ICON_LOST];
    }

    /* 内置主题，或外部主题缺少该图标：回退到编译期内嵌的问号 */
    theme_tint_icon(builtin_lost_texture);
    return builtin_lost_texture;
}

void theme_quit(void){
    theme_free(&theme);
    release_icon_rules();
    if(builtin_lost_texture!=NULL){
        SDL_DestroyTexture(builtin_lost_texture);
        builtin_lost_texture=NULL;
    }
    release_font_cache();
}


static TTF_Font *open_font_file(const char *name,const char *path,int index,float ptsize){
    if(path==NULL){
        return NULL;
    }

    SDL_PropertiesID props=SDL_CreateProperties();
    if(props==0){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("create_font: failed to create font properties: %s"),SDL_GetError());
        return NULL;
    }

    TTF_Font *font=NULL;
    if(SDL_SetStringProperty(props,TTF_PROP_FONT_CREATE_FILENAME_STRING,path)&&
       SDL_SetFloatProperty(props,TTF_PROP_FONT_CREATE_SIZE_FLOAT,ptsize)&&
       SDL_SetNumberProperty(props,TTF_PROP_FONT_CREATE_FACE_NUMBER,(Sint64)index)){
        font=TTF_OpenFontWithProperties(props);
    }else{
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("create_font: failed to set font properties: %s"),SDL_GetError());
    }
    SDL_DestroyProperties(props);

    if(font==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("create_font: failed to open font %s (index %d): %s"),path,index,SDL_GetError());
    }else{
        TTF_SetFontHinting(font,TTF_HINTING_MONO);
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,_("create_font: %s -> %s (index %d, %.0f px)"),name,path,index,ptsize);
    }
    return font;
}

/* 通过平台字体后端解析字体名，返回新字体以及解析出的路径/index（路径由调用方释放）。
 * ptsize 是物理像素尺寸（调用方已经乘过 UI 缩放）。 */
static TTF_Font *create_font(const char *name,float ptsize,char **path_out,int *index_out){
    if(path_out!=NULL){
        *path_out=NULL;
    }
    if(index_out!=NULL){
        *index_out=0;
    }
    if(name==NULL||name[0]=='\0'){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("create_font: font name must not be empty"));
        return NULL;
    }
    if(!TTF_WasInit()){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("create_font: TTF is not initialized"));
        return NULL;
    }

    /* 把 "字体族[:style=...]" 解析成具体字体文件：macOS 走 CoreText，其他平台走 fontconfig */
    int index=0;
    char *path=sdlgui_font_lookup(name,&index);
    if(path==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("create_font: could not find font %s"),name);
        return NULL;
    }

    TTF_Font *font=open_font_file(name,path,index,ptsize);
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
static int font_cache_name_cmp(const char *a,const char *b){
    if(a==NULL){
        return b==NULL?0:-1;
    }
    if(b==NULL){
        return 1;
    }
    return strcmp(a,b);
}

static int font_pair_cmp(const font_pair *a,const font_pair *b){
    int name_cmp=font_cache_name_cmp(a->name,b->name);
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
static size_t font_cache_lower_bound(const font_pair *key){
    size_t lo=0;
    size_t hi=font_cache.size;
    while(lo<hi){
        size_t mid=lo+(hi-lo)/2;
        if(font_pair_cmp(&font_cache.arr[mid],key)<0){
            lo=mid+1;
        }else{
            hi=mid;
        }
    }
    return lo;
}

/* 精确查找 (name, ptsize) */
static font_pair *font_cache_find(const char *name,float ptsize){
    font_pair key={.name=(char *)name,.ptsize=ptsize};
    size_t i=font_cache_lower_bound(&key);
    if(i<font_cache.size&&font_pair_cmp(&font_cache.arr[i],&key)==0){
        return &font_cache.arr[i];
    }
    return NULL;
}

/* 查找同名且已经记录文件路径的项，用于换字号时跳过字体查找 */
static font_pair *font_cache_find_named(const char *name){
    font_pair key={.name=(char *)name,.ptsize=0.0f};
    size_t i=font_cache_lower_bound(&key);
    while(i<font_cache.size&&font_cache_name_cmp(font_cache.arr[i].name,name)==0){
        if(font_cache.arr[i].path!=NULL){
            return &font_cache.arr[i];
        }
        i++;
    }
    return NULL;
}

/* 二分插入，保持缓存按 (name, ptsize) 有序 */
static int font_cache_insert(font_pair *entry){
    font_pair key={.name=entry->name,.ptsize=entry->ptsize};
    size_t pos=font_cache_lower_bound(&key);
    return da_add_loc(sizeof(*entry),&font_cache,entry,pos);
}

/* 关闭缓存里的所有字体；必须在 TTF_Quit() 之前调用 */
static void release_font_cache(void){
    for(size_t i=0;i<font_cache.size;i++){
        if(font_cache.arr[i].font!=NULL){
            TTF_CloseFont(font_cache.arr[i].font);
        }
        free(font_cache.arr[i].name);
        free(font_cache.arr[i].path);
    }
    da_clear(&font_cache);
}

TTF_Font *obtain_font(const char *name,float ptsize){
    if(name!=NULL&&name[0]=='\0'){
        name=NULL;
    }
    if(!isfinite(ptsize)||ptsize<=0.0f){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("obtain_font: invalid point size %.1f"),(double)ptsize);
        return NULL;
    }

    font_pair *hit=font_cache_find(name,ptsize);
    if(hit!=NULL){
        return hit->font;
    }

    /* 缓存键用逻辑字号；实际栅格化按 Retina 缩放放大 */
    float pixel_size=ptsize*sdlgui_get_scale();

    TTF_Font *font=NULL;
    char *path=NULL;
    int index=0;

    /* 同名不同字号：已有文件路径就直接按路径打开，不再查字体后端 */
    font_pair *named=(name!=NULL)?font_cache_find_named(name):NULL;
    if(named!=NULL){
        font=open_font_file(name,named->path,named->index,pixel_size);
        if(font!=NULL){
            path=theme_dup_string(named->path);
            index=named->index;
            if(path==NULL){
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("obtain_font: failed to copy font path"));
                TTF_CloseFont(font);
                return NULL;
            }
        }
    }

    /* 没有记录过路径时才走字体后端 */
    if(font==NULL&&name!=NULL&&named==NULL){
        font=create_font(name,pixel_size,&path,&index);
    }

    if(font==NULL){
        font=create_embedded_font(pixel_size);
        if(font==NULL){
            free(path);
            return NULL;
        }
        if(name!=NULL){
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        _("obtain_font: font %s not found; using the embedded font"),name);
        }
        free(path);
        path=NULL;
        index=0;
    }

    char *name_copy=theme_dup_string(name);
    if(name!=NULL&&name_copy==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("obtain_font: failed to copy font name"));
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
    if(font_cache_insert(&entry)!=0){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("obtain_font: failed to grow the font cache"));
        free(entry.name);
        free(entry.path);
        TTF_CloseFont(entry.font);
        return NULL;
    }
    return font;
}


/* ---- 图标 ---- */

static void release_icon_rules(void){
    for(size_t i=0;i<icon_rules.size;i++){
        free(icon_rules.arr[i].name);
    }
    da_clear(&icon_rules);
    icon_index_max=0;
}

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

    SDL_Renderer *icon_renderer=get_renderer();
    if(icon_renderer==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("load_icon: renderer is not available"));
        SDL_DestroySurface(surface);
        return NULL;
    }

    SDL_Texture *texture=SDL_CreateTextureFromSurface(icon_renderer,surface);
    SDL_DestroySurface(surface);
    if(texture==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     _("load_icon: SDL_CreateTextureFromSurface failed: %s"),SDL_GetError());
        return NULL;
    }
    SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_NEAREST);
    SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);
    return texture;
}

SDL_Texture *load_icon(const char *path,const char *name){
    char *filename=theme_icon_filename(name);
    if(filename==NULL){
        return NULL;
    }

    SDL_Surface *surface=NULL;
    if(path==NULL){
        /* 内置主题没有图标目录，只有编译期嵌入的 lost */
        if(SDL_strcasecmp(filename,"lost.png")==0){
            surface=theme_builtin_lost_surface();
        }else{
            SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION,
                         _("load_icon: no built-in icon named %s"),filename);
        }
        free(filename);
    }else{
        char *file=theme_join_path(path,filename);
        free(filename);
        if(file!=NULL){
            surface=SDL_LoadSurface(file);
            if(surface==NULL){
                SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION,
                             _("load_icon: cannot load %s: %s"),file,SDL_GetError());
            }
            free(file);
        }
    }

    return theme_texture_from_surface(surface);
}

static int theme_create_builtin_lost(void){
    if(builtin_lost_texture!=NULL){
        return 1;
    }
    builtin_lost_texture=load_icon(NULL,"lost");
    if(builtin_lost_texture==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     _("theme_init: failed to create the built-in lost icon"));
        return 0;
    }
    return 1;
}

/* 主题加载后新增规则时，按需扩大纹理槽数组 */
static int theme_ensure_icon_slots(void){
    if(theme.name==NULL){
        return 1;   /* 内置主题直接用 builtin_lost_texture */
    }
    if(icon_index_max<=theme.icon_size){
        return 1;
    }

    size_t count=icon_index_max;
    SDL_Texture **grown=realloc(theme.icons,count*sizeof(*grown));
    if(grown==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("theme: failed to grow icon slots"));
        return 0;
    }
    for(size_t i=theme.icon_size;i<count;i++){
        grown[i]=NULL;
    }
    theme.icons=grown;
    theme.icon_size=count;
    return 1;
}

/* 按规则名加载还没有纹理的槽；同名别名共享同一个 slot */
static void theme_load_icons(void){
    if(theme.name==NULL||theme.icon_path==NULL||theme.icons==NULL){
        return;
    }

    SDL_PathInfo info;
    if(!SDL_GetPathInfo(theme.icon_path,&info)||info.type!=SDL_PATHTYPE_DIRECTORY){
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    _("theme: icon directory %s not found; using built-in icons"),
                    theme.icon_path);
        return;
    }

    for(size_t i=0;i<icon_rules.size;i++){
        size_t slot=(size_t)icon_rules.arr[i].index;
        if(slot>=theme.icon_size||theme.icons[slot]!=NULL){
            continue;
        }
        theme.icons[slot]=load_icon(theme.icon_path,icon_rules.arr[i].name);
    }
}

static size_t icon_rule_lower_bound(const char *name){
    size_t low=0;
    size_t high=icon_rules.size;
    while(low<high){
        size_t mid=low+(high-low)/2;
        if(strcmp(icon_rules.arr[mid].name,name)<0){
            low=mid+1;
        }else{
            high=mid;
        }
    }
    return low;
}

/* 规则名必须能安全地当作标识符/文件名：
 * 只允许 A-Z a-z 0-9 和 '_'，且首字符不能是数字。 */
static int icon_rule_name_valid(const char *name){
    if(name==NULL||name[0]=='\0'){
        return 0;
    }

    unsigned char first=(unsigned char)name[0];
    if(!((first>='A'&&first<='Z')||(first>='a'&&first<='z')||first=='_')){
        return 0;
    }

    for(const char *p=name;*p!='\0';p++){
        unsigned char c=(unsigned char)*p;
        if(!((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_')){
            return 0;
        }
    }
    return 1;
}

long add_icon_rule(const char *name,long index){
    if(!icon_rule_name_valid(name)){
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    _("add_icon_rule: invalid icon name \"%s\""),
                    name!=NULL?name:"(null)");
        return -1;
    }

    size_t pos=icon_rule_lower_bound(name);
    if(pos<icon_rules.size&&strcmp(icon_rules.arr[pos].name,name)==0){
        return -1;   /* 同名规则已经存在 */
    }

    size_t old_max=icon_index_max;
    long assigned=index;
    if(assigned<0){
        if(icon_index_max>=(size_t)LONG_MAX){
            return -1;
        }
        assigned=(long)icon_index_max++;
    }else if((size_t)assigned>=icon_index_max){
        icon_index_max=(size_t)assigned+1;
    }

    char *copy=theme_dup_string(name);
    if(copy==NULL){
        icon_index_max=old_max;
        return -1;
    }

    icon_pair_t pair={.name=copy,.index=(theme_icon_t)assigned};
    if(da_add_loc(sizeof(pair),&icon_rules,&pair,pos)!=0){
        free(copy);
        icon_index_max=old_max;
        return -1;
    }

    if(theme.name!=NULL&&theme_ensure_icon_slots()){
        theme_load_icons();
    }
    return assigned;
}

int del_icon_rule(const char *name,theme_icon_t index){
    if(name==NULL){
        return 1;
    }

    size_t pos=icon_rule_lower_bound(name);
    if(pos>=icon_rules.size||strcmp(icon_rules.arr[pos].name,name)!=0||
       icon_rules.arr[pos].index!=index){
        return 1;
    }

    theme_icon_t removed=icon_rules.arr[pos].index;
    free(icon_rules.arr[pos].name);
    da_del(sizeof(icon_pair_t),&icon_rules,pos);

    int used=0;
    for(size_t i=0;i<icon_rules.size;i++){
        if(icon_rules.arr[i].index==removed){
            used=1;
            break;
        }
    }
    if(!used&&theme.name!=NULL&&theme.icons!=NULL&&(size_t)removed<theme.icon_size){
        if(theme.icons[(size_t)removed]!=NULL){
            SDL_DestroyTexture(theme.icons[(size_t)removed]);
            theme.icons[(size_t)removed]=NULL;
        }
    }
    return 0;
}

unsigned long find_icon(const char *name){
    if(!icon_rule_name_valid(name)){
        return ICON_LOST;
    }
    size_t pos=icon_rule_lower_bound(name);
    if(pos<icon_rules.size&&strcmp(icon_rules.arr[pos].name,name)==0){
        return icon_rules.arr[pos].index;
    }
    return ICON_LOST;
}
