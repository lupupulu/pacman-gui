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
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pkg_search.h"
#include "input.h"
#include "pacman.h"
#include "sdlgui_i18n.h"

#define PS_MAX_ROWS 8
#define PS_MAX_PENDING 16
#define PS_ROW_HEIGHT 34.0f
#define PS_SEARCH_DELAY 300
#define PS_GAP 4.0f
#define PS_COMMAND_HEIGHT 24.0f
#define PS_TAG_HEIGHT 30.0f

typedef struct {
    char *name;
    char *repo;              /* meta_data：local / formula / cask */
    char *version;
    const pacman_t *backend; /* package_t.from，后端指针 */
    char *backend_name;      /* 后端名副本，用于显示和选择命令 */
    int installed;
}pkg_item_t;

typedef struct {
    layout_t l;
    pkg_search_t *owner;
}pkg_panel_t;

struct pkg_search_t {
    layout_t l;

    widget_input_t *input;   /* 搜索输入框（带清除按钮/放大镜） */
    layout_t *tag_row;       /* 待处理标签行 */
    layout_t *command_row;   /* 命令预览 */
    layout_t *warn_row;      /* 危险提醒 / 预览提示 */
    pkg_panel_t *panel;      /* 下拉面板，挂在父布局上并 draw_last */

    TTF_Font *font;
    float input_height;
    float row_height;

    pkg_item_t rows[PS_MAX_ROWS];
    size_t row_count;
    size_t row_selected;
    draft_texture_t *row_draft[PS_MAX_ROWS];

    pkg_item_t pending[PS_MAX_PENDING];
    size_t pending_count;
    draft_rrect_t *tag_bg[PS_MAX_PENDING];
    draft_text_t *tag_text[PS_MAX_PENDING];
    char *tag_str[PS_MAX_PENDING];
    float tag_x[PS_MAX_PENDING];
    float tag_w[PS_MAX_PENDING];

    draft_rrect_t *panel_bg;
    draft_rrect_t *row_hl;

    char keyword[128];
    char running_keyword[128];
    char command[512];
    char warn[256];
    int dangerous;
    int previewed;

    draft_text_t *command_draft;
    char *command_text;
    draft_text_t *warn_draft;
    char *warn_text;

    unsigned long change_time;
    unsigned keyword_dirty:1;
    unsigned searching:1;
    unsigned rows_visible:1;

    SDL_AtomicInt ready;
    pthread_t thread;

    pkg_search_change_func callback;
    void *callback_data;
};

