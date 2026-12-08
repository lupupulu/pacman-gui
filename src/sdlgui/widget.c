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
#include "widget.h"
#include "sdlgui.h"
#include "sdlgui_internal.h"
#include "input.h"
#include "CDS/darray.h"
#include <stdlib.h>


#define MAX(a,b) ((a)>(b)?(a):(b))

/* 图标+文字控件里，图标高度相对控件高度的比例 */
#define ICON_TEXT_SCALE 0.6f

/* timer 是已过去的时间，whole 是总时长；返回 origin -> target 的插值颜色 */
static unsigned color_gradient(unsigned target,unsigned origin,size_t timer,size_t whole){
    if(whole==0||timer>=whole){
        return target;
    }
    if(timer==0){
        return origin;
    }

    float t=(float)timer/(float)whole;
    unsigned tr=(target>>24)&0xFF, tg=(target>>16)&0xFF, tb=(target>>8)&0xFF, ta=target&0xFF;
    unsigned or=(origin>>24)&0xFF, og=(origin>>16)&0xFF, ob=(origin>>8)&0xFF, oa=origin&0xFF;

    unsigned r=(unsigned)((float)or+((float)tr-(float)or)*t+0.5f);
    unsigned g=(unsigned)((float)og+((float)tg-(float)og)*t+0.5f);
    unsigned b=(unsigned)((float)ob+((float)tb-(float)ob)*t+0.5f);
    unsigned a=(unsigned)((float)oa+((float)ta-(float)oa)*t+0.5f);
    return (r<<24)|(g<<16)|(b<<8)|a;
}

typedef struct {
    unsigned origin_color;   /* 本次动画起始颜色 */
    unsigned target_color;   /* 本次动画目标颜色 */
    unsigned base_color;     /* 常态背景色 */
    unsigned hover_color;    /* 悬停背景色 */
    unsigned press_color;    /* 按下背景色 */
    unsigned long duration;  /* 颜色动画时长（ms） */
    int trigger_hold;        /* 触发色是否还在展示 */
    int pending_status;      /* 触发色结束后要切换到的状态 */
}button_anim_data_t;

static unsigned button_status_color(const button_anim_data_t *data,int status){
    if(status==BUTTON_STATUS_HOVER){
        return data->hover_color;
    }
    if(status==BUTTON_STATUS_TRIGGER){
        return data->press_color;
    }
    return data->base_color;
}

/* 动画数据挂在 layout_animation_t.data 上，由动画自身的 clear 释放。 */
static void button_animation_clear(void *p){
    layout_animation_t *animation=p;
    if(animation==NULL){
        return;
    }
    free(animation->data);
    animation->data=NULL;
    animation_clear(p);
}

/* 本次颜色动画结束：如果触发色还在保持，等它结束后再切到待处理状态。 */
static void button_animation_finish(button_anim_data_t *data,layout_animation_t *animation,draft_rrect_t *draft){
    animation->lasting=0;
    animation->status=0;

    if(data->trigger_hold){
        data->trigger_hold=0;
        int pending=data->pending_status;
        if(pending!=BUTTON_STATUS_TRIGGER){
            data->origin_color=draft->color;
            data->target_color=button_status_color(data,pending);
            animation->status=pending;
            animation->timer=SDL_GetTicks();
            animation->lasting=1;
        }
    }
}

static void button_animation(void *a){
    layout_animation_t *animation=a;
    if(animation==NULL||animation->drafts==NULL||animation->draft_size==0){
        return;
    }

    draft_rrect_t *draft=(draft_rrect_t *)animation->drafts[0];
    button_anim_data_t *data=animation->data;
    if(draft==NULL||data==NULL){
        return;
    }

    unsigned target=data->target_color;
    unsigned long duration=data->duration;
    if(animation->lasting&&duration>0){
        unsigned long elapsed=SDL_GetTicks()-animation->timer;
        if(elapsed<duration){
            draft->color=color_gradient(target,data->origin_color,elapsed,duration);
            return;
        }
    }

    draft->color=target;
    button_animation_finish(data,animation,draft);
}

static layout_animation_t *widget_find_animation(void *p){
    layout_t *parent=p;
    if(parent==NULL){
        return NULL;
    }
    for(size_t i=0;i<parent->son_size;i++){
        if(parent->sons[i]!=NULL&&parent->sons[i]->draw==animation_draw){
            return (layout_animation_t *)parent->sons[i];
        }
    }
    return NULL;
}

static void button_callback(int status,void *data){
    widget_button_t *widget=data;
    if(widget==NULL){
        return;
    }

    layout_animation_t *animation=widget_find_animation(&widget->l);
    if(animation==NULL||animation->drafts==NULL||animation->draft_size==0){
        return;
    }
    button_anim_data_t *anim=animation->data;
    draft_rrect_t *draft=(draft_rrect_t *)animation->drafts[0];
    if(anim==NULL||draft==NULL){
        return;
    }

    /* 触发色展示期间，鼠标移入/移出只记录待处理状态，不立刻覆盖确认色。 */
    if(status!=BUTTON_STATUS_TRIGGER&&anim->trigger_hold){
        anim->pending_status=status;
        return;
    }

    anim->origin_color=draft->color;
    anim->target_color=button_status_color(anim,status);
    if(status==BUTTON_STATUS_TRIGGER){
        anim->trigger_hold=1;
        anim->pending_status=BUTTON_STATUS_TRIGGER;
    }

    animation->status=status;
    animation->timer=SDL_GetTicks();
    animation->lasting=1;
    if(animation->animation!=NULL){
        animation->animation(animation);
    }

    if(status==BUTTON_STATUS_TRIGGER&&widget->callback!=NULL){
        widget->callback(status,widget->data);
    }
}

static widget_button_t *create_button(void *parent,float w,float h,float r,align_t align,
    TTF_Font *font,const char *text,
    unsigned color,unsigned hover_color,unsigned press_color,unsigned border_color,unsigned text_color,
    unsigned long animation_time,
    button_callback_func callback,void *data){
    if(w<=0.0f||h<=0.0f||font==NULL){
        return NULL;
    }

    widget_button_t *widget=create_layout(
        sizeof(*widget),
        parent,
        w,
        h,
        NULL,
        layout_update,
        NULL,
        NULL,
        align
    );
    if(widget==NULL){
        return NULL;
    }

    widget->callback=callback;
    widget->data=data;
    widget->font=font;
    widget->text_width=w;
    widget->text_height=h*ICON_TEXT_SCALE;
    widget->text_color=text_color;

    align_t full=make_align(3,3,1,1,0,0,1.0f,1.0f);

    const char *context=text!=NULL?text:"";
    layout_animation_t *animation=create_layout_animation(widget,button_animation,
        draft_create_rrect(full,w,h,r,color,border_color),
        draft_create_icon_with_text(
            make_align(3,3,0,0,0.0f,0.0f,0.0f,0.0f),
            font,
            (char *)context,
            w,
            h*ICON_TEXT_SCALE,
            text_color
        ),
        NULL
    );
    if(animation==NULL){
        delete_layout((layout_t *)widget);
        return NULL;
    }

    button_anim_data_t *anim=calloc(1,sizeof(*anim));
    if(anim==NULL){
        delete_layout((layout_t *)widget);
        return NULL;
    }
    anim->origin_color=color;
    anim->target_color=color;
    anim->base_color=color;
    anim->hover_color=hover_color;
    anim->press_color=press_color;
    anim->duration=animation_time;
    anim->pending_status=BUTTON_STATUS_OUT;
    animation->data=anim;
    animation->l.clear=button_animation_clear;

    bbox_rrect_t *bbox=bbox_create_rrect(full,w,h,r);
    layout_button_t *button=create_layout_button(widget,w,h,full,button_callback,widget,bbox,NULL);
    (void)button;

    return widget;
}

widget_button_t *widget_create_raw_button(void *parent,float w,float h,float r,align_t align,
    TTF_Font *font,const char *text,
    unsigned color,unsigned hover_color,unsigned press_color,unsigned text_color,
    unsigned long animation_time,
    button_callback_func callback,void *data){
    return create_button(parent,w,h,r,align,font,text,
        color,hover_color,press_color,0,text_color,animation_time,callback,data);
}

int widget_button_set_text(widget_button_t *button,const char *text){
    if(button==NULL||button->font==NULL){
        return 0;
    }

    layout_animation_t *animation=widget_find_animation(&button->l);
    if(animation==NULL||animation->drafts==NULL||animation->draft_size<2){
        return 0;
    }

    draft_texture_t *draft=draft_create_icon_with_text(
        make_align(3,3,0,0,0.0f,0.0f,0.0f,0.0f),
        button->font,
        (char *)(text!=NULL?text:""),
        button->text_width,
        button->text_height,
        button->text_color
    );
    if(draft==NULL){
        return 0;
    }
    if(!layout_animation_replace_draft(animation,1,(draft_t *)draft)){
        draft_texture_clear(draft);
        free(draft);
        return 0;
    }
    return 1;
}

