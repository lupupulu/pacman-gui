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

#ifndef SDLGUI_WIDGET_H
#define SDLGUI_WIDGET_H

#include "layout.h"
#include "theme.h"

typedef struct {
    layout_t l;
    button_callback_func callback;
    void *data;                      /* 用户回调数据，由调用方持有 */

    draft_rrect_t *background;
    draft_texture_t *label;
    unsigned origin_color;
    unsigned target_color;
    unsigned base_color;
    unsigned hover_color;
    unsigned press_color;
    unsigned long duration;
    int trigger_hold;
    int pending_status;

    /* 重建按钮文字 draft 需要的样式；由 create 函数填好 */
    TTF_Font *font;
    float text_width;
    float text_height;
    unsigned text_color;
}widget_button_t;

/* 按钮的尺寸、圆角、字体、常态/悬停/按下颜色、文字颜色和动画时长
 * 全部由调用方传入，不读取主题。文字里的 \icon 仍通过图标注册表解析。
 * 需要主题样式时用 widget_button_create()。 */
widget_button_t *widget_button_create_raw(void *parent,float w,float h,float r,align_pos_t align_pos,align_size_t align_size,
    TTF_Font *font,const char *text,
    unsigned color,unsigned hover_color,unsigned press_color,unsigned text_color,
    unsigned long animation_time,
    button_callback_func callback,void *data);
/* 读取主题高度/圆角/字体/配色和动画时长，然后调用 widget_button_create_raw()。 */
widget_button_t *widget_button_create(void *parent,float width,align_pos_t align_pos,align_size_t align_size,const char *text,
    button_callback_func callback,void *data);
/* 与 widget_button_create() 相同，但字体和文字颜色使用 TEXT_SUBTITLE。 */
widget_button_t *widget_button_create_subtitle(void *parent,float width,align_pos_t align_pos,align_size_t align_size,const char *text,
    button_callback_func callback,void *data);
/* 重建按钮文字（支持 \icon 标记），成功返回 1。 */
int widget_button_set_text(widget_button_t *button,const char *text);

/* 开关状态回调：on 是切换后的状态，0=关，1=开 */
typedef void (*switch_callback_func)(int on,void *data);

typedef struct {
    layout_t l;
    draft_rrect_t *track;
    draft_rrect_t *on_block;
    draft_texture_t *knob;
    float progress;
    float start_progress;
    int on:1;
    unsigned controllable:1;   /* 0 时忽略鼠标点击，widget_switch_set() 仍可设置 */
    unsigned off_color;
    unsigned on_color;
    float corner_radius;
    unsigned long animation_time;
    switch_callback_func callback;
    void *data;
}widget_switch_t;

/* 不读取主题的开关：轨道宽高、圆角半径、旋钮高度、关/开轨道颜色、
 * 动画时长、旋钮纹理全部由调用方传入。r<0 表示取轨道高度的一半。
 * 旋钮纹理不由开关释放。 */
widget_switch_t *widget_switch_create_raw(void *parent,float w,float track_h,float knob_h,
    float r,align_pos_t align_pos,align_size_t align_size,unsigned off_color,unsigned on_color,
    unsigned long animation_time,SDL_Texture *knob_icon,
    switch_callback_func callback,void *data);

/* 开关总长取 switch.width，高度取 button.height，旋钮高度取
 * switch.icon_height，颜色、动画与旋钮纹理也取主题值。 */
widget_switch_t *widget_switch_create(void *parent,align_pos_t align_pos,align_size_t align_size,switch_callback_func callback,void *data);

/* 程序化设置状态；会启动旋钮动画，但不触发 callback。 */
void widget_switch_set(widget_switch_t *sw,int on);


