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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "input.h"
#include "sdlgui.h"
#include "sdlgui_internal.h"
#include "theme.h"
#include "CDS/darray.h"
#include "CDS/input.h"

static layout_input_t *focused_input=NULL;
static layout_input_t *input_hover=NULL;
static SDL_Cursor *input_text_cursor=NULL;
static int input_last_left=0;

static int input_contains_mouse(const layout_t *l){
    if(l==NULL){
        return 0;
    }
    float x=sdlgui_get_mouse_x();
    float y=sdlgui_get_mouse_y();
    return x>=l->x&&x<=l->x+l->width&&y>=l->y&&y<=l->y+l->height;
}

static unsigned input_color_gradient(unsigned target,unsigned origin,Uint64 timer,Uint64 whole){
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

static float input_theme_height(void){
    float height=theme_get_size("item_height");
    if(height<=0.0f){
        height=theme_get_size("button.height");
    }
    if(height<=0.0f){
        height=32.0f;
    }
    return height;
}

/* ---- input layout：鼠标形状/焦点/键盘编辑/选区，文字 draft 只绘制文字 ---- */

static void input_sync_ime_area(layout_input_t *input);
void layout_input_scroll_into_view(layout_input_t *input);

#define INPUT_SCROLL_STEP 48.0f
/* 光标离文字区左右边缘的最小留白，滚动跟随光标时使用 */
#define INPUT_CARET_MARGIN 2.0f

/* 文字和光标都放在 CDS input_buffer_t 里：data.arr 以 '\0' 结尾，
 * data.size 是字节数，pos 是光标字节下标。 */
static const char *input_text(const layout_input_t *input){
    if(input==NULL||input->buffer==NULL||input->buffer->data.arr==NULL){
        return "";
    }
    return input->buffer->data.arr;
}

static size_t input_size(const layout_input_t *input){
    return (input!=NULL&&input->buffer!=NULL)?input->buffer->data.size:0;
}

static size_t input_pos(const layout_input_t *input){
    return (input!=NULL&&input->buffer!=NULL)?input->buffer->pos:0;
}

/* 与 CDS input 的 IS_LEGAL 一致：ASCII 字母数字/下划线和所有非 ASCII 字节 */
static int input_is_word_char(unsigned char c){
    return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'||c>=0x80;
}

/* 截断到 max_bytes，并保证不切断 UTF-8 字符。max_bytes=0 表示不限制。 */
static size_t input_limit_prefix(const char *text,size_t length,size_t max_bytes){
    if(text==NULL||max_bytes==0||length<=max_bytes){
        return length;
    }
    size_t limit=max_bytes;
    while(limit>0&&((unsigned char)text[limit]&0xC0)==0x80){
        limit--;
    }
    return limit;
}

static void input_measure_text(layout_input_t *input){
    if(input==NULL){
        return;
    }
    input->text_width=0.0f;
    size_t length=input_size(input);
    if(input->font==NULL||length==0){
        return;
    }

    int width=0;
    int height=0;
    if(TTF_GetStringSize(input->font,input_text(input),length,&width,&height)&&width>0){
        float scale=sdlgui_get_scale();
        if(scale<=0.0f){
            scale=1.0f;
        }
        input->text_width=(float)width/scale;
    }else if(input->text_draft!=NULL){
        input->text_width=input->text_draft->width;
    }
}

static void input_clamp_scroll(layout_input_t *input){
    if(input==NULL){
        return;
    }
    float max_scroll=input->text_width-input->l.width;
    if(max_scroll<0.0f){
        max_scroll=0.0f;
    }
    if(input->text_scroll<0.0f){
        input->text_scroll=0.0f;
    }else if(input->text_scroll>max_scroll){
        input->text_scroll=max_scroll;
    }
}

static void input_position_text(layout_input_t *input){
    if(input==NULL||input->text_draft==NULL){
        return;
    }

    float scale=sdlgui_get_scale();
    if(scale<=0.0f){
        scale=1.0f;
    }
    float line_height=input->font!=NULL?(float)TTF_GetFontHeight(input->font)/scale:0.0f;

    input->text_draft->x=input->l.x-input->text_scroll;
    input->text_draft->y=input->l.y;
    if(input->text_draft->height>0.0f){
        input->text_draft->y+=(input->l.height-input->text_draft->height)/2.0f;
    }else if(line_height>0.0f){
        input->text_draft->y+=(input->l.height-line_height)/2.0f;
    }
}

static int input_trim_to_limit(layout_input_t *input){
    if(input==NULL||input->buffer==NULL||input->max_bytes==0){
        return 0;
    }
    if(input->buffer->data.size<=input->max_bytes){
        return 0;
    }

    size_t length=input_limit_prefix(input_text(input),input->buffer->data.size,
        input->max_bytes);
    input->buffer->data.arr[length]='\0';
    input->buffer->data.size=length;
    if(input->buffer->pos>length){
        input->buffer->pos=length;
    }
    if(input->selecting){
        if(input->anchor>length){
            input->anchor=length;
        }
        if(input->anchor==input->buffer->pos){
            input->selecting=0;
        }
    }
    return 1;
}

static void input_rebuild_text(layout_input_t *input){
    if(input==NULL){
        return;
    }

    if(input->text_draft!=NULL){
        input->text_draft->context=(char *)input_text(input);
        input->text_draft->can_enter=0;
        input->text_draft->can_change=0;
        draft_text_clear(input->text_draft);
        draft_text_rebuild_cache(input->text_draft);
    }

    input_measure_text(input);
    input_clamp_scroll(input);
    input_position_text(input);
}

static size_t input_utf8_next(const char *text,size_t length,size_t at){
    if(text==NULL||at>=length){
        return length;
    }
    at++;
    while(at<length&&((unsigned char)text[at]&0xC0)==0x80){
        at++;
    }
    return at;
}

/* 光标前缀宽度：at 个字节的文字宽度（逻辑像素）。
 * TTF_GetStringSize(...,0,...) 会测量整段字符串，传入 0 会得到
 * “光标在末尾”的宽度，必须单独处理 at==0。 */
static float input_width_at(const layout_input_t *input,size_t at){
    if(input==NULL||input->font==NULL||at==0){
        return 0.0f;
    }

    int width=0;
    int height=0;
    if(!TTF_GetStringSize(input->font,input_text(input),at,&width,&height)||width<=0){
        return 0.0f;
    }

    float scale=sdlgui_get_scale();
    if(scale<=0.0f){
        scale=1.0f;
    }
    return (float)width/scale;
}

float layout_input_prefix_width(const layout_input_t *input){
    return input!=NULL?input_width_at(input,input_pos(input)):0.0f;
}

float layout_input_offset_x(const layout_input_t *input,size_t offset){
    if(input==NULL){
        return 0.0f;
    }
    if(offset>input_size(input)){
        offset=input_size(input);
    }
    return input->l.x+input_width_at(input,offset)-input->text_scroll;
}

/* 把窗口横坐标换算成最近的字符边界 */
static size_t input_cursor_from_x(const layout_input_t *input,float x){
    if(input==NULL){
        return 0;
    }

    float local=x-(input->l.x-input->text_scroll);
    size_t size=input_size(input);
    size_t best=0;
    float best_distance=SDL_fabsf(local);
    size_t at=0;
    while(1){
        float width=input_width_at(input,at);
        float distance=SDL_fabsf(local-width);
        if(distance<best_distance){
            best=at;
            best_distance=distance;
        }
        if(at>=size||width>local){
            break;
        }
        at=input_utf8_next(input_text(input),size,at);
    }
    return best;
}

/* ---- 选区 ---- */

int layout_input_has_selection(const layout_input_t *input){
    return layout_input_selection_range(input,NULL,NULL);
}

int layout_input_selection_range(const layout_input_t *input,size_t *start,size_t *end){
    if(input==NULL||!input->selecting||input->buffer==NULL){
        return 0;
    }

    size_t size=input_size(input);
    size_t a=input->anchor;
    size_t b=input->buffer->pos;
    if(a>size){
        a=size;
    }
    if(b>size){
        b=size;
    }
    if(a==b){
        return 0;
    }
    if(a>b){
        size_t tmp=a;
        a=b;
        b=tmp;
    }
    if(start!=NULL){
        *start=a;
    }
    if(end!=NULL){
        *end=b;
    }
    return 1;
}

void layout_input_clear_selection(layout_input_t *input){
    if(input==NULL){
        return;
    }
    input->selecting=0;
    input->anchor=input_pos(input);
}

void layout_input_select_all(layout_input_t *input){
    if(input==NULL||input->buffer==NULL){
        return;
    }
    size_t size=input_size(input);
    if(size==0){
        layout_input_clear_selection(input);
        return;
    }
    input->anchor=0;
    input->buffer->pos=size;
    input->selecting=1;
    layout_input_scroll_into_view(input);
}

void layout_input_begin_selection(layout_input_t *input){
    if(input==NULL||input->buffer==NULL){
        return;
    }
    input->anchor=input->buffer->pos;
    input->selecting=1;
}

void layout_input_set_selection(layout_input_t *input,size_t anchor,size_t cursor){
    if(input==NULL||input->buffer==NULL){
        return;
    }

    size_t size=input_size(input);
    if(anchor>size){
        anchor=size;
    }
    if(cursor>size){
        cursor=size;
    }
    while(anchor>0&&((unsigned char)input_text(input)[anchor]&0xC0)==0x80){
        anchor--;
    }
    while(cursor>0&&((unsigned char)input_text(input)[cursor]&0xC0)==0x80){
        cursor--;
    }

    input->buffer->pos=cursor;
    input->anchor=anchor;
    input->selecting=anchor!=cursor;
    layout_input_scroll_into_view(input);
}

/* 删除 [start,end)，光标落到 start；调用方负责重建/滚动 */
static void input_delete_range(layout_input_t *input,size_t start,size_t end){
    if(input==NULL||input->buffer==NULL||start>=end){
        return;
    }

    char *text=input->buffer->data.arr;
    memmove(text+start,text+end,input->buffer->data.size-end+1);
    input->buffer->data.size-=end-start;
    input->buffer->pos=start;
    input->selecting=0;
    input_rebuild_text(input);
}

int layout_input_delete_selection(layout_input_t *input){
    size_t start=0;
    size_t end=0;
    if(!layout_input_selection_range(input,&start,&end)){
        return 0;
    }
    input_delete_range(input,start,end);
    layout_input_scroll_into_view(input);
    return 1;
}

int layout_input_copy_selection(layout_input_t *input){
    size_t start=0;
    size_t end=0;
    if(!layout_input_selection_range(input,&start,&end)){
        return 0;
    }

    size_t length=end-start;
    char *copy=malloc(length+1);
    if(copy==NULL){
        return 0;
    }
    memcpy(copy,input_text(input)+start,length);
    copy[length]='\0';
    int ok=SDL_SetClipboardText(copy)?1:0;
    free(copy);
    return ok;
}

int layout_input_cut_selection(layout_input_t *input){
    if(!layout_input_has_selection(input)){
        return 0;
    }
    int copied=layout_input_copy_selection(input);
    layout_input_delete_selection(input);
    return copied;
}

void layout_input_extend_selection_at(layout_input_t *input,float x){
    if(input==NULL||input->buffer==NULL){
        return;
    }
    if(!input->selecting){
        input->anchor=input->buffer->pos;
        input->selecting=1;
    }
    input->buffer->pos=input_cursor_from_x(input,x);
    layout_input_scroll_into_view(input);
}

int layout_input_select_word_at(layout_input_t *input,float x){
    if(input==NULL||input->buffer==NULL){
        return 0;
    }

    size_t size=input_size(input);
    if(size==0){
        return 0;
    }

    size_t pos=input_cursor_from_x(input,x);
    if(pos>=size){
        pos=size-1;
    }
    const char *text=input_text(input);

    size_t start=pos;
    size_t end=pos;
    if(input_is_word_char((unsigned char)text[pos])){
        while(start>0&&input_is_word_char((unsigned char)text[start-1])){
            start--;
        }
        while(end<size&&input_is_word_char((unsigned char)text[end])){
            end++;
        }
    }else{
        while(start>0&&!input_is_word_char((unsigned char)text[start-1])){
            start--;
        }
        while(end<size&&!input_is_word_char((unsigned char)text[end])){
            end++;
        }
    }

    if(start==end){
        return 0;
    }
    input->buffer->pos=end;
    input->anchor=start;
    input->selecting=1;
    layout_input_scroll_into_view(input);
    return 1;
}

/* 整段替换：text 可能指向自己的缓冲区，先复制出来再改 */
static int input_replace_text(layout_input_t *input,const char *text,size_t length){
    if(input==NULL||input->buffer==NULL){
        return 0;
    }

    char *copy=NULL;
    if(text==input->buffer->data.arr){
        copy=malloc(length+1);
        if(copy==NULL){
            return 0;
        }
        memcpy(copy,text,length);
        copy[length]='\0';
        text=copy;
    }

    if(da_resize(sizeof(char),&input->buffer->data,length+1)!=0){
        free(copy);
        return 0;
    }
    if(length>0){
        memmove(input->buffer->data.arr,text,length);
    }
    input->buffer->data.arr[length]='\0';
    input->buffer->data.size=length;
    free(copy);
    return 1;
}

/* 插入文本：先替换选区，再按 max_bytes 截断；实际插入交给 CDS input_insert */
static int input_layout_insert(layout_input_t *input,const char *text){
    if(input==NULL||input->buffer==NULL||text==NULL){
        return 0;
    }

    layout_input_delete_selection(input);
    input_trim_to_limit(input);

    size_t add=strlen(text);
    if(input->max_bytes>0){
        size_t used=input->buffer->data.size;
        size_t available=used<input->max_bytes?input->max_bytes-used:0;
        if(add>available){
            add=available>0?input_limit_prefix(text,add,available):0;
        }
    }

    if(add==0){
        input_rebuild_text(input);
        return 1;
    }

    input_insert(input->buffer,text,add);
    layout_input_clear_selection(input);
    input_rebuild_text(input);
    layout_input_scroll_into_view(input);
    return 1;
}

/* 把 IME/候选窗的位置同步到输入框和当前光标。
 * SDL3 的 SDL_SetTextInputArea() 会交给平台输入法使用；
 * rect 是窗口逻辑坐标，cursor 是相对 rect.x 的偏移。 */
static void input_sync_ime_area(layout_input_t *input){
    SDL_Window *w=sdlgui_get_window();
    if(input==NULL||!input->focused||w==NULL){
        return;
    }

    /* 把区域缩到光标所在的小矩形。macOS 的 SDL Cocoa 后端直接用这个
     * rect 决定候选窗位置，不读取 cursor 偏移；给整块输入框会让候选窗
     * 停在输入框左下角，所以这里传光标位置。 */
    float caret_x=input->l.x+layout_input_prefix_width(input)-input->text_scroll;
    if(caret_x<input->l.x){
        caret_x=input->l.x;
    }
    if(caret_x>input->l.x+input->l.width){
        caret_x=input->l.x+input->l.width;
    }

    float scale=sdlgui_get_scale();
    if(scale<=0.0f){
        scale=1.0f;
    }
    float line_height=input->font!=NULL?(float)TTF_GetFontHeight(input->font)/scale:0.0f;
    if(line_height<=0.0f){
        line_height=input->l.height;
    }
    if(line_height>input->l.height){
        line_height=input->l.height;
    }

    SDL_Rect area={
        (int)SDL_floorf(caret_x),
        (int)SDL_floorf(input->l.y+(input->l.height-line_height)/2.0f),
        1,
        (int)SDL_ceilf(line_height)
    };
    SDL_SetTextInputArea(w,&area,0);
}

void layout_input_focus(layout_input_t *input){
    if(input==NULL||focused_input==input){
        return;
    }

    if(focused_input!=NULL){
        focused_input->focused=0;
    }
    focused_input=input;
    input->focused=1;

    if(sdlgui_get_window()!=NULL){
        SDL_StartTextInput(sdlgui_get_window());
        input_sync_ime_area(input);
    }
}

void layout_input_blur(void){
    if(focused_input==NULL){
        return;
    }

    focused_input->focused=0;
    focused_input=NULL;

    if(sdlgui_get_window()!=NULL){
        SDL_SetTextInputArea(sdlgui_get_window(),NULL,0);
        SDL_StopTextInput(sdlgui_get_window());
    }
}

const char *layout_input_text(const layout_input_t *input){
    return input_text(input);
}

size_t layout_input_length(const layout_input_t *input){
    return input_size(input);
}

size_t layout_input_cursor(const layout_input_t *input){
    return input_pos(input);
}

int layout_input_is_focused(const layout_input_t *input){
    return input!=NULL&&input->focused;
}

void layout_input_scroll_into_view(layout_input_t *input){
    if(input==NULL||input->font==NULL){
        return;
    }

    /* 输入法编辑后立刻调用时 text_width 还是上一帧的值，先按当前文本重新测量，
     * 否则夹取范围会用到过期宽度，光标可能停在可见区外。 */
    input_measure_text(input);
    input_clamp_scroll(input);

    float view=input->l.width;
    if(view>0.0f){
        float prefix=layout_input_prefix_width(input);
        float caret=prefix-input->text_scroll;
        if(caret<INPUT_CARET_MARGIN){
            input->text_scroll=prefix-INPUT_CARET_MARGIN;
        }else if(caret>view-INPUT_CARET_MARGIN){
            input->text_scroll=prefix-(view-INPUT_CARET_MARGIN);
        }
        input_clamp_scroll(input);
    }

    input_position_text(input);
    input_sync_ime_area(input);
}

void layout_input_set_text(layout_input_t *input,const char *text){
    if(input==NULL||input->buffer==NULL){
        return;
    }

    const char *src=text!=NULL?text:"";
    size_t length=input_limit_prefix(src,strlen(src),input->max_bytes);
    if(!input_replace_text(input,src,length)){
        return;
    }

    input->buffer->pos=length;
    input->buffer->limit=input->max_bytes;
    layout_input_clear_selection(input);
    input_rebuild_text(input);
    layout_input_scroll_into_view(input);
}

void layout_input_set_cursor(layout_input_t *input,size_t cursor){
    if(input==NULL||input->buffer==NULL){
        return;
    }

    size_t size=input_size(input);
    if(cursor>size){
        cursor=size;
    }
    while(cursor>0&&((unsigned char)input_text(input)[cursor]&0xC0)==0x80){
        cursor--;
    }

    input->buffer->pos=cursor;
    layout_input_clear_selection(input);
    layout_input_scroll_into_view(input);
}

void layout_input_set_cursor_at(layout_input_t *input,float x){
    if(input==NULL||input->buffer==NULL){
        return;
    }
    input->buffer->pos=input_cursor_from_x(input,x);
    layout_input_clear_selection(input);
    layout_input_scroll_into_view(input);
}

void layout_input_set_max_bytes(layout_input_t *input,size_t max_bytes){
    if(input==NULL||input->buffer==NULL){
        return;
    }
    input->max_bytes=max_bytes;
    input->buffer->limit=max_bytes;
    if(input_trim_to_limit(input)){
        input_rebuild_text(input);
        layout_input_scroll_into_view(input);
    }
}

/* Shift+方向键扩展选区；普通方向键先收起选区 */
static void input_extend_from_key(layout_input_t *input,int shift){
    if(input==NULL){
        return;
    }
    if(shift){
        if(!input->selecting){
            input->anchor=input->buffer->pos;
            input->selecting=1;
        }
    }else{
        layout_input_clear_selection(input);
    }
}

int layout_input_event(const SDL_Event *event){
    if(event==NULL||focused_input==NULL){
        return 0;
    }

    layout_input_t *input=focused_input;

    /* 组合控件可以先拦截 Up/Down/Tab/Esc 等按键 */
    if(input->key_filter!=NULL&&input->key_filter(input,event,input->key_filter_data)){
        return 1;
    }

    if(event->type==SDL_EVENT_TEXT_INPUT){
        input_layout_insert(input,event->text.text);
        return 1;
    }
    if(event->type!=SDL_EVENT_KEY_DOWN){
        return 0;
    }

    int shift=(event->key.mod&SDL_KMOD_SHIFT)!=0;
    int ctrl=(event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI))!=0;

    switch(event->key.key){
    case SDLK_ESCAPE:
        /* 有选区时先取消选区，再按一次才失焦 */
        if(layout_input_has_selection(input)){
            layout_input_clear_selection(input);
            return 1;
        }
        layout_input_blur();
        return 1;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        if(input->callback!=NULL){
            input->callback(layout_input_text(input),input->data);
        }
        return 1;
    case SDLK_BACKSPACE:
        if(layout_input_delete_selection(input)){
            return 1;
        }
        if(ctrl){
            /* Ctrl+Backspace：删前一个词 */
            size_t end=input_pos(input);
            if(end>0){
                input_last_word(input->buffer);
                input_delete_range(input,input_pos(input),end);
                layout_input_scroll_into_view(input);
            }
            return 1;
        }
        input_backspace(input->buffer);
        layout_input_clear_selection(input);
        input_rebuild_text(input);
        layout_input_scroll_into_view(input);
        return 1;
    case SDLK_DELETE:
        if(layout_input_delete_selection(input)){
            return 1;
        }
        input_delete(input->buffer);
        layout_input_clear_selection(input);
        input_rebuild_text(input);
        layout_input_scroll_into_view(input);
        return 1;
    case SDLK_LEFT:
        input_extend_from_key(input,shift);
        if(ctrl){
            input_last_word(input->buffer);
        }else{
            input_left(input->buffer);
        }
        layout_input_scroll_into_view(input);
        return 1;
    case SDLK_RIGHT:
        input_extend_from_key(input,shift);
        if(ctrl){
            input_next_word(input->buffer);
        }else{
            input_right(input->buffer);
        }
        layout_input_scroll_into_view(input);
        return 1;
    case SDLK_HOME:
        input_extend_from_key(input,shift);
        input_to_start(input->buffer);
        layout_input_scroll_into_view(input);
        return 1;
    case SDLK_END:
        input_extend_from_key(input,shift);
        input_to_end(input->buffer);
        layout_input_scroll_into_view(input);
        return 1;
    case SDLK_A:
        if(ctrl){
            layout_input_select_all(input);
            return 1;
        }
        break;
    case SDLK_C:
        if(ctrl){
            layout_input_copy_selection(input);
            return 1;
        }
        break;
    case SDLK_X:
        if(ctrl){
            layout_input_cut_selection(input);
            return 1;
        }
        break;
    case SDLK_V:
        if(ctrl){
            char *clipboard=SDL_GetClipboardText();
            if(clipboard!=NULL){
                input_layout_insert(input,clipboard);
                SDL_free(clipboard);
            }
            return 1;
        }
        break;
    default:
        break;
    }

    return 0;
}

