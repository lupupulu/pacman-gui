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

#ifndef SDLGUI_INTERNAL_H
#define SDLGUI_INTERNAL_H

#include <SDL3/SDL.h>

/* 核心与 layout/input 模块共享的内部状态，不属于公开 API。 */
extern SDL_Renderer *renderer;
void sdlgui_sync_render_geometry(void);
void sdlgui_consume_wheel(void);
void widget_messages_update(void);

/* 在平台分隔符（Windows ';'、其他 ':'）的路径列表里查找可读文件；
 * 支持 "~/..." 展开。theme.c 也需要它来按绝对/相对路径找配置文件。 */
char *sdlgui_find_file_in_path(const char *path_list,const char *target);

void theme_apply_preferences(const char *name,int cover);

/* 读取可选的切片颜色，缺少键时使用控件原先的颜色。 */
unsigned theme_color_or(const char *key,unsigned fallback);

#endif