static char *ps_strdup(const char *text){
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

static int ps_contains(const layout_t *l,float x,float y){
    if(l==NULL){
        return 0;
    }
    return x>=l->x&&x<=l->x+l->width&&y>=l->y&&y<=l->y+l->height;
}

static void ps_item_clear(pkg_item_t *item){
    if(item==NULL){
        return;
    }
    free(item->name);
    free(item->repo);
    free(item->version);
    free(item->backend_name);
    memset(item,0,sizeof(*item));
}

/* 内核 / 驱动 / 系统关键组件：只提示，不阻止 */
static const struct {
    const char *prefix;
    const char *reason;
}ps_danger_rules[]={
    {"linux","内核/内核模块"},
    {"nvidia","显卡驱动"},
    {"xf86-video","显卡驱动"},
    {"mesa","图形驱动"},
    {"amdgpu","显卡驱动"},
    {"intel-media-driver","显卡驱动"},
    {"dkms","内核模块"},
    {"systemd","系统核心组件"},
    {"glibc","系统 C 库"},
    {"grub","引导器"},
    {"zfs","文件系统内核模块"},
    {"virtualbox-host-modules","内核模块"},
};

static const char *ps_danger_reason(const char *name){
    if(name==NULL){
        return NULL;
    }
    for(size_t i=0;i<sizeof(ps_danger_rules)/sizeof(ps_danger_rules[0]);i++){
        size_t length=strlen(ps_danger_rules[i].prefix);
        if(strncmp(name,ps_danger_rules[i].prefix,length)==0&&
           (name[length]=='\0'||name[length]=='-')){
            return ps_danger_rules[i].reason;
        }
    }
    return NULL;
}

/* ---- 命令预览 ---- */

static void ps_append_name(char *buffer,size_t size,const char *name){
    if(name==NULL||name[0]=='\0'){
        return;
    }
    size_t used=strlen(buffer);
    if(used>0&&used+1<size){
        buffer[used++]=' ';
        buffer[used]='\0';
    }
    snprintf(buffer+used,size-used,"%s",name);
}

static void ps_rebuild_command(pkg_search_t *s){
    char pacman[256]="";
    char brew[256]="";
    char dangers[192]="";

    s->dangerous=0;
    for(size_t i=0;i<s->pending_count;i++){
        pkg_item_t *item=&s->pending[i];
        if(item->backend_name!=NULL&&strcmp(item->backend_name,"homebrew")==0){
            ps_append_name(brew,sizeof(brew),item->name);
        }else{
            ps_append_name(pacman,sizeof(pacman),item->name);
        }
        const char *reason=ps_danger_reason(item->name);
        if(reason!=NULL){
            s->dangerous=1;
            ps_append_name(dangers,sizeof(dangers),item->name);
        }
    }

    char command[sizeof(s->command)]="";
    if(pacman[0]!='\0'){
        snprintf(command,sizeof(command),"sudo pacman -S --needed %s",pacman);
    }
    if(brew[0]!='\0'){
        size_t used=strlen(command);
        snprintf(command+used,sizeof(command)-used,"%sbrew install %s",
            used>0?" && ":"",brew);
    }
    if(command[0]=='\0'){
        snprintf(command,sizeof(command),"%s",_("Type a package name, then press Enter to preview the command"));
    }
    snprintf(s->command,sizeof(s->command),"%s",command);

    if(s->dangerous){
        snprintf(s->warn,sizeof(s->warn),
            _("Warning: %s is a kernel/driver package!"),dangers);
    }else{
        snprintf(s->warn,sizeof(s->warn),"%s",
            s->previewed?_("Preview only: the command is not executed"):_("Commands are previews only and are never executed"));
    }

    if(s->command_draft!=NULL){
        draft_text_clear(s->command_draft);
        free(s->command_draft);
        s->command_draft=NULL;
    }
    free(s->command_text);
    s->command_text=ps_strdup(s->command);
    align_t zero=make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f);
    if(s->command_text!=NULL){
        s->command_draft=draft_create_text(zero,s->font,s->command_text,0.0f,0.0f,
            get_text_color(TEXT_CONTEXT));
    }

    if(s->warn_draft!=NULL){
        draft_text_clear(s->warn_draft);
        free(s->warn_draft);
        s->warn_draft=NULL;
    }
    free(s->warn_text);
    s->warn_text=ps_strdup(s->warn);
    if(s->warn_text!=NULL){
        unsigned color=s->dangerous?0xFFB020FFu:((get_text_color(TEXT_CONTEXT)&0xFFFFFF00u)|0xA0u);
        s->warn_draft=draft_create_text(zero,s->font,s->warn_text,0.0f,0.0f,color);
    }

    if(s->callback!=NULL){
        s->callback(s->command,s->pending_count,s->callback_data);
    }
}

/* ---- 待处理标签 ---- */

static void ps_free_tags(pkg_search_t *s){
    for(size_t i=0;i<PS_MAX_PENDING;i++){
        if(s->tag_bg[i]!=NULL){
            free(s->tag_bg[i]);
            s->tag_bg[i]=NULL;
        }
        if(s->tag_text[i]!=NULL){
            draft_text_clear(s->tag_text[i]);
            free(s->tag_text[i]);
            s->tag_text[i]=NULL;
        }
        free(s->tag_str[i]);
        s->tag_str[i]=NULL;
    }
}