static void input_layout_clear(void *p){
    layout_input_t *input=p;
    if(input==NULL){
        return;
    }

    if(focused_input==input){
        layout_input_blur();
    }
    if(input_hover==input){
        SDL_SetCursor(SDL_GetDefaultCursor());
        input_hover=NULL;
    }

    if(input->text_draft!=NULL){
        draft_text_clear(input->text_draft);
        free(input->text_draft);
        input->text_draft=NULL;
    }

    if(input->buffer!=NULL){
        input_clear(input->buffer);
        free(input->buffer);
        input->buffer=NULL;
    }
    input->text_width=0.0f;
    input->text_scroll=0.0f;
}

static void input_mouse(void *p){
    layout_input_t *input=p;
    if(input==NULL){
        return;
    }

    int inside=input_contains_mouse(&input->l);
    int left=sdlgui_get_mouse_left();

    if(inside){
        if(input_hover!=input){
            if(input_text_cursor==NULL){
                input_text_cursor=SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_TEXT);
            }
            if(input_text_cursor!=NULL){
                SDL_SetCursor(input_text_cursor);
            }
            input_hover=input;
        }
        if(left&&!input->last_left){
            layout_input_focus(input);
        }

        if(input->text_width>input->l.width&&input->l.width>0.0f){
            float wheel=sdlgui_get_mouse_wheel_x();
            if(wheel!=0.0f){
                input->text_scroll+=wheel*INPUT_SCROLL_STEP;
                input_clamp_scroll(input);
                sdlgui_consume_wheel();
                input_position_text(input);
                input_sync_ime_area(input);
            }
        }
    }else if(input_hover==input){
        SDL_SetCursor(SDL_GetDefaultCursor());
        input_hover=NULL;
    }

    input->last_left=left?1:0;
}

