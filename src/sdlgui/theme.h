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

/* 生命周期函数，供 sdlgui_init() / sdlgui_quit() 调用。
 * theme_init() 预热内置字体和占位图标。 */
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
unsigned theme_get_color(const char *key);
float theme_get_size(const char *key);
unsigned long theme_get_time(const char *key);
unsigned theme_get_text_color(theme_text_t index);
/* 取得字体族名，名称在更换主题或退出前有效。 */
const char *theme_get_font(theme_text_t index);
float theme_get_text_size(theme_text_t index);

/* 按字体族名和字号取字体：命中缓存直接返回；找不到时返回内嵌字体。
 * 返回的 TTF_Font 归缓存所有，调用方不要 TTF_CloseFont()。 */
TTF_Font *theme_obtain_font(const char *name,float ptsize);

/* 按图标文件和逻辑边长取图标。file 可以是绝对路径、相对路径或图标名：
 * 图标名相对主题的 icon_path 查找，无扩展名时优先 .svg 再试 .png。
 * 纹理按请求尺寸栅格化并缓存，找不到时回退到内嵌 lost。
 * 返回的 SDL_Texture 归缓存所有，调用方不要销毁。 */
SDL_Texture *theme_obtain_icon(const char *file,float size);


#endif