typedef struct {
    layout_t l;
    draft_rrect_t *box;
    draft_texture_t *outline;
    draft_texture_t *correct;
    draft_text_t *text;
    float progress;
    float start_progress;
    unsigned on:1;
    unsigned controllable:1;   /* 0 时忽略鼠标点击，widget_checkbox_set() 仍可设置 */
    unsigned off_color;
    unsigned on_color;
    unsigned check_color;
    float size;
    float corner_radius;
    unsigned long animation_time;
    switch_callback_func callback;
    void *data;
}widget_checkbox_t;

widget_checkbox_t *widget_checkbox_create(void *parent,align_pos_t align_pos,align_size_t align_size,switch_callback_func callback,void *data);
/* 程序设置不会触发点击回调。文字会复制，传 NULL 可清除。 */
void widget_checkbox_set(widget_checkbox_t *checkbox,int on);
int widget_checkbox_set_text(widget_checkbox_t *checkbox,const char *text);


typedef void (*selector_callback_func)(size_t now,size_t from,void *data);
typedef struct {
    layout_list_t l;
    size_t now_button;
    unsigned vertical:1;      /* 纵向导航；默认仍为横向选择器 */
    unsigned controllable:1;   /* 0 时忽略鼠标点击 */
    selector_callback_func callback;
    void *data;

    /* 内部状态 */
    size_t item_count;
    float item_width;
    float corner_radius;
    draft_rrect_t *track;
    draft_rrect_t *thumb;
    float from_x;
    float to_x;
    unsigned last_left:1;

    TTF_Font *font;
    float item_height;
    unsigned text_color;
    unsigned track_color;
    unsigned selected_color;
    unsigned long animation_time;
    char **items;
}widget_selector_t;

/* 不读取主题的 selector：项目宽度/高度、圆角半径、字体、项目数组、
 * 轨道/选中/文字颜色、动画时长全部由调用方传入。r<0 表示取高度的一半。
 * items 可以为 NULL，表示 count 个空项目；数组中的 NULL 项同样按空文字处理。 */
widget_selector_t *widget_selector_create_raw(void *parent,align_pos_t align_pos,align_size_t align_size,float item_width,
    float height,float r,TTF_Font *font,const char *const *items,size_t count,
    unsigned track_color,unsigned selected_color,unsigned text_color,
    unsigned long animation_time,
    selector_callback_func callback,void *data);

/* 可变参数部分是若干项目文字，以 NULL 结尾；每项宽度不超过 item_width。
 * 文字支持 draft_create_icon_with_text() 的 \icon 标记。
 * 点击切换后 callback(now,from,data)。 */
widget_selector_t *widget_selector_create(void *parent,align_pos_t align_pos,align_size_t align_size,float item_width,
    selector_callback_func callback,void *data,...);
/* 大号选择器：文字使用 TEXT_TITLE，高度取标题行高（至少 button.height）。 */
widget_selector_t *widget_selector_create_title(void *parent,align_pos_t align_pos,align_size_t align_size,float item_width,
    selector_callback_func callback,void *data,...);

/* 竖向滑动选择器，每行一项。切换时长读取 slider.vertical.animation_time。 */
widget_selector_t *widget_slider_vertical_create(void *parent,align_pos_t align_pos,align_size_t align_size,
    float item_width,float item_height,TTF_Font *font,const char *const *items,size_t count,
    selector_callback_func callback,void *data);

/* 设置/重设第 i 项文字（会重建该项文字纹理）和项目宽度。 */
void widget_selector_set_item(widget_selector_t *selector,size_t i,const char *text);
void widget_selector_set_item_width(widget_selector_t *selector,float width);
/* 切换为纵向导航，保留回调、选中项和每项尺寸。 */
void widget_selector_set_vertical(widget_selector_t *selector,int vertical);

typedef void (*widget_size_func)(float *w,float *h);
typedef struct {
    layout_t l;
    widget_size_func get_size;

    widget_selector_t *selector;

    /* selector 原来的 callback/data；tabs 会覆盖成内部转发函数 */
    selector_callback_func selector_callback;
    void *selector_data;

    layout_t **pages;
    size_t page_count;
    size_t now_page;

    unsigned selector_attached:1;
}widget_tabs_t;