static void input_update(void *p){
    layout_input_t *input=p;
    if(input==NULL){
        return;
    }

    layout_update(&input->l);
    if(input_trim_to_limit(input)){
        input_rebuild_text(input);
    }
    input_measure_text(input);
    input_clamp_scroll(input);
    input_position_text(input);
    input_sync_ime_area(input);
}

static void input_draw(void *p){
    layout_input_t *input=p;
    if(input==NULL||input->text_draft==NULL||renderer==NULL){
        return;
    }

    draft_draw_text(input->text_draft);
}

layout_input_t *layout_create_input(void *parent,float w,float h,align_pos_t align_pos,align_size_t align_size,
    const char *text,TTF_Font *font,unsigned color,size_t max_bytes,
    input_callback_func callback,void *data){
    if(w<=0.0f||h<=0.0f||font==NULL){
        return NULL;
    }

    layout_input_t *input=(layout_input_t *)layout_create(
        sizeof(*input),
        parent,
        w,
        h,
        input_draw,
        input_update,
        input_layout_clear,
        input_mouse,
        align_pos,align_size
    );
    if(input==NULL){
        return NULL;
    }

    input->buffer=malloc(sizeof(*input->buffer));
    if(input->buffer==NULL){
        layout_delete((layout_t *)input);
        return NULL;
    }
    /* 只借用 CDS 的行编辑函数：关掉终端回显和终端模式切换 */
    input_init(input->buffer);
    input->buffer->echo=0;
    input->buffer->auto_terminal=0;
    input->buffer->limit=max_bytes;
    input->buffer->limit_count=0;

    input->max_bytes=max_bytes;
    input->font=font;
    input->text_color=color;
    input->callback=callback;
    input->data=data;
    input->focused=0;
    input->last_left=0;
    input->selecting=0;
    input->anchor=0;

    const char *initial=text!=NULL?text:"";
    size_t length=input_limit_prefix(initial,strlen(initial),max_bytes);
    if(!input_replace_text(input,initial,length)){
        layout_delete((layout_t *)input);
        return NULL;
    }
    input->buffer->pos=length;

    input->text_draft=draft_create_text(ALIGN_POS_FREE,ALIGN_SIZE_FIXED,font,(char *)input_text(input),0.0f,0.0f,color);
    if(input->text_draft==NULL){
        layout_delete((layout_t *)input);
        return NULL;
    }
    input->text_draft->parent=(sublayout_t *)&input->l;
    input->text_draft->can_enter=0;
    input->text_draft->can_change=0;
    input_rebuild_text(input);
    return input;
}


