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
static unsigned color_gradient(unsigned target,unsigned origin,Uint64 timer,Uint64 whole){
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

static unsigned button_status_color(const widget_button_t *data,int status){
    if(status==BUTTON_STATUS_HOVER){
        return data->hover_color;
    }
    if(status==BUTTON_STATUS_TRIGGER){
        return data->press_color;
    }
    return data->base_color;
}

static void button_draw(void *p){
    widget_button_t *button=p;
    draft_draw_rrect(button->background);
    if(button->label!=NULL){
        draft_draw_texture(button->label);
    }
}

static void button_clear_visuals(void *p){
    widget_button_t *button=p;
    free(button->background);
    if(button->label!=NULL){
        draft_texture_clear(button->label);
        free(button->label);
    }
}

static void button_animation(void *p,Uint64 elapsed){
    widget_button_t *button=p;
    button->background->color=color_gradient(button->target_color,button->origin_color,elapsed,button->duration);
    if(elapsed<button->duration){
        return;
    }
    layout_set_animation(&button->l,NULL);
    if(button->trigger_hold){
        button->trigger_hold=0;
        if(button->pending_status!=BUTTON_STATUS_TRIGGER){
            button->origin_color=button->background->color;
            button->target_color=button_status_color(button,button->pending_status);
            layout_set_animation(&button->l,button_animation);
        }
    }
}

static void button_callback(int status,void *data){
    widget_button_t *widget=data;
    /* 触发色展示期间，鼠标移入/移出只记录待处理状态，不立刻覆盖确认色。 */
    if(status!=BUTTON_STATUS_TRIGGER&&widget->trigger_hold){
        widget->pending_status=status;
        return;
    }

    widget->origin_color=widget->background->color;
    widget->target_color=button_status_color(widget,status);
    if(status==BUTTON_STATUS_TRIGGER){
        widget->trigger_hold=1;
        widget->pending_status=BUTTON_STATUS_TRIGGER;
    }

    layout_set_animation(&widget->l,button_animation);

    if(status==BUTTON_STATUS_TRIGGER&&widget->callback!=NULL){
        widget->callback(status,widget->data);
    }
}

static widget_button_t *widget_button_create_internal(void *parent,float w,float h,float r,align_pos_t align_pos,align_size_t align_size,
    TTF_Font *font,const char *text,
    unsigned color,unsigned hover_color,unsigned press_color,unsigned border_color,unsigned text_color,
    unsigned long animation_time,
    button_callback_func callback,void *data){
    if(w<=0.0f||h<=0.0f||font==NULL){
        return NULL;
    }

    widget_button_t *widget=layout_create(
        sizeof(*widget),
        parent,
        w,
        h,
        button_draw,
        layout_update,
        button_clear_visuals,
        NULL,
        align_pos,align_size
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


    const char *context=text!=NULL?text:"";
    widget->background=draft_create_rrect(ALIGN_POS_CENTER,ALIGN_SIZE_FILL,w,h,r,color,border_color);
    if(widget->background==NULL||!widget_button_set_text(widget,context)){
        layout_detach(&widget->l);
        layout_delete(&widget->l);
        return NULL;
    }
    widget->background->parent=(sublayout_t *)widget;
    widget->origin_color=color;
    widget->target_color=color;
    widget->base_color=color;
    widget->hover_color=hover_color;
    widget->press_color=press_color;
    widget->duration=animation_time;
    widget->pending_status=BUTTON_STATUS_OUT;

    bbox_rrect_t *bbox=bbox_create_rrect(ALIGN_POS_CENTER,ALIGN_SIZE_FILL,w,h,r);
    if(bbox==NULL||layout_button_create(widget,w,h,ALIGN_POS_CENTER,ALIGN_SIZE_FILL,button_callback,widget,bbox,NULL)==NULL){
        free(bbox);
        layout_detach(&widget->l);
        layout_delete(&widget->l);
        return NULL;
    }
    return widget;
}

widget_button_t *widget_button_create_raw(void *parent,float w,float h,float r,align_pos_t align_pos,align_size_t align_size,
    TTF_Font *font,const char *text,
    unsigned color,unsigned hover_color,unsigned press_color,unsigned text_color,
    unsigned long animation_time,
    button_callback_func callback,void *data){
    return widget_button_create_internal(parent,w,h,r,align_pos,align_size,font,text,
        color,hover_color,press_color,0,text_color,animation_time,callback,data);
}

int widget_button_set_text(widget_button_t *button,const char *text){
    if(button==NULL||button->font==NULL){
        return 0;
    }

    draft_texture_t *draft=NULL;
    if(text!=NULL&&text[0]!='\0'){
        draft=draft_create_icon_with_text(
            ALIGN_POS_CENTER,ALIGN_SIZE_FIXED,
            button->font,(char *)text,button->text_width,button->text_height,button->text_color
        );
        if(draft==NULL){
            return 0;
        }
        draft->parent=(sublayout_t *)button;
    }
    if(button->label!=NULL){
        draft_texture_clear(button->label);
        free(button->label);
    }
    button->label=draft;
    return 1;
}

widget_button_t *widget_button_create(void *parent,float width,align_pos_t align_pos,align_size_t align_size,const char *text,
    button_callback_func callback,void *data){
    float height=theme_get_size("button.height");
    if(width<=0.0f||height<=0.0f){
        return NULL;
    }

    TTF_Font *font=theme_obtain_font(theme_get_font(TEXT_CONTEXT),theme_get_text_size(TEXT_CONTEXT));
    if(font==NULL){
        return NULL;
    }

    return widget_button_create_internal(
        parent,
        width,
        height,
        theme_get_size("button.rrect"),
        align_pos,align_size,
        font,
        text,
        theme_get_color("button.normal"),
        theme_get_color("button.highlight"),
        theme_get_color("button.confirm"),
        theme_get_color("button.border"),
        theme_get_text_color(TEXT_CONTEXT),
        theme_get_time("button.animation_time"),
        callback,
        data
    );
}

widget_button_t *widget_button_create_subtitle(void *parent,float width,align_pos_t align_pos,align_size_t align_size,const char *text,
    button_callback_func callback,void *data){
    float height=theme_get_size("button.height");
    if(width<=0.0f||height<=0.0f){
        return NULL;
    }

    TTF_Font *font=theme_obtain_font(theme_get_font(TEXT_SUBTITLE),theme_get_text_size(TEXT_SUBTITLE));
    if(font==NULL){
        return NULL;
    }

    return widget_button_create_internal(
        parent,
        width,
        height,
        theme_get_size("button.rrect"),
        align_pos,align_size,
        font,
        text,
        theme_get_color("button.normal"),
        theme_get_color("button.highlight"),
        theme_get_color("button.confirm"),
        theme_get_color("button.border"),
        theme_get_text_color(TEXT_SUBTITLE),
        theme_get_time("button.animation_time"),
        callback,
        data
    );
}

static void switch_draw(void *p){
    widget_switch_t *sw=p;
    draft_draw_rrect(sw->track);
    draft_draw_rrect(sw->on_block);
    draft_draw_texture(sw->knob);
}

static void switch_clear(void *p){
    widget_switch_t *sw=p;
    free(sw->track);
    free(sw->on_block);
    free(sw->knob); /* 旋钮纹理由调用方持有 */
}

static void switch_animation(void *p,Uint64 elapsed){
    widget_switch_t *sw=p;
    float step=sw->animation_time?(float)elapsed/(float)sw->animation_time:1.0f;
    float progress=sw->start_progress+(sw->on?step:-step);
    sw->progress=SDL_clamp(progress,0.0f,1.0f);
    if(sw->progress==(sw->on?1.0f:0.0f)){
        layout_set_animation(&sw->l,NULL);
    }
}

static void switch_update(void *p){
    widget_switch_t *sw=p;
    layout_update(&sw->l);
    draft_rrect_t *track=sw->track;
    draft_rrect_t *on_block=sw->on_block;
    float track_w=track->width;
    float track_h=track->height;
    if(track_w<=0.0f||track_h<=0.0f){
        return;
    }

    float track_x=sw->l.x+(sw->l.width-track_w)/2.0f;
    track->x=track_x;
    track->y=sw->l.y+(sw->l.height-track_h)/2.0f;
    track->color=sw->off_color;
    track->r=sw->corner_radius;
    on_block->x=track_x;
    on_block->y=track->y;
    on_block->width=track_w*sw->progress;
    on_block->height=track_h;
    on_block->r=sw->corner_radius;
    on_block->color=sw->on_color;
    sw->knob->x=sw->l.x+SDL_max(0.0f,sw->l.width-sw->knob->width)*sw->progress;
}

/* layout_button 只上报按钮状态，这里翻译成开关切换 */
static void switch_button_callback(int status,void *data){
    widget_switch_t *sw=data;
    if(sw==NULL||!sw->controllable||status!=BUTTON_STATUS_TRIGGER){
        return;
    }

    widget_switch_set(sw,!sw->on);

    if(sw->callback!=NULL){
        sw->callback(sw->on?1:0,sw->data);
    }
}

widget_switch_t *widget_switch_create_raw(void *parent,float w,float track_h,float knob_h,
    float r,align_pos_t align_pos,align_size_t align_size,unsigned off_color,unsigned on_color,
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

    widget_switch_t *sw=layout_create(
        sizeof(*sw),
        parent,
        w,
        height,
        switch_draw,
        switch_update,
        switch_clear,
        NULL,
        align_pos,align_size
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

    bbox_rrect_t *bbox=bbox_create_rrect(ALIGN_POS_CENTER,ALIGN_SIZE_FILL,w,height,corner_radius);
    if(bbox==NULL){
        layout_detach(&sw->l);
        layout_delete(&sw->l);
        return NULL;
    }
    layout_button_t *button=layout_button_create(sw,w,track_h,ALIGN_POS_CENTER,ALIGN_SIZE_FILL,switch_button_callback,sw,bbox,NULL);
    if(button==NULL){
        free(bbox);
        layout_detach(&sw->l);
        layout_delete(&sw->l);
        return NULL;
    }

    sw->track=draft_create_rrect(ALIGN_POS_CENTER,ALIGN_SIZE_FIXED,track_w,track_h,corner_radius,off_color,0);
    sw->on_block=draft_create_rrect(ALIGN_POS_CENTER_Y,ALIGN_SIZE_FIXED,0.0f,track_h,corner_radius,on_color,0);
    sw->knob=draft_create_texture(ALIGN_POS_CENTER_Y,ALIGN_SIZE_FIXED,knob_icon,0.0f,knob_h);
    if(sw->track==NULL||sw->on_block==NULL||sw->knob==NULL){
        layout_detach(&sw->l);
        layout_delete(&sw->l);
        return NULL;
    }
    sw->track->parent=(sublayout_t *)sw;
    sw->on_block->parent=(sublayout_t *)sw;
    sw->knob->parent=(sublayout_t *)sw;
    switch_update(sw);
    return sw;
}

widget_switch_t *widget_switch_create(void *parent,align_pos_t align_pos,align_size_t align_size,switch_callback_func callback,void *data){
    float track_h=theme_get_size("button.height");
    float knob_h=theme_get_size("switch.icon_height");
    if(knob_h<=0.0f){
        knob_h=track_h;
    }
    float width=theme_get_size("switch.width");
    SDL_Texture *knob=theme_obtain_icon("knob",knob_h);
    if(width<=0.0f||track_h<=0.0f||knob_h<=0.0f||knob==NULL){
        return NULL;
    }

    return widget_switch_create_raw(
        parent,
        width,
        track_h,
        knob_h,
        theme_get_size("switch.rrect"),
        align_pos,align_size,
        theme_get_color("switch.off"),
        theme_get_color("switch.on"),
        theme_get_time("switch.animation_time"),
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

    sw->start_progress=sw->progress;
    sw->on=state;
    layout_set_animation(&sw->l,switch_animation);
    switch_update(sw);
}


typedef struct {
    layout_t l;
    draft_texture_t *text;
    draft_text_t line;
}selector_label_t;

static void selector_label_draw(void *p){
    selector_label_t *label=p;
    if(label==NULL){
        return;
    }
    if(label->line.context!=NULL){
        draft_draw_text(&label->line);
    }else if(label->text!=NULL){
        draft_draw_texture(label->text);
    }
}

static void selector_label_clear(void *p){
    selector_label_t *label=p;
    if(label==NULL){
        return;
    }
    draft_text_clear(&label->line);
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
    free(selector->track);
    free(selector->thumb);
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

    selector_label_clear(label);
    const char *text=selector->items!=NULL?selector->items[index]:NULL;
    if(text==NULL){
        text="";
    }
    if(selector->vertical&&strchr(text,'\\')==NULL){
        label->line=(draft_text_t){
            .parent=(sublayout_t *)&label->l,
            .align_pos=ALIGN_POS(ALIGN_START,ALIGN_CENTER,12.0f,0),
            .align_size=ALIGN_SIZE_FIXED,
            .center_ink=1,
            .font=selector->font,
            .context=(char *)text,
            .width_limit=SDL_max(1.0f,selector->item_width-24.0f),
            .height_limit=selector->item_height,
            .color=selector->text_color
        };
        return;
    }
    label->line.context=NULL;
    label->text=draft_create_icon_with_text(
        selector->vertical?ALIGN_POS(ALIGN_START,ALIGN_CENTER,12.0f,0):ALIGN_POS_CENTER,ALIGN_SIZE_FIXED,
        selector->font,
        (char *)text,
        SDL_max(1.0f,selector->item_width-(selector->vertical?24.0f:0.0f)),
        selector->item_height*0.55f,
        selector->text_color
    );
    if(label->text!=NULL){
        label->text->parent=(sublayout_t *)&label->l;
    }
}

static void selector_draw(void *p){
    widget_selector_t *selector=p;
    draft_draw_rrect(selector->track);
    draft_draw_rrect(selector->thumb);
}

static void selector_animation(void *p,Uint64 elapsed){
    widget_selector_t *selector=p;
    float t=elapsed>=selector->animation_time?1.0f:(float)elapsed/(float)selector->animation_time;
    float position=selector->from_x+(selector->to_x-selector->from_x)*t;
    if(selector->vertical){
        selector->thumb->y=selector->l.l.y+position;
    }else{
        selector->thumb->x=selector->l.l.x+position;
    }
    if(elapsed>=selector->animation_time){
        layout_set_animation(&selector->l.l,NULL);
    }
}

static void selector_update(void *p){
    widget_selector_t *selector=p;
    if(selector==NULL){
        return;
    }

    layout_update(&selector->l.l);

    draft_rrect_t *track=selector->track;
    draft_rrect_t *thumb=selector->thumb;
    float width=selector->l.l.width;
    float height=selector->l.l.height;
    float radius=selector->corner_radius;
    if(radius<0.0f){
        radius=height/2.0f;
    }

    track->x=selector->l.l.x;
    track->y=selector->l.l.y;
    track->width=width;
    track->height=height;
    track->r=radius;
    track->auto_radius=0;
    track->color=selector->track_color;
    track->border_color=0;

    if(selector->vertical){
        thumb->x=selector->l.l.x;
    }else{
        thumb->y=selector->l.l.y;
    }
    thumb->width=selector->item_width;
    thumb->height=selector->vertical?selector->item_height:height;
    thumb->r=radius;
    thumb->auto_radius=0;
    thumb->color=selector->selected_color;
    thumb->border_color=0;
    if(selector->l.l.animation==NULL){
        if(selector->vertical){
            thumb->y=selector->l.l.y+selector->now_button*selector->item_height;
        }else{
            thumb->x=selector->l.l.x+selector->now_button*selector->item_width;
        }
    }
}

static void selector_select(widget_selector_t *selector,size_t index){
    if(selector==NULL||index>=selector->item_count||index==selector->now_button){
        return;
    }

    size_t from=selector->now_button;
    selector_update(selector);
    selector->from_x=selector->vertical?selector->thumb->y-selector->l.l.y:
        selector->thumb->x-selector->l.l.x;
    selector->to_x=index*(selector->vertical?selector->item_height:selector->item_width);
    selector->now_button=index;
    if(selector->animation_time!=0){
        layout_set_animation(&selector->l.l,selector_animation);
    }else{
        layout_set_animation(&selector->l.l,NULL);
        selector_update(selector);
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

    int pressed=sdlgui_get_mouse_left();
    if(selector->controllable&&pressed&&!selector->last_left){
        float mouse_x=sdlgui_get_mouse_x();
        float mouse_y=sdlgui_get_mouse_y();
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

static widget_selector_t *selector_create(void *parent,align_pos_t align_pos,align_size_t align_size,float item_width,
    float height,float r,TTF_Font *font,const char *const *items,size_t count,
    unsigned track_color,unsigned selected_color,unsigned text_color,
    unsigned long animation_time,int vertical,
    selector_callback_func callback,void *data){
    if(item_width<=0.0f||height<=0.0f||font==NULL||count==0){
        return NULL;
    }

    float width=vertical?item_width:item_width*(float)count;
    float track_height=vertical?height*(float)count:height;
    if(width<=0.0f){
        return NULL;
    }

    widget_selector_t *selector=(widget_selector_t *)layout_create(
        sizeof(*selector),
        parent,
        width,
        track_height,
        selector_draw,
        selector_update,
        selector_clear,
        selector_mouse,
        align_pos,align_size
    );
    if(selector==NULL){
        return NULL;
    }

    selector->now_button=0;
    selector->vertical=vertical?1u:0u;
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
        layout_detach(&selector->l.l);
        layout_delete(&selector->l.l);
        return NULL;
    }
    for(size_t i=0;i<count;i++){
        const char *text=items!=NULL?items[i]:NULL;
        if(text!=NULL){
            selector->items[i]=selector_strdup(text);
            if(selector->items[i]==NULL){
                layout_detach(&selector->l.l);
                layout_delete(&selector->l.l);
                return NULL;
            }
        }
    }

    selector->track=draft_create_rrect(ALIGN_POS_FREE,ALIGN_SIZE_FIXED,width,track_height,r,track_color,0);
    selector->thumb=draft_create_rrect(ALIGN_POS_FREE,ALIGN_SIZE_FIXED,item_width,height,r,selected_color,0);
    if(selector->track==NULL||selector->thumb==NULL){
        layout_detach(&selector->l.l);
        layout_delete(&selector->l.l);
        return NULL;
    }
    selector->track->parent=(sublayout_t *)selector;
    selector->thumb->parent=(sublayout_t *)selector;

    for(size_t i=0;i<count;i++){
        selector_label_t *label=layout_create(
            sizeof(*label),
            (layout_t *)selector,
            item_width,
            height,
            selector_label_draw,
            layout_update,
            selector_label_clear,
            NULL,
            vertical?ALIGN_POS(ALIGN_START,ALIGN_START,0,height*i):ALIGN_POS(ALIGN_START,ALIGN_CENTER,item_width*i,0),
            vertical?ALIGN_SIZE_FIXED:ALIGN_SIZE_FILL_HEIGHT
        );
        if(label==NULL){
            layout_detach(&selector->l.l);
            layout_delete(&selector->l.l);
            return NULL;
        }
        selector_label_apply(selector,label,i);
    }

    selector_update(selector);
    return selector;
}

widget_selector_t *widget_selector_create_raw(void *parent,align_pos_t align_pos,align_size_t align_size,float item_width,
    float height,float r,TTF_Font *font,const char *const *items,size_t count,
    unsigned track_color,unsigned selected_color,unsigned text_color,
    unsigned long animation_time,selector_callback_func callback,void *data){
    return selector_create(parent,align_pos,align_size,item_width,height,r,font,items,count,
        track_color,selected_color,text_color,animation_time,0,callback,data);
}

widget_selector_t *widget_slider_vertical_create(void *parent,align_pos_t align_pos,align_size_t align_size,
    float item_width,float item_height,TTF_Font *font,const char *const *items,size_t count,
    selector_callback_func callback,void *data){
    return selector_create(
        parent,align_pos,align_size,item_width,item_height,theme_get_size("selector.rrect"),font,items,count,
        theme_color_or("selector.track",theme_get_color("switch.off")),
        theme_color_or("selector.selected",theme_get_color("switch.on")),theme_get_text_color(TEXT_CONTEXT),
        theme_get_time("slider.vertical.animation_time"),1,callback,data
    );
}

void widget_selector_set_item(widget_selector_t *selector,size_t i,const char *text){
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
    layout_update_sons((sublayout_t *)selector);
}

void widget_selector_set_item_width(widget_selector_t *selector,float width){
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
        label->l.align_pos=selector->vertical?
            ALIGN_POS(ALIGN_START,ALIGN_START,0,index*selector->item_height):
            ALIGN_POS(ALIGN_START,ALIGN_CENTER,index*width,0);
        label->l.align_size=selector->vertical?ALIGN_SIZE_FIXED:ALIGN_SIZE_FILL_HEIGHT;
        selector_label_apply(selector,label,index);
        index++;
    }

    if(!selector->vertical){
        layout_set_animation(&selector->l.l,NULL);
    }
    selector_update(selector);
    layout_update_sons((sublayout_t *)selector);
}

void widget_selector_set_vertical(widget_selector_t *selector,int vertical){
    if(selector==NULL){
        return;
    }
    selector->vertical=vertical?1u:0u;
    layout_set_animation(&selector->l.l,NULL);
    widget_selector_set_item_width(selector,selector->item_width);
}

widget_selector_t *widget_selector_create(void *parent,align_pos_t align_pos,align_size_t align_size,float item_width,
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

    TTF_Font *font=theme_obtain_font(theme_get_font(TEXT_CONTEXT),theme_get_text_size(TEXT_CONTEXT));
    if(font==NULL){
        da_clear(&items);
        return NULL;
    }

    float height=theme_get_size("button.height");
    int line_height=TTF_GetFontHeight(font);
    if(line_height>0&&height<(float)line_height){
        height=(float)line_height;
    }

    widget_selector_t *selector=widget_selector_create_raw(
        parent,
        align_pos,align_size,
        item_width,
        height,
        theme_get_size("selector.rrect"),
        font,
        items.arr,
        items.size,
        theme_color_or("selector.track",theme_get_color("switch.off")),
        theme_color_or("selector.selected",theme_get_color("switch.on")),
        theme_get_text_color(TEXT_CONTEXT),
        theme_get_time("switch.animation_time"),
        callback,
        data
    );
    da_clear(&items);
    return selector;
}

widget_selector_t *widget_selector_create_title(void *parent,align_pos_t align_pos,align_size_t align_size,float item_width,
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

    TTF_Font *font=theme_obtain_font(theme_get_font(TEXT_TITLE),theme_get_text_size(TEXT_TITLE));
    if(font==NULL){
        da_clear(&items);
        return NULL;
    }

    float button_height=theme_get_size("button.height");
    float height=MAX((float)TTF_GetFontHeight(font),button_height);

    widget_selector_t *selector=widget_selector_create_raw(
        parent,
        align_pos,align_size,
        item_width,
        height,
        theme_get_size("selector.rrect"),
        font,
        items.arr,
        items.size,
        theme_color_or("selector.track",theme_get_color("switch.off")),
        theme_color_or("selector.selected",theme_get_color("switch.on")),
        theme_get_text_color(TEXT_TITLE),
        theme_get_time("switch.animation_time"),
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
        label->align_pos=ALIGN_POS(ALIGN_START,ALIGN_CENTER,item_width*label_index,0.0f);
        label->align_size=ALIGN_SIZE_FILL_HEIGHT;
        selector_label_apply(selector,(selector_label_t *)label,label_index);
        label_index++;
    }

    selector->to_x=selector->now_button*item_width;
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
        page->align_pos=ALIGN_POS_FREE;
        page->align_size=ALIGN_SIZE_FIXED;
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
     * 如果 selector 是 tabs 的子布局，它已经先被 layout_delete() 删除，不能再访问。 */
    if(tabs->selector!=NULL&&!tabs->selector_attached){
        if(tabs->selector->callback==tabs_selector_callback&&
           tabs->selector->data==tabs){
            tabs->selector->callback=tabs->selector_callback;
            tabs->selector->data=tabs->selector_data;
        }
    }

    /* 页面是 tabs 的直接子布局，layout_delete() 已经先删掉它们；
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

    page->align_pos=ALIGN_POS_FREE;
    page->align_size=ALIGN_SIZE_FIXED;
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
            layout_delete(old);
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
        layout_delete(old);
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

widget_tabs_t *widget_tabs_create(void *parent,align_pos_t align_pos,align_size_t align_size,widget_size_func get_size,widget_selector_t *selector){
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

    widget_tabs_t *tabs=(widget_tabs_t *)layout_create(
        sizeof(*tabs),
        parent,
        width,
        height,
        NULL,
        tabs_update,
        tabs_clear,
        NULL,
        align_pos,align_size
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
            layout_delete((layout_t*)tabs);
            return NULL;
        }
        selector->l.l.align_pos=ALIGN_POS_FREE;
        selector->l.l.align_size=ALIGN_SIZE_FILL_WIDTH;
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
#define SIDEBAR_ROW_HEIGHT 34.0f
#define SIDEBAR_ROW_STEP 38.0f
#define SIDEBAR_ICON_SIZE 18.0f
#define SIDEBAR_ICON_GAP 10.0f

#define SIDEBAR_NONE SIZE_MAX
#define SIDEBAR_TOGGLE (SIZE_MAX-1)
#define SIDEBAR_DIVIDER (SIZE_MAX-2)

/* 侧栏宽度和内容区边界对齐到物理像素，避免动画/缩放时出现半像素虚边。 */
static float sidebar_snap_pixel(float value){
    float scale=sdlgui_get_scale();
    if(scale<=0.0f){
        scale=1.0f;
    }
    return SDL_roundf(value*scale)/scale;
}

static float sidebar_snap_size(float value){
    float scale=sdlgui_get_scale();
    if(scale<=0.0f){
        scale=1.0f;
    }
    return SDL_roundf(value*scale)/scale;
}

static float sidebar_max_width(const widget_sidebar_t *view){
    return SDL_min(SIDEBAR_MAX_WIDTH,view->l.width-view->content_min_width);
}

static float sidebar_compact_width(const widget_sidebar_t *view){
    return SDL_min(SIDEBAR_COMPACT_WIDTH,view->l.width);
}

static float sidebar_expanded_width(const widget_sidebar_t *view){
    float max_width=sidebar_max_width(view);
    if(max_width<SIDEBAR_MIN_WIDTH){
        return sidebar_compact_width(view);
    }
    return SDL_clamp(view->preferred_width,SIDEBAR_MIN_WIDTH,max_width);
}

static float sidebar_target_progress(const widget_sidebar_t *view){
    return !view->collapsed&&sidebar_max_width(view)>=SIDEBAR_MIN_WIDTH?1.0f:0.0f;
}

static float sidebar_open_amount(const widget_sidebar_t *view){
    float t=SDL_clamp(view->expand_progress,0.0f,1.0f);
    return t*t*(3.0f-2.0f*t);
}

static unsigned sidebar_label_alpha(const widget_sidebar_t *view){
    float alpha=SDL_clamp((sidebar_open_amount(view)-0.35f)/0.35f,0.0f,1.0f);
    return (unsigned)(alpha*255.0f+0.5f);
}

static void sidebar_apply_width(widget_sidebar_t *view){
    float open=sidebar_open_amount(view);
    float compact_width=sidebar_compact_width(view);
    float expanded_width=sidebar_expanded_width(view);
    view->compact=sidebar_target_progress(view)==0.0f;
    view->sidebar_width=sidebar_snap_pixel(compact_width+(expanded_width-compact_width)*open);

    layout_t *pane=&view->tabs->l;
    pane->x=sidebar_snap_pixel(view->l.x+view->sidebar_width);
    pane->y=view->l.y;
    pane->width=sidebar_snap_pixel(view->l.x+view->l.width)-pane->x;
    pane->height=view->l.height;

    if(view->controls!=NULL){
        layout_t *controls=view->controls;
        float top=SIDEBAR_ROW_TOP+view->count*SIDEBAR_ROW_STEP+SIDEBAR_INSET;
        controls->x=view->l.x+SIDEBAR_INSET;
        controls->y=view->l.y+top;
        controls->width=view->sidebar_width-2.0f*SIDEBAR_INSET;
        controls->height=SDL_max(0.0f,view->l.height-top);
        view->controls_alpha=(unsigned)(SDL_clamp((open-0.55f)/0.45f,0.0f,1.0f)*255.0f+0.5f);
        controls->enable=view->controls_alpha>0;
        controls->active=!view->compact&&!view->animating;
    }
}

static void sidebar_animation(void *p,Uint64 elapsed){
    widget_sidebar_t *view=p;
    float target=sidebar_target_progress(view);
    float step=view->animation_time?(float)elapsed/(float)view->animation_time:1.0f;
    view->expand_progress=view->expand_from_progress+(target-view->expand_from_progress)*step;
    if(elapsed>=view->animation_time||view->expand_progress==target){
        view->expand_progress=target;
        view->animating=0;
        layout_set_animation(&view->l,NULL);
    }
}

static void sidebar_update(void *p){
    widget_sidebar_t *view=p;
    layout_update(&view->l);
    if(!view->animating){
        view->expand_progress=sidebar_target_progress(view);
    }
    sidebar_apply_width(view);
}

static SDL_FRect sidebar_toggle_box(const widget_sidebar_t *view){
    float inset=42.0f+2.0f*sidebar_open_amount(view);
    return (SDL_FRect){
        .x=sidebar_snap_pixel(view->l.x+view->sidebar_width-inset),
        .y=sidebar_snap_pixel(view->l.y+12.0f),
        .w=sidebar_snap_size(32.0f),
        .h=sidebar_snap_size(32.0f)
    };
}

static SDL_FRect sidebar_row_box(const widget_sidebar_t *view,size_t item){
    float left=sidebar_snap_pixel(view->l.x+SIDEBAR_INSET);
    float right=sidebar_snap_pixel(view->l.x+view->sidebar_width-SIDEBAR_INSET);
    return (SDL_FRect){
        .x=left,
        .y=sidebar_snap_pixel(view->l.y+SIDEBAR_ROW_TOP+item*SIDEBAR_ROW_STEP),
        .w=right-left,
        .h=sidebar_snap_size(SIDEBAR_ROW_HEIGHT)
    };
}

static void sidebar_fill_box(float x,float y,float width,float height,unsigned color){
    float left=sidebar_snap_pixel(x);
    float top=sidebar_snap_pixel(y);
    float right=sidebar_snap_pixel(x+width);
    float bottom=sidebar_snap_pixel(y+height);
    layout_rect_t box={.l={.x=left,.y=top,.width=right-left,.height=bottom-top},.color=color};
    layout_rect_draw(&box);
}

static void sidebar_fill_round(SDL_FRect box,float radius,unsigned color){
    draft_rrect_t draft={
        .x=box.x,.y=box.y,.width=box.w,.height=box.h,.r=radius,.color=color
    };
    draft_draw_rrect(&draft);
}

static void sidebar_draw_text(draft_text_t *label,float x,float center_y,unsigned color,unsigned alpha){
    if(alpha==0){
        return;
    }
    if(label->color!=color){
        label->color=color;
        draft_text_clear(label);
    }
    if(label->cache==NULL&&label->context[0]!='\0'){
        draft_text_rebuild_cache(label);
    }
    if(label->cache==NULL){
        return;
    }
    label->x=x;
    label->y=center_y-label->height/2.0f;
    SDL_SetTextureAlphaMod(label->cache,alpha);
    draft_draw_text(label);
    SDL_SetTextureAlphaMod(label->cache,255);
}

static void sidebar_tint_icon(SDL_Texture *icon,unsigned color){
    if(icon==NULL){
        return;
    }
    SDL_SetTextureColorMod(icon,
        (Uint8)((color>>24)&0xFF),
        (Uint8)((color>>16)&0xFF),
        (Uint8)((color>>8)&0xFF));
    SDL_SetTextureAlphaMod(icon,(Uint8)(color&0xFF));
}

static void sidebar_draw_toggle(const widget_sidebar_t *view,SDL_Renderer *target,
    unsigned hover_color,unsigned text_color){
    SDL_FRect box=sidebar_toggle_box(view);
    if(view->hover==SIDEBAR_TOGGLE){
        sidebar_fill_round(box,5.0f,hover_color);
    }

    /* 小窗格和朝向箭头共用一个图形，紧凑模式下也能找到展开入口。 */
    float x=sidebar_snap_pixel(box.x+7.0f);
    float y=sidebar_snap_pixel(box.y+9.0f);
    SDL_FRect panel={.x=x,.y=y,.w=sidebar_snap_size(18.0f),.h=sidebar_snap_size(14.0f)};
    SDL_SetRenderDrawColor(target,(Uint8)(text_color>>24),(Uint8)(text_color>>16),
        (Uint8)(text_color>>8),(Uint8)text_color);
    SDL_RenderRect(target,&panel);
    SDL_RenderLine(target,sidebar_snap_pixel(x+5.0f),sidebar_snap_pixel(y+1.0f),
        sidebar_snap_pixel(x+5.0f),sidebar_snap_pixel(y+13.0f));
    float tip=sidebar_snap_pixel(x+(view->compact?14.0f:9.0f));
    float tail=sidebar_snap_pixel(x+(view->compact?10.0f:13.0f));
    SDL_FPoint arrow[]={
        {.x=tail,.y=sidebar_snap_pixel(y+4.0f)},
        {.x=tip,.y=sidebar_snap_pixel(y+7.0f)},
        {.x=tail,.y=sidebar_snap_pixel(y+10.0f)}
    };
    SDL_RenderLines(target,arrow,3);
}

static void sidebar_draw(void *p){
    widget_sidebar_t *view=p;
    SDL_Renderer *target=sdlgui_get_renderer();
    unsigned divider=theme_get_color("divider");
    unsigned accent=theme_color_or("input.focus_border",theme_get_color("color.2"));
    unsigned hover=theme_color_or("sidebar.hover",theme_get_color("button.highlight"));
    unsigned selected=theme_color_or("sidebar.selected",
        theme_color_or("selector.selected",theme_get_color("button.confirm")));
    unsigned text=theme_get_text_color(TEXT_CONTEXT);
    float seam=sidebar_snap_pixel(view->l.x+view->sidebar_width);
    unsigned label_alpha=sidebar_label_alpha(view);

    /* 宽度动画期间把文字和图标裁在侧栏内，避免收缩时画到内容区。 */
    SDL_Rect old_clip={0,0,0,0};
    int had_clip=SDL_RenderClipEnabled(target)?1:0;
    if(had_clip){
        SDL_GetRenderClipRect(target,&old_clip);
    }
    SDL_Rect clip={
        .x=(int)SDL_floorf(view->l.x),
        .y=(int)SDL_floorf(view->l.y),
        .w=(int)SDL_ceilf(view->l.x+view->sidebar_width)-(int)SDL_floorf(view->l.x),
        .h=(int)SDL_ceilf(view->l.y+view->l.height)-(int)SDL_floorf(view->l.y)
    };
    SDL_SetRenderClipRect(target,&clip);

    sidebar_fill_box(view->l.x,view->l.y,view->sidebar_width,view->l.height,theme_get_color("color.0"));
    sidebar_fill_box(seam-1.0f,view->l.y,1.0f,view->l.height,divider);

    if(label_alpha>0){
        sidebar_draw_text(view->brand,view->l.x+16.0f,view->l.y+28.0f,
            theme_get_text_color(TEXT_TITLE),label_alpha);
    }
    if(!view->compact&&!view->animating){
        int resizing=view->hover==SIDEBAR_DIVIDER||view->pressed==SIDEBAR_DIVIDER;
        unsigned grip=resizing?accent:theme_color_or("sidebar.grip",theme_get_text_color(TEXT_SUBTITLE));
        float grip_y=view->l.y+view->l.height/2.0f;
        for(int i=-1;i<=1;i++){
            sidebar_fill_box(seam-5.0f,grip_y+i*5.0f,3.0f,2.0f,grip);
        }
        if(resizing){
            sidebar_fill_box(seam-1.0f,view->l.y,1.0f,view->l.height,accent);
        }
    }
    sidebar_draw_toggle(view,target,hover,
        sidebar_max_width(view)>=SIDEBAR_MIN_WIDTH?text:theme_get_text_color(TEXT_SUBTITLE));

    for(size_t item=0;item<view->count;item++){
        SDL_FRect box=sidebar_row_box(view,item);
        float center_y=box.y+box.h/2.0f;
        int is_selected=view->tabs->now_page==item;
        if(is_selected){
            sidebar_fill_round(box,5.0f,selected);
        }else if(view->hover==item){
            sidebar_fill_round(box,5.0f,hover);
        }

        draft_icon_text_t *entry=view->items[item].draft;
        if(entry!=NULL){
            unsigned item_text=is_selected?
                theme_color_or("sidebar.selected_text",0xFCFCFCFF):text;
            entry->icon=theme_obtain_icon(view->items[item].icon,SIDEBAR_ICON_SIZE);
            if(is_selected){
                sidebar_tint_icon(entry->icon,item_text);
            }
            if(entry->text.color!=item_text){
                entry->text.color=item_text;
                draft_text_clear(&entry->text);
            }
            /* 图标固定在紧凑栏的居中位置；展开时只改变裁剪宽度和文字透明度。
             * 像素对齐交给 draft_draw_icon_text()，避免此处先取整造成纵向跳动。 */
            float icon_x=(SIDEBAR_COMPACT_WIDTH-SIDEBAR_ICON_SIZE)/2.0f-SIDEBAR_INSET;
            entry->x=box.x+icon_x;
            entry->y=center_y-entry->height/2.0f;
            entry->show_text=label_alpha>0;
            entry->text_alpha=label_alpha;
            draft_draw_icon_text(entry);
        }
    }

    SDL_SetRenderClipRect(target,had_clip?&old_clip:NULL);
}

static int sidebar_contains(const widget_sidebar_t *view,SDL_FPoint point){
    SDL_FRect box={.x=view->l.x,.y=view->l.y,.w=view->sidebar_width,.h=view->l.height};
    return SDL_PointInRectFloat(&point,&box);
}

static size_t sidebar_hit(const widget_sidebar_t *view,SDL_FPoint point){
    if(!sidebar_contains(view,point)){
        return SIDEBAR_NONE;
    }
    if(!view->compact&&!view->animating&&point.x>=view->l.x+view->sidebar_width-SIDEBAR_HANDLE_WIDTH){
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
    SDL_Window *window=sdlgui_get_window();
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
            sdlgui_set_mouse_pos(SDL_min(event->motion.x,view->l.x+view->sidebar_width-1.0f),event->motion.y);
            return 1;
        }
        sidebar_set_hover(view,sidebar_hit(view,(SDL_FPoint){.x=event->motion.x,.y=event->motion.y}));
    }else if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN||event->type==SDL_EVENT_MOUSE_BUTTON_UP){
        if(event->button.button!=SDL_BUTTON_LEFT){
            return 0;
        }
        SDL_FPoint point={.x=event->button.x,.y=event->button.y};
        size_t target=sidebar_hit(view,point);
        if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN&&target!=SIDEBAR_NONE){
            sdlgui_set_mouse_pos(point.x,point.y);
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
            sdlgui_set_mouse_pos(point.x,point.y);
            if(pressed==SIDEBAR_DIVIDER){
                sidebar_resize(view,point.x);
            }else if(pressed==target&&target==SIDEBAR_TOGGLE){
                view->collapsed=!view->collapsed;
                view->expand_from_progress=view->expand_progress;
                view->animating=1;
                layout_set_animation(&view->l,sidebar_animation);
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

static void widget_free_text(draft_text_t *text){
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
    widget_free_text(view->brand);
    for(size_t i=0;i<view->count;i++){
        if(view->items[i].draft!=NULL){
            draft_icon_text_clear(view->items[i].draft);
            free(view->items[i].draft);
        }
        SDL_free(view->items[i].icon);
    }
    free(view->items);
}

static draft_text_t *sidebar_create_text(TTF_Font *font,const char *text,float width,unsigned color){
    char *copy=SDL_strdup(text!=NULL?text:"");
    if(copy==NULL){
        return NULL;
    }
    draft_text_t *label=draft_create_text(ALIGN_POS_FREE,ALIGN_SIZE_FIXED,font,copy,width,0.0f,color);
    if(label==NULL){
        SDL_free(copy);
    }
    return label;
}

widget_sidebar_t *widget_sidebar_create(layout_t *parent,align_pos_t align_pos,align_size_t align_size,float content_min_width,
    const char *title,const widget_sidebar_item_t *items,size_t count){
    if(parent==NULL||items==NULL||count==0||count>=SIDEBAR_DIVIDER){
        return NULL;
    }
    TTF_Font *title_font=theme_obtain_font(theme_get_font(TEXT_SUBTITLE),theme_get_text_size(TEXT_SUBTITLE));
    TTF_Font *font=theme_obtain_font(theme_get_font(TEXT_CONTEXT),theme_get_text_size(TEXT_CONTEXT));
    if(title_font==NULL||font==NULL){
        return NULL;
    }

    widget_sidebar_t *view=layout_create(sizeof(*view),parent,parent->width,parent->height,
        sidebar_draw,sidebar_update,sidebar_clear,NULL,align_pos,align_size);
    if(view==NULL){
        return NULL;
    }

    view->content_min_width=SDL_max(0.0f,content_min_width);
    view->preferred_width=theme_get_size("sidebar.width");
    view->animation_time=theme_get_time("sidebar.animation_time");
    view->hover=SIDEBAR_NONE;
    view->pressed=SIDEBAR_NONE;
    view->tabs=widget_tabs_create(&view->l,ALIGN_POS_FREE,ALIGN_SIZE_FIXED,NULL,NULL);
    view->items=calloc(count,sizeof(*view->items));
    view->brand=sidebar_create_text(title_font,title,SIDEBAR_MIN_WIDTH-62.0f,
        theme_get_text_color(TEXT_TITLE));
    if(view->tabs==NULL||view->items==NULL||view->brand==NULL){
        goto fail;
    }

    view->count=count;
    for(size_t i=0;i<count;i++){
        view->items[i].icon=items[i].icon!=NULL?SDL_strdup(items[i].icon):NULL;
        SDL_Texture *icon=theme_obtain_icon(items[i].icon,SIDEBAR_ICON_SIZE);
        view->items[i].draft=draft_create_icon_text(
            ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
            icon,SIDEBAR_ICON_SIZE,SIDEBAR_ICON_GAP,
            font,items[i].text,theme_get_text_color(TEXT_CONTEXT)
        );
        if(view->items[i].draft==NULL||(items[i].icon!=NULL&&view->items[i].icon==NULL)){
            goto fail;
        }
    }

    view->resize_cursor=SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_EW_RESIZE);
    sidebar_update(view);
    return view;

fail:
    layout_detach(&view->l);
    layout_delete(&view->l);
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

static void slider_animation(void *p,Uint64 elapsed){
    widget_slider_t *slider=p;
    float mouse_x=sdlgui_get_mouse_x();
    float mouse_y=sdlgui_get_mouse_y();
    int inside=mouse_x>=slider->l.x&&mouse_x<=slider->l.x+slider->l.width
            && mouse_y>=slider->l.y&&mouse_y<=slider->l.y+slider->l.height;
    if(slider->dragging||inside){
        layout_set_animation(&slider->l,slider_animation);
        elapsed=0;
    }

    unsigned base=theme_get_color(slider->dragging?"slider.highlight":"slider.normal");
    if(slider->lasting_time==0||elapsed<=slider->lasting_time){
        slider->slider->color=base;
    }else{
        slider->slider->color=color_gradient(0,base,elapsed-slider->lasting_time,slider->slider_animation_time);
    }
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
        layout_set_animation(&slider->l,slider_animation);
        slider->slider->color=0;
        return;
    }

    float view=slider_view_size(slider);
    float thumb=slider_thumb_size(slider);
    float max_offset=slider_max_offset(slider);
    slider_clamp_offset(slider);

    if((slider->slider->color&0xFF)==0){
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

    float r=theme_get_size("slider.rrect");
    float limit=(slider->slider->width<slider->slider->height
                ?slider->slider->width:slider->slider->height)/2.0f;
    if(r<0.0f||r>limit){
        r=limit;
    }
    slider->slider->r=r;
    slider->slider->auto_radius=0;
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

widget_slider_t *widget_slider_create(void *parent,align_pos_t align_pos,align_size_t align_size,align_pos_t slider_pos,align_size_t slider_size,
    float all_height,int direction,slider_callback_func callback,void *data){
    (void)slider_pos;
    (void)slider_size;

    layout_t *p=parent!=NULL?parent:layout_root_get_layout();
    float thickness=theme_get_size("slider.width");
    if(thickness<=0.0f){
        thickness=8.0f;
    }

    float width=direction?p->width:thickness;
    float height=direction?thickness:p->height;

    widget_slider_t *slider=layout_create(
        sizeof(widget_slider_t),
        p,
        width,
        height,
        slider_draw,
        slider_update,
        slider_clear,
        slider_mouse,
        align_pos,align_size
    );
    if(slider==NULL){
        return NULL;
    }

    slider->all_height=all_height;
    slider->least_height=theme_get_size("slider.least_height");
    slider->slider_animation_time=theme_get_time("slider.animation_time");
    slider->lasting_time=0;
    slider->offset=0.0f;
    slider->direction=direction?1u:0u;
    slider->dragging=0;
    slider->last_left=0;
    slider->callback=callback;
    slider->data=data;

    float thumb=slider_thumb_size(slider);
    slider->slider=draft_create_rrect(
        ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
        direction?thumb:thickness,
        direction?thickness:thumb,
        theme_get_size("slider.rrect"),
        theme_get_color("slider.normal"),
        0
    );
    if(slider->slider==NULL){
        layout_delete((layout_t *)slider);
        return NULL;
    }

    layout_set_animation(&slider->l,slider_animation);
    slider_update(slider);
    return slider;
}

void slider_mouse(void *p){
    widget_slider_t *slider=p;
    if(slider==NULL){
        return;
    }

    int pressed=sdlgui_get_mouse_left();
    if(!slider_can_scroll(slider)){
        slider->dragging=0;
        slider->last_left=pressed?1u:0u;
        return;
    }

    float mouse_x=sdlgui_get_mouse_x();
    float mouse_y=sdlgui_get_mouse_y();
    int inside=mouse_x>=slider->l.x&&mouse_x<=slider->l.x+slider->l.width
            && mouse_y>=slider->l.y&&mouse_y<=slider->l.y+slider->l.height;

    if(pressed&&!slider->last_left&&inside){
        slider->dragging=1;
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
    float height=theme_get_size("item_height");
    if(height<=0.0f){
        height=theme_get_size("button.height");
    }
    if(height<=0.0f){
        height=32.0f;
    }
    return height;
}

static float item_parent_width(void *parent){
    layout_t *p=parent!=NULL?(layout_t *)parent:layout_root_get_layout();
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

widget_item_t *widget_item_create_raw(void *parent,align_pos_t align_pos,align_size_t align_size,float w,float h,
    draft_texture_t *text,int type,void *widget){
    if(h<=0.0f){
        h=item_theme_height();
    }
    if(w<0.0f){
        w=0.0f;
    }

    widget_item_t *item=layout_create(
        sizeof(*item),
        parent,
        w,
        h,
        item_draw,
        item_update,
        item_clear,
        NULL,
        align_pos,align_size
    );
    if(item==NULL){
        return NULL;
    }

    item->type=type;
    item->text=NULL;
    item->widget=NULL;

    if(widget!=NULL){
        if(!layout_attach((layout_t *)widget,(layout_t *)item)){
            layout_delete((layout_t *)item);
            return NULL;
        }
        ((layout_t *)widget)->align_pos=ALIGN_POS_FREE;
        ((layout_t *)widget)->align_size=ALIGN_SIZE_FIXED;
        item->widget=widget;
    }

    if(text!=NULL){
        text->parent=(sublayout_t *)&item->l;
        text->align_pos=ALIGN_POS_FREE;
        text->align_size=ALIGN_SIZE_FIXED;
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

    TTF_Font *font=theme_obtain_font(theme_get_font(TEXT_CONTEXT),theme_get_text_size(TEXT_CONTEXT));
    if(font==NULL){
        return 0;
    }

    draft_texture_t *draft=draft_create_icon_with_text(
        ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
        font,
        (char *)text,
        item_text_limit(item),
        0.0f,
        theme_get_text_color(TEXT_CONTEXT)
    );
    if(draft==NULL){
        return 0;
    }

    draft->parent=(sublayout_t *)&item->l;
    draft->align_pos=ALIGN_POS_FREE;
    draft->align_size=ALIGN_SIZE_FIXED;
    item->text=draft;
    return 1;
}

static widget_item_t *item_base(void *parent,align_pos_t align_pos,align_size_t align_size,int type){
    widget_item_t *item=widget_item_create_raw(
        parent,align_pos,align_size,0.0f,item_theme_height(),NULL,type,NULL);
    if(item==NULL){
        return NULL;
    }

    layout_update(&item->l);
    if(item->l.width<=0.0f){
        item->l.width=item_parent_width(parent);
    }
    return item;
}

widget_item_t *widget_item_switch_create(void *parent,align_pos_t align_pos,align_size_t align_size,const char *text,
    switch_callback_func callback,void *data){
    widget_item_t *item=item_base(parent,align_pos,align_size,WIDGET_ITEM_SWITCH);
    if(item==NULL){
        return NULL;
    }

    widget_switch_t *sw=widget_switch_create(item,ALIGN_POS_FREE,ALIGN_SIZE_FIXED,callback,data);
    if(sw==NULL){
        layout_delete((layout_t *)item);
        return NULL;
    }

    sw->l.align_pos=ALIGN_POS_FREE;
    sw->l.align_size=ALIGN_SIZE_FIXED;
    item->widget=sw;

    if(!item_set_text(item,text)){
        layout_delete((layout_t *)item);
        return NULL;
    }

    item_update(item);
    return item;
}

widget_item_t *widget_item_with_button_create(void *parent,align_pos_t align_pos,align_size_t align_size,const char *text,
    const char *button,button_callback_func callback,void *data){
    float width=theme_get_size("switch.width");
    if(width<=0.0f){
        return NULL;
    }

    widget_item_t *item=item_base(parent,align_pos,align_size,WIDGET_ITEM_WITH_BUTTON);
    if(item==NULL){
        return NULL;
    }

    widget_button_t *btn=widget_button_create(item,width,ALIGN_POS_FREE,ALIGN_SIZE_FIXED,button,callback,data);
    if(btn==NULL){
        layout_delete((layout_t *)item);
        return NULL;
    }

    btn->l.align_pos=ALIGN_POS_FREE;
    btn->l.align_size=ALIGN_SIZE_FIXED;
    item->widget=btn;

    if(!item_set_text(item,text)){
        layout_delete((layout_t *)item);
        return NULL;
    }

    item_update(item);
    return item;
}

widget_item_t *widget_item_selector_create(void *parent,align_pos_t align_pos,align_size_t align_size,const char *text,
    selector_callback_func callback,void *data,...){
    float item_width=theme_get_size("selector.item_width");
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

    widget_item_t *item=item_base(parent,align_pos,align_size,WIDGET_ITEM_SELECTOR);
    if(item==NULL){
        da_clear(&items);
        return NULL;
    }

    TTF_Font *font=theme_obtain_font(theme_get_font(TEXT_CONTEXT),theme_get_text_size(TEXT_CONTEXT));
    if(font==NULL){
        da_clear(&items);
        layout_delete((layout_t *)item);
        return NULL;
    }

    float height=theme_get_size("button.height");
    int line_height=TTF_GetFontHeight(font);
    if(line_height>0&&height<(float)line_height){
        height=(float)line_height;
    }

    widget_selector_t *selector=widget_selector_create_raw(
        item,
        ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
        item_width,
        height,
        theme_get_size("selector.rrect"),
        font,
        items.arr,
        items.size,
        theme_color_or("selector.track",theme_get_color("switch.off")),
        theme_color_or("selector.selected",theme_get_color("switch.on")),
        theme_get_text_color(TEXT_CONTEXT),
        theme_get_time("switch.animation_time"),
        callback,
        data
    );
    da_clear(&items);
    if(selector==NULL){
        layout_delete((layout_t *)item);
        return NULL;
    }

    selector->l.l.align_pos=ALIGN_POS_FREE;
    selector->l.l.align_size=ALIGN_SIZE_FIXED;
    item->widget=selector;

    if(!item_set_text(item,text)){
        layout_delete((layout_t *)item);
        return NULL;
    }

    item_update(item);
    return item;
}

/* ---- 临时消息 ---- */

static void message_clear(void *p){
    widget_message_t *view=p;
    widget_free_text(view->message);
    free(view->background);
}

static void message_draw(void *p){
    widget_message_t *view=p;
    draft_text_t *text=view->message;
    if(view->alpha==0||text->cache==NULL){
        return;
    }

    /* 动画透明度叠加在主题背景的透明度上。 */
    unsigned color=theme_get_color("message.background");
    unsigned alpha=((color&0xFFu)*view->alpha+127u)/255u;
    view->background->color=(color&0xFFFFFF00u)|alpha;
    draft_draw_rrect(view->background);
    SDL_SetTextureAlphaMod(text->cache,(Uint8)view->alpha);
    draft_draw_text(text);
}

static float message_max_width(void){
    float ratio=SDL_min(1.0f,theme_get_size("message.max_width_offset"));
    return SDL_max(1.0f,SDL_floorf(layout_root_width()*ratio));
}

widget_message_t *widget_message_create(const char *text){
    if(text==NULL||text[0]=='\0'){
        return NULL;
    }
    TTF_Font *font=theme_obtain_font(theme_get_font(TEXT_CONTEXT),theme_get_text_size(TEXT_CONTEXT));
    if(font==NULL){
        return NULL;
    }

    widget_message_t *view=layout_create(
        sizeof(*view),layout_root_get_layout(),0.0f,0.0f,
        message_draw,NULL,message_clear,NULL,ALIGN_POS_BOTTOM,ALIGN_SIZE_FIXED
    );
    if(view==NULL){
        return NULL;
    }
    view->l.active=0;
    view->l.draw_last=1;
    view->fade_time=theme_get_time("message.animation_time");
    view->last_time=theme_get_time("message.last_time");
    view->background=draft_create_rrect(
        ALIGN_POS_CENTER,ALIGN_SIZE_FILL,0.0f,0.0f,theme_get_size("message.rrect"),0,0
    );
    /* 首帧前根布局可能还没有宽度，等布局确定换行宽度后再建立纹理。 */
    view->message=draft_create_text(
        ALIGN_POS_CENTER,ALIGN_SIZE_FIXED,font,NULL,0.0f,0.0f,theme_get_color("message.text")
    );
    if(view->message!=NULL){
        view->message->context=SDL_strdup(text);
    }
    if(view->background==NULL||view->message==NULL||view->message->context==NULL){
        layout_detach(&view->l);
        layout_delete(&view->l);
        return NULL;
    }

    view->background->parent=(sublayout_t *)&view->l;
    view->message->parent=(sublayout_t *)&view->l;
    return view;
}

/* 从首次布局开始计时，避免同步刷新软件包列表占用消息的显示时间。 */
static int message_tick(widget_message_t *view,Uint64 now){
    if(!view->started){
        view->started=1;
        view->l.animation_start=now;
    }
    Uint64 elapsed=now-view->l.animation_start;
    Uint64 fade=view->fade_time;
    if(elapsed<fade){
        view->alpha=(unsigned)(255.0f*(float)elapsed/(float)fade);
    }else if(elapsed-fade<view->last_time){
        view->alpha=255;
    }else{
        Uint64 out=elapsed-fade-view->last_time;
        if(out>=fade){
            return 0;
        }
        view->alpha=255-(unsigned)(255.0f*(float)out/(float)fade);
    }
    return 1;
}

void widget_messages_update(void){
    layout_t *root=layout_root_get_layout();
    Uint64 now=SDL_GetTicks();
    float bottom=24.0f;

    /* 等常规更新遍历结束再摘除到期消息。逆序排列使最新消息始终靠近底边。 */
    for(size_t i=root->son_size;i>0;i--){
        layout_t *l=root->sons[i-1];
        if(l->draw!=message_draw){
            continue;
        }
        widget_message_t *view=(widget_message_t *)l;
        if(!message_tick(view,now)){
            layout_detach(l);
            layout_delete(l);
            continue;
        }

        draft_text_t *text=view->message;
        float width=message_max_width();
        float limit=SDL_max(1.0f,width-32.0f);
        if(text->width_limit!=limit){
            text->width_limit=limit;
            draft_text_clear(text);
        }
        if(text->cache==NULL&&!draft_text_rebuild_cache(text)){
            continue;
        }
        l->width=SDL_min(width,text->width+32.0f);
        l->height=text->height+18.0f;
        l->align_pos.vertical_offset=-bottom;
        layout_update(l);
        bottom+=l->height+8.0f;
    }
}

/* ---- 复选框 ---- */

static void checkbox_clear(void *p){
    widget_checkbox_t *cb=p;
    widget_free_text(cb->text);
    draft_texture_clear(cb->outline);
    draft_texture_clear(cb->correct);
    free(cb->outline);
    free(cb->correct);
    free(cb->box);
}

static void checkbox_animation(void *p,Uint64 elapsed){
    widget_checkbox_t *cb=p;
    float step=cb->animation_time?(float)elapsed/(float)cb->animation_time:1.0f;
    cb->progress=SDL_clamp(cb->start_progress+(cb->on?step:-step),0.0f,1.0f);
    if(cb->progress==(float)cb->on){
        layout_set_animation(&cb->l,NULL);
    }
}

void widget_checkbox_set(widget_checkbox_t *cb,int on){
    if(cb==NULL||cb->on==(unsigned)(on!=0)){
        return;
    }
    cb->on=on!=0;
    cb->start_progress=cb->progress;
    layout_set_animation(&cb->l,checkbox_animation);
    layout_update(&cb->l);
}

static void checkbox_click(int status,void *data){
    widget_checkbox_t *cb=data;
    if(!cb->controllable||status!=BUTTON_STATUS_TRIGGER){
        return;
    }
    widget_checkbox_set(cb,!cb->on);
    if(cb->callback){
        cb->callback(cb->on,cb->data);
    }
}

int widget_checkbox_set_text(widget_checkbox_t *cb,const char *text){
    if(cb==NULL){
        return 0;
    }
    draft_text_t *label=NULL;
    if(text&&*text){
        TTF_Font *font=theme_obtain_font(theme_get_font(TEXT_CONTEXT),theme_get_text_size(TEXT_CONTEXT));
        if(font==NULL){
            return 0;
        }
        label=draft_create_text(ALIGN_POS_LEFT,ALIGN_SIZE_FIXED,font,NULL,0,0,theme_get_text_color(TEXT_CONTEXT));
        if(label==NULL){
            return 0;
        }
        label->context=SDL_strdup(text);
        if(!label->context){
            free(label);
            return 0;
        }
        label->parent=(sublayout_t *)cb;
        label->center_ink=1;
    }
    widget_free_text(cb->text);
    cb->text=label;
    return 1;
}

static void checkbox_icon(draft_texture_t *icon,unsigned color,float opacity){
    SDL_SetTextureColorMod(icon->tex,color>>24,(color>>16)&255,(color>>8)&255);
    SDL_SetTextureAlphaMod(icon->tex,(Uint8)((color&255)*opacity+0.5f));
    draft_draw_texture(icon);
}

static void checkbox_colors(widget_checkbox_t *cb){
    cb->off_color=theme_get_color("checkbox.off");
    cb->on_color=theme_get_color("checkbox.on");
    cb->check_color=theme_get_color("checkbox.check");
    unsigned text=theme_get_text_color(TEXT_CONTEXT);
    if(cb->text&&cb->text->color!=text){
        cb->text->color=text;
        draft_text_clear(cb->text);
    }
}

static void checkbox_draw(void *p){
    widget_checkbox_t *cb=p;
    float side=SDL_min(cb->size,SDL_min(cb->l.height,cb->l.width));
    if(side<=0.0f){
        return;
    }
    checkbox_colors(cb);
    /* 前半段填充方框，后半段放大勾号。共用进度，快速反向时从原位置退回。 */
    float fill=SDL_min(1.0f,cb->progress/0.7f);
    fill=fill*fill*(3.0f-2.0f*fill);
    float mark=SDL_max(0.0f,(cb->progress-0.3f)/0.7f);
    mark=mark*mark*(3.0f-2.0f*mark);
    float left=cb->text?0.0f:(cb->l.width-side)*0.5f;
    cb->outline->width=cb->outline->height=side;
    cb->outline->align_pos.horizon_offset=left;
    if(fill<1.0f){
        checkbox_icon(cb->outline,cb->off_color,1.0f-fill);
    }
    if(fill>0.0f){
        cb->box->width=cb->box->height=side;
        cb->box->align_pos.horizon_offset=left;
        cb->box->color=(cb->on_color&0xFFFFFF00u)|(unsigned)((cb->on_color&255)*fill+0.5f);
        draft_draw_rrect(cb->box);
    }
    if(mark>0.0f){
        float size=side*(0.55f+0.45f*mark);
        cb->correct->width=cb->correct->height=size;
        cb->correct->align_pos.horizon_offset=left+(side-size)*0.5f;
        /* 勾号纹理由主题共享，动画不能改变其他控件的着色。 */
        SDL_Texture *tex=cb->correct->tex;
        Uint8 r,g,b,a;
        SDL_GetTextureColorMod(tex,&r,&g,&b);
        SDL_GetTextureAlphaMod(tex,&a);
        checkbox_icon(cb->correct,cb->check_color,mark);
        SDL_SetTextureColorMod(tex,r,g,b);
        SDL_SetTextureAlphaMod(tex,a);
    }
    if(cb->text&&cb->l.width>side+8.0f){
        cb->text->align_pos.horizon_offset=side+8.0f;
        draft_draw_text(cb->text);
    }
}

widget_checkbox_t *widget_checkbox_create(void *parent,align_pos_t align_pos,align_size_t align_size,
    switch_callback_func callback,void *data){
    float size=theme_get_size("checkbox.size");
    widget_checkbox_t *cb=layout_create(
        sizeof(*cb),parent,size,size,checkbox_draw,layout_update,checkbox_clear,NULL,align_pos,align_size
    );
    if(cb==NULL){
        return NULL;
    }
    cb->size=size;
    cb->callback=callback;
    cb->data=data;
    cb->controllable=1;
    cb->animation_time=theme_get_time("checkbox.animation_time");
    cb->corner_radius=theme_get_size("checkbox.rrect");
    checkbox_colors(cb);

    /* 用透明描边保留空心区域，独立于父布局底色和系统字体。 */
    char outline[256];
    float radius=cb->corner_radius<0?size/2:SDL_min(size/2,cb->corner_radius);
    SDL_snprintf(outline,sizeof(outline),
        "<svg xmlns='http://www.w3.org/2000/svg' width='64' height='64'>"
        "<rect x='3' y='3' width='58' height='58' rx='%d' fill='none' stroke='white' stroke-width='6'/></svg>",
        SDL_max(0,(int)SDL_roundf(radius/size*64)-3)
    );
    cb->outline=draft_create_picture_from_memory(ALIGN_POS_LEFT,ALIGN_SIZE_FIXED,outline,SDL_strlen(outline),size,size);
    SDL_Texture *check=theme_obtain_icon("check",size);
    cb->correct=draft_create_texture(ALIGN_POS_LEFT,ALIGN_SIZE_FIXED,check,size,size);
    cb->box=draft_create_rrect(ALIGN_POS_LEFT,ALIGN_SIZE_FIXED,size,size,cb->corner_radius,cb->on_color,0);
    if(!cb->outline||!cb->correct||!cb->box){
        goto fail;
    }
    cb->outline->parent=(sublayout_t *)cb;
    cb->correct->parent=(sublayout_t *)cb;
    cb->box->parent=(sublayout_t *)cb;
    bbox_rrect_t *bbox=bbox_create_rrect(ALIGN_POS_CENTER,ALIGN_SIZE_FILL,size,size,0);
    if(!bbox){
        goto fail;
    }
    layout_button_t *button=layout_button_create(cb,size,size,ALIGN_POS_CENTER,ALIGN_SIZE_FILL,checkbox_click,cb,bbox,NULL);
    if(!button){
        free(bbox);
        goto fail;
    }
    button->need_bounce=2;
    return cb;

fail:
    layout_detach(&cb->l);
    layout_delete(&cb->l);
    return NULL;
}

/* ---- 单页滑入与返回 ---- */

static void tab_animation(void *p,Uint64 elapsed){
    widget_tab_t *tab=p;
    layout_t *l=&tab->l.l;
    layout_t *parent=(layout_t *)l->parent;
    float step=tab->duration?(float)elapsed/(float)tab->duration:1.0f;
    tab->progress=SDL_clamp(tab->from+(tab->opening?step:-step),0.0f,1.0f);
    if(tab->progress!=(float)tab->opening){
        return;
    }
    layout_set_animation(l,NULL);
    if(tab->opening){
        parent->enable=0;
        l->active=1;
    }else{
        l->enable=0;
        layout_set_overlay(parent,NULL);
        l->delete_pending=tab->delete_on_close;
    }
}

static void tab_update(void *p){
    widget_tab_t *tab=p;
    layout_t *l=&tab->l.l;
    layout_update(l);
    float t=tab->progress;
    l->x=l->parent->x+l->width*(1.0f-t*t*(3.0f-2.0f*t));
    tab->l.color=theme_get_color("color.1");
}

widget_tab_t *widget_tab_create(void *parent){
    layout_t *host=parent?parent:layout_root_get_layout();
    widget_tab_t *tab=layout_create(
        sizeof(*tab),host,host->width,host->height,layout_rect_draw,tab_update,NULL,NULL,
        ALIGN_POS(ALIGN_FREE,ALIGN_START,0,0),ALIGN_SIZE_FILL
    );
    if(tab){
        tab->l.l.enable=0;
        tab->l.l.active=0;
        tab->l.l.draw_last=1;
        tab->duration=theme_get_time("tab.animation_time");
    }
    return tab;
}

void widget_tab_enable(widget_tab_t *tab){
    if(!tab||!tab->l.l.parent||tab->opening){
        return;
    }
    layout_t *l=&tab->l.l;
    layout_t *parent=(layout_t *)l->parent;
    if(!layout_set_overlay(parent,l)){
        return;
    }
    layout_input_blur();
    l->delete_pending=0;
    l->enable=1;
    l->active=0;
    tab->opening=1;
    tab->from=tab->progress;
    layout_set_animation(l,tab_animation);
    tab_update(tab);
}

void widget_tab_disable(widget_tab_t *tab){
    if(!tab||!tab->opening||!tab->l.l.parent){
        return;
    }
    layout_t *l=&tab->l.l;
    layout_t *parent=(layout_t *)l->parent;
    /* 先露出原页面，待覆盖层完全移出后再交还鼠标。 */
    parent->enable=1;
    l->active=0;
    tab->opening=0;
    tab->from=tab->progress;
    layout_input_blur();
    layout_set_animation(l,tab_animation);
    tab_update(tab);
}