/* get_size 在 update 时返回 tabs 的总宽高；NULL 或返回 0 时沿用布局尺寸。
 * selector 可为 NULL，由调用方通过 widget_tabs_select() 切换页面。
 * 传入 selector 时，只有 selector->l.l.parent == NULL 才把它挂到 tabs 下，
 * 否则保持它原来的父布局和位置。页面与 tabs 等大，selector 只是浮在页面
 * 上方（会被标记为 draw_last）；需要避免遮挡时由页面/列表自己预留偏移量。
 * tabs 会保存 selector 原来的 callback/data，并覆盖为内部转发函数：
 * 先切换页面，再调用原 callback。删除 tabs 时，外部 selector 的 callback 会恢复。
 * widget_set_tabs 把页面挂到 tabs 内，只有当前页 enable/active=1；
 * 页面布局由 tabs 接管，删除 tabs 时会一并删除。 */
widget_tabs_t *widget_tabs_create(void *parent,align_pos_t align_pos,align_size_t align_size,widget_size_func get_size,widget_selector_t *selector);

/* l 是 layout_t* 数组，n 是数组长度；传 NULL/0 可清空页面。 */
void widget_set_tabs(widget_tabs_t *tabs,void *l,size_t n);
/* 单独设置/替换第 index 页；l 为 NULL 时移除该页。 */
void widget_set_tab(widget_tabs_t *tabs,void *l,size_t index);
/* 程序化切换到第 index 页；有 selector 时同步其选中状态。 */
void widget_tabs_select(widget_tabs_t *tabs,size_t index);


typedef struct {
    const char *text;
    const char *icon;   /* 图标名或文件；图标名相对主题 icon_path 解析，借用 */
}widget_sidebar_item_t;

typedef struct {
    char *icon;                 /* 图标名或文件，主题切换后按它重新取图 */
    draft_icon_text_t *draft;   /* 图标 + 文字，控件拥有 */
}widget_sidebar_entry_t;

typedef struct widget_sidebar_t {
    layout_t l;
    widget_tabs_t *tabs;  /* 侧栏拥有的页面容器 */
    unsigned controls_alpha;  /* 控件区不透明度，范围 0 到 255 */
    layout_t *controls;  /* 可选的导航下方控件区，挂接到侧栏并由侧栏管理几何 */
    /* 内部绘制与交互状态 */
    draft_text_t *brand;
    widget_sidebar_entry_t *items;
    size_t count;
    SDL_Cursor *resize_cursor;
    float content_min_width;
    float preferred_width;
    float sidebar_width;
    float expand_progress;  /* 0 为紧凑栏，1 为展开栏，动画中保留中间值 */
    float expand_from_progress;
    unsigned long animation_time;
    float drag_offset;
    size_t hover;
    size_t pressed;
    unsigned collapsed:1;
    unsigned compact:1;
    unsigned animating:1;
    unsigned owns_press:1;
}widget_sidebar_t;

/* 创建左侧导航和右侧页面容器。控件首成员为 layout_t，归 parent 管理。
 * 控件会复制标题和导航项；content_min_width 为右侧内容区的最小宽度。
 * 首次展开宽度和导航配色读取主题的 [sidebar] 表，开合时长读取
 * sidebar.animation_time。 */
widget_sidebar_t *widget_sidebar_create(layout_t *parent,align_pos_t align_pos,align_size_t align_size,float content_min_width,
    const char *title,const widget_sidebar_item_t *items,size_t count);
/* tabs 归侧栏管理。用 widget_set_tabs() 按导航项的对应顺序设置页面。 */
widget_tabs_t *widget_sidebar_get_tabs(widget_sidebar_t *sidebar);
/* 在 sdlgui_handle_event() 之前调用，消费事件时返回 1。 */
int widget_sidebar_handle_event(widget_sidebar_t *sidebar,const SDL_Event *event);