#define INPUT_ICON_CROSS 0
#define INPUT_ICON_SEARCH 1
#define INPUT_DEFAULT_BLINK 1000

static void input_widget_update(void *p);
static float input_theme_height(void);

typedef struct {
    float ax;
    float ay;
    float bx;
    float by;
}input_icon_stroke_t;

static int input_widget_contains(const layout_t *l,float x,float y){
    if(l==NULL){
        return 0;
    }
    return x>=l->x&&x<=l->x+l->width&&y>=l->y&&y<=l->y+l->height;
}

static char *input_widget_strdup(const char *text){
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

static void input_widget_draw_color(unsigned color){
    SDL_Renderer *r=sdlgui_get_renderer();
    if(r==NULL){
        return;
    }
    SDL_SetRenderDrawColor(r,
        (Uint8)((color>>24)&0xFF),
        (Uint8)((color>>16)&0xFF),
        (Uint8)((color>>8)&0xFF),
        (Uint8)(color&0xFF));
    SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_BLEND);
}

/* 点到圆头线段的最短距离，用于按覆盖率生成图标 */
static float input_icon_stroke_distance(float px,float py,const input_icon_stroke_t *stroke){
    float dx=stroke->bx-stroke->ax;
    float dy=stroke->by-stroke->ay;
    float length2=dx*dx+dy*dy;
    float t=0.0f;
    if(length2>0.0f){
        t=((px-stroke->ax)*dx+(py-stroke->ay)*dy)/length2;
        if(t<0.0f){
            t=0.0f;
        }else if(t>1.0f){
            t=1.0f;
        }
    }

    float offset_x=stroke->ax+t*dx-px;
    float offset_y=stroke->ay+t*dy-py;
    return SDL_sqrtf(offset_x*offset_x+offset_y*offset_y);
}

/* 在物理像素表面上画圆环和若干线段，输出白色 + 覆盖率 alpha。
 * 绘制时再用 SDL_SetTextureColorMod() 染色，这样一套纹理能适配任何主题色。 */
