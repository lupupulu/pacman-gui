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

#ifndef SDLGUI_THEME_H
#define SDLGUI_THEME_H

#include <stddef.h>

#ifndef SDL_TTF_H_
typedef struct TTF_Font TTF_Font;
#endif

#ifndef SDL_render_h_
typedef struct SDL_Texture SDL_Texture;
#endif

/* 文本级别：用于 fonts、text_size 和当前切片的 text 数组。 */
typedef enum {
    TEXT_TITLE=0,
    TEXT_SUBTITLE,
    TEXT_CONTEXT
}theme_text_t;

/* 内置图标下标。其他图标通过 add_icon_rule() 动态分配。 */
typedef enum {
    ICON_LOST=0,
    ICON_KNOB,        /* 开关旋钮 */
    ICON_SETTINGS,    /* 设置 */
    ICON_PACKAGE,     /* 安装包 */
    ICON_INSTALLED,   /* 已安装 */
    ICON_INSTALL,     /* 安装 */
    ICON_UPDATE,      /* 更新 */
    ICON_DELETE,      /* 删除 */
    ICON_WARNING,     /* 关键包操作确认 */
}theme_icon_t;

/* 生命周期函数，供 sdlgui_init() / sdlgui_quit() 调用。
 * theme_init() 预热内置字体并初始化图标规则和占位图标。 */
int theme_init(void);
int theme_load_default_font(void);
void theme_quit(void);

/* 读取主题配置和切片；失败时保留当前主题。需在 theme_init() 之后调用。 */
void theme_set(const char *path,const char *file);

/* 按切片名切换当前配色；成功返回 1，找不到返回 0。 */
int theme_select_slice(const char *name);
/* 根据 SDL_GetSystemTheme() 选择 dark/light；未知或缺少对应切片时保持当前切片。 */
int theme_select_system(void);

/* 按点分键名查询。颜色来自当前切片，尺寸（px）和时长（ms）来自主配置。
 * 内置键有默认值；其他键缺失或类型不符时返回 0。 */
unsigned get_color(const char *key);
float get_theme_size(const char *key);
unsigned long get_theme_time(const char *key);
unsigned get_text_color(theme_text_t index);
/* 取得字体族名，名称在更换主题或退出前有效。 */
const char *get_font(theme_text_t index);
float get_text_size(theme_text_t index);
/* 取图标；返回的纹理归主题所有，主题切换/退出后失效。
 * 主题没有 ICON_KNOB 时返回 NULL；其余图标回退到 lost 问号。 */
SDL_Texture *get_icon(theme_icon_t index);

/* 按字体族名和字号取字体：命中缓存直接返回；找不到时返回内嵌字体。
 * 返回的 TTF_Font 归缓存所有，调用方不要 TTF_CloseFont()。 */
TTF_Font *obtain_font(const char *name,float ptsize);

/* 只负责查找并加载图标：在 path 下找 name.png（name 已带 .png 时不重复添加）。
 * path 为 NULL 时只支持内置的 "lost"。返回的纹理由调用方释放。 */
SDL_Texture *load_icon(const char *path,const char *name);
/* 按 name 有序插入规则；index<0 时自动分配新下标。
 * name 必须匹配 [A-Za-z_][A-Za-z0-9_]*（数字不能作首字母）。
 * 返回 name 对应的下标，name 已存在、非法或失败返回 -1。 */
long add_icon_rule(const char *name,long index);
/* 删除一条规则；返回 0-完成 1-无条目 */
int del_icon_rule(const char *name,theme_icon_t index);
/* 按 name 查规则；找不到时返回 ICON_LOST。 */
unsigned long find_icon(const char *name);


#endif