static void ps_tags_layout(pkg_search_t *s){
    if(s==NULL||s->tag_row==NULL){
        return;
    }
    float x=s->tag_row->x+2.0f;
    for(size_t i=0;i<s->pending_count;i++){
        float width=s->tag_text[i]!=NULL?s->tag_text[i]->width+28.0f:60.0f;
        s->tag_x[i]=x;
        s->tag_w[i]=width;
        x+=width+6.0f;
    }
}

static void ps_rebuild_tags(pkg_search_t *s){
    ps_free_tags(s);

    align_t zero=make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f);
    for(size_t i=0;i<s->pending_count;i++){
        char text[192];
        snprintf(text,sizeof(text),"%s  ×",s->pending[i].name!=NULL?s->pending[i].name:"-");
        s->tag_str[i]=ps_strdup(text);
        if(s->tag_str[i]==NULL){
            continue;
        }
        s->tag_text[i]=draft_create_text(zero,s->font,s->tag_str[i],0.0f,0.0f,
            get_text_color(TEXT_CONTEXT));
        s->tag_bg[i]=draft_create_rrect(zero,1.0f,1.0f,10.0f,get_color(COLOR_BUTTON),0);
    }
    ps_tags_layout(s);
}

static void ps_remove_pending(pkg_search_t *s,size_t index){
    if(s==NULL||index>=s->pending_count){
        return;
    }
    ps_item_clear(&s->pending[index]);
    for(size_t i=index;i+1<s->pending_count;i++){
        s->pending[i]=s->pending[i+1];
    }
    s->pending_count--;
    memset(&s->pending[s->pending_count],0,sizeof(pkg_item_t));
    ps_rebuild_tags(s);
    ps_rebuild_command(s);
}

static void ps_add_pending(pkg_search_t *s,size_t index){
    if(s==NULL||index>=s->row_count||s->pending_count>=PS_MAX_PENDING){
        return;
    }

    pkg_item_t *row=&s->rows[index];
    for(size_t i=0;i<s->pending_count;i++){
        if(strcmp(s->pending[i].name,row->name)==0&&
           s->pending[i].backend==row->backend){
            return;
        }
    }
    pkg_item_t *item=&s->pending[s->pending_count];
    item->backend=row->backend;
    item->name=ps_strdup(row->name);
    item->backend_name=ps_strdup(row->backend_name);
    item->repo=ps_strdup(row->repo);
    item->version=ps_strdup(row->version);
    item->installed=row->installed;
    s->pending_count++;

    s->rows_visible=0;
    ps_rebuild_tags(s);
    ps_rebuild_command(s);

    if(s->input!=NULL){
        widget_input_set_text(s->input,"");
        widget_input_focus(s->input);
    }
}

/* ---- 后台搜索 ---- */

static void ps_clear_rows(pkg_search_t *s){
    for(size_t i=0;i<PS_MAX_ROWS;i++){
        if(s->row_draft[i]!=NULL){
            draft_texture_clear(s->row_draft[i]);
            free(s->row_draft[i]);
            s->row_draft[i]=NULL;
        }
        ps_item_clear(&s->rows[i]);
    }
    s->row_count=0;
    s->row_selected=0;
}

static void ps_close_rows(pkg_search_t *s){
    s->rows_visible=0;
    if(s->panel!=NULL){
        s->panel->l.enable=0;
        s->panel->l.active=0;
    }
}

static void ps_take_results(pkg_search_t *s){
    ps_clear_rows(s);
    size_t count=pacman_available_count();
    for(size_t i=0;i<count&&s->row_count<PS_MAX_ROWS;i++){
        package_t *package=pacman_available_at(i);
        if(package==NULL||package->name==NULL){
            continue;
        }
        pkg_item_t *item=&s->rows[s->row_count];
        item->backend=package->from;
        item->name=ps_strdup(package->name);
        item->backend_name=ps_strdup(package->from!=NULL&&package->from->name!=NULL
            ?package->from->name:"-");
        item->repo=ps_strdup(package->meta_data);
        package_t *installed=pacman_installed_find(package->from,package->name);
        item->installed=installed!=NULL;
        const char *version=package->version;
        if(installed!=NULL&&installed->version!=NULL){
            version=installed->version;
        }
        item->version=ps_strdup(version!=NULL?version:"-");
        if(item->name==NULL){
            ps_item_clear(item);
            continue;
        }
        s->row_count++;
    }
}

static void ps_build_row_drafts(pkg_search_t *s){
    align_t zero=make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f);
    float width=s->l.width-24.0f;
    if(width<80.0f){
        width=80.0f;
    }
    for(size_t i=0;i<s->row_count;i++){
        pkg_item_t *item=&s->rows[i];
        char line[512];
        const char *repo=item->repo!=NULL?item->repo:"-";
        const char *version=item->version!=NULL?item->version:"-";
        snprintf(line,sizeof(line),"%s   ·   %s/%s   ·   %s%s",
            item->name,item->backend_name!=NULL?item->backend_name:"-",repo,version,
            item->installed?_("   [installed]"):"");
        s->row_draft[i]=draft_create_icon_with_text(
            zero,s->font,line,width,PS_ROW_HEIGHT*0.55f,get_text_color(TEXT_CONTEXT));
    }
}

static void ps_rebuild_rows(pkg_search_t *s){
    for(size_t i=0;i<s->row_count;i++){
        if(s->row_draft[i]!=NULL){
            draft_texture_clear(s->row_draft[i]);
            free(s->row_draft[i]);
            s->row_draft[i]=NULL;
        }
    }
    ps_build_row_drafts(s);
    s->row_selected=0;
    s->rows_visible=s->row_count>0?1u:0u;
}

int pkg_search_refresh_installed(pkg_search_t *search){
    if(search==NULL||search->searching){
        return 0;
    }

    for(size_t i=0;i<search->row_count;i++){
        pkg_item_t *item=&search->rows[i];
        item->installed=pacman_installed_find(item->backend,item->name)!=NULL;
    }
    for(size_t i=0;i<search->pending_count;i++){
        pkg_item_t *item=&search->pending[i];
        item->installed=pacman_installed_find(item->backend,item->name)!=NULL;
    }

    if(search->row_count>0){
        for(size_t i=0;i<search->row_count;i++){
            if(search->row_draft[i]!=NULL){
                draft_texture_clear(search->row_draft[i]);
                free(search->row_draft[i]);
                search->row_draft[i]=NULL;
            }
        }
        ps_build_row_drafts(search);
    }
    ps_rebuild_command(search);
    return 1;
}

static void *ps_search_thread(void *data){
    pkg_search_t *s=data;
    pacman_search_all(s->running_keyword);
    SDL_SetAtomicInt(&s->ready,1);
    return NULL;
}

static void ps_start_search(pkg_search_t *s){
    if(s==NULL||s->searching){
        return;
    }

    ps_close_rows(s);
    ps_clear_rows(s);
    if(s->keyword[0]=='\0'){
        pacman_available_clear();
        return;
    }

    snprintf(s->running_keyword,sizeof(s->running_keyword),"%s",s->keyword);
    SDL_SetAtomicInt(&s->ready,0);
    if(pthread_create(&s->thread,NULL,ps_search_thread,s)!=0){
        pacman_search_all(s->running_keyword);
        s->searching=0;
        return;
    }
    s->searching=1;
}

static void ps_finish_search(pkg_search_t *s){
    if(s->searching){
        pthread_join(s->thread,NULL);
        s->searching=0;
    }
    /* 搜索期间用户已经清空输入：丢掉这次结果 */
    if(s->keyword[0]=='\0'){
        ps_clear_rows(s);
        ps_close_rows(s);
        return;
    }
    ps_take_results(s);
    ps_rebuild_rows(s);
}

void pkg_search_stop(pkg_search_t *search){
    if(search==NULL){
        return;
    }
    if(search->searching){
        pthread_join(search->thread,NULL);
        search->searching=0;
    }
}

/* ---- 子布局绘制/交互 ---- */

static void ps_tags_draw(void *p){
    layout_t *l=p;
    pkg_search_t *s=l!=NULL?(pkg_search_t *)l->parent:NULL;
    if(s==NULL||!l->enable){
        return;
    }

    float height=l->height-4.0f;
    for(size_t i=0;i<s->pending_count;i++){
        draft_rrect_t *bg=s->tag_bg[i];
        const char *reason=ps_danger_reason(s->pending[i].name);
        if(bg!=NULL){
            bg->x=s->tag_x[i];
            bg->y=l->y+2.0f;
            bg->width=s->tag_w[i];
            bg->height=height;
            bg->r=height/2.0f;
            bg->auto_radius=0;
            bg->border_color=reason!=NULL?0xFFB020FFu:0;
            draft_draw_rrect(bg);
        }
        if(s->tag_text[i]!=NULL){
            s->tag_text[i]->x=s->tag_x[i]+10.0f;
            s->tag_text[i]->y=l->y+(l->height-s->tag_text[i]->height)/2.0f;
            draft_draw_text(s->tag_text[i]);
        }
    }
}

static void ps_tags_mouse(void *p){
    layout_t *l=p;
    pkg_search_t *s=l!=NULL?(pkg_search_t *)l->parent:NULL;
    if(s==NULL||!get_mouse_left()){
        return;
    }

    float x=get_mouse_x();
    float y=get_mouse_y();
    if(y<l->y||y>l->y+l->height){
        return;
    }
    for(size_t i=0;i<s->pending_count;i++){
        if(x>=s->tag_x[i]&&x<=s->tag_x[i]+s->tag_w[i]){
            ps_remove_pending(s,i);
            return;
        }
    }
}

static void ps_command_draw(void *p){
    layout_t *l=p;
    pkg_search_t *s=l!=NULL?(pkg_search_t *)l->parent:NULL;
    if(s==NULL||s->command_draft==NULL||!l->enable){
        return;
    }
    s->command_draft->x=l->x+2.0f;
    s->command_draft->y=l->y+(l->height-s->command_draft->height)/2.0f;
    draft_draw_text(s->command_draft);
}

static void ps_warn_draw(void *p){
    layout_t *l=p;
    pkg_search_t *s=l!=NULL?(pkg_search_t *)l->parent:NULL;
    if(s==NULL||s->warn_draft==NULL||!l->enable){
        return;
    }
    s->warn_draft->x=l->x+2.0f;
    s->warn_draft->y=l->y+(l->height-s->warn_draft->height)/2.0f;
    draft_draw_text(s->warn_draft);
}

static void ps_panel_draw(void *p){
    pkg_panel_t *panel=p;
    pkg_search_t *s=panel!=NULL?panel->owner:NULL;
    if(s==NULL||!panel->l.enable||s->row_count==0||get_renderer()==NULL){
        return;
    }

    draft_rrect_t *bg=s->panel_bg;
    if(bg!=NULL){
        bg->x=panel->l.x;
        bg->y=panel->l.y;
        bg->width=panel->l.width;
        bg->height=panel->l.height;
        bg->r=8.0f;
        bg->auto_radius=0;
        bg->color=get_color(COLOR_SECONDARY);
        bg->border_color=get_divider_color();
        draft_draw_rrect(bg);
    }

    for(size_t i=0;i<s->row_count;i++){
        float row_y=panel->l.y+4.0f+(float)i*s->row_height;
        if(i==s->row_selected&&s->row_hl!=NULL){
            s->row_hl->x=panel->l.x+4.0f;
            s->row_hl->y=row_y+1.0f;
            s->row_hl->width=panel->l.width-8.0f;
            s->row_hl->height=s->row_height-2.0f;
            s->row_hl->r=6.0f;
            s->row_hl->auto_radius=0;
            s->row_hl->color=(get_color(COLOR_BUTTON)&0xFFFFFF00u)|0x70u;
            s->row_hl->border_color=0;
            draft_draw_rrect(s->row_hl);
        }
        draft_texture_t *text=s->row_draft[i];
        if(text!=NULL){
            text->x=panel->l.x+12.0f;
            text->y=row_y+(s->row_height-text->height)/2.0f;
            draft_draw_texture(text);
        }
    }
}

static void ps_panel_mouse(void *p){
    pkg_panel_t *panel=p;
    pkg_search_t *s=panel!=NULL?panel->owner:NULL;
    if(s==NULL||!panel->l.enable||s->row_count==0){
        return;
    }

    float x=get_mouse_x();
    float y=get_mouse_y();
    if(!ps_contains(&panel->l,x,y)){
        return;
    }

    int index=(int)((y-(panel->l.y+4.0f))/s->row_height);
    if(index<0){
        index=0;
    }
    if((size_t)index>=s->row_count){
        index=(int)s->row_count-1;
    }
    s->row_selected=(size_t)index;

    if(get_mouse_left()){
        ps_add_pending(s,(size_t)index);
    }
}

static void ps_panel_clear(void *p){
    pkg_panel_t *panel=p;
    if(panel!=NULL&&panel->owner!=NULL){
        panel->owner->panel=NULL;
    }
}

/* ---- 输入框回调 ---- */

static void ps_input_change(const char *text,void *data){
    pkg_search_t *s=data;
    if(s==NULL){
        return;
    }
    if(text==NULL){
        text="";
    }
    if(strcmp(s->keyword,text)==0){
        return;
    }
    snprintf(s->keyword,sizeof(s->keyword),"%s",text);
    s->change_time=SDL_GetTicks();
    s->keyword_dirty=1;
}

/* 回车只预览/加入待处理，不执行任何命令 */
static void ps_input_submit(const char *text,void *data){
    (void)text;
    pkg_search_t *s=data;
    if(s==NULL){
        return;
    }
    if(s->rows_visible&&s->row_count>0){
        ps_add_pending(s,s->row_selected);
    }
    s->previewed=1;
    ps_rebuild_command(s);
}

static int ps_key_filter(layout_input_t *input,const SDL_Event *event,void *data){
    (void)input;
    pkg_search_t *s=data;
    if(s==NULL||event==NULL||event->type!=SDL_EVENT_KEY_DOWN){
        return 0;
    }
    if(!s->rows_visible||s->row_count==0){
        return 0;
    }

    switch(event->key.key){
    case SDLK_DOWN:
        s->row_selected=(s->row_selected+1)%s->row_count;
        return 1;
    case SDLK_UP:
        s->row_selected=(s->row_selected+s->row_count-1)%s->row_count;
        return 1;
    case SDLK_TAB:
        if(s->rows[s->row_selected].name!=NULL){
            widget_input_set_text(s->input,s->rows[s->row_selected].name);
        }
        ps_close_rows(s);
        return 1;
    case SDLK_ESCAPE:
        ps_close_rows(s);
        return 1;
    default:
        return 0;
    }
}

/* ---- 控件本体 ---- */

static void ps_draw(void *p){
    (void)p;
}

static void ps_update(void *p){
    pkg_search_t *s=p;
    if(s==NULL||s->input==NULL){
        return;
    }

    layout_update(&s->l);
    float x=s->l.x;
    float y=s->l.y;
    float width=s->l.width;
    if(width<=0.0f){
        return;
    }

    float input_height=s->input_height;
    s->input->l.x=x;
    s->input->l.y=y;
    s->input->l.width=width;
    s->input->l.height=input_height;

    float cursor_y=y+input_height+PS_GAP;
    int has_tags=s->pending_count>0;
    s->tag_row->x=x;
    s->tag_row->y=cursor_y;
    s->tag_row->width=width;
    s->tag_row->height=has_tags?PS_TAG_HEIGHT:0.0f;
    s->tag_row->enable=has_tags?1u:0u;
    s->tag_row->active=has_tags?1u:0u;
    if(has_tags){
        ps_tags_layout(s);
        cursor_y+=PS_TAG_HEIGHT+PS_GAP;
    }

    s->command_row->x=x;
    s->command_row->y=cursor_y;
    s->command_row->width=width;
    s->command_row->height=PS_COMMAND_HEIGHT;
    cursor_y+=PS_COMMAND_HEIGHT+2.0f;

    s->warn_row->x=x;
    s->warn_row->y=cursor_y;
    s->warn_row->width=width;
    s->warn_row->height=PS_COMMAND_HEIGHT;
    s->warn_row->enable=s->warn_text!=NULL?1u:0u;
    cursor_y+=PS_COMMAND_HEIGHT;

    s->l.height=cursor_y-y;

    unsigned long now=SDL_GetTicks();
    if(s->keyword_dirty&&!s->searching&&now-s->change_time>=PS_SEARCH_DELAY){
        s->keyword_dirty=0;
        ps_start_search(s);
    }
    if(s->searching&&SDL_GetAtomicInt(&s->ready)){
        ps_finish_search(s);
    }

    if(s->panel!=NULL){
        float panel_height=(float)s->row_count*s->row_height+8.0f;
        s->panel->l.x=x;
        s->panel->l.y=y+input_height+PS_GAP;
        s->panel->l.width=width;
        s->panel->l.height=panel_height;
        s->panel->l.enable=s->rows_visible?1u:0u;
        s->panel->l.active=s->rows_visible?1u:0u;
    }

    /* 点击控件外时收起下拉；面板里的点击由 panel_mouse 处理 */
    if(s->rows_visible){
        int in_control=ps_contains(&s->l,get_mouse_x(),get_mouse_y());
        int in_panel=s->panel!=NULL&&ps_contains(&s->panel->l,get_mouse_x(),get_mouse_y());
        if(!widget_input_is_focused(s->input)&&!in_control&&!in_panel){
            ps_close_rows(s);
        }
    }
}

static void ps_mouse(void *p){
    (void)p;
}

static void ps_clear(void *p){
    pkg_search_t *s=p;
    if(s==NULL){
        return;
    }

    pkg_search_stop(s);
    ps_clear_rows(s);
    for(size_t i=0;i<s->pending_count;i++){
        ps_item_clear(&s->pending[i]);
    }
    s->pending_count=0;
    ps_free_tags(s);

    if(s->panel!=NULL){
        delete_layout(&s->panel->l);
        s->panel=NULL;
    }
    free(s->panel_bg);
    s->panel_bg=NULL;
    free(s->row_hl);
    s->row_hl=NULL;

    if(s->command_draft!=NULL){
        draft_text_clear(s->command_draft);
        free(s->command_draft);
        s->command_draft=NULL;
    }
    free(s->command_text);
    s->command_text=NULL;
    if(s->warn_draft!=NULL){
        draft_text_clear(s->warn_draft);
        free(s->warn_draft);
        s->warn_draft=NULL;
    }
    free(s->warn_text);
    s->warn_text=NULL;
}

void pkg_search_place(pkg_search_t *search,float x,float y,float width){
    if(search==NULL){
        return;
    }
    search->l.x=x;
    search->l.y=y;
    search->l.width=width;
}

void pkg_search_focus(pkg_search_t *search){
    if(search!=NULL&&search->input!=NULL){
        widget_input_focus(search->input);
    }
}

