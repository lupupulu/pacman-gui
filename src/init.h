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

#ifndef INIT_H
#define INIT_H

#include <stddef.h>
#include <SDL3/SDL_events.h>

/* 创建侧栏和页面布局；成功返回 1。
 * 调用前只需执行 pacman_init_all()；包列表由后台线程另行加载。 */
int init_ui(void);
/* 侧栏处理了事件时返回 1；其他事件由 SDLGUI 处理。 */
int init_ui_handle_event(const SDL_Event *event);
/* 开始增量重建 installed 页：清空旧卡片并记录当前包总数。
 * 调用前必须确保后台枚举线程已经结束（例如 pthread_join）。 */
int init_ui_begin_refresh_packages(void);
/* 继续增量刷新：每次最多推进 max_items 个已枚举包；返回 1 表示还有未
 * 枚举的包。卡片由 installed_page_update() 每帧按限额补进列表。 */
int init_ui_refresh_packages_batch(size_t max_items);
/* 包操作完成后刷新 packages 页当前搜索结果的卡片（重新标记已安装/
 * 可更新版本）。搜索线程仍在运行时返回 0，不碰列表。 */
int init_ui_refresh_available_packages(void);
/* 停止搜索等 UI 后台线程；必须在 sdlgui_quit() 之前调用。 */
void init_ui_stop_threads(void);
/* 释放 pacman 后端和已安装包数据；应在界面销毁后调用。 */
void init_ui_quit(void);

#endif