widget_button_t *widget_create_button(void *parent,float width,align_t align,const char *text,
    button_callback_func callback,void *data){
    float height=get_theme_size("button.height");
    if(width<=0.0f||height<=0.0f){
        return NULL;
    }

    TTF_Font *font=obtain_font(get_font(TEXT_CONTEXT),get_text_size(TEXT_CONTEXT));
    if(font==NULL){
        return NULL;
    }

    return create_button(
        parent,
        width,
        height,
        get_theme_size("button.rrect"),
        align,
        font,
        text,
        get_color("button.normal"),
        get_color("button.highlight"),
        get_color("button.confirm"),
        get_color("button.border"),
        get_text_color(TEXT_CONTEXT),
        get_theme_time("button.animation_time"),
        callback,
        data
    );
}

widget_button_t *widget_create_button_subtitle(void *parent,float width,align_t align,const char *text,
    button_callback_func callback,void *data){
    float height=get_theme_size("button.height");
    if(width<=0.0f||height<=0.0f){
        return NULL;
    }

    TTF_Font *font=obtain_font(get_font(TEXT_SUBTITLE),get_text_size(TEXT_SUBTITLE));
    if(font==NULL){
        return NULL;
    }

    return create_button(
        parent,
        width,
        height,
        get_theme_size("button.rrect"),
        align,
        font,
        text,
        get_color("button.normal"),
        get_color("button.highlight"),
        get_color("button.confirm"),
        get_color("button.border"),
        get_text_color(TEXT_SUBTITLE),
        get_theme_time("button.animation_time"),
        callback,
        data
    );
}

typedef struct {
    draft_rrect_t *track;
    draft_rrect_t *on_block;
    draft_texture_t *knob;
}switch_drafts_t;

static int switch_get_drafts(layout_animation_t *animation,switch_drafts_t *d){
    if(animation==NULL||animation->drafts==NULL||animation->draft_size<3){
        return 0;
    }
    d->track=(draft_rrect_t *)animation->drafts[0];
    d->on_block=(draft_rrect_t *)animation->drafts[1];
    d->knob=(draft_texture_t *)animation->drafts[2];
    return d->track!=NULL&&d->on_block!=NULL;
}

/* 按当前旋钮位置更新轨道、开启色块和旋钮。 */
static void switch_apply(switch_drafts_t *d,float left,float top,float width,float height,
    float knob_x,int on,unsigned off_color,unsigned on_color,float corner_radius){
    draft_rrect_t *track=d->track;
    draft_rrect_t *on_block=d->on_block;
    float track_w=track->width;
    float track_h=track->height;
    if(track_w<=0.0f||track_h<=0.0f){
        return;
    }

    float track_x=left+(width-track_w)/2.0f;
    float track_y=top+(height-track_h)/2.0f;
    track->x=track_x;
    track->y=track_y;
    track->r=corner_radius;
    track->auto_radius=0;
    track->color=off_color;
    track->border_color=0;

    float knob_w=d->knob!=NULL?d->knob->width:0.0f;
    float travel=width-knob_w;
    float progress=0.0f;
    if(d->knob!=NULL&&travel>0.0f){
        progress=(knob_x-left)/travel;
    }else{
        progress=on?1.0f:0.0f;
    }
    if(progress<0.0f){
        progress=0.0f;
    }else if(progress>1.0f){
        progress=1.0f;
    }

    on_block->x=track_x;
    on_block->y=track_y;
    on_block->width=track_w*progress;
    on_block->height=track_h;
    on_block->r=corner_radius;
    on_block->auto_radius=0;
    on_block->color=on_color;
    on_block->border_color=0;

    if(d->knob!=NULL){
        d->knob->x=knob_x;
    }
}

static void switch_update(void *p){
    widget_switch_t *sw=p;
    if(sw==NULL){
        return;
    }

    layout_update(&sw->l);
    layout_animation_t *animation=widget_find_animation(sw);
    switch_drafts_t d;
    if(!switch_get_drafts(animation,&d)){
        return;
    }

    float width=sw->l.width;
    float knob_w=d.knob!=NULL?d.knob->width:0.0f;
    float left=sw->l.x;
    float right=left+width-knob_w;
    if(right<left){
        right=left;
    }

    /* 静止时由布局更新保证旋钮贴住当前状态；动画期间由 animation 推进。 */
    if(animation->status==0&&d.knob!=NULL){
        d.knob->x=sw->on?right:left;
    }

    switch_apply(&d,left,sw->l.y,width,sw->l.height,
        d.knob!=NULL?d.knob->x:left,sw->on,sw->off_color,sw->on_color,
        sw->corner_radius);
}

static void switch_animation(void *a){
    layout_animation_t *animation=a;
    if(animation==NULL){
        return;
    }
    widget_switch_t *sw=(widget_switch_t *)animation->l.parent;
    if(sw==NULL){
        return;
    }

    switch_drafts_t d;
    if(!switch_get_drafts(animation,&d)){
        return;
    }
    if(d.knob==NULL){
        animation->status=0;
        animation->lasting=0;
        return;
    }

    float left=animation->l.x;
    float right=left+animation->l.width-d.knob->width;
    if(right<left){
        right=left;
    }

    unsigned long now=SDL_GetTicks();
    unsigned long elapsed=now-animation->timer;
    animation->timer=now;

    float need=(float)sw->animation_time;
    float step=need>0.0f?(right-left)*((float)elapsed/need):(right-left);

    if(animation->status==1){
        d.knob->x+=step;
        if(d.knob->x>=right){
            d.knob->x=right;
            animation->status=0;
            animation->lasting=0;
        }
    }else if(animation->status==2){
        d.knob->x-=step;
        if(d.knob->x<=left){
            d.knob->x=left;
            animation->status=0;
            animation->lasting=0;
        }
    }

    int on=sw->on;
    switch_apply(&d,left,animation->l.y,animation->l.width,animation->l.height,
        d.knob->x,on,sw->off_color,sw->on_color,sw->corner_radius);
}
/* layout_button 只上报按钮状态，这里翻译成开关切换 */
static void switch_button_callback(int status,void *data){
    widget_switch_t *sw=data;
    if(sw==NULL||!sw->controllable||status!=BUTTON_STATUS_TRIGGER){
        return;
    }

    layout_animation_t *animation=widget_find_animation(sw);
    if(animation==NULL){
        return;
    }

    sw->on=sw->on?0:1;
    animation->timer=SDL_GetTicks();
    animation->status=sw->on?1:2;
    animation->lasting=1;
    switch_update(sw);

    if(sw->callback!=NULL){
        sw->callback(sw->on?1:0,sw->data);
    }
}

widget_switch_t *widget_create_raw_switch(void *parent,float w,float track_h,float knob_h,
    float r,align_t align,unsigned off_color,unsigned on_color,
    unsigned long animation_time,SDL_Texture *knob_icon,
    switch_callback_func callback,void *data){
    if(w<=0.0f||track_h<=0.0f||knob_h<=0.0f||knob_icon==NULL){
        return NULL;
    }

    float corner_radius=r>=0.0f?r:track_h/2.0f;
    float height=MAX(track_h,knob_h);
    float track_r=track_h/2.0f;
    float knob_r=knob_h/2.0f;
    float track_w=knob_r>track_r?w-knob_r*2.0f+track_r*2.0f:w;
    if(track_w<=0.0f){
        track_w=w;
    }

    widget_switch_t *sw=create_layout(
        sizeof(*sw),
        parent,
        w,
        height,
        NULL,
        switch_update,
        NULL,
        NULL,
        align
    );
    if(sw==NULL){
        return NULL;
    }

    sw->on=0;
    sw->controllable=1;
    sw->off_color=off_color;
    sw->on_color=on_color;
    sw->corner_radius=corner_radius;
    sw->animation_time=animation_time;
    sw->callback=callback;
    sw->data=data;

    align_t full=make_align(3,3,1,1,0,0,1.0f,1.0f);
    bbox_rrect_t *bbox=bbox_create_rrect(full,w,height,corner_radius);
    if(bbox==NULL){
        delete_layout((layout_t *)sw);
        return NULL;
    }
    layout_button_t *button=create_layout_button(sw,w,track_h,full,switch_button_callback,sw,bbox,NULL);
    if(button==NULL){
        free(bbox);
        delete_layout((layout_t *)sw);
        return NULL;
    }

    align_t track_align=make_align(3,3,0,0,0.0f,0.0f,0.0f,0.0f);
    align_t on_align=make_align(0,3,0,0,0.0f,0.0f,0.0f,0.0f);
    align_t knob_align=make_align(0,3,0,0,0.0f,0.0f,0.0f,0.0f);
    layout_animation_t *animation=create_layout_animation(
        sw,switch_animation,
        draft_create_rrect(track_align,track_w,track_h,corner_radius,off_color,0),
        draft_create_rrect(on_align,0.0f,track_h,corner_radius,on_color,0),
        draft_create_texture(knob_align,knob_icon,0.0f,knob_h),
        NULL
    );
    if(animation==NULL){
        delete_layout((layout_t *)sw);
        return NULL;
    }
    animation->timer=SDL_GetTicks();

    switch_update(sw);
    return sw;
}

