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

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <pthread.h>
#include <stdlib.h>
#include "sdlgui.h"
#include "sdlgui_app.h"
#include "pacman.h"
#include "init.h"
#ifdef HAVE_LIBALPM
#include "pacman_aur.h"
#endif

#define APP_NAME "pacman-gui"
#define WINDOW_W 960
#define WINDOW_H 640
#define WINDOW_MIN_W 360
#define WINDOW_MIN_H 480

#ifdef SDL_PLATFORM_ANDROID
/* build/android/pacman_assets.c 由 tools/gen_android_assets.py 生成 */
extern const char *const pacman_android_assets[];
#include "pacman_i18n.h"
#endif

#define TRUE 1
#define FALSE 0

/* 后台枚举线程完成后置 1；主线程据此 join 并刷新 installed 页。 */
static SDL_AtomicInt packages_ready;

static void *load_installed_packages(void *data){
    (void)data;
    pacman_list_installed_all();
    SDL_SetAtomicInt(&packages_ready,1);
    return NULL;
}

int main(int argc,char *argv[]){
    (void)argc;
    (void)argv;

    /* 先启用应用名和翻译，窗口标题在创建时就要使用当前语言。 */
#ifdef SDL_PLATFORM_ANDROID
    pacman_i18n_init();
#endif
    sdlgui_app_init(APP_NAME);

    /* 应用名/版本/标识符；macOS 的菜单栏和包信息会用到 */
    SDL_SetAppMetadata(_("pacman-gui"),"0.0.5","io.github.lupupulu.pacman-gui");

#if defined(__linux__)&&!defined(__ANDROID__)
    /* 让桌面环境按 pacman-gui.desktop 匹配窗口和应用图标。 */
    SDL_SetHint(SDL_HINT_APP_ID,APP_NAME);
#endif

    /* 包管理器先于 SDL 和窗口初始化；这里只注册并初始化后端，不枚举软件包。
     * 枚举放到 init_ui() 之后的后台线程，避免阻塞窗口出现。 */
    int backends_initialized=pacman_init_all();

    const char *icon_path=NULL;
    char *icon_owned=NULL;
#ifdef SDL_PLATFORM_ANDROID
    /* APK 里的 assets 不能被 fopen 读取，先解压到内部存储。主题配置由
     * CDS 用 fopen 加载，图标也走普通文件路径，所以都要用解压后的绝对路径。 */
    SDL_Init(SDL_INIT_VIDEO);
    char *asset_dir=sdlgui_prepare_assets("assets",pacman_android_assets);
    if(asset_dir!=NULL){
        setenv("SDLGUI_THEME_PATH",asset_dir,1);
        if(SDL_asprintf(&icon_owned,"%s/icon.svg",asset_dir)>=0){
            icon_path=icon_owned;
        }
        SDL_free(asset_dir);
    }
#elif defined(DEBUG)||defined(__APPLE__)||defined(_WIN32)
    /* 调试目录和桌面应用包都以可执行文件的资源目录为基准。 */
    const char *base=SDL_GetBasePath();
    if(base&&SDL_asprintf(&icon_owned,"%sassets/icon.svg",base)>=0){
        icon_path=icon_owned;
    }
#elif defined(PACMAN_GUI_ICON)
    if(SDL_GetPathInfo(PACMAN_GUI_ICON,NULL)){
        icon_path=PACMAN_GUI_ICON;
    }
#endif

    sdlgui_init(_("pacman-gui"),WINDOW_W,WINDOW_H,icon_path,NULL,APP_NAME);
#ifdef SDL_PLATFORM_ANDROID
    /* SDL 就绪后再刷新一次首选语言，保证自定义翻译目录已初始化。 */
    pacman_i18n_init();
#endif

    if(backends_initialized<=0){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("No package backend initialized"));
    }

    /* 窗口可以缩小到手机竖屏宽度，方便在窄窗口里检查紧凑侧栏布局 */
    sdlgui_set_min_window_size(WINDOW_MIN_W,WINDOW_MIN_H);

    int ui_ready=init_ui(icon_path);
    SDL_free(icon_owned);
    if(!ui_ready){
        sdlgui_quit();
        init_ui_quit();
        return 1;
    }

    /* macOS 的交互式缩放会阻塞主循环，需要事件 watch 里同步重绘；
     * Linux/Windows 的合成器异步处理 resize，主循环每帧都会渲染。
     * 在事件 watch 里额外 present 可能在窗口尺寸真正生效前提交一张
     * 旧尺寸的帧，拖动缩放时就会被合成器拉伸成虚影。 */
