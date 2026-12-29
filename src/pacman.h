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

#ifndef PACMAN_H
#define PACMAN_H

#include <stddef.h>
#include <SDL3/SDL_atomic.h>
#include "sdlgui.h"

typedef enum{
    PKG_STAT_NULL,
    PKG_STAT_INSTALLED,
    PKG_STAT_INSTALLING,
    PKG_STAT_UPDATING,
    PKG_STAT_UNINSTALLING
}pkg_stat_t;

typedef enum{
    PKG_REASON_UNKNOWN,
    PKG_REASON_EXPLICIT,
    PKG_REASON_DEPENDENCY
}pkg_reason_t;

typedef struct pacman_t pacman_t;

enum { PACMAN_CANCELLED=-1,PACMAN_DEFERRED=2 };

typedef struct {
    pacman_t *from;  // 所属后端；来自 AUR 的包由 AUR 后端提供
    char *name;
    char *meta_data;  /* Flatpak 完整应用 ID，其他后端沿用各自类型标记 */
    char *variant;    /* 注册表接管，Flatpak 为范围/仓库/架构/分支 */

    char *description;
    char **licenses; // 以 NULL 结尾的许可证列表
    char *submitter;

    char *version;
    char *new_version;        // 可更新的新版本，没有更新时为 NULL

    pkg_stat_t stat;
    pkg_reason_t reason;

    unsigned version_in_arena:1; /* 初始版本随注册表回收 */
    unsigned owns_meta_data:1; /* 为 1 时注册表接管 meta_data */
    unsigned update_available:1; // 来自非 AUR 官方仓库且检测到新版本
    unsigned foreign:1; // 不在官方同步仓库（AUR/手动安装），不参与 pacman 操作
    unsigned need_warning:1; // 关键包：操作前需要二次确认
}package_t;

struct pacman_t {
    char *name; // 管理器名

    /* 1 表示后端实现了安装/更新/删除，UI 可以显示操作按钮。
     * 不提供这些能力的后端保持 0，只显示信息。 */
    unsigned official:1;
    unsigned update_only:1; /* 已安装项只支持更新，不提供重装 */

    /* 1 表示后端能管理 foreign 包。alpm 通过内置 AUR 助手管理，此时 AUR 包也可以显示安装/更新/删除按钮。 */
    unsigned foreign_manageable:1;

    int (*init)(void);
    /* 返回尚未挂接的设置页，失败返回 NULL。未注册时不显示设置入口。 */
    layout_t *(*init_settings)(void);
    const char *settings_title; /* 借用翻译原文，打开页面时再翻译，缺省显示管理器名。 */
    int (*refresh)(void); // 用于更新进度等
    int (*update)(void); // 更新源（对应pacman -Sy）
    int (*update_all)(void); // 更新所有包（对应pacman -Syu）
    void (*quit)(void);

    /* 检查该后端已安装包的更新；只应在后台线程或 UI 重建前调用。
     * 更新结果写入 package_t.update_available/new_version。 */
    int (*check_updates)(void);

    /* 枚举全部已安装包，连同安装原因一起交给 pkg_add()。 */
    void (*list_installed)(void);

    /* 按关键字搜索可安装包，并通过 pkg_available_add() 加入 packages 栏目。
     * 关键字是用户输入的 UTF-8 文本；后端自己负责转义/过滤，禁止直接拼进
     * shell 命令。搜索通常由后台线程调用，返回时结果即已写入注册表。 */
    void (*search)(const char *keyword);

    /* 查询任意已安装包（包括依赖包）。
     * 命中时填充 stat/version/foreign，并清空 update 字段；返回 1。 */
    int (*query_installed)(package_t *pkg);

    /* 返回 1 表示成功，0 表示失败，也可上报取消或转交系统。 */
    /* 检查本地包，返回由调用方 SDL_free 的包名。 */
    char *(*inspect_file)(const char *path);
    int (*install_file)(const char *path);
    int (*install_package)(package_t *pkg);
    int (*update_package)(package_t *pkg);
    int (*uninstall_package)(package_t *pkg);