widget_switch_t *widget_create_switch(void *parent,align_t align,switch_callback_func callback,void *data){
    float track_h=get_theme_size("button.height");
    float knob_h=get_theme_size("switch.icon_height");
    if(knob_h<=0.0f){
        knob_h=track_h;
    }
    float width=get_theme_size("switch.width");
    SDL_Texture *knob=get_icon(ICON_KNOB);
    if(width<=0.0f||track_h<=0.0f||knob_h<=0.0f||knob==NULL){
        return NULL;
    }

    return widget_create_raw_switch(
        parent,
        width,
        track_h,
        knob_h,
        get_theme_size("switch.rrect"),
        align,
        get_color("switch.off"),
        get_color("switch.on"),
        get_theme_time("switch.animation_time"),
        knob,
        callback,
        data
    );
}


void widget_switch_set(widget_switch_t *sw,int on){
    if(sw==NULL){
        return;
    }

    int state=on?1:0;
    if((sw->on?1:0)==state){
        return;
    }

    sw->on=state;
    layout_animation_t *animation=widget_find_animation(sw);
    if(animation!=NULL){
        animation->timer=SDL_GetTicks();
        animation->status=sw->on?1:2;
        animation->lasting=1;
    }
    switch_update(sw);
}


typedef struct {
    layout_t l;
    draft_texture_t *text;
}selector_label_t;

static void selector_label_draw(void *p){
    selector_label_t *label=p;
    if(label!=NULL&&label->text!=NULL){
        draft_draw_texture(label->text);
    }
}

static void selector_label_clear(void *p){
    selector_label_t *label=p;
    if(label==NULL){
        return;
    }
    if(label->text!=NULL){
        draft_texture_clear(label->text);
        free(label->text);
        label->text=NULL;
    }
}

static void selector_update(void *p);

static char *selector_strdup(const char *s){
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

static void selector_clear(void *p){
    widget_selector_t *selector=p;
    if(selector==NULL){
        return;
    }
    if(selector->items!=NULL){
        for(size_t i=0;i<selector->item_count;i++){
            free(selector->items[i]);
        }
        free(selector->items);
        selector->items=NULL;
    }
    selector->item_count=0;
}

static selector_label_t *selector_label_at(widget_selector_t *selector,size_t index){
    if(selector==NULL||index>=selector->item_count){
        return NULL;
    }
    size_t seen=0;
    for(size_t i=0;i<selector->l.l.son_size;i++){
        layout_t *son=selector->l.l.sons[i];
        if(son==NULL||son->draw!=selector_label_draw){
            continue;
        }
        if(seen==index){
            return (selector_label_t *)son;
        }
        seen++;
    }
    return NULL;
}

static void selector_label_apply(widget_selector_t *selector,selector_label_t *label,size_t index){
    if(selector==NULL||label==NULL){
        return;
    }

    if(label->text!=NULL){
        draft_texture_clear(label->text);
        free(label->text);
        label->text=NULL;
    }

    const char *text=selector->items!=NULL?selector->items[index]:NULL;
    if(text==NULL){
        text="";
    }
    label->text=draft_create_icon_with_text(
        make_align(selector->vertical?1:3,3,0,0,selector->vertical?12.0f-selector->item_width:0.0f,0.0f,0.0f,0.0f),
        selector->font,
        (char *)text,
        selector->item_width-(selector->vertical?24.0f:0.0f),
        selector->item_height*0.55f,
        selector->text_color
    );
    if(label->text!=NULL){
        label->text->parent=(sublayout_t *)&label->l;
    }
}

static void selector_animation(void *a){
    layout_animation_t *animation=a;
    widget_selector_t *selector=animation!=NULL?(widget_selector_t *)animation->l.parent:NULL;
    if(selector==NULL||animation->draft_size<2){
        return;
    }

    draft_rrect_t *thumb=(draft_rrect_t *)animation->drafts[1];
    if(thumb==NULL){
        animation->lasting=0;
        animation->status=0;
        return;
    }

    float *position=selector->vertical?&thumb->y:&thumb->x;
    unsigned long duration=selector->animation_time;
    if(!animation->lasting||duration==0){
        *position=selector->to_x;
        animation->lasting=0;
        animation->status=0;
        return;
    }

    unsigned long elapsed=SDL_GetTicks()-animation->timer;
    if(elapsed>=duration){
        *position=selector->to_x;
        animation->lasting=0;
        animation->status=0;
        return;
    }

    float t=(float)elapsed/(float)duration;
    *position=selector->from_x+(selector->to_x-selector->from_x)*t;
}

static void selector_update(void *p){
    widget_selector_t *selector=p;
    if(selector==NULL){
        return;
    }

    layout_update(&selector->l.l);

    layout_animation_t *animation=widget_find_animation(selector);
    if(animation==NULL||animation->draft_size<2){
        return;
    }
    layout_update(&animation->l);

    draft_rrect_t *track=(draft_rrect_t *)animation->drafts[0];
    draft_rrect_t *thumb=(draft_rrect_t *)animation->drafts[1];
    if(track==NULL||thumb==NULL){
        return;
    }

    float width=animation->l.width;
    float height=animation->l.height;
    float radius=selector->corner_radius;
    if(radius<0.0f){
        radius=height/2.0f;
    }

    track->x=animation->l.x;
    track->y=animation->l.y;
    track->width=width;
    track->height=height;
    track->r=radius;
    track->auto_radius=0;
    track->color=selector->track_color;
    track->border_color=0;

    if(selector->vertical){
        thumb->x=animation->l.x;
    }else{
        thumb->y=animation->l.y;
    }
    thumb->width=selector->item_width;
    thumb->height=selector->vertical?selector->item_height:height;
    thumb->r=radius;
    thumb->auto_radius=0;
    thumb->color=selector->selected_color;
    thumb->border_color=0;
    if(!animation->lasting){
        if(selector->vertical){
            thumb->y=animation->l.y+selector->now_button*selector->item_height;
        }else{
            thumb->x=animation->l.x+selector->now_button*selector->item_width;
        }
    }
}

static void selector_select(widget_selector_t *selector,size_t index){
    if(selector==NULL||index>=selector->item_count||index==selector->now_button){
        return;
    }

    size_t from=selector->now_button;
    layout_animation_t *animation=widget_find_animation(selector);
    if(animation!=NULL&&animation->draft_size>=2){
        selector_update(selector);
        draft_rrect_t *thumb=(draft_rrect_t *)animation->drafts[1];
        if(thumb!=NULL){
            selector->from_x=selector->vertical?thumb->y:thumb->x;
            selector->to_x=selector->vertical?animation->l.y+index*selector->item_height:
                animation->l.x+index*selector->item_width;
            selector->now_button=index;
            animation->timer=SDL_GetTicks();
            animation->lasting=1;
            animation->status=1;
            if(animation->animation!=NULL){
                animation->animation(animation);
            }
        }else{
            selector->now_button=index;
        }
    }else{
        selector->now_button=index;
    }

    if(selector->callback!=NULL){
        selector->callback(selector->now_button,from,selector->data);
    }
}

static void selector_mouse(void *p){
    widget_selector_t *selector=p;
    if(selector==NULL){
        return;
    }

    int pressed=get_mouse_left();
    if(selector->controllable&&pressed&&!selector->last_left){
        float mouse_x=get_mouse_x();
        float mouse_y=get_mouse_y();
        int inside=mouse_x>=selector->l.l.x&&mouse_x<=selector->l.l.x+selector->l.l.width
                && mouse_y>=selector->l.l.y&&mouse_y<=selector->l.l.y+selector->l.l.height;
        if(inside&&selector->item_width>0.0f){
            float local=selector->vertical?mouse_y-selector->l.l.y:mouse_x-selector->l.l.x;
            float extent=selector->vertical?selector->item_height:selector->item_width;
            size_t index=(size_t)(local/extent);
            if(index<selector->item_count){
                selector_select(selector,index);
            }
        }
    }
    selector->last_left=pressed?1u:0u;
}

widget_selector_t *widget_create_raw_selector(void *parent,align_t align,float item_width,
    float height,float r,TTF_Font *font,const char *const *items,size_t count,
    unsigned track_color,unsigned selected_color,unsigned text_color,
    unsigned long animation_time,
    selector_callback_func callback,void *data){
    if(item_width<=0.0f||height<=0.0f||font==NULL||count==0){
        return NULL;
    }

    float width=item_width*(float)count;
    if(width<=0.0f){
        return NULL;
    }

    widget_selector_t *selector=(widget_selector_t *)create_layout(
        sizeof(*selector),
        parent,
        width,
        height,
        NULL,
        selector_update,
        selector_clear,
        selector_mouse,
        align
    );
    if(selector==NULL){
        return NULL;
    }

    selector->now_button=0;
    selector->controllable=1;
    selector->callback=callback;
    selector->data=data;
    selector->item_count=count;
    selector->item_width=item_width;
    selector->corner_radius=r;
    selector->from_x=0.0f;
    selector->to_x=0.0f;
    selector->last_left=0;
    selector->font=font;
    selector->item_height=height;
    selector->text_color=text_color;
    selector->track_color=track_color;
    selector->selected_color=selected_color;
    selector->animation_time=animation_time;

    selector->items=calloc(count,sizeof(*selector->items));
    if(selector->items==NULL){
        delete_layout((layout_t *)selector);
        return NULL;
    }
    for(size_t i=0;i<count;i++){
        const char *text=items!=NULL?items[i]:NULL;
        if(text!=NULL){
            selector->items[i]=selector_strdup(text);
            if(selector->items[i]==NULL){
                delete_layout((layout_t *)selector);
                return NULL;
            }
        }
    }

    align_t zero=make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f);
    layout_animation_t *animation=create_layout_animation(
        selector,selector_animation,
        draft_create_rrect(zero,width,height,r>=0.0f?r:height/2.0f,track_color,0),
        draft_create_rrect(zero,item_width,height,r>=0.0f?r:height/2.0f,selected_color,0),
        NULL
    );
    if(animation==NULL){
        delete_layout((layout_t *)selector);
        return NULL;
    }
    animation->timer=SDL_GetTicks();
    animation->lasting=0;
    animation->status=0;

    for(size_t i=0;i<count;i++){
        selector_label_t *label=create_layout(
            sizeof(*label),
            (layout_t *)selector,
            item_width,
            height,
            selector_label_draw,
            layout_update,
            selector_label_clear,
            NULL,
            make_align(1,3,0,1,item_width*((float)i-(float)count),0.0f,0.0f,1.0f)
        );
        if(label==NULL){
            delete_layout((layout_t *)selector);
            return NULL;
        }
        selector_label_apply(selector,label,i);
    }

    selector_update(selector);
    return selector;
}