#ifdef __APPLE__
    sdlgui_enable_live_resize();
#endif

    /* UI 已经就绪：在后台线程枚举所有后端的已安装包。主循环只轮询完成
     * 标志；完成后 join 并刷新快照，卡片由虚拟列表按需生成，保持界面
     * 在枚举期间可交互。 */
    SDL_SetAtomicInt(&packages_ready,0);
    pthread_t loader;
    int loader_started=pthread_create(&loader,NULL,load_installed_packages,NULL)==0;
    int loader_done=0;
    int installed_progress_seen=0;
    if(!loader_started){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     _("Failed to create the package loader thread"));
        pacman_list_installed_all();
        loader_done=1;
        if(!init_ui_begin_refresh_packages()){
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         _("Failed to refresh the installed package list"));
        }
    }

    int running=TRUE;
    int refresh_requested=0;
    while(running){
        SDL_Event ev;
        while(SDL_PollEvent(&ev)){
#ifdef SDL_PLATFORM_ANDROID
            /* 用户从商店或系统卸载界面返回后，重新查询真实安装状态。 */
            if(ev.type==SDL_EVENT_WINDOW_FOCUS_GAINED&&loader_done){
                refresh_requested=1;
            }
#endif
#ifdef HAVE_LIBALPM
            if(pacman_aur_review_event(&ev)){
                continue;
            }
#endif
            SDL_Window *target=SDL_GetWindowFromEvent(&ev);
            if((!target||target==sdlgui_get_window())&&init_ui_handle_event(&ev)){
                continue;
            }
            if(!sdlgui_handle_event(&ev)){
                running=FALSE;
                break;
            }
        }

        if(!running){
            break;
        }
#ifdef HAVE_LIBALPM
        pacman_aur_review_poll();
#endif
        /* 每完成一个后端就刷新一次 installed 列表，不必等所有后端结束。 */
        int installed_progress=pacman_installed_progress();
        if(installed_progress!=installed_progress_seen){
            installed_progress_seen=installed_progress;
            if(!init_ui_begin_refresh_packages()){
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                             _("Failed to refresh the installed package list"));
            }
        }

        if(!loader_done&&SDL_GetAtomicInt(&packages_ready)){
            int join_error=pthread_join(loader,NULL);
            loader_started=0;
            loader_done=1;
            if(join_error!=0){
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                             _("Failed to join the package loader thread: %d"),join_error);
            }
            installed_progress_seen=pacman_installed_progress();
            if(!init_ui_begin_refresh_packages()){
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                             _("Failed to refresh the installed package list"));
            }
            /* 装载完成前搜索结果不读取已安装注册表；现在补一次已安装标记。 */
            init_ui_refresh_available_packages();
        }

        if(loader_done&&pacman_action_poll()){
            refresh_requested=1;
        }
        if(loader_done&&refresh_requested&&!pacman_action_busy()){
            refresh_requested=0;
            /* 先释放卡片，再清空注册表和快照。网络更新检查仍在后台运行。 */
            init_ui_begin_refresh_packages();
            pacman_clear_installed();
            init_ui_begin_refresh_packages();
            installed_progress_seen=0;
            SDL_SetAtomicInt(&packages_ready,0);
            loader_started=pthread_create(&loader,NULL,load_installed_packages,NULL)==0;
            loader_done=!loader_started;
            if(!loader_started){
                pacman_list_installed_all();
                if(!init_ui_begin_refresh_packages()){
                    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                                 _("Failed to refresh the installed package list"));
                }
                init_ui_refresh_available_packages();
            }
        }

        init_ui_release_idle_pages(SDL_GetTicks());
        sdlgui_render_frame();
    }

    /* 退出前先取消外部 pacman 或 AUR 查询 命令，再等待枚举线程；否则网络卡住时
     * 关闭窗口会一直卡在 pthread_join()。 */
#ifdef HAVE_LIBALPM
    pacman_aur_review_stop();
#endif
    pacman_search_cancel();
    if(loader_started){
        pthread_join(loader,NULL);
        loader_started=0;
    }

#ifdef __APPLE__
    sdlgui_disable_live_resize();
#endif

    init_ui_stop_threads();
    init_ui_save_state();

    sdlgui_quit();
    init_ui_quit();
    return 0;
}