static void input_icon_paint(SDL_Surface *surface,int size,
    float ring_x,float ring_y,float ring_radius,
    const input_icon_stroke_t *strokes,int stroke_count,float half_width){
    for(int y=0;y<size;y++){
        for(int x=0;x<size;x++){
            float px=(float)x+0.5f;
            float py=(float)y+0.5f;
            float distance=1.0e9f;

            for(int i=0;i<stroke_count;i++){
                float d=input_icon_stroke_distance(px,py,&strokes[i]);
                if(d<distance){
                    distance=d;
                }
            }
            if(ring_radius>0.0f){
                float dx=px-ring_x;
                float dy=py-ring_y;
                float d=SDL_fabsf(SDL_sqrtf(dx*dx+dy*dy)-ring_radius);
                if(d<distance){
                    distance=d;
                }
            }

            float coverage=half_width+0.5f-distance;
            if(coverage<=0.0f){
                continue;
            }
            if(coverage>1.0f){
                coverage=1.0f;
            }
            SDL_WriteSurfacePixel(surface,x,y,255,255,255,
                (Uint8)SDL_roundf(coverage*255.0f));
        }
    }
}

/* 生成内置图标：× 或放大镜。纹理按物理像素生成，绘制时缩放到逻辑尺寸，
 * 这样高分屏上不需要依赖字体字形或主题资源里的图片。 */
static SDL_Texture *input_icon_create(int kind,float size){
    SDL_Renderer *r=sdlgui_get_renderer();
    if(r==NULL||size<=0.0f){
        return NULL;
    }

    float scale=sdlgui_get_scale();
    if(scale<=0.0f){
        scale=1.0f;
    }
    int pixels=(int)SDL_roundf(size*scale);
    if(pixels<4){
        pixels=4;
    }

    SDL_Surface *surface=SDL_CreateSurface(pixels,pixels,SDL_PIXELFORMAT_RGBA32);
    if(surface==NULL){
        return NULL;
    }
    SDL_ClearSurface(surface,0.0f,0.0f,0.0f,0.0f);

    float extent=(float)pixels;
    float half=SDL_max(1.0f,extent*0.07f);
    float inset=extent*0.26f;
    input_icon_stroke_t strokes[2];
    int count=0;
    float ring_x=0.0f;
    float ring_y=0.0f;
    float ring_radius=0.0f;

    if(kind==INPUT_ICON_SEARCH){
        ring_radius=extent*0.24f;
        ring_x=extent*0.42f;
        ring_y=extent*0.42f;
        float diagonal=ring_radius*0.7071f;
        strokes[0]=(input_icon_stroke_t){
            .ax=ring_x+diagonal,.ay=ring_y+diagonal,
            .bx=extent-inset,.by=extent-inset
        };
        count=1;
    }else{
        strokes[0]=(input_icon_stroke_t){
            .ax=inset,.ay=inset,.bx=extent-inset,.by=extent-inset
        };
        strokes[1]=(input_icon_stroke_t){
            .ax=extent-inset,.ay=inset,.bx=inset,.by=extent-inset
        };
        count=2;
    }

    input_icon_paint(surface,pixels,ring_x,ring_y,ring_radius,strokes,count,half);

    SDL_Texture *texture=SDL_CreateTextureFromSurface(r,surface);
    SDL_DestroySurface(surface);
    return texture;
}

/* 选区高亮画在背景之后、文字之前；裁剪到文字区，滚动时一起移动 */
static void input_widget_draw_selection(widget_input_t *widget){
    layout_input_t *input=widget->input;
    size_t start=0;
    size_t end=0;
    if(!layout_input_selection_range(input,&start,&end)){
        return;
    }

    float left=input->l.x;
    float right=input->l.x+input->l.width;
    float x1=layout_input_offset_x(input,start);
    float x2=layout_input_offset_x(input,end);
    if(x1<left){
        x1=left;
    }
    if(x2>right){
        x2=right;
    }
    if(x2<=x1){
        return;
    }

    float height=widget->line_height+widget->caret_inset;
    if(height>input->l.height){
        height=input->l.height;
    }
    SDL_FRect rect={
        .x=x1,
        .y=input->l.y+(input->l.height-height)/2.0f,
        .w=x2-x1,
        .h=height
    };
    input_widget_draw_color(widget->selection_color);
    SDL_RenderFillRect(sdlgui_get_renderer(),&rect);
}

static void input_widget_draw(void *p){
    widget_input_t *widget=p;
    if(widget==NULL||widget->box==NULL||sdlgui_get_renderer()==NULL){
        return;
    }

    draft_draw_rrect(widget->box);
    if(widget->input!=NULL){
        input_widget_draw_selection(widget);
    }

    draft_texture_t *icon=widget->icon;
    if(icon==NULL||icon->tex==NULL){
        return;
    }

    icon->x=widget->l.x+widget->padding;
    icon->y=widget->l.y+(widget->l.height-icon->height)/2.0f;
    if(widget->icon_owned){
        unsigned color=widget->icon_color;
        SDL_SetTextureColorMod(icon->tex,
            (Uint8)((color>>24)&0xFF),
            (Uint8)((color>>16)&0xFF),
            (Uint8)((color>>8)&0xFF));
        SDL_SetTextureAlphaMod(icon->tex,(Uint8)(color&0xFF));
    }
    draft_draw_texture(icon);
}

/* 占位文字放在独立子布局里，裁剪范围等于文字区，不会盖到图标或清除按钮上 */
static void input_placeholder_draw(void *p){
    layout_t *l=p;
    widget_input_t *widget=l!=NULL?(widget_input_t *)l->parent:NULL;
    if(widget==NULL||widget->placeholder==NULL||widget->input==NULL){
        return;
    }
    if(layout_input_length(widget->input)>0){
        return;
    }

    draft_text_t *text=widget->placeholder;
    text->x=l->x;
    text->y=l->y+(l->height-text->height)/2.0f;
    draft_draw_text(text);
}

/* 光标与清除按钮画在文字之后，保证不会被文字盖住 */
static void input_overlay_draw(void *p){
    layout_t *l=p;
    widget_input_t *widget=l!=NULL?(widget_input_t *)l->parent:NULL;
    if(widget==NULL||widget->input==NULL||sdlgui_get_renderer()==NULL){
        return;
    }

    layout_input_t *input=widget->input;
    float center_x=l->x+l->width-widget->padding-widget->clear_size/2.0f;
    float center_y=l->y+l->height/2.0f;

    if(widget->clear_visible&&widget->clear_icon!=NULL&&widget->clear_icon->tex!=NULL){
        float diameter=widget->clear_size+8.0f;
        if(widget->clear_hover&&widget->clear_bg!=NULL){
            widget->clear_bg->x=center_x-diameter/2.0f;
            widget->clear_bg->y=center_y-diameter/2.0f;
            widget->clear_bg->width=diameter;
            widget->clear_bg->height=diameter;
            widget->clear_bg->r=diameter/2.0f;
            widget->clear_bg->auto_radius=0;
            widget->clear_bg->color=(widget->clear_color&0xFFFFFF00u)|0x22u;
            widget->clear_bg->border_color=0;
            draft_draw_rrect(widget->clear_bg);
        }

        SDL_Texture *texture=widget->clear_icon->tex;
        unsigned color=widget->clear_color;
        Uint8 alpha=(Uint8)(color&0xFF);
        if(!widget->clear_hover){
            alpha=(Uint8)((unsigned)alpha*3u/5u);
        }
        SDL_SetTextureColorMod(texture,
            (Uint8)((color>>24)&0xFF),
            (Uint8)((color>>16)&0xFF),
            (Uint8)((color>>8)&0xFF));
        SDL_SetTextureAlphaMod(texture,alpha);
        widget->clear_icon->x=center_x-widget->clear_icon->width/2.0f;
        widget->clear_icon->y=center_y-widget->clear_icon->height/2.0f;
        draft_draw_texture(widget->clear_icon);
    }

    if(!widget->caret_visible||!layout_input_is_focused(input)){
        return;
    }

    float caret_x=input->l.x+layout_input_prefix_width(input)-input->text_scroll;
    /* 光标覆盖完整字体行高，再略加一点高度，避免看起来比文字矮一截。 */
    float height=widget->line_height+widget->caret_inset;
    if(height<2.0f){
        height=2.0f;
    }
    if(height>input->l.height){
        height=input->l.height;
    }

    float right=input->l.x+input->l.width-widget->caret_width;
    if(caret_x<input->l.x){
        caret_x=input->l.x;
    }else if(caret_x>right){
        caret_x=right;
    }

    SDL_FRect caret={
        .x=caret_x,
        .y=input->l.y+(input->l.height-height)/2.0f,
        .w=widget->caret_width,
        .h=height
    };
    input_widget_draw_color(widget->caret_color);
    SDL_RenderFillRect(sdlgui_get_renderer(),&caret);
}

/* 光标与背景分别计时，输入时只重置光标的亮灭周期。 */
static void input_caret_animation(void *p,Uint64 elapsed){
    layout_t *overlay=p;
    widget_input_t *widget=(widget_input_t *)overlay->parent;
    Uint64 half=widget->caret_blink_time/2;
    widget->caret_visible=half==0||elapsed<widget->caret_blink_time||(elapsed/half)%2==0;
}

static void input_restart_caret(widget_input_t *widget){
    widget->caret_visible=widget_input_is_focused(widget);
    layout_set_animation(widget->overlay,
        widget->caret_visible&&widget->caret_blink_time>=2?input_caret_animation:NULL);
}

static void input_color_animation(void *p,Uint64 elapsed){
    widget_input_t *widget=p;
    widget->shown_color=input_color_gradient(widget->anim_to_color,widget->anim_from_color,
        elapsed,widget->animation_time);
    widget->shown_border=input_color_gradient(widget->anim_to_border,widget->anim_from_border,
        elapsed,widget->animation_time);
    if(widget->box!=NULL){
        widget->box->color=widget->shown_color;
        widget->box->border_color=widget->shown_border;
    }
    if(elapsed>=widget->animation_time){
        layout_set_animation(&widget->l,NULL);
    }
}

static void input_widget_update(void *p){
    widget_input_t *widget=p;
    if(widget==NULL||widget->input==NULL){
        return;
    }

    layout_update(&widget->l);

    layout_input_t *input=widget->input;
    float width=widget->l.width;
    float height=widget->l.height;
    if(width<=0.0f||height<=0.0f){
        return;
    }

    int hover=input_widget_contains(&widget->l,sdlgui_get_mouse_x(),sdlgui_get_mouse_y());
    int focused=input->focused?1:0;

    /* 键盘/粘贴在 sdlgui.c 里直接改 layout_input；这里统一检测并转发 change 回调。 */
    const char *text=layout_input_text(input);
    int text_changed=layout_input_length(input)!=widget->last_length||
        (widget->last_text!=NULL?strcmp(text,widget->last_text)!=0:text[0]!='\0');
    int cursor_changed=layout_input_cursor(input)!=widget->last_cursor;

    if(text_changed&&widget->change_callback!=NULL){
        widget->change_callback(text,widget->change_data);
    }

    if(focused&&(text_changed||cursor_changed)){
        layout_input_scroll_into_view(input);
    }
    if(text_changed||cursor_changed||focused!=widget->last_focused){
        input_restart_caret(widget);
    }
    widget->last_focused=focused?1u:0u;

    /* 回调里可能改写了文字，重新取一次再同步基准值 */
    text=layout_input_text(input);
    if(widget->last_text==NULL||strcmp(text,widget->last_text)!=0){
        char *copy=input_widget_strdup(text);
        if(copy!=NULL){
            free(widget->last_text);
            widget->last_text=copy;
        }
    }
    widget->last_length=layout_input_length(input);
    widget->last_cursor=layout_input_cursor(input);

    /* 几何：左图标 + 文字区 + 右清除按钮 */
    float icon_width=0.0f;
    if(widget->icon!=NULL){
        icon_width=widget->icon->width+widget->icon_gap;
    }
    int clear_visible=widget->show_clear&&layout_input_length(input)>0&&(focused||hover);
    widget->clear_visible=clear_visible?1u:0u;
    float clear_width=clear_visible?widget->clear_size+widget->clear_gap:0.0f;

    float text_left=widget->l.x+widget->padding+icon_width;
    float text_width=widget->l.x+width-widget->padding-clear_width-text_left;
    if(text_width<1.0f){
        text_width=1.0f;
    }

    input->l.x=text_left;
    input->l.y=widget->l.y;
    input->l.width=text_width;
    input->l.height=height;

    if(widget->placeholder_box!=NULL){
        widget->placeholder_box->x=text_left;
        widget->placeholder_box->y=widget->l.y;
        widget->placeholder_box->width=text_width;
        widget->placeholder_box->height=height;
    }
    if(widget->overlay!=NULL){
        widget->overlay->x=widget->l.x;
        widget->overlay->y=widget->l.y;
        widget->overlay->width=width;
        widget->overlay->height=height;
    }

    if(widget->box!=NULL){
        widget->box->x=widget->l.x;
        widget->box->y=widget->l.y;
        widget->box->width=width;
        widget->box->height=height;
        widget->box->r=widget->corner_radius;
        widget->box->auto_radius=0;
    }

    /* 背景/边框朝目标色渐变，避免聚焦时颜色突跳 */
    unsigned back_color=focused?widget->focus_color:(hover?widget->hover_color:widget->color);
    unsigned border_color=focused?widget->focus_border_color:widget->border_color;
    if(back_color!=widget->anim_to_color||border_color!=widget->anim_to_border){
        widget->anim_from_color=widget->shown_color;
        widget->anim_from_border=widget->shown_border;
        widget->anim_to_color=back_color;
        widget->anim_to_border=border_color;
        layout_set_animation(&widget->l,input_color_animation);
        if(widget->animation_time==0){
            input_color_animation(widget,0);
        }
    }
}

static void input_widget_mouse(void *p){
    widget_input_t *widget=p;
    if(widget==NULL||widget->input==NULL){
        return;
    }

    layout_t *l=&widget->l;
    int pressed=sdlgui_get_mouse_left()?1:0;
    int inside=input_widget_contains(l,sdlgui_get_mouse_x(),sdlgui_get_mouse_y());

    float center_x=l->x+l->width-widget->padding-widget->clear_size/2.0f;
    float center_y=l->y+l->height/2.0f;
    float hit=widget->clear_size/2.0f+4.0f;
    int clear_hit=0;
    if(widget->clear_visible){
        float mouse_x=sdlgui_get_mouse_x();
        float mouse_y=sdlgui_get_mouse_y();
        clear_hit=mouse_x>=center_x-hit&&mouse_x<=center_x+hit&&
                 mouse_y>=center_y-hit&&mouse_y<=center_y+hit;
    }
    widget->clear_hover=(inside&&clear_hit)?1u:0u;

    if(!widget->controllable){
        widget->last_left=pressed?1u:0u;
        return;
    }

    if(pressed&&!widget->last_left&&clear_hit){
        widget->clear_press=1;
    }
    if(!pressed&&widget->last_left&&widget->clear_press){
        widget->clear_press=0;
        if(clear_hit){
            layout_input_focus(widget->input);
            layout_input_set_text(widget->input,"");
            layout_input_set_cursor(widget->input,0);
        }
    }

    /* 文字区：按下定位光标并记下选区起点，拖拽扩展；双击选词 */
    if(pressed&&inside&&!clear_hit){
        float mouse_x=sdlgui_get_mouse_x();
        layout_input_focus(widget->input);
        if(!widget->last_left){
            unsigned long now=(unsigned long)SDL_GetTicks();
            int shift=(SDL_GetModState()&SDL_KMOD_SHIFT)!=0;
            if(widget->click_time!=0&&now-widget->click_time<400&&
               SDL_fabsf(mouse_x-widget->click_x)<4.0f){
                layout_input_select_word_at(widget->input,mouse_x);
                widget->click_time=0;
            }else{
                if(shift){
                    layout_input_extend_selection_at(widget->input,mouse_x);
                }else{
                    layout_input_set_cursor_at(widget->input,mouse_x);
                    layout_input_begin_selection(widget->input);
                }
                widget->click_time=now;
                widget->click_x=mouse_x;
            }
        }else{
            layout_input_extend_selection_at(widget->input,mouse_x);
        }
        input_restart_caret(widget);
    }

    widget->last_left=pressed?1u:0u;
}

static void input_widget_clear(void *p){
    widget_input_t *widget=p;
    if(widget==NULL){
        return;
    }

    /* 子布局已经先于本函数被 layout_delete() 删除，这里只清自己的资源 */
    widget->input=NULL;
    widget->placeholder_box=NULL;
    widget->overlay=NULL;

    if(widget->placeholder!=NULL){
        draft_text_clear(widget->placeholder);
        free(widget->placeholder);
        widget->placeholder=NULL;
    }
    free(widget->placeholder_text);
    widget->placeholder_text=NULL;

    if(widget->icon!=NULL){
        draft_texture_clear(widget->icon);   /* 只销毁自己创建的纹理 */
        free(widget->icon);
        widget->icon=NULL;
    }
    if(widget->clear_icon!=NULL){
        draft_texture_clear(widget->clear_icon);
        free(widget->clear_icon);
        widget->clear_icon=NULL;
    }

    free(widget->clear_bg);
    widget->clear_bg=NULL;
    free(widget->box);
    widget->box=NULL;
    free(widget->last_text);
    widget->last_text=NULL;
}

void widget_input_set_placeholder(widget_input_t *widget,const char *placeholder){
    if(widget==NULL||widget->input==NULL){
        return;
    }

    if(widget->placeholder!=NULL){
        draft_text_clear(widget->placeholder);
        free(widget->placeholder);
        widget->placeholder=NULL;
    }
    free(widget->placeholder_text);
    widget->placeholder_text=NULL;

    if(placeholder==NULL||placeholder[0]=='\0'){
        return;
    }

    char *copy=input_widget_strdup(placeholder);
    if(copy==NULL){
        return;
    }

    draft_text_t *text=draft_create_text(ALIGN_POS_FREE,ALIGN_SIZE_FIXED,widget->input->font,copy,0.0f,0.0f,
        widget->placeholder_color);
    if(text==NULL){
        free(copy);
        return;
    }
    text->can_enter=0;
    text->can_change=0;
    widget->placeholder_text=copy;
    widget->placeholder=text;
}

void widget_input_set_icon(widget_input_t *widget,SDL_Texture *icon){
    if(widget==NULL){
        return;
    }

    if(widget->icon!=NULL){
        draft_texture_clear(widget->icon);
        free(widget->icon);
        widget->icon=NULL;
    }
    widget->icon_owned=0;
    if(icon==NULL){
        return;
    }

    float size=widget->icon_size>0.0f?widget->icon_size:16.0f;
    widget->icon=draft_create_texture(ALIGN_POS_FREE,ALIGN_SIZE_FIXED,icon,size,size);
}

void widget_input_set_clear(widget_input_t *widget,int enable){
    if(widget==NULL){
        return;
    }

    widget->show_clear=enable?1u:0u;
    if(!widget->show_clear||widget->clear_icon!=NULL){
        return;
    }

    float size=widget->clear_size>0.0f?widget->clear_size:16.0f;
    SDL_Texture *texture=input_icon_create(INPUT_ICON_CROSS,size);
    if(texture==NULL){
        widget->show_clear=0;
        return;
    }

    draft_texture_t *draft=draft_create_texture(ALIGN_POS_FREE,ALIGN_SIZE_FIXED,texture,size,size);
    if(draft==NULL){
        SDL_DestroyTexture(texture);
        widget->show_clear=0;
        return;
    }
    draft->owns_texture=1;
    widget->clear_icon=draft;
}

void widget_input_set_text(widget_input_t *widget,const char *text){
    if(widget==NULL||widget->input==NULL){
        return;
    }

    layout_input_set_text(widget->input,text);
    /* 程序化改写文本后光标放到末尾，用户可以直接接着输入 */
    layout_input_set_cursor(widget->input,layout_input_length(widget->input));
    input_restart_caret(widget);
}

const char *widget_input_get_text(const widget_input_t *widget){
    if(widget==NULL||widget->input==NULL){
        return "";
    }
    return layout_input_text(widget->input);
}

void widget_input_set_max_bytes(widget_input_t *widget,size_t max_bytes){
    if(widget==NULL||widget->input==NULL){
        return;
    }

    layout_input_set_max_bytes(widget->input,max_bytes);
}

void widget_input_focus(widget_input_t *widget){
    if(widget!=NULL&&widget->input!=NULL){
        layout_input_focus(widget->input);
        input_restart_caret(widget);
    }
}

void widget_input_blur(widget_input_t *widget){
    if(widget!=NULL&&widget->input!=NULL&&layout_input_is_focused(widget->input)){
        layout_input_blur();
    }
}

int widget_input_is_focused(const widget_input_t *widget){
    return widget!=NULL&&layout_input_is_focused(widget->input);
}

void widget_input_set_key_filter(widget_input_t *widget,input_key_filter_func filter,void *data){
    if(widget==NULL||widget->input==NULL){
        return;
    }
    widget->input->key_filter=filter;
    widget->input->key_filter_data=data;
}

void widget_input_set_selection_color(widget_input_t *widget,unsigned color){
    if(widget!=NULL){
        widget->selection_color=color;
    }
}

void widget_input_set_caret_blink(widget_input_t *widget,unsigned long blink_time){
    if(widget==NULL){
        return;
    }
    widget->caret_blink_time=blink_time;
    input_restart_caret(widget);
}

/* 控件创建的图标纹理归控件所有（清除按钮、放大镜），clear 时随 draft 一起销毁 */
static int input_widget_take_icon(widget_input_t *widget,SDL_Texture *texture,float size){
    if(widget==NULL||texture==NULL){
        if(texture!=NULL){
            SDL_DestroyTexture(texture);
        }
        return 0;
    }

    if(widget->icon!=NULL){
        draft_texture_clear(widget->icon);
        free(widget->icon);
        widget->icon=NULL;
    }

    draft_texture_t *draft=draft_create_texture(ALIGN_POS_FREE,ALIGN_SIZE_FIXED,texture,size,size);
    if(draft==NULL){
        SDL_DestroyTexture(texture);
        widget->icon_owned=0;
        return 0;
    }

    draft->owns_texture=1;
    widget->icon=draft;
    widget->icon_owned=1;
    widget->icon_size=size;
    return 1;
}

/* 回车从 layout_input 转发到控件的 submit_callback */
static void input_widget_submit(const char *text,void *data){
    widget_input_t *widget=data;
    if(widget!=NULL&&widget->submit_callback!=NULL){
        widget->submit_callback(text,widget->submit_data);
    }
}