void set_selector_item(widget_selector_t *selector,size_t i,const char *text){
    if(selector==NULL||i>=selector->item_count||selector->items==NULL){
        return;
    }

    char *copy=selector_strdup(text);
    if(text!=NULL&&copy==NULL){
        return;
    }
    free(selector->items[i]);
    selector->items[i]=copy;

    selector_label_t *label=selector_label_at(selector,i);
    if(label!=NULL){
        selector_label_apply(selector,label,i);
    }

    selector_update(selector);
    update_sons(selector);
}

void set_selector_item_width(widget_selector_t *selector,float width){
    if(selector==NULL||width<=0.0f||selector->item_count==0){
        return;
    }

    selector->item_width=width;
    selector->l.l.width=selector->vertical?width:width*(float)selector->item_count;
    selector->l.l.height=selector->vertical?selector->item_height*(float)selector->item_count:
        selector->item_height;

    size_t index=0;
    for(size_t i=0;i<selector->l.l.son_size;i++){
        layout_t *son=selector->l.l.sons[i];
        if(son==NULL||son->draw!=selector_label_draw){
            continue;
        }
        selector_label_t *label=(selector_label_t *)son;
        label->l.width=width;
        label->l.height=selector->item_height;
        label->l.align=selector->vertical?
            make_align(1,1,0,0,-width,selector->item_height*((float)index-(float)selector->item_count),0.0f,0.0f):
            make_align(1,3,0,1,width*((float)index-(float)selector->item_count),0.0f,0.0f,1.0f);
        selector_label_apply(selector,label,index);
        index++;
    }

    layout_animation_t *animation=widget_find_animation(selector);
    if(animation!=NULL){
        animation->lasting=0;
        animation->status=0;
    }
    selector->from_x=selector->vertical?selector->l.l.y+(float)selector->now_button*selector->item_height:
        selector->l.l.x+(float)selector->now_button*width;
    selector->to_x=selector->from_x;

    selector_update(selector);
    update_sons(selector);
}

void set_selector_vertical(widget_selector_t *selector,int vertical){
    if(selector==NULL){
        return;
    }
    selector->vertical=vertical?1u:0u;
    set_selector_item_width(selector,selector->item_width);
}

widget_selector_t *widget_create_selector(void *parent,align_t align,float item_width,
    selector_callback_func callback,void *data,...){
    if(item_width<=0.0f){
        return NULL;
    }

    darray_t(const char*) items;
    da_init(&items);

    va_list arg;
    va_start(arg,data);
    const char *text=NULL;
    while((text=va_arg(arg,const char *))!=NULL){
        if(da_add(sizeof(text),&items,&text)!=0){
            da_clear(&items);
            va_end(arg);
            return NULL;
        }
    }
    va_end(arg);

    if(items.size==0){
        da_clear(&items);
        return NULL;
    }

    TTF_Font *font=obtain_font(get_font(TEXT_CONTEXT),get_text_size(TEXT_CONTEXT));
    if(font==NULL){
        da_clear(&items);
        return NULL;
    }

    float height=get_theme_size("button.height");
    int line_height=TTF_GetFontHeight(font);
    if(line_height>0&&height<(float)line_height){
        height=(float)line_height;
    }

    widget_selector_t *selector=widget_create_raw_selector(
        parent,
        align,
        item_width,
        height,
        get_theme_size("selector.rrect"),
        font,
        items.arr,
        items.size,
        theme_color_or("selector.track",get_color("switch.off")),
        theme_color_or("selector.selected",get_color("switch.on")),
        get_text_color(TEXT_CONTEXT),
        get_theme_time("switch.animation_time"),
        callback,
        data
    );
    da_clear(&items);
    return selector;
}

widget_selector_t *widget_create_selector_title(void *parent,align_t align,float item_width,
    selector_callback_func callback,void *data,...){
    if(item_width<=0.0f){
        return NULL;
    }

    darray_t(const char*) items;
    da_init(&items);

    va_list arg;
    va_start(arg,data);
    const char *text=NULL;
    while((text=va_arg(arg,const char *))!=NULL){
        if(da_add(sizeof(text),&items,&text)!=0){
            da_clear(&items);
            va_end(arg);
            return NULL;
        }
    }
    va_end(arg);

    if(items.size==0){
        da_clear(&items);
        return NULL;
    }

    TTF_Font *font=obtain_font(get_font(TEXT_TITLE),get_text_size(TEXT_TITLE));
    if(font==NULL){
        da_clear(&items);
        return NULL;
    }

    float button_height=get_theme_size("button.height");
    float height=MAX((float)TTF_GetFontHeight(font),button_height);

    widget_selector_t *selector=widget_create_raw_selector(
        parent,
        align,
        item_width,
        height,
        get_theme_size("selector.rrect"),
        font,
        items.arr,
        items.size,
        theme_color_or("selector.track",get_color("switch.off")),
        theme_color_or("selector.selected",get_color("switch.on")),
        get_text_color(TEXT_TITLE),
        get_theme_time("switch.animation_time"),
        callback,
        data
    );
    da_clear(&items);
    return selector;
}

/* ---- tabs ---- */

static void tabs_show_page(widget_tabs_t *tabs,size_t index){
    if(tabs==NULL){
        return;
    }
    tabs->now_page=index;

    for(size_t i=0;i<tabs->page_count;i++){
        layout_t *page=tabs->pages!=NULL?tabs->pages[i]:NULL;
        if(page==NULL){
            continue;
        }
        unsigned selected=(i==index)?1u:0u;
        page->enable=selected;
        page->active=selected;
    }
}

/* tabs 接管 selector 的 callback：先切页面，再转发给 selector 原来的 callback。 */
static void tabs_selector_callback(size_t now,size_t from,void *data){
    widget_tabs_t *tabs=data;
    if(tabs==NULL){
        return;
    }

    tabs_show_page(tabs,now);

    if(tabs->selector_callback!=NULL){
        tabs->selector_callback(now,from,tabs->selector_data);
    }
}

static void tabs_resize_selector(widget_tabs_t *tabs){
    if(tabs==NULL||tabs->selector==NULL||tabs->selector->vertical||tabs->selector->item_count==0){
        return;
    }

    widget_selector_t *selector=tabs->selector;
    if(selector->l.l.parent!=(sublayout_t *)tabs){
        return;
    }
    float item_width=tabs->l.width/(float)selector->item_count;
    if(item_width<=0.0f){
        return;
    }

    float diff=item_width-selector->item_width;
    if(diff<0.0f){
        diff=-diff;
    }
    if(diff<=0.01f){
        return;
    }

    selector->item_width=item_width;
    selector->l.l.width=tabs->l.width;

    size_t label_index=0;
    for(size_t i=0;i<selector->l.l.son_size;i++){
        layout_t *label=selector->l.l.sons[i];
        if(label==NULL||label->draw!=selector_label_draw){
            continue;
        }
        label->width=item_width;
        label->align=make_align(1,3,0,1,
            item_width*((float)label_index-(float)selector->item_count),
            0.0f,0.0f,1.0f);
        selector_label_apply(selector,(selector_label_t *)label,label_index);
        label_index++;
    }

    layout_animation_t *animation=widget_find_animation(selector);
    if(animation==NULL||!animation->lasting){
        selector->from_x=selector->l.l.x+(float)selector->now_button*item_width;
        selector->to_x=selector->from_x;
    }
}

static void tabs_update(void *p){
    widget_tabs_t *tabs=p;
    if(tabs==NULL){
        return;
    }
    layout_update(&tabs->l);

    if(tabs->get_size!=NULL){
        float width=tabs->l.width;
        float height=tabs->l.height;
        tabs->get_size(&width,&height);
        if(width>0.0f){
            tabs->l.width=width;
        }
        if(height>0.0f){
            tabs->l.height=height;
        }
    }

    /* 只有 orphan selector 才由 tabs 接管布局；有父布局的 selector
     * 保持原来的位置和宽度。 */
    if(tabs->selector!=NULL&&tabs->selector->l.l.parent==(sublayout_t *)tabs){
        tabs->selector->l.l.x=tabs->l.x;
        tabs->selector->l.l.y=tabs->l.y;
        if(!tabs->selector->vertical){
            tabs->selector->l.l.width=tabs->l.width;
            tabs_resize_selector(tabs);
        }
    }

    /* 页面和 tabs 一样大：selector 不占用内容区，而是浮在页面之上。
     * 内容需要避开 selector 时由页面/列表自己的偏移量处理。 */
    for(size_t i=0;i<tabs->page_count;i++){
        layout_t *page=tabs->pages!=NULL?tabs->pages[i]:NULL;
        if(page==NULL){
            continue;
        }
        page->align=make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f);
        page->x=tabs->l.x;
        page->y=tabs->l.y;
        page->width=tabs->l.width;
        page->height=tabs->l.height;
    }

}