size_t pkg_search_pending_count(const pkg_search_t *search){
    return search!=NULL?search->pending_count:0;
}

const char *pkg_search_command(const pkg_search_t *search){
    return search!=NULL?search->command:"";
}

int pkg_search_dropdown_open(const pkg_search_t *search){
    return search!=NULL&&search->rows_visible;
}

const char *pkg_search_input_text(const pkg_search_t *search){
    if(search==NULL||search->input==NULL){
        return "";
    }
    return widget_input_get_text(search->input);
}

int pkg_search_is_dangerous(const pkg_search_t *search){
    return search!=NULL&&search->dangerous;
}

pkg_search_t *pkg_search_create(void *parent,align_t align,
    pkg_search_change_func callback,void *data){
    align_t zero=make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f);

    pkg_search_t *s=(pkg_search_t *)create_layout(
        sizeof(*s),
        parent,
        360.0f,
        70.0f,
        ps_draw,
        ps_update,
        ps_clear,
        ps_mouse,
        align
    );
    if(s==NULL){
        return NULL;
    }

    s->font=obtain_font(get_font(TEXT_CONTEXT),get_text_size(TEXT_CONTEXT));
    if(s->font==NULL){
        delete_layout(&s->l);
        return NULL;
    }

    float input_height=get_theme()->button_height;
    if(input_height<32.0f){
        input_height=32.0f;
    }
    if(input_height>44.0f){
        input_height=44.0f;
    }
    s->input_height=input_height;
    s->row_height=PS_ROW_HEIGHT;
    s->callback=callback;
    s->callback_data=data;
    SDL_SetAtomicInt(&s->ready,0);

    s->input=widget_create_search_input(s,1.0f,zero,
        _("Search packages"),ps_input_change,s,ps_input_submit,s);
    if(s->input==NULL){
        delete_layout(&s->l);
        return NULL;
    }
    widget_input_set_max_bytes(s->input,sizeof(s->keyword)-1);
    widget_input_set_key_filter(s->input,ps_key_filter,s);

    s->tag_row=create_layout(sizeof(layout_t),(layout_t *)s,
        1.0f,1.0f,ps_tags_draw,layout_update,NULL,ps_tags_mouse,zero);
    s->command_row=create_layout(sizeof(layout_t),(layout_t *)s,
        1.0f,1.0f,ps_command_draw,layout_update,NULL,NULL,zero);
    s->warn_row=create_layout(sizeof(layout_t),(layout_t *)s,
        1.0f,1.0f,ps_warn_draw,layout_update,NULL,NULL,zero);
    if(s->tag_row==NULL||s->command_row==NULL||s->warn_row==NULL){
        delete_layout(&s->l);
        return NULL;
    }
    s->tag_row->enable=0;
    s->tag_row->active=0;
    s->warn_row->enable=0;

    s->panel_bg=draft_create_rrect(zero,1.0f,1.0f,8.0f,get_color(COLOR_SECONDARY),
        get_divider_color());
    s->row_hl=draft_create_rrect(zero,1.0f,1.0f,6.0f,
        (get_color(COLOR_BUTTON)&0xFFFFFF00u)|0x70u,0);

    layout_t *page=s->l.parent!=NULL?(layout_t *)s->l.parent:get_root_layout();
    pkg_panel_t *panel=create_layout(sizeof(*panel),page,
        1.0f,1.0f,ps_panel_draw,NULL,ps_panel_clear,ps_panel_mouse,zero);
    if(s->panel_bg==NULL||s->row_hl==NULL||panel==NULL){
        if(panel!=NULL){
            panel->owner=NULL;
            delete_layout(&panel->l);
        }
        delete_layout(&s->l);
        return NULL;
    }
    panel->owner=s;
    panel->l.draw_last=1;
    panel->l.enable=0;
    panel->l.active=0;
    s->panel=panel;

    ps_rebuild_tags(s);
    ps_rebuild_command(s);
    return s;
}
