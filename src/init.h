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

#ifndef INIT_H
#define INIT_H

#include <stddef.h>
#include <SDL3/SDL_events.h>

/* 创建侧栏和页面布局；成功返回 1。
 * 调用前只需执行 pacman_init_all()；包列表由后台线程另行加载。 */
int init_ui(const char *icon_path);
/* 侧栏处理了事件时返回 1；其他事件由 SDLGUI 处理。 */
int init_ui_handle_event(const SDL_Event *event);
/* 开始重建 installed 页：重新取包快照、按当前过滤条件构建显示数组，
 * 并重置虚拟列表。调用前必须确保后台枚举线程已经结束（例如 pthread_join）。 */
int init_ui_begin_refresh_packages(void);
/* 保留的兼容接口：虚拟列表按需生成可见卡片，不再分批创建，返回 0。 */
int init_ui_refresh_packages_batch(size_t max_items);
/* 包操作完成后刷新 packages 页当前搜索结果的卡片（重新标记已安装/
 * 可更新版本）。搜索期间重新筛选当前快照。 */
int init_ui_refresh_available_packages(void);
/* 停止搜索等 UI 后台线程；必须在 sdlgui_quit() 之前调用。 */
void init_ui_stop_threads(void);
/* 释放 pacman 后端和已安装包数据；应在界面销毁后调用。 */
void init_ui_quit(void);

#endif