static void tabs_clear(void *p){
    widget_tabs_t *tabs=p;
    if(tabs==NULL){
        return;
    }

    /* 外部 selector 不归 tabs 所有，删除 tabs 时恢复它原来的 callback。
     * 如果 selector 是 tabs 的子布局，它已经先被 delete_layout() 删除，不能再访问。 */
    if(tabs->selector!=NULL&&!tabs->selector_attached){
        if(tabs->selector->callback==tabs_selector_callback&&
           tabs->selector->data==tabs){
            tabs->selector->callback=tabs->selector_callback;
            tabs->selector->data=tabs->selector_data;
        }
    }

    /* 页面是 tabs 的直接子布局，delete_layout() 已经先删掉它们；
     * 这里只释放页面指针数组。 */
    free(tabs->pages);
    tabs->pages=NULL;
    tabs->page_count=0;
    tabs->selector=NULL;
}

static int tabs_attach_page(widget_tabs_t *tabs,layout_t *page,size_t index){
    if(tabs==NULL||page==NULL){
        return 0;
    }
    if(!layout_attach(page,(layout_t *)tabs)){
        return 0;
    }

    page->align=make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f);
    unsigned selected=(index==tabs->now_page)?1u:0u;
    page->enable=selected;
    page->active=selected;
    return 1;
}

void widget_set_tabs(widget_tabs_t *tabs,void *l,size_t n){
    if(tabs==NULL){
        return;
    }
    layout_t **new_pages=(layout_t **)l;
    if(n>0&&new_pages==NULL){
        return;
    }

    for(size_t i=0;i<tabs->page_count;i++){
        layout_t *old=tabs->pages!=NULL?tabs->pages[i]:NULL;
        if(old!=NULL){
            layout_detach(old);
            delete_layout(old);
        }
    }
    free(tabs->pages);
    tabs->pages=NULL;
    tabs->page_count=0;

    if(n==0){
        return;
    }

    tabs->pages=calloc(n,sizeof(*tabs->pages));
    if(tabs->pages==NULL){
        return;
    }
    tabs->page_count=n;

    for(size_t i=0;i<n;i++){
        layout_t *page=new_pages[i];
        if(page==NULL){
            continue;
        }
        if(tabs_attach_page(tabs,page,i)){
            tabs->pages[i]=page;
        }else{
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        "widget_set_tabs: failed to attach page %zu",i);
        }
    }

    tabs_show_page(tabs,tabs->now_page);
    tabs_update(tabs);
}

void widget_set_tab(widget_tabs_t *tabs,void *l,size_t index){
    if(tabs==NULL){
        return;
    }

    if(index>=tabs->page_count){
        size_t old_count=tabs->page_count;
        size_t new_count=index+1;
        layout_t **pages=realloc(tabs->pages,new_count*sizeof(*pages));
        if(pages==NULL){
            return;
        }
        tabs->pages=pages;
        for(size_t i=old_count;i<new_count;i++){
            tabs->pages[i]=NULL;
        }
        tabs->page_count=new_count;
    }

    layout_t *old=tabs->pages[index];
    if(old!=NULL){
        layout_detach(old);
        delete_layout(old);
        tabs->pages[index]=NULL;
    }

    if(l==NULL){
        return;
    }

    layout_t *page=l;
    if(tabs_attach_page(tabs,page,index)){
        tabs->pages[index]=page;
    }else{
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "widget_set_tab: failed to attach page %zu",index);
    }
    tabs_update(tabs);
}

void widget_tabs_select(widget_tabs_t *tabs,size_t index){
    if(tabs==NULL){
        return;
    }

    if(tabs->selector!=NULL){
        if(index>=tabs->selector->item_count){
            return;
        }
        if(index==tabs->selector->now_button){
            tabs_show_page(tabs,index);
            return;
        }
        selector_select(tabs->selector,index);
        tabs_show_page(tabs,index);
        return;
    }

    if(index<tabs->page_count&&tabs->pages[index]!=NULL){
        tabs_show_page(tabs,index);
    }
}

widget_tabs_t *widget_create_tabs(void *parent,align_t align,widget_size_func get_size,widget_selector_t *selector){
    float width=0.0f;
    float height=0.0f;
    if(parent!=NULL){
        layout_t *p=parent;
        width=p->width;
        height=p->height;
    }
    if(get_size!=NULL){
        float wanted_w=width;
        float wanted_h=height;
        get_size(&wanted_w,&wanted_h);
        if(wanted_w>0.0f){
            width=wanted_w;
        }
        if(wanted_h>0.0f){
            height=wanted_h;
        }
    }
    if(width<=0.0f||height<=0.0f){
        return NULL;
    }

    widget_tabs_t *tabs=(widget_tabs_t *)create_layout(
        sizeof(*tabs),
        parent,
        width,
        height,
        NULL,
        tabs_update,
        tabs_clear,
        NULL,
        align
    );
    if(tabs==NULL){
        return NULL;
    }

    tabs->get_size=get_size;
    tabs->pages=NULL;
    tabs->page_count=0;
    tabs->selector=selector;
    tabs->selector_callback=selector!=NULL?selector->callback:NULL;
    tabs->selector_data=selector!=NULL?selector->data:NULL;
    tabs->selector_attached=0;
    tabs->now_page=selector!=NULL?selector->now_button:0;

    if(selector==NULL){
        return tabs;
    }

    /* 页面铺满 tabs，selector 是浮在页面上的控件：绘制时延后到页面之后。 */
    selector->l.l.draw_last=1;

    if(selector->l.l.parent==NULL){
        if(!layout_attach((layout_t*)selector,(layout_t*)tabs)){
            layout_detach(&tabs->l);
            delete_layout((layout_t*)tabs);
            return NULL;
        }
        selector->l.l.align=make_align(0,0,1,0,0.0f,0.0f,1.0f,0.0f);
        tabs->selector_attached=1;
    }else if(selector->l.l.parent==(sublayout_t *)tabs){
        tabs->selector_attached=1;
    }

    /* 保存原 callback 后覆盖为 tabs 的转发函数。 */
    selector->callback=tabs_selector_callback;
    selector->data=tabs;

    return tabs;
}


/* ---- 侧栏导航 ---- */

#define SIDEBAR_MIN_WIDTH 148.0f
#define SIDEBAR_MAX_WIDTH 320.0f
#define SIDEBAR_COMPACT_WIDTH 52.0f
#define SIDEBAR_INSET 8.0f
#define SIDEBAR_HANDLE_WIDTH 7.0f
#define SIDEBAR_ROW_TOP 64.0f
#define SIDEBAR_ROW_HEIGHT 38.0f
#define SIDEBAR_ROW_STEP 42.0f

#define SIDEBAR_NONE SIZE_MAX
#define SIDEBAR_TOGGLE (SIZE_MAX-1)
#define SIDEBAR_DIVIDER (SIZE_MAX-2)

static float sidebar_max_width(const widget_sidebar_t *view){
    return SDL_min(SIDEBAR_MAX_WIDTH,view->l.width-view->content_min_width);
}

static void sidebar_update(void *p){
    widget_sidebar_t *view=p;
    layout_update(&view->l);
    float max_width=sidebar_max_width(view);
    view->compact=view->collapsed||max_width<SIDEBAR_MIN_WIDTH;
    view->sidebar_width=view->compact?SDL_min(SIDEBAR_COMPACT_WIDTH,view->l.width):
        SDL_clamp(view->preferred_width,SIDEBAR_MIN_WIDTH,max_width);

    layout_t *pane=&view->tabs->l;
    pane->x=view->l.x+view->sidebar_width;
    pane->y=view->l.y;
    pane->width=view->l.width-view->sidebar_width;
    pane->height=view->l.height;
}

static SDL_FRect sidebar_toggle_box(const widget_sidebar_t *view){
    return (SDL_FRect){
        .x=view->l.x+view->sidebar_width-(view->compact?42.0f:44.0f),
        .y=view->l.y+12.0f,
        .w=32.0f,
        .h=32.0f
    };
}

static SDL_FRect sidebar_row_box(const widget_sidebar_t *view,size_t item){
    return (SDL_FRect){
        .x=view->l.x+SIDEBAR_INSET,
        .y=view->l.y+SIDEBAR_ROW_TOP+item*SIDEBAR_ROW_STEP,
        .w=view->sidebar_width-2.0f*SIDEBAR_INSET,
        .h=SIDEBAR_ROW_HEIGHT
    };
}

static void sidebar_fill_box(float x,float y,float width,float height,unsigned color){
    layout_rect_t box={.l={.x=x,.y=y,.width=width,.height=height},.color=color};
    rect_draw(&box);
}