/* offset 是内容滚动偏移（逻辑像素），不是相对增量 */
typedef void (*slider_callback_func)(float offset,void *data);
typedef struct {
    layout_t l;
    draft_rrect_t *slider;

    unsigned long lasting_time; // 多少 ms 后开始逐渐消失，0 为始终保持绘制
    unsigned long slider_animation_time;

    float all_height;    // 内容总长度（竖向为高度，横向为宽度）
    float least_height;  // 滑块最小长度
    float offset;        // 当前滚动偏移

    unsigned direction:1; // 0=竖向 1=横向
    unsigned dragging:1;
    unsigned last_left:1;

    slider_callback_func callback;
    void *data;
}widget_slider_t;

/* all_height 是内容总长度，direction=0 竖向、1 横向；滑块长度取视口与内容的
 * 比例并限制在 least_height 以上。callback 收到绝对滚动偏移，
 * 可直接用于 layout_list_set_slide()。 */
widget_slider_t *widget_slider_create(void *parent,align_pos_t align_pos,align_size_t align_size,align_pos_t slider_pos,align_size_t slider_size,
    float all_height,int direction,slider_callback_func callback,void *data);

/* 同步滑块位置（例如列表滚轮滚动后调用），不触发 callback。 */
void widget_slider_set(widget_slider_t *slider,float offset);
float widget_slider_get(const widget_slider_t *slider);




typedef struct {
    layout_t l;
    enum{
        WIDGET_ITEM_SWITCH,
        WIDGET_ITEM_WITH_BUTTON,
        WIDGET_ITEM_SELECTOR,
        WIDGET_ITEM_BAR, // 暂未实现
        WIDGET_ITEM_BUTTON // 暂未实现
    }type;
    draft_texture_t *text;   /* 左侧文字（可含 \icon），由 item 释放 */
    void *widget;            /* 右侧控件，作为 item 的子布局 */
}widget_item_t;

/* 左侧文字 + 右侧控件的通用行布局。
 * text 的所有权会在成功后交给 item；widget 会被挂到 item 下。
 * w<=0 时由 align 决定宽度，h<=0 时使用主题 item_height。 */
widget_item_t *widget_item_create_raw(void *parent,align_pos_t align_pos,align_size_t align_size,float w,float h,
    draft_texture_t *text,int type,void *widget);

/* 右侧开关/按钮；按钮宽度取主题 switch_width。 */
widget_item_t *widget_item_switch_create(void *parent,align_pos_t align_pos,align_size_t align_size,const char *text,
    switch_callback_func callback,void *data);
widget_item_t *widget_item_with_button_create(void *parent,align_pos_t align_pos,align_size_t align_size,const char *text,
    const char *button,button_callback_func callback,void *data);
/* 右侧 selector；每一项宽度取主题 selector_item_width。 */
widget_item_t *widget_item_selector_create(void *parent,align_pos_t align_pos,align_size_t align_size,const char *text,
    selector_callback_func callback,void *data,...);


typedef struct {
    layout_t l;
    draft_rrect_t *background;
    draft_text_t *message;
    unsigned alpha;
    Uint64 fade_time;
    Uint64 last_time;
    unsigned started:1;
}widget_message_t;

/* 复制文字并挂接到根布局。返回的指针仅在消息到期前有效。 */
widget_message_t *widget_message_create(const char *text);

/* 创建时隐藏。默认关闭后可复用，临时页面可设置 delete_on_close。 */
typedef struct {
    layout_rect_t l;
    float progress;
    float from;
    Uint64 duration;
    unsigned opening:1;
    unsigned delete_on_close:1;
}widget_tab_t;

widget_tab_t *widget_tab_create(void *parent);
void widget_tab_enable(widget_tab_t *tab);
void widget_tab_disable(widget_tab_t *tab);

#endif