widget_input_t *widget_create_raw_input(void *parent,float w,float h,float r,align_pos_t align_pos,align_size_t align_size,
    TTF_Font *font,const char *text,
    unsigned color,unsigned hover_color,unsigned focus_color,
    unsigned border_color,unsigned focus_border_color,
    unsigned text_color,unsigned placeholder_color,unsigned caret_color,unsigned clear_color,
    unsigned long animation_time,unsigned long caret_blink_time,
    input_change_func change_callback,void *change_data,
    input_callback_func submit_callback,void *submit_data){
    if(w<=0.0f||h<=0.0f||font==NULL){
        return NULL;
    }

    widget_input_t *widget=(widget_input_t *)layout_create(
        sizeof(*widget),
        parent,
        w,
        h,
        input_widget_draw,
        input_widget_update,
        input_widget_clear,
        input_widget_mouse,
        align_pos,align_size
    );
    if(widget==NULL){
        return NULL;
    }

    widget->color=color;
    widget->hover_color=hover_color;
    widget->focus_color=focus_color;
    widget->border_color=border_color;
    widget->focus_border_color=focus_border_color;
    widget->text_color=text_color;
    widget->placeholder_color=placeholder_color;
    widget->caret_color=caret_color;
    widget->clear_color=clear_color;
    widget->selection_color=(focus_border_color&0xFFFFFF00u)|0x55u;
    widget->icon_color=text_color;

    widget->corner_radius=r>=0.0f?r:h/2.0f;
    widget->padding=SDL_max(8.0f,h*0.3f);
    widget->icon_size=SDL_min(h*0.55f,18.0f);
    widget->icon_gap=SDL_max(4.0f,h*0.2f);
    widget->clear_size=SDL_min(h*0.5f,16.0f);
    widget->clear_gap=SDL_max(4.0f,h*0.15f);
    widget->caret_width=SDL_max(1.0f,SDL_floorf(h/16.0f));
    widget->caret_inset=SDL_max(2.0f,h*0.12f);
    widget->animation_time=animation_time;
    widget->caret_blink_time=caret_blink_time;

    float scale=sdlgui_get_scale();
    if(scale<=0.0f){
        scale=1.0f;
    }
    widget->line_height=(float)TTF_GetFontHeight(font)/scale;
    if(widget->line_height<=0.0f){
        widget->line_height=h;
    }

    widget->shown_color=color;
    widget->shown_border=border_color;
    widget->anim_from_color=color;
    widget->anim_from_border=border_color;
    widget->anim_to_color=color;
    widget->anim_to_border=border_color;
    widget->controllable=1;
    widget->change_callback=change_callback;
    widget->change_data=change_data;
    widget->submit_callback=submit_callback;
    widget->submit_data=submit_data;

    widget->last_text=input_widget_strdup(text!=NULL?text:"");
    if(widget->last_text==NULL){
        layout_delete((layout_t *)widget);
        return NULL;
    }
    widget->last_length=strlen(widget->last_text);
    widget->last_cursor=widget->last_length;


    widget->box=draft_create_rrect(ALIGN_POS_FREE,ALIGN_SIZE_FIXED,w,h,widget->corner_radius,color,border_color);
    widget->clear_bg=draft_create_rrect(ALIGN_POS_FREE,ALIGN_SIZE_FIXED,1.0f,1.0f,1.0f,0,0);
    widget->placeholder_box=layout_create(sizeof(layout_t),(layout_t *)widget,
        1.0f,1.0f,input_placeholder_draw,layout_update,NULL,NULL,ALIGN_POS_FREE,ALIGN_SIZE_FIXED);
    widget->input=layout_create_input(widget,1.0f,1.0f,ALIGN_POS_FREE,ALIGN_SIZE_FIXED,text,font,text_color,0,
        input_widget_submit,widget);
    widget->overlay=layout_create(sizeof(layout_t),(layout_t *)widget,
        1.0f,1.0f,input_overlay_draw,layout_update,NULL,NULL,ALIGN_POS_FREE,ALIGN_SIZE_FIXED);
    if(widget->box==NULL||widget->clear_bg==NULL||
       widget->placeholder_box==NULL||widget->input==NULL||widget->overlay==NULL){
        layout_delete((layout_t *)widget);
        return NULL;
    }

    input_widget_update(widget);
    return widget;
}

widget_input_t *widget_create_input(void *parent,float width,align_pos_t align_pos,align_size_t align_size,
    const char *placeholder,
    input_change_func change_callback,void *change_data,
    input_callback_func submit_callback,void *submit_data){
    if(width<=0.0f){
        layout_t *p=parent!=NULL?(layout_t *)parent:layout_root_get_layout();
        width=p!=NULL?p->width:0.0f;
    }
    if(width<=0.0f){
        width=200.0f;
    }

    float height=input_theme_height();
    TTF_Font *font=theme_obtain_font(theme_get_font(TEXT_CONTEXT),theme_get_text_size(TEXT_CONTEXT));
    if(font==NULL){
        return NULL;
    }

    /* 搜索框比工具栏底色更深一点，悬停稍亮，聚焦只换强调色边框。 */
    unsigned text_color=theme_get_text_color(TEXT_CONTEXT);
    unsigned placeholder_color=(text_color&0xFFFFFF00u)|0xAAu;
    unsigned field_color=theme_get_color("color.1");
    unsigned hover_color=input_color_gradient(theme_get_color("button.normal"),
        field_color,1,4);

    widget_input_t *widget=widget_create_raw_input(
        parent,
        width,
        height,
        theme_get_size("button.rrect"),
        align_pos,align_size,
        font,
        "",
        field_color,
        hover_color,
        field_color,
        theme_color_or("button.border",theme_get_color("color.3")),
        theme_color_or("input.focus_border",theme_get_color("button.highlight")),
        text_color,
        placeholder_color,
        text_color,
        placeholder_color,
        theme_get_time("button.animation_time"),
        INPUT_DEFAULT_BLINK,
        change_callback,
        change_data,
        submit_callback,
        submit_data
    );
    if(widget==NULL){
        return NULL;
    }

    widget_input_set_placeholder(widget,placeholder);
    return widget;
}

widget_input_t *widget_create_search_input(void *parent,float width,align_pos_t align_pos,align_size_t align_size,
    const char *placeholder,
    input_change_func change_callback,void *change_data,
    input_callback_func submit_callback,void *submit_data){
    widget_input_t *widget=widget_create_input(parent,width,align_pos,align_size,placeholder,
        change_callback,change_data,submit_callback,submit_data);
    if(widget==NULL){
        return NULL;
    }

    float size=widget->icon_size>0.0f?widget->icon_size:16.0f;
    SDL_Texture *icon=input_icon_create(INPUT_ICON_SEARCH,size);
    if(icon!=NULL&&input_widget_take_icon(widget,icon,size)){
        widget->icon_color=widget->placeholder_color;
    }
    widget_input_set_clear(widget,1);

    input_widget_update(widget);
    return widget;
}


void layout_input_root_mouse(void){
    int left=sdlgui_get_mouse_left();
    if(left&&!input_last_left&&focused_input!=NULL&&
       !input_contains_mouse(&focused_input->l)){
        layout_input_blur();
    }
    input_last_left=left;
}

void input_quit(void){
    if(input_text_cursor!=NULL){
        SDL_SetCursor(SDL_GetDefaultCursor());
        SDL_DestroyCursor(input_text_cursor);
        input_text_cursor=NULL;
    }
    focused_input=NULL;
    input_hover=NULL;
    input_last_left=0;
}