static void sidebar_fill_round(SDL_FRect box,float radius,unsigned color){
    draft_rrect_t draft={
        .x=box.x,.y=box.y,.width=box.w,.height=box.h,.r=radius,.color=color
    };
    draft_draw_rrect(&draft);
}

static void sidebar_draw_text(draft_text_t *label,float x,float center_y,unsigned color){
    if(label->color!=color){
        label->color=color;
        draft_text_clear(label);
    }
    if(label->cache==NULL&&label->context[0]!='\0'){
        draft_text_rebuild_cache(label);
    }
    label->x=x;
    label->y=center_y-label->height/2.0f;
    draft_draw_text(label);
}

static void sidebar_draw_toggle(const widget_sidebar_t *view,SDL_Renderer *target,
    unsigned hover_color,unsigned text_color){
    SDL_FRect box=sidebar_toggle_box(view);
    if(view->hover==SIDEBAR_TOGGLE){
        sidebar_fill_round(box,5.0f,hover_color);
    }

    /* 小窗格和朝向箭头共用一个图形，紧凑模式下也能找到展开入口。 */
    float x=box.x+7.0f;
    float y=box.y+9.0f;
    SDL_FRect panel={.x=x,.y=y,.w=18.0f,.h=14.0f};
    SDL_SetRenderDrawColor(target,(Uint8)(text_color>>24),(Uint8)(text_color>>16),
        (Uint8)(text_color>>8),(Uint8)text_color);
    SDL_RenderRect(target,&panel);
    SDL_RenderLine(target,x+5.0f,y+1.0f,x+5.0f,y+13.0f);
    float tip=x+(view->compact?14.0f:9.0f);
    float tail=x+(view->compact?10.0f:13.0f);
    SDL_FPoint arrow[]={
        {.x=tail,.y=y+4.0f},{.x=tip,.y=y+7.0f},{.x=tail,.y=y+10.0f}
    };
    SDL_RenderLines(target,arrow,3);
}

static void sidebar_draw(void *p){
    widget_sidebar_t *view=p;
    SDL_Renderer *target=get_renderer();
    unsigned divider=get_color("color.3");
    unsigned accent=theme_color_or("input.focus_border",get_color("color.2"));
    unsigned hover=theme_color_or("sidebar.hover",get_color("button.highlight"));
    unsigned selected=theme_color_or("sidebar.selected",
        theme_color_or("selector.selected",get_color("button.confirm")));
    unsigned text=get_text_color(TEXT_CONTEXT);
    float seam=view->l.x+view->sidebar_width;
    sidebar_fill_box(view->l.x,view->l.y,view->sidebar_width,view->l.height,get_color("color.0"));
    sidebar_fill_box(seam-1.0f,view->l.y,1.0f,view->l.height,divider);

    if(!view->compact){
        sidebar_draw_text(view->brand,view->l.x+16.0f,view->l.y+28.0f,get_text_color(TEXT_TITLE));
        int resizing=view->hover==SIDEBAR_DIVIDER||view->pressed==SIDEBAR_DIVIDER;
        unsigned grip=resizing?accent:theme_color_or("sidebar.grip",get_text_color(TEXT_SUBTITLE));
        float grip_y=view->l.y+view->l.height/2.0f;
        for(int i=-1;i<=1;i++){
            sidebar_fill_box(seam-5.0f,grip_y+i*5.0f,3.0f,2.0f,grip);
        }
        if(resizing){
            sidebar_fill_box(seam-1.0f,view->l.y,1.0f,view->l.height,accent);
        }
    }
    sidebar_draw_toggle(view,target,hover,
        sidebar_max_width(view)>=SIDEBAR_MIN_WIDTH?text:get_text_color(TEXT_SUBTITLE));

    for(size_t item=0;item<view->count;item++){
        SDL_FRect box=sidebar_row_box(view,item);
        float center_y=box.y+box.h/2.0f;
        if(view->tabs->now_page==item){
            sidebar_fill_round(box,5.0f,selected);
            sidebar_fill_box(box.x,center_y-8.0f,2.0f,16.0f,accent);
        }else if(view->hover==item){
            sidebar_fill_round(box,5.0f,hover);
        }

        SDL_Texture *icon=get_icon(view->items[item].icon);
        if(icon!=NULL){
            SDL_FRect dst={
                .x=box.x+(view->compact?(box.w-18.0f)/2.0f:12.0f),
                .y=center_y-9.0f,.w=18.0f,.h=18.0f
            };
            SDL_RenderTexture(target,icon,NULL,&dst);
        }
        if(!view->compact){
            sidebar_draw_text(view->items[item].label,box.x+40.0f,center_y,text);
        }
    }
}

static int sidebar_contains(const widget_sidebar_t *view,SDL_FPoint point){
    SDL_FRect box={.x=view->l.x,.y=view->l.y,.w=view->sidebar_width,.h=view->l.height};
    return SDL_PointInRectFloat(&point,&box);
}

static size_t sidebar_hit(const widget_sidebar_t *view,SDL_FPoint point){
    if(!sidebar_contains(view,point)){
        return SIDEBAR_NONE;
    }
    if(!view->compact&&point.x>=view->l.x+view->sidebar_width-SIDEBAR_HANDLE_WIDTH){
        return SIDEBAR_DIVIDER;
    }
    SDL_FRect toggle=sidebar_toggle_box(view);
    if(sidebar_max_width(view)>=SIDEBAR_MIN_WIDTH&&SDL_PointInRectFloat(&point,&toggle)){
        return SIDEBAR_TOGGLE;
    }
    for(size_t item=0;item<view->count;item++){
        SDL_FRect row=sidebar_row_box(view,item);
        if(SDL_PointInRectFloat(&point,&row)){
            return item;
        }
    }
    return SIDEBAR_NONE;
}

static void sidebar_set_hover(widget_sidebar_t *view,size_t target){
    view->hover=target;
    if(view->resize_cursor==NULL){
        return;
    }
    if(target==SIDEBAR_DIVIDER){
        if(SDL_GetCursor()!=view->resize_cursor){
            SDL_SetCursor(view->resize_cursor);
        }
    }else if(SDL_GetCursor()==view->resize_cursor){
        SDL_SetCursor(SDL_GetDefaultCursor());
    }
}

static void sidebar_resize(widget_sidebar_t *view,float x){
    float max_width=sidebar_max_width(view);
    if(max_width>=SIDEBAR_MIN_WIDTH){
        view->preferred_width=SDL_clamp(SDL_roundf(x-view->l.x+view->drag_offset),
            SIDEBAR_MIN_WIDTH,max_width);
        sidebar_update(view);
    }
}

int widget_sidebar_handle_event(widget_sidebar_t *view,const SDL_Event *event){
    SDL_Window *window=get_window();
    if(view==NULL||event==NULL||window==NULL||SDL_GetWindowFromEvent(event)!=window||
       !view->l.enable||!view->l.active){
        return 0;
    }

    if(event->type==SDL_EVENT_WINDOW_FOCUS_LOST){
        view->owns_press=0;
        view->pressed=SIDEBAR_NONE;
        sidebar_set_hover(view,SIDEBAR_NONE);
    }else if(event->type==SDL_EVENT_WINDOW_MOUSE_LEAVE&&view->pressed!=SIDEBAR_DIVIDER){
        sidebar_set_hover(view,SIDEBAR_NONE);
    }else if(event->type==SDL_EVENT_MOUSE_MOTION){
        if(view->pressed==SIDEBAR_DIVIDER){
            sidebar_resize(view,event->motion.x);
            /* 拖住分隔线时，内容区控件不接收悬停。 */
            set_mouse_pos(SDL_min(event->motion.x,view->l.x+view->sidebar_width-1.0f),event->motion.y);
            return 1;
        }
        sidebar_set_hover(view,sidebar_hit(view,(SDL_FPoint){.x=event->motion.x,.y=event->motion.y}));
    }else if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN||event->type==SDL_EVENT_MOUSE_BUTTON_UP){
        if(event->button.button!=SDL_BUTTON_LEFT){
            return 0;
        }
        SDL_FPoint point={.x=event->button.x,.y=event->button.y};
        size_t target=sidebar_hit(view,point);
        if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN&&sidebar_contains(view,point)){
            set_mouse_pos(point.x,point.y);
            layout_input_blur();
            view->owns_press=1;
            view->pressed=target;
            sidebar_set_hover(view,target);
            view->drag_offset=view->l.x+view->sidebar_width-point.x;
            return 1;
        }
        if(event->type==SDL_EVENT_MOUSE_BUTTON_UP&&view->owns_press){
            size_t pressed=view->pressed;
            view->owns_press=0;
            view->pressed=SIDEBAR_NONE;
            set_mouse_pos(point.x,point.y);
            if(pressed==SIDEBAR_DIVIDER){
                sidebar_resize(view,point.x);
            }else if(pressed==target&&target==SIDEBAR_TOGGLE){
                view->collapsed=!view->collapsed;
                sidebar_update(view);
            }else if(pressed==target&&target<view->count){
                widget_tabs_select(view->tabs,target);
            }
            sidebar_set_hover(view,sidebar_hit(view,point));
            return 1;
        }
    }
    return 0;
}

