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

#ifndef PKG_SEARCH_H
#define PKG_SEARCH_H

#include <stddef.h>
#include "sdlgui.h"

/* 可复用的“包搜索输入框”：
 * - 输入时在后台线程搜索（防抖），下拉显示 包名/来源/版本/是否已安装；
 * - Up/Down 选择，Tab 补全，Esc 关闭，回车只把选中项加入待处理并预览命令；
 * - 选中项显示为可点击删除的小标签，下方实时生成 pacman/brew 命令；
 * - 内核、驱动等危险包会在命令下方给出提醒，不执行任何命令。 */

typedef struct pkg_search_t pkg_search_t;

/* 待处理列表或命令变化时调用；command 是当前预览命令（不会执行）。 */
typedef void (*pkg_search_change_func)(const char *command,size_t pending,void *data);

/* parent 下创建控件；下拉面板会挂到 parent 并置为 draw_last，删除控件时一并释放。
 * 控件只占用输入框 + 标签 + 命令 + 提醒的高度，下拉浮在页面上。 */
pkg_search_t *pkg_search_create(void *parent,align_t align,
    pkg_search_change_func callback,void *data);

/* 设置控件位置与宽度（高度由内容决定）；每帧可以调用。 */
void pkg_search_place(pkg_search_t *search,float x,float y,float width);

void pkg_search_focus(pkg_search_t *search);
/* 停止后台搜索线程；退出或删除控件前调用。 */
void pkg_search_stop(pkg_search_t *search);

size_t pkg_search_pending_count(const pkg_search_t *search);
const char *pkg_search_command(const pkg_search_t *search);
/* 待处理列表里是否有内核/驱动类危险包。 */
int pkg_search_is_dangerous(const pkg_search_t *search);

/* 包安装/删除完成后刷新“已安装”标记；搜索线程在跑时返回 0 并跳过。 */
int pkg_search_refresh_installed(pkg_search_t *search);

/* 下拉是否打开 / 输入框当前文字（只读，供嵌入方和测试使用）。 */
int pkg_search_dropdown_open(const pkg_search_t *search);
const char *pkg_search_input_text(const pkg_search_t *search);

#endif