    /* 返回由详情页接管的孤儿布局，不能借用可能被刷新释放的 pkg。 */
    layout_t *(*create_description)(package_t *pkg);
};

void pacman_register(pacman_t *m);

/* 后端列表：pacman.c 统一管理，init/main 不直接引用具体后端。 */
/* 只初始化各后端，不枚举已安装包；枚举见 pacman_list_installed_all()。 */
int pacman_init_all(void);
/* 枚举所有后端的已安装包并写入 pkg_installed，然后调用
 * pacman_check_updates_all()。会修改全局包列表，调用期间 UI 不能并发
 * 读取；适合放到后台线程，完成后通知主线程刷新。 */
void pacman_list_installed_all(void);
/* 清空已安装注册表并重新枚举所有后端，然后检查更新。
 * 调用前必须先清空引用旧 package_t 的 UI 卡片。 */
void pacman_reload_installed_all(void);
void pacman_clear_installed(void);
/* 让支持 check_updates 的后端检查已安装包更新。 */
void pacman_check_updates_all(void);
/* 已安装注册表是否已经完整枚举并完成更新检查。装载期间 UI 不应启动
 * 需要知道完整 foreign 状态的包操作。 */
int pacman_installed_ready(void);
/* 已完成枚举的后端数量；每次变化都代表注册表新增了一批包。 */
int pacman_installed_progress(void);
/* 通过包所属后端查询它是否已安装（包括依赖包）。 */
int pacman_query_installed(package_t *pkg);
void pacman_quit_all(void);
size_t pacman_backend_count(void);
pacman_t *pacman_backend_at(size_t index);
/* 按 pacman_t.name 查找已注册后端；找不到返回 NULL。 */
pacman_t *pacman_backend_find(char *name);

/* installed 卡片使用的统一包视图：全局 pkg_installed 按 name 升序排列。
 * package_t 分块分配，pacman_package_at() 返回的指针在包被删除前一直有效；
 * 后台追加新包不会让它失效。 */
size_t pacman_package_count(void);
package_t *pacman_package_at(size_t index);
/* 取已安装注册表的稳定指针副本；package_t 归注册表，数组由调用方 free()。
 * 后台线程继续追加时，已经拿到的 package_t 指针仍然有效。 */
package_t **pacman_package_snapshot(size_t *count);
/* 按 from 后端指针+name 在已安装注册表里查找；找不到返回 NULL。 */
package_t *pacman_installed_find(const pacman_t *from,const char *name);
/* variant 非空时进一步区分同一应用的安装范围和分支。 */
package_t *pacman_installed_find_variant(const pacman_t *from,const char *name,const char *meta,const char *variant);
/* 指定 meta 时同时匹配软件包类型，如 Homebrew 的 formula/cask。 */
package_t *pacman_installed_find_kind(const pacman_t *from,const char *name,const char *meta);

/* packages 栏目的可安装包视图：后端搜索结果，每个检查点按相关性排序。
 * 搜索在后台线程写入，读取请用 pacman_available_snapshot() 取稳定快照。 */
size_t pacman_available_count(void);
package_t *pacman_available_at(size_t index);
/* 取当前搜索结果的有序稳定指针副本；数组由调用方 free()。 */
package_t **pacman_available_snapshot(size_t *count);
/* 后端可在完成一批结果后调用：按当前关键词排序并推进搜索进度，
 * 让 UI 先显示这一批结果，不必等整个后端搜索结束。 */
void pacman_search_commit(void);
/* 搜索进度检查点数量 / 全部后端是否都已结束。 */
int pacman_search_progress(void);
int pacman_search_done(void);
/* 请求后台搜索尽快结束（窗口关闭时调用）；外部命令会被终止。 */
void pacman_search_cancel(void);
int pacman_search_is_cancelled(void);
/* 在后台读取 CLI 输出。stop 为 NULL 时跟随搜索取消标记，返回值由调用方 free。 */
char *pacman_read_command(const char *const *args,SDL_AtomicInt *stop);
/* 清空可安装注册表。 */
void pacman_available_clear(void);
/* 接管 pkg 的字符串字段；按 from+name+meta_data+variant 去重，重复或失败时释放。
 * 新条目先追加到末尾，由 pacman_search_commit() 统一按相关性排序。 */