static void sidebar_free_text(draft_text_t *text){
    if(text!=NULL){
        draft_text_clear(text);
        SDL_free(text->context);
        free(text);
    }
}

static void sidebar_clear(void *p){
    widget_sidebar_t *view=p;
    sidebar_set_hover(view,SIDEBAR_NONE);
    if(view->resize_cursor!=NULL){
        SDL_DestroyCursor(view->resize_cursor);
    }
    sidebar_free_text(view->brand);
    for(size_t i=0;i<view->count;i++){
        sidebar_free_text(view->items[i].label);
    }
    free(view->items);
}

static draft_text_t *sidebar_create_text(TTF_Font *font,const char *text,float width,unsigned color){
    char *copy=SDL_strdup(text!=NULL?text:"");
    if(copy==NULL){
        return NULL;
    }
    draft_text_t *label=draft_create_text(make_align_free(),font,copy,width,0.0f,color);
    if(label==NULL){
        SDL_free(copy);
    }
    return label;
}

widget_sidebar_t *widget_create_sidebar(layout_t *parent,align_t align,float content_min_width,
    const char *title,const widget_sidebar_item_t *items,size_t count){
    if(parent==NULL||items==NULL||count==0||count>=SIDEBAR_DIVIDER){
        return NULL;
    }
    TTF_Font *title_font=obtain_font(get_font(TEXT_SUBTITLE),get_text_size(TEXT_SUBTITLE));
    TTF_Font *font=obtain_font(get_font(TEXT_CONTEXT),get_text_size(TEXT_CONTEXT));
    if(title_font==NULL||font==NULL){
        return NULL;
    }

    widget_sidebar_t *view=create_layout(sizeof(*view),parent,parent->width,parent->height,
        sidebar_draw,sidebar_update,sidebar_clear,NULL,align);
    if(view==NULL){
        return NULL;
    }

    view->content_min_width=SDL_max(0.0f,content_min_width);
    view->preferred_width=get_theme_size("sidebar.width");
    view->hover=SIDEBAR_NONE;
    view->pressed=SIDEBAR_NONE;
    view->tabs=widget_create_tabs(&view->l,make_align_free(),NULL,NULL);
    view->items=calloc(count,sizeof(*view->items));
    view->brand=sidebar_create_text(title_font,title,SIDEBAR_MIN_WIDTH-62.0f,
        get_text_color(TEXT_TITLE));
    if(view->tabs==NULL||view->items==NULL||view->brand==NULL){
        goto fail;
    }

    view->count=count;
    for(size_t i=0;i<count;i++){
        view->items[i].icon=items[i].icon;
        view->items[i].label=sidebar_create_text(font,items[i].text,SIDEBAR_MIN_WIDTH-60.0f,
            get_text_color(TEXT_CONTEXT));
        if(view->items[i].label==NULL){
            goto fail;
        }
    }

    view->resize_cursor=SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_EW_RESIZE);
    sidebar_update(view);
    return view;

fail:
    layout_detach(&view->l);
    delete_layout(&view->l);
    return NULL;
}

widget_tabs_t *widget_sidebar_get_tabs(widget_sidebar_t *sidebar){
    return sidebar!=NULL?sidebar->tabs:NULL;
}


static void slider_update(void *p);
static void slider_draw(void *p);
static void slider_mouse(void *p);
static void slider_clear(void *p);

static float slider_view_size(const widget_slider_t *slider){
    return slider->direction?slider->l.width:slider->l.height;
}

static float slider_content_size(const widget_slider_t *slider){
    float view=slider_view_size(slider);
    return slider->all_height>view?slider->all_height:view;
}

static int slider_can_scroll(const widget_slider_t *slider){
    return slider->all_height>slider_view_size(slider);
}

static float slider_thumb_size(const widget_slider_t *slider){
    float view=slider_view_size(slider);
    float content=slider_content_size(slider);
    if(view<=0.0f){
        return 0.0f;
    }
    if(content<=view){
        return view;
    }

    float thumb=view*view/content;
    if(thumb<slider->least_height){
        thumb=slider->least_height;
    }
    return thumb>view?view:thumb;
}

static float slider_max_offset(const widget_slider_t *slider){
    float view=slider_view_size(slider);
    float content=slider_content_size(slider);
    return content>view?content-view:0.0f;
}

static void slider_clamp_offset(widget_slider_t *slider){
    float max=slider_max_offset(slider);
    if(slider->offset<0.0f){
        slider->offset=0.0f;
    }else if(slider->offset>max){
        slider->offset=max;
    }
}

/* 使用 color_gradient 从当前滑块色渐变到全透明；返回 0 表示完全透明。 */
static unsigned slider_color(widget_slider_t *slider){
    unsigned base=get_color(slider->dragging?"slider.highlight":"slider.normal");
    if(slider->lasting_time==0){
        return base;
    }

    unsigned long now=SDL_GetTicks();
    if(now-slider->active_time<=slider->lasting_time){
        return base;
    }

    unsigned long elapsed=now-slider->active_time-slider->lasting_time;
    return color_gradient(0,base,elapsed,slider->slider_animation_time);
}

static void slider_update(void *p){
    widget_slider_t *slider=p;
    if(slider==NULL){
        return;
    }

    layout_update(&slider->l);
    if(slider->slider==NULL){
        return;
    }

    if(!slider_can_scroll(slider)){
        slider->offset=0.0f;
        slider->dragging=0;
        slider->active_time=SDL_GetTicks();
        slider->slider->color=0;
        return;
    }

    float view=slider_view_size(slider);
    float thumb=slider_thumb_size(slider);
    float max_offset=slider_max_offset(slider);
    slider_clamp_offset(slider);

    float mouse_x=get_mouse_x();
    float mouse_y=get_mouse_y();
    int inside=mouse_x>=slider->l.x&&mouse_x<=slider->l.x+slider->l.width
            && mouse_y>=slider->l.y&&mouse_y<=slider->l.y+slider->l.height;
    if(slider->dragging||inside){
        slider->active_time=SDL_GetTicks();
    }

    unsigned color=slider_color(slider);
    if((color&0xFF)==0){
        slider->slider->color=0;
        return;
    }

    float travel=view-thumb;
    float position=max_offset>0.0f?slider->offset/max_offset*travel:0.0f;

    if(slider->direction){
        slider->slider->x=slider->l.x+position;
        slider->slider->y=slider->l.y;
        slider->slider->width=thumb;
        slider->slider->height=slider->l.height;
    }else{
        slider->slider->x=slider->l.x;
        slider->slider->y=slider->l.y+position;
        slider->slider->width=slider->l.width;
        slider->slider->height=thumb;
    }

    float r=get_theme_size("slider.rrect");
    float limit=(slider->slider->width<slider->slider->height
                ?slider->slider->width:slider->slider->height)/2.0f;
    if(r<0.0f||r>limit){
        r=limit;
    }
    slider->slider->r=r;
    slider->slider->auto_radius=0;
    slider->slider->color=color;
    slider->slider->border_color=0;
}

static void slider_draw(void *p){
    widget_slider_t *slider=p;
    if(slider==NULL||slider->slider==NULL||(slider->slider->color&0xFF)==0){
        return;
    }
    draft_draw_rrect(slider->slider);
}

static void slider_clear(void *p){
    widget_slider_t *slider=p;
    if(slider==NULL){
        return;
    }
    free(slider->slider);
    slider->slider=NULL;
}

void widget_slider_set(widget_slider_t *slider,float offset){
    if(slider==NULL){
        return;
    }
    slider->offset=offset;
    slider_clamp_offset(slider);
    slider_update(slider);
}

float widget_slider_get(const widget_slider_t *slider){
    return slider!=NULL?slider->offset:0.0f;
}

widget_slider_t *create_layout_slider(void *parent,align_t align,align_t slider_align,
    float all_height,int direction,slider_callback_func callback,void *data){
    (void)slider_align;

    layout_t *p=parent!=NULL?parent:get_root_layout();
    float thickness=get_theme_size("slider.width");
    if(thickness<=0.0f){
        thickness=8.0f;
    }

    float width=direction?p->width:thickness;
    float height=direction?thickness:p->height;

    widget_slider_t *slider=create_layout(
        sizeof(widget_slider_t),
        p,
        width,
        height,
        slider_draw,
        slider_update,
        slider_clear,
        slider_mouse,
        align
    );
    if(slider==NULL){
        return NULL;
    }

    slider->all_height=all_height;
    slider->least_height=get_theme_size("slider.least_height");
    slider->slider_animation_time=get_theme_time("slider.animation_time");
    slider->lasting_time=0;
    slider->offset=0.0f;
    slider->direction=direction?1u:0u;
    slider->active_time=SDL_GetTicks();
    slider->dragging=0;
    slider->last_left=0;
    slider->callback=callback;
    slider->data=data;

    float thumb=slider_thumb_size(slider);
    align_t draft_align=make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f);
    slider->slider=draft_create_rrect(
        draft_align,
        direction?thumb:thickness,
        direction?thickness:thumb,
        get_theme_size("slider.rrect"),
        get_color("slider.normal"),
        0
    );
    if(slider->slider==NULL){
        delete_layout((layout_t *)slider);
        return NULL;
    }

    slider_update(slider);
    return slider;
}

void slider_mouse(void *p){
    widget_slider_t *slider=p;
    if(slider==NULL){
        return;
    }

    int pressed=get_mouse_left();
    if(!slider_can_scroll(slider)){
        slider->dragging=0;
        slider->last_left=pressed?1u:0u;
        return;
    }

    float mouse_x=get_mouse_x();
    float mouse_y=get_mouse_y();
    int inside=mouse_x>=slider->l.x&&mouse_x<=slider->l.x+slider->l.width
            && mouse_y>=slider->l.y&&mouse_y<=slider->l.y+slider->l.height;

    if(pressed&&!slider->last_left&&inside){
        slider->dragging=1;
        slider->active_time=SDL_GetTicks();
    }

    if(slider->dragging&&pressed){
        float view=slider_view_size(slider);
        float thumb=slider_thumb_size(slider);
        float max_offset=slider_max_offset(slider);
        float travel=view-thumb;
        float axis=slider->direction?mouse_x:mouse_y;
        float start=slider->direction?slider->l.x:slider->l.y;
        float offset=0.0f;
        if(travel>0.0f&&max_offset>0.0f){
            float local=axis-start-thumb/2.0f;
            offset=local/travel*max_offset;
        }
        if(offset<0.0f){
            offset=0.0f;
        }else if(offset>max_offset){
            offset=max_offset;
        }

        if(offset!=slider->offset){
            slider->offset=offset;
            slider->active_time=SDL_GetTicks();
            slider_update(slider);
            if(slider->callback!=NULL){
                slider->callback(slider->offset,slider->data);
            }
        }
    }

    if(!pressed){
        slider->dragging=0;
    }
    slider->last_left=pressed?1u:0u;
}
/* ---- 输入框控件：在 layout_input 之上补全背景/边框/光标/占位/图标 ---- */

/* ---- 设置行：左侧文字 + 右侧控件 ---- */

#define ITEM_SIDE_MARGIN 12.0f
#define ITEM_CONTROL_GAP 12.0f

static float item_theme_height(void){
    float height=get_theme_size("item_height");
    if(height<=0.0f){
        height=get_theme_size("button.height");
    }
    if(height<=0.0f){
        height=32.0f;
    }
    return height;
}

static float item_parent_width(void *parent){
    layout_t *p=parent!=NULL?(layout_t *)parent:get_root_layout();
    return p!=NULL?p->width:0.0f;
}

static float item_text_limit(widget_item_t *item){
    if(item==NULL){
        return 1.0f;
    }

    float control_width=0.0f;
    if(item->widget!=NULL){
        layout_t *control=item->widget;
        layout_update(control);
        control_width=control->width;
    }

    float width=item->l.width-ITEM_SIDE_MARGIN*2.0f-ITEM_CONTROL_GAP-control_width;
    return width>1.0f?width:1.0f;
}

static void item_draw(void *p){
    widget_item_t *item=p;
    if(item!=NULL&&item->text!=NULL){
        draft_draw_texture(item->text);
    }
}

static void item_update(void *p){
    widget_item_t *item=p;
    if(item==NULL){
        return;
    }

    layout_update(&item->l);

    if(item->text!=NULL){
        item->text->x=item->l.x+ITEM_SIDE_MARGIN;
        item->text->y=item->l.y+(item->l.height-item->text->height)/2.0f;
    }

    if(item->widget!=NULL){
        layout_t *control=item->widget;
        layout_update(control);
        control->x=item->l.x+item->l.width-ITEM_SIDE_MARGIN-control->width;
        control->y=item->l.y+(item->l.height-control->height)/2.0f;
    }
}

static void item_clear(void *p){
    widget_item_t *item=p;
    if(item==NULL){
        return;
    }

    if(item->text!=NULL){
        draft_texture_clear(item->text);
        free(item->text);
        item->text=NULL;
    }
    item->widget=NULL;
}

widget_item_t *create_raw_item(void *parent,align_t align,float w,float h,
    draft_texture_t *text,int type,void *widget){
    if(h<=0.0f){
        h=item_theme_height();
    }
    if(w<0.0f){
        w=0.0f;
    }

    widget_item_t *item=create_layout(
        sizeof(*item),
        parent,
        w,
        h,
        item_draw,
        item_update,
        item_clear,
        NULL,
        align
    );
    if(item==NULL){
        return NULL;
    }

    item->type=type;
    item->text=NULL;
    item->widget=NULL;

    if(widget!=NULL){
        if(!layout_attach((layout_t *)widget,(layout_t *)item)){
            delete_layout((layout_t *)item);
            return NULL;
        }
        ((layout_t *)widget)->align=make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f);
        item->widget=widget;
    }

    if(text!=NULL){
        text->parent=(sublayout_t *)&item->l;
        text->align=make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f);
        item->text=text;
    }

    item_update(item);
    return item;
}

static int item_set_text(widget_item_t *item,const char *text){
    if(item==NULL){
        return 0;
    }
    if(text==NULL||text[0]=='\0'){
        return 1;
    }

    TTF_Font *font=obtain_font(get_font(TEXT_CONTEXT),get_text_size(TEXT_CONTEXT));
    if(font==NULL){
        return 0;
    }

    align_t zero=make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f);
    draft_texture_t *draft=draft_create_icon_with_text(
        zero,
        font,
        (char *)text,
        item_text_limit(item),
        0.0f,
        get_text_color(TEXT_CONTEXT)
    );
    if(draft==NULL){
        return 0;
    }

    draft->parent=(sublayout_t *)&item->l;
    draft->align=zero;
    item->text=draft;
    return 1;
}

static widget_item_t *item_base(void *parent,align_t align,int type){
    widget_item_t *item=create_raw_item(
        parent,align,0.0f,item_theme_height(),NULL,type,NULL);
    if(item==NULL){
        return NULL;
    }

    layout_update(&item->l);
    if(item->l.width<=0.0f){
        item->l.width=item_parent_width(parent);
    }
    return item;
}

widget_item_t *create_item_switch(void *parent,align_t align,const char *text,
    switch_callback_func callback,void *data){
    widget_item_t *item=item_base(parent,align,WIDGET_ITEM_SWITCH);
    if(item==NULL){
        return NULL;
    }

    align_t zero=make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f);
    widget_switch_t *sw=widget_create_switch(item,zero,callback,data);
    if(sw==NULL){
        delete_layout((layout_t *)item);
        return NULL;
    }

    sw->l.align=zero;
    item->widget=sw;

    if(!item_set_text(item,text)){
        delete_layout((layout_t *)item);
        return NULL;
    }

    item_update(item);
    return item;
}

widget_item_t *create_item_with_button(void *parent,align_t align,const char *text,
    const char *button,button_callback_func callback,void *data){
    float width=get_theme_size("switch.width");
    if(width<=0.0f){
        return NULL;
    }

    widget_item_t *item=item_base(parent,align,WIDGET_ITEM_WITH_BUTTON);
    if(item==NULL){
        return NULL;
    }

    align_t zero=make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f);
    widget_button_t *btn=widget_create_button(item,width,zero,button,callback,data);
    if(btn==NULL){
        delete_layout((layout_t *)item);
        return NULL;
    }

    btn->l.align=zero;
    item->widget=btn;

    if(!item_set_text(item,text)){
        delete_layout((layout_t *)item);
        return NULL;
    }

    item_update(item);
    return item;
}

widget_item_t *create_item_selector(void *parent,align_t align,const char *text,
    selector_callback_func callback,void *data,...){
    float item_width=get_theme_size("selector.item_width");
    if(item_width<=0.0f){
        return NULL;
    }

    darray_t(const char *)items;
    da_init(&items);

    va_list arg;
    va_start(arg,data);
    const char *value=NULL;
    while((value=va_arg(arg,const char *))!=NULL){
        if(da_add(sizeof(value),&items,&value)!=0){
            da_clear(&items);
            va_end(arg);
            return NULL;
        }
    }
    va_end(arg);

    if(items.size==0){
        da_clear(&items);
        return NULL;
    }

    widget_item_t *item=item_base(parent,align,WIDGET_ITEM_SELECTOR);
    if(item==NULL){
        da_clear(&items);
        return NULL;
    }

    TTF_Font *font=obtain_font(get_font(TEXT_CONTEXT),get_text_size(TEXT_CONTEXT));
    if(font==NULL){
        da_clear(&items);
        delete_layout((layout_t *)item);
        return NULL;
    }

    float height=get_theme_size("button.height");
    int line_height=TTF_GetFontHeight(font);
    if(line_height>0&&height<(float)line_height){
        height=(float)line_height;
    }

    align_t zero=make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f);
    widget_selector_t *selector=widget_create_raw_selector(
        item,
        zero,
        item_width,
        height,
        get_theme_size("selector.rrect"),
        font,
        items.arr,
        items.size,
        theme_color_or("selector.track",get_color("switch.off")),
        theme_color_or("selector.selected",get_color("switch.on")),
        get_text_color(TEXT_CONTEXT),
        get_theme_time("switch.animation_time"),
        callback,
        data
    );
    da_clear(&items);
    if(selector==NULL){
        delete_layout((layout_t *)item);
        return NULL;
    }

    selector->l.l.align=zero;
    item->widget=selector;

    if(!item_set_text(item,text)){
        delete_layout((layout_t *)item);
        return NULL;
    }

    item_update(item);
    return item;
}