void pkg_available_add(package_t *pkg);
/* 输入字段的所有权留给调用方。meta_data 仍按 owns_meta_data 决定复制或借用。 */
void pkg_available_add_borrowed(const package_t *pkg);
/* 在 UI 线程清空旧搜索并设置关键词/进度（不执行后端搜索）。 */
void pacman_search_begin(const char *keyword);
/* 在后台线程执行所有后端的搜索；每批结果完成后通过 progress/commit 通知 UI。 */
void pacman_search_run(void);
/* begin + run；同步调用时使用。 */
void pacman_search_all(const char *keyword);

/* 软件包卡片的基础高度和实际高度（包含维护者/提交者信息时增加一行）。 */
#define PACKAGE_CARD_HEIGHT 104.0f
float layout_package_height(const package_t *package);
/* 生成一张软件包卡片（首页 packages/installed 共用）。 */
layout_rect_t *layout_package_create(package_t *package);
layout_rect_t *layout_manager_create(pacman_t *backend,const char *name,
    button_callback_func sources,button_callback_func upgrade);
void package_detail_text(layout_label_t *label);

/* 卡片上显示的来源包管理器名：普通后端用 pacman_t.name；alpm 后端里
 * 非 AUR 包显示 "pacman"，AUR/外部包显示 "aur"。返回借用字符串。 */
const char *pacman_package_source_name(const package_t *package);

/* 内核、驱动、基础库等关键包；安装/重装/更新/删除前需要二次确认。 */
int pacman_package_is_critical(const package_t *package);


/* pkg_add 接管 pkg->name/version/new_version/description/licenses/submitter
 * 的所有权；from 是后端指针，meta_data 默认借用，variant 由注册表释放。重复或插入失败时
 * 释放这些字段。 */
void pkg_add(package_t *pkg);
/* 从数据库借用字段，返回前复制到注册表。 */
int pkg_add_borrowed(const package_t *pkg);
/* 接管新版本字符串，处理原版本的所有权。 */
void pacman_package_set_version(package_t *pkg,char *version);

/* 按 from/name/meta_data/variant/version 全部一致查找并删除；找不到时清空该管理器
 * 的包并重新调用它的 list_installed()。 */
void pkg_del(package_t *pkg);

/* 删除所有 from == 给定后端的包。 */
void pkg_del_from(pacman_t *from);

/* ---- 安装/更新/删除操作 ----
 * 这些操作由 package_t.from 指向的后端执行，只对 official
 * 后端开放。操作在后台线程里运行，主线程通过 pacman_action_poll() 收尾。 */
typedef enum{
    PACMAN_ACTION_INSTALL,
    PACMAN_ACTION_UPDATE,
    PACMAN_ACTION_UNINSTALL
}pacman_action_t;

/* 启动一个后台操作；已有操作在跑、后端不支持或包名非法时返回 0。
 * 包的 name 等字段在启动时会复制，后台线程不会继续引用注册表里的
 * package_t，因此搜索/刷新可以同时发生。 */
int pacman_file_start(pacman_t *backend,const char *name,const char *path);
int pacman_action_start(package_t *pkg,pacman_action_t action);
/* 是否有操作仍在运行。 */
int pacman_action_busy(void);
/* 主线程按操作序号同步置顶卡片。快照借用至下一次操作，0 表示无需置顶。 */
unsigned pacman_action_pin(package_t **package);
int pacman_action_matches(const package_t *package);
/* 工作线程从命令输出读取百分比。主线程读取 -1 表示当前阶段进度未知。 */
int pacman_action_progress(void);
void pacman_action_output(const char *data,size_t size);
int pacman_action_execute(const char *const *args);
int pacman_maintenance_start(pacman_t *backend,int all);
/* 主线程轮询：操作完成并 join 后返回 1，调用方应据此重建 UI。 */
int pacman_action_poll(void);

#endif