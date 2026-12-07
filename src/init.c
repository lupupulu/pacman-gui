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
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sdlgui/sdlgui.h"
#include "sdlgui/sdlgui_internal.h"
#include "CDS/input.h"
#include "widget.h"
#include "sdlgui/sdlgui_i18n.h"
#include "pacman.h"
#include "init.h"

#define PAGE_MARGIN 16.0f
#define PAGE_TITLE_HEIGHT 56.0f
#define PAGE_SEARCH_TOP 52.0f
#define PAGE_SEARCH_BOTTOM 12.0f
/* 每帧最多创建的卡片数，以及建卡时间预算；搜索输入、后台枚举时都
 * 保持界面可响应。达到任一上限就回到事件循环。 */
#define PAGE_CARDS_PER_FRAME 12
#define PAGE_CARD_BUDGET_NS 4000000ull
/* 停止输入多久后才发起后端搜索，避免每敲一个字符都起一个 brew 进程 */
#define PACKAGES_SEARCH_DELAY 350

/* 通过 pacman.c 的统一包视图生成列表。 */
static layout_list_t *create_package_list(layout_t *parent){
    layout_list_t *list=create_layout_list(
        parent,
        0.0f,
        0.0f,
        make_align(3,3,1,1,0.0f,0.0f,1.0f,1.0f),
        0,
        NULL
    );
    if(list==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to create package list"));
        return NULL;
    }
    return list;
}

static char *page_strdup(const char *text){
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

static float page_header_height(const widget_input_t *search){
    return search!=NULL?PAGE_SEARCH_TOP+search->l.height+PAGE_SEARCH_BOTTOM:PAGE_TITLE_HEIGHT;
}

/* 搜索栏和滚动视口分开，列表的裁剪与命中范围都不会进入工具栏。 */
static void page_update_view(layout_rect_t *rect,widget_input_t *search,
    layout_list_t *list,widget_slider_t *slider){
    float header_height=page_header_height(search);
    if(search!=NULL){
        search->l.x=rect->l.x+PAGE_MARGIN;
        search->l.y=rect->l.y+PAGE_SEARCH_TOP;
        search->l.width=SDL_max(0.0f,rect->l.width-PAGE_MARGIN*2.0f);
    }
    if(list!=NULL){
        list->l.x=rect->l.x;
        list->l.y=rect->l.y+header_height;
        list->l.width=rect->l.width;
        list->l.height=SDL_max(0.0f,rect->l.height-header_height);
    }
    if(slider!=NULL&&list!=NULL){
        slider->l.align=make_align_free();
        slider->l.x=rect->l.x+rect->l.width-get_theme_size("slider.width")-3.0f;
        slider->l.y=list->l.y+4.0f;
        slider->l.width=get_theme_size("slider.width");
        slider->l.height=SDL_max(0.0f,list->l.height-8.0f);
    }
}

static void fill_box(float x,float y,float width,float height,unsigned color){
    layout_rect_t box={.l={.x=x,.y=y,.width=width,.height=height},.color=color};
    rect_draw(&box);
}

static void page_draw(layout_rect_t *rect,float height){
    rect->color=get_color("color.1");
    rect_draw(rect);
    fill_box(rect->l.x,rect->l.y,rect->l.width,height,get_color("color.0"));
    fill_box(rect->l.x,rect->l.y+height-1.0f,rect->l.width,1.0f,get_color("color.3"));
}

static void settings_page_draw(void *p){
    layout_rect_t *rect=p;
    page_draw(rect,PAGE_TITLE_HEIGHT);
    float width=SDL_min(560.0f,SDL_max(0.0f,rect->l.width-PAGE_MARGIN*2.0f));
    unsigned divider=get_color("color.3");
    fill_box(rect->l.x+PAGE_MARGIN,rect->l.y+142.0f,width,1.0f,divider);
    fill_box(rect->l.x+PAGE_MARGIN,rect->l.y+224.0f,width,1.0f,divider);
}

static layout_label_t *page_label(layout_t *parent,const char *text,float y,
    theme_text_t level){
    return create_layout_label(parent,1.0f,28.0f,
        make_align(3,2,2,0,0.0f,28.0f+y,-PAGE_MARGIN*2.0f,0.0f),
        make_align(0,3,0,0,0.0f,0.0f,0.0f,0.0f),obtain_font(get_font(level),get_text_size(level)),
        text,get_text_color(level));
}

/* ---- packages 页：搜索可安装包 ---- */

typedef struct {
    layout_rect_t rect;
    layout_list_t *list;
    widget_slider_t *slider;
    widget_input_t *search;
    layout_label_t *intro_hint;     /* 还没输入关键词 */
    layout_label_t *searching_hint; /* 正在等后端结果 */
    layout_label_t *empty_hint;     /* 搜索完成但没有结果 */

    char keyword[128];          /* 搜索框当前内容 */
    package_t **results;        /* 当前显示结果的稳定指针快照 */
    size_t results_count;
    size_t scan_index;          /* 已经生成卡片的结果下标 */
    float restore_slide;        /* 新一批结果到达前记下的滚动位置 */
    unsigned long change_time;  /* 最近一次输入时间，用于防抖 */
    int last_progress;          /* 已经消费的搜索进度 */

    unsigned keyword_dirty:1;
    unsigned scan_running:1;
    unsigned searching:1;       /* 后台搜索线程在跑 */

    pthread_t thread;
}packages_page_t;

static packages_page_t *packages_page_view=NULL;

static void packages_page_sync_hints(packages_page_t *page);
static void packages_page_start_search(packages_page_t *page);

/* 后台线程：只写 pacman 的可安装注册表；主线程按 progress 取快照 */
static void *packages_page_search_thread(void *data){
    (void)data;
    pacman_search_run();
    return NULL;
}

/* 单个搜索结果如果已经装过，就补上本地版本和更新标记，卡片会显示
 * update/delete。这个函数在创建卡片时按帧调用，避免一次性扫描几百条结果
 * 把主线程卡住。 */
static void packages_page_mark_installed(package_t *package){
    if(!pacman_installed_ready()||package==NULL||package->name==NULL){
        return;
    }

    package_t *installed=pacman_installed_find(package->from,package->name);
    if(installed==NULL){
        /* 依赖包不在 installed 页的显式列表里，但仍然算已安装。 */
        if(pacman_query_installed(package)){
            return;
        }
        /* 之前标记成已安装、但已经被删掉的搜索结果恢复为可安装。
         * AUR 搜索结果靠 meta_data 记住来源，不能退回 pacman。 */
        package->stat=PKG_STAT_NULL;
        package->foreign=(package->meta_data!=NULL&&
            strcmp(package->meta_data,"aur")==0)?1u:0u;
        package->update_available=0;
        free(package->new_version);
        package->new_version=NULL;
        return;
    }

    package->stat=PKG_STAT_INSTALLED;
    package->foreign=installed->foreign;
    char *version=page_strdup(installed->version);
    if(version!=NULL){
        free(package->version);
        package->version=version;
    }
    free(package->new_version);
    package->new_version=NULL;
    package->update_available=0;
    if(installed->update_available&&installed->new_version!=NULL){
        char *new_version=page_strdup(installed->new_version);
        if(new_version!=NULL){
            package->new_version=new_version;
            package->update_available=1;
        }
    }
}

/* 清空当前显示结果（新搜索/刷新前用） */
static void packages_page_reset_results(packages_page_t *page){
    if(page==NULL){
        return;
    }
    if(page->list!=NULL){
        list_clear(page->list);
        list_set_slide(page->list,0.0f);
    }
    free(page->results);
    page->results=NULL;
    page->results_count=0;
    page->scan_index=0;
    page->scan_running=0;
    page->restore_slide=0.0f;
    if(page->slider!=NULL){
        page->slider->all_height=0.0f;
        widget_slider_set(page->slider,0.0f);
    }
}

/* 从注册表取一份稳定快照并重建卡片来源。每次后端搜索完成都会调用，
 * 所以列表可以边搜边显示；旧快照的 package_t 指针仍然有效，直接释放
 * 数组即可。 */
static void packages_page_rebuild_results(packages_page_t *page){
    if(page==NULL||page->list==NULL){
        return;
    }

    float slide=list_get_slide(page->list);
    if(slide>0.5f&&page->results_count>0){
        page->restore_slide=slide;
    }
    list_clear(page->list);
    free(page->results);
    page->results=NULL;
    page->results_count=0;

    page->results=pacman_available_snapshot(&page->results_count);
    page->scan_index=0;
    page->scan_running=page->results_count>0?1:0;
    if(page->results_count==0){
        page->restore_slide=0.0f;
    }
    if(page->slider!=NULL){
        page->slider->all_height=0.0f;
        widget_slider_set(page->slider,0.0f);
    }
}

static void packages_page_sync_hints(packages_page_t *page){
    if(page==NULL){
        return;
    }

    int empty=page->list==NULL||page->list->sons.size==0;
    int has_keyword=page->keyword[0]!='\0';
    int busy=page->searching||page->scan_running||page->keyword_dirty;
    /* 清空关键词时不需要等后端，直接回到输入提示。 */
    int show_intro=!has_keyword&&empty;
    int show_searching=has_keyword&&busy&&empty;
    int show_empty=has_keyword&&empty&&!busy;

    if(page->intro_hint!=NULL){
        page->intro_hint->l.enable=show_intro?1:0;
    }
    if(page->searching_hint!=NULL){
        page->searching_hint->l.enable=show_searching?1:0;
    }
    if(page->empty_hint!=NULL){
        page->empty_hint->l.enable=show_empty?1:0;
    }
}

static void packages_page_scan(packages_page_t *page){
    if(page==NULL||page->list==NULL||!page->scan_running){
        return;
    }

    size_t budget=PAGE_CARDS_PER_FRAME;
    Uint64 started=SDL_GetTicksNS();
    while(page->scan_index<page->results_count&&budget>0&&
          SDL_GetTicksNS()-started<PAGE_CARD_BUDGET_NS){
        size_t index=page->scan_index++;
        package_t *package=page->results[index];
        if(package==NULL){
            continue;
        }
        packages_page_mark_installed(package);
        budget--;

        layout_rect_t *card=create_layout_package(package);
        if(card==NULL||!list_add(page->list,(layout_t *)card)){
            if(card!=NULL){
                delete_layout((layout_t *)card);
            }
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         _("Failed to create package card %zu"),index);
        }
    }

    if(page->scan_index>=page->results_count){
        page->scan_running=0;
    }
}

static void packages_page_draw(void *p){
    packages_page_t *page=p;
    if(page!=NULL){
        page_draw(&page->rect,page_header_height(page->search));
    }
}

static void packages_page_update(void *p){
    packages_page_t *page=p;
    if(page==NULL){
        return;
    }

    layout_update(&page->rect.l);
    page_update_view(&page->rect,page->search,page->list,page->slider);

    unsigned long now=SDL_GetTicks();

    /* 输入框已经变化：旧结果立即视为过期并清空，让用户马上看到
     * “正在搜索”，而不是继续显示上一个关键词的卡片。 */
    if(page->keyword_dirty&&page->results_count>0){
        packages_page_reset_results(page);
    }

    if(page->keyword_dirty&&!page->searching&&
       now-page->change_time>=PACKAGES_SEARCH_DELAY){
        page->keyword_dirty=0;
        packages_page_start_search(page);
    }

    if(page->searching){
        /* 新关键词已经排队时，旧搜索线程的中间结果不再刷新到界面。 */
        if(!page->keyword_dirty){
            int progress=pacman_search_progress();
            if(progress!=page->last_progress){
                page->last_progress=progress;
                packages_page_rebuild_results(page);
            }
        }
        if(pacman_search_done()){
            pthread_join(page->thread,NULL);
            page->searching=0;
            int final_progress=pacman_search_progress();
            if(!page->keyword_dirty&&final_progress!=page->last_progress){
                page->last_progress=final_progress;
                packages_page_rebuild_results(page);
            }
        }
    }

    packages_page_scan(page);
    packages_page_sync_hints(page);

    if(page->restore_slide>0.0f&&page->list!=NULL&&
       page->scan_index>=page->results_count){
        if(page->list->can_be_slided){
            list_set_slide(page->list,page->restore_slide);
        }
        page->restore_slide=0.0f;
    }

    float width=page->rect.l.width;
    float hint_y=0.0f;
    if(width>0.0f){
        if(page->search!=NULL){
            hint_y=page->search->l.y+page->search->l.height+32.0f;
        }

        layout_label_t *hints[]={
            page->intro_hint,
            page->searching_hint,
            page->empty_hint
        };
        for(size_t i=0;i<sizeof(hints)/sizeof(hints[0]);i++){
            if(hints[i]==NULL){
                continue;
            }
            hints[i]->l.x=page->rect.l.x+PAGE_MARGIN;
            hints[i]->l.y=hint_y;
            hints[i]->l.width=width-PAGE_MARGIN*2.0f;
            hints[i]->l.height=32.0f;
        }
    }

    if(page->list!=NULL&&page->slider!=NULL){
        page->slider->all_height=list_get_content_height(page->list);
        widget_slider_set(page->slider,list_get_slide(page->list));
    }
}

/* 搜索框变化：只记录关键词和输入时间，真正的搜索在 update 里防抖触发 */
static void packages_page_search_change(const char *text,void *data){
    packages_page_t *page=data;
    if(page==NULL){
        return;
    }

    if(text==NULL){
        text="";
    }
    if(strcmp(page->keyword,text)==0){
        return;
    }

    snprintf(page->keyword,sizeof(page->keyword),"%s",text);
    page->change_time=SDL_GetTicks();
    page->keyword_dirty=1;
}

/* 回车立即搜索，跳过防抖等待 */
static void packages_page_search_submit(const char *text,void *data){
    packages_page_t *page=data;
    if(page==NULL||page->searching){
        return;
    }

    if(text!=NULL&&strcmp(page->keyword,text)!=0){
        snprintf(page->keyword,sizeof(page->keyword),"%s",text);
    }
    page->change_time=SDL_GetTicks();
    page->keyword_dirty=0;
    packages_page_start_search(page);
}

static void packages_page_slide(float offset,void *data){
    list_set_slide((layout_list_t *)data,offset);
}

static layout_label_t *packages_page_hint(layout_t *parent,const char *text){
    layout_label_t *label=create_layout_label(
        parent,
        1.0f,
        32.0f,
        make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f),
        make_align(3,3,0,0,0.0f,0.0f,0.0f,0.0f),
        obtain_font(get_font(TEXT_CONTEXT),get_text_size(TEXT_CONTEXT)),
        text,
        get_text_color(TEXT_CONTEXT)
    );
    if(label!=NULL){
        label->l.enable=0;
    }
    return label;
}

static void packages_page_clear(void *p){
    packages_page_t *page=p;
    if(page!=NULL){
        free(page->results);
        page->results=NULL;
        page->results_count=0;
    }
}

static packages_page_t *create_packages_page(void){
    align_t zero=make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f);
    packages_page_t *page=create_layout(
        sizeof(*page),
        NULL,
        0.0f,
        0.0f,
        packages_page_draw,
        packages_page_update,
        packages_page_clear,
        NULL,
        zero
    );
    if(page==NULL){
        return NULL;
    }

    page->rect.color=get_color("color.1");

    page->list=create_package_list((layout_t *)&page->rect.l);
    if(page->list==NULL){
        delete_layout((layout_t *)page);
        return NULL;
    }

    page->slider=create_layout_slider(
        (layout_t *)&page->rect.l,
        make_align(1,3,0,1,-get_theme_size("slider.width"),0.0f,0.0f,1.0f),
        zero,
        0.0f,
        0,
        packages_page_slide,
        page->list
    );
    if(page->slider==NULL){
        delete_layout((layout_t *)page);
        return NULL;
    }

    page->search=widget_create_search_input(
        (layout_t *)&page->rect.l,
        1.0f,
        zero,
        _("Search packages to install"),
        packages_page_search_change,
        page,
        packages_page_search_submit,
        page
    );
    if(page->search==NULL){
        delete_layout((layout_t *)page);
        return NULL;
    }
    widget_input_set_max_bytes(page->search,sizeof(page->keyword)-1);

    page->intro_hint=packages_page_hint((layout_t *)&page->rect.l,
        _("Type a package name in the search box"));
    page->searching_hint=packages_page_hint((layout_t *)&page->rect.l,
        _("Searching packages..."));
    page->empty_hint=packages_page_hint((layout_t *)&page->rect.l,
        _("No matching packages"));
    if(page->intro_hint==NULL||page->searching_hint==NULL||page->empty_hint==NULL){
        delete_layout((layout_t *)page);
        return NULL;
    }

    page->last_progress=-1;
    packages_page_sync_hints(page);
    return page;
}

/* 清空当前结果并发起一次搜索；关键词为空时只清空，不启动线程 */
static void packages_page_start_search(packages_page_t *page){
    if(page==NULL||page->searching){
        return;
    }

    packages_page_reset_results(page);

    /* 在 UI 线程清空旧注册表/释放旧包，再交给后台线程；否则后台清空时
     * 页面可能还拿着上一轮的快照指针。 */
    pacman_search_begin(page->keyword);

    if(page->keyword[0]=='\0'){
        packages_page_sync_hints(page);
        return;
    }

    page->last_progress=-1;
    if(pthread_create(&page->thread,NULL,packages_page_search_thread,page)!=0){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     _("Failed to create the package search thread"));
        /* 线程起不来时退回同步搜索，保证功能仍可用 */
        pacman_search_run();
        page->last_progress=pacman_search_progress();
        packages_page_rebuild_results(page);
        packages_page_sync_hints(page);
        return;
    }
    page->searching=1;
    packages_page_sync_hints(page);
}

static void packages_page_stop(packages_page_t *page){
    if(page==NULL){
        return;
    }
    if(page->searching){
        /* 窗口关闭时不能无限等外部 pacman/yay 进程：先请求取消，
         * 搜索线程会在命令轮询/后端循环里尽快退出。 */
        pacman_search_cancel();
        pthread_join(page->thread,NULL);
        page->searching=0;
    }
}

/* 包操作完成后刷新搜索结果的已安装标记（搜索线程在跑时跳过）。 */
int init_ui_refresh_available_packages(void){
    packages_page_t *page=packages_page_view;
    if(page==NULL||page->list==NULL||page->searching||page->keyword_dirty){
        return 0;
    }
    packages_page_rebuild_results(page);
    return 1;
}

typedef struct {
    layout_rect_t rect;
    layout_list_t *list;
    widget_slider_t *slider;
    widget_input_t *search;
    layout_label_t *empty_hint;

    char filter[128];      /* 当前过滤词，空串表示不过滤 */
    package_t **snapshot;  /* 当前已加载包的稳定指针快照 */
    size_t snapshot_count;
    size_t scan_index;     /* 已经扫过的包下标，卡片由 scan 逐步补进列表 */
    float restore_slide;   /* 整表重建前记下的滚动位置，重建完成后恢复 */

    unsigned filter_dirty:1;
    unsigned scan_running:1;
}installed_page_t;

/* 供异步加载完成后的刷新函数使用；UI 销毁前清空。 */
static installed_page_t *installed_page_view=NULL;

/* 不区分 ASCII 大小写的子串匹配；filter 为空时全部命中。 */
static int package_name_matches(const package_t *package,const char *filter){
    if(package==NULL||package->name==NULL){
        return 0;
    }
    if(filter==NULL||filter[0]=='\0'){
        return 1;
    }

    for(size_t i=0;package->name[i]!='\0';i++){
        size_t j=0;
        while(filter[j]!='\0'&&package->name[i+j]!='\0'&&
              tolower((unsigned char)package->name[i+j])==
              tolower((unsigned char)filter[j])){
            j++;
        }
        if(filter[j]=='\0'){
            return 1;
        }
    }
    return 0;
}

static void installed_page_add_card(installed_page_t *page,size_t index){
    if(page==NULL||page->snapshot==NULL||index>=page->snapshot_count){
        return;
    }
    package_t *package=page->snapshot[index];
    if(package==NULL){
        return;
    }

    layout_rect_t *card=create_layout_package(package);
    if(card==NULL||!list_add(page->list,(layout_t *)card)){
        if(card!=NULL){
            delete_layout((layout_t *)card);
        }
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to create package card %zu"),index);
    }
}

/* 把已枚举的包按当前过滤词补进列表：
 * - 每帧最多生成 PAGE_CARDS_PER_FRAME 张卡片，输入时不卡顿；
 * - 不匹配的包只做字符串比较，不占预算。 */
static void installed_page_scan(installed_page_t *page){
    if(page==NULL||page->list==NULL){
        return;
    }
    if(page->scan_index<page->snapshot_count){
        page->scan_running=1;
    }
    if(!page->scan_running){
        return;
    }

    size_t budget=PAGE_CARDS_PER_FRAME;
    Uint64 started=SDL_GetTicksNS();
    while(page->scan_index<page->snapshot_count&&budget>0&&
          SDL_GetTicksNS()-started<PAGE_CARD_BUDGET_NS){
        size_t index=page->scan_index++;
        package_t *package=page->snapshot!=NULL?page->snapshot[index]:NULL;
        if(package==NULL||!package_name_matches(package,page->filter)){
            continue;
        }
        budget--;
        installed_page_add_card(page,index);
    }

    if(page->scan_index>=page->snapshot_count){
        page->scan_running=0;
    }
}

static void installed_page_sync_empty(installed_page_t *page){
    if(page==NULL||page->empty_hint==NULL){
        return;
    }

    int filtering=page->filter[0]!='\0';
    int empty=page->list==NULL||page->list->sons.size==0;
    page->empty_hint->l.enable=(filtering&&empty&&!page->scan_running)?1:0;
}

static void installed_page_draw(void *p){
    installed_page_t *page=p;
    if(page!=NULL){
        page_draw(&page->rect,page_header_height(page->search));
    }
}

static void installed_page_update(void *p){
    installed_page_t *page=p;
    if(page==NULL){
        return;
    }

    layout_update(&page->rect.l);
    page_update_view(&page->rect,page->search,page->list,page->slider);

    /* 过滤词变化时清空列表重新扫描；重建放在这里而不是回调里，
     * 避免在遍历子布局的过程中删除列表项。 */
    if(page->filter_dirty){
        page->filter_dirty=0;
        if(page->list!=NULL){
            list_clear(page->list);
        }
        page->scan_index=0;
        page->scan_running=1;
        page->restore_slide=0.0f;   /* 换过滤词是重新浏览，不恢复旧位置 */
    }

    installed_page_scan(page);
    installed_page_sync_empty(page);

    /* 包操作完成后整表重建：卡片是逐帧补进来的，等内容重新长到足够高再
     * 恢复原来的滚动位置，避免更新一个包就跳回列表顶部。 */
    if(page->restore_slide>0.0f&&page->list!=NULL){
        float content=list_get_content_height(page->list);
        float max_offset=content-page->list->l.height;
        if(max_offset<0.0f){
            max_offset=0.0f;
        }
        int done=page->scan_index>=page->snapshot_count;
        if(page->list->can_be_slided&&(max_offset+0.5f>=page->restore_slide||done)){
            list_set_slide(page->list,page->restore_slide);
            page->restore_slide=0.0f;
        }else if(done&&!page->list->can_be_slided){
            page->restore_slide=0.0f;
        }
    }

    float width=page->rect.l.width;
    if(width>0.0f){
        if(page->empty_hint!=NULL&&page->search!=NULL){
            page->empty_hint->l.x=page->rect.l.x+PAGE_MARGIN;
            page->empty_hint->l.y=page->search->l.y+page->search->l.height+32.0f;
            page->empty_hint->l.width=width-PAGE_MARGIN*2.0f;
            page->empty_hint->l.height=32.0f;
        }
    }

    if(page->list!=NULL&&page->slider!=NULL){
        page->slider->all_height=list_get_content_height(page->list);
        widget_slider_set(page->slider,list_get_slide(page->list));
    }
}

/* 搜索框文本变化：只记过滤词和脏标记，重建在 installed_page_update() 里做。 */
static void installed_page_search_change(const char *text,void *data){
    installed_page_t *page=data;
    if(page==NULL){
        return;
    }

    if(text==NULL){
        text="";
    }
    if(strcmp(page->filter,text)==0){
        return;
    }

    snprintf(page->filter,sizeof(page->filter),"%s",text);
    page->filter_dirty=1;
}

static void installed_page_slide(float offset,void *data){
    list_set_slide((layout_list_t *)data,offset);
}

static void installed_page_clear(void *p){
    installed_page_t *page=p;
    if(page!=NULL){
        free(page->snapshot);
        page->snapshot=NULL;
        page->snapshot_count=0;
    }
}

static installed_page_t *create_installed_page(void){
    align_t zero=make_align(0,0,0,0,0.0f,0.0f,0.0f,0.0f);
    installed_page_t *page=create_layout(
        sizeof(*page),
        NULL,
        0.0f,
        0.0f,
        installed_page_draw,
        installed_page_update,
        installed_page_clear,
        NULL,
        zero
    );
    if(page==NULL){
        return NULL;
    }

    page->rect.color=get_color("color.1");

    page->list=create_package_list((layout_t *)&page->rect.l);
    if(page->list==NULL){
        delete_layout((layout_t *)page);
        return NULL;
    }

    page->slider=create_layout_slider(
        (layout_t *)&page->rect.l,
        make_align(1,3,0,1,-get_theme_size("slider.width"),0.0f,0.0f,1.0f),
        zero,
        list_get_content_height(page->list),
        0,
        installed_page_slide,
        page->list
    );
    if(page->slider==NULL){
        delete_layout((layout_t *)page);
        return NULL;
    }

    /* 搜索框和空状态提示在列表之后创建，绘制时会盖住滚动到顶部的卡片 */
    page->search=widget_create_search_input(
        (layout_t *)&page->rect.l,
        1.0f,
        zero,
        _("Search installed packages"),
        installed_page_search_change,
        page,
        NULL,
        NULL
    );
    if(page->search==NULL){
        delete_layout((layout_t *)page);
        return NULL;
    }
    widget_input_set_max_bytes(page->search,sizeof(page->filter)-1);

    page->empty_hint=create_layout_label(
        (layout_t *)&page->rect.l,
        1.0f,
        32.0f,
        zero,
        make_align(3,3,0,0,0.0f,0.0f,0.0f,0.0f),
        obtain_font(get_font(TEXT_CONTEXT),get_text_size(TEXT_CONTEXT)),
        _("No matching packages"),
        get_text_color(TEXT_CONTEXT)
    );
    if(page->empty_hint==NULL){
        delete_layout((layout_t *)page);
        return NULL;
    }
    page->empty_hint->l.enable=0;

    return page;
}

/* ---- 主窗口侧栏 ---- */

#define SIDEBAR_MIN_WIDTH 148.0f
#define SIDEBAR_MAX_WIDTH 320.0f
#define SIDEBAR_COMPACT_WIDTH 52.0f
#define CONTENT_MIN_WIDTH 400.0f
#define SIDEBAR_INSET 8.0f
#define SIDEBAR_HANDLE_WIDTH 7.0f
#define SIDEBAR_ROW_TOP 64.0f
#define SIDEBAR_ROW_HEIGHT 38.0f
#define SIDEBAR_ROW_STEP 42.0f

typedef enum {
    SIDEBAR_NONE=-1,
    SIDEBAR_EXPLORE,
    SIDEBAR_INSTALLED,
    SIDEBAR_SETTINGS,
    SIDEBAR_TOGGLE,
    SIDEBAR_DIVIDER
}sidebar_target_t;

typedef struct {
    layout_t l;
    widget_tabs_t *tabs;
    draft_text_t *brand;
    draft_text_t *labels[SIDEBAR_TOGGLE];
    SDL_Cursor *resize_cursor;
    float preferred_width;
    float sidebar_width;
    float drag_offset;
    sidebar_target_t hover;
    sidebar_target_t pressed;
    unsigned collapsed:1;
    unsigned compact:1;
    unsigned owns_press:1;
}main_view_t;

static main_view_t *main_view=NULL;

static float sidebar_max_width(const main_view_t *view){
    return SDL_min(SIDEBAR_MAX_WIDTH,view->l.width-CONTENT_MIN_WIDTH);
}

static void main_view_update(void *p){
    main_view_t *view=p;
    layout_update(&view->l);
    float max_width=sidebar_max_width(view);
    view->compact=view->collapsed||max_width<SIDEBAR_MIN_WIDTH;
    view->sidebar_width=view->compact?SDL_min(SIDEBAR_COMPACT_WIDTH,view->l.width):
        SDL_clamp(view->preferred_width,SIDEBAR_MIN_WIDTH,max_width);

    layout_t *pane=&view->tabs->l;
    pane->x=view->l.x+view->sidebar_width;
    pane->y=view->l.y;
    pane->width=view->l.width-view->sidebar_width;
    pane->height=view->l.height;
}

static SDL_FRect sidebar_toggle_box(const main_view_t *view){
    return (SDL_FRect){
        .x=view->l.x+view->sidebar_width-(view->compact?42.0f:44.0f),
        .y=view->l.y+12.0f,
        .w=32.0f,
        .h=32.0f
    };
}

static SDL_FRect sidebar_row_box(const main_view_t *view,sidebar_target_t item){
    return (SDL_FRect){
        .x=view->l.x+SIDEBAR_INSET,
        .y=view->l.y+SIDEBAR_ROW_TOP+item*SIDEBAR_ROW_STEP,
        .w=view->sidebar_width-2.0f*SIDEBAR_INSET,
        .h=SIDEBAR_ROW_HEIGHT
    };
}

static void sidebar_fill_round(SDL_FRect box,float radius,unsigned color){
    draft_rrect_t draft={
        .x=box.x,.y=box.y,.width=box.w,.height=box.h,.r=radius,.color=color
    };
    draft_draw_rrect(&draft);
}

static void sidebar_draw_text(draft_text_t *label,float x,float center_y,unsigned color){
    if(label->color!=color){
        label->color=color;
        draft_text_clear(label);
    }
    label->x=x;
    label->y=center_y-label->height/2.0f;
    draft_draw_text(label);
}

static void sidebar_draw_toggle(const main_view_t *view,SDL_Renderer *target,
    unsigned hover_color,unsigned text_color){
    SDL_FRect box=sidebar_toggle_box(view);
    if(view->hover==SIDEBAR_TOGGLE){
        sidebar_fill_round(box,5.0f,hover_color);
    }

    /* 小窗格和朝向箭头共用一个图形，紧凑模式下也能找到展开入口。 */
    float x=box.x+7.0f;
    float y=box.y+9.0f;
    SDL_FRect panel={.x=x,.y=y,.w=18.0f,.h=14.0f};
    SDL_SetRenderDrawColor(target,(Uint8)(text_color>>24),(Uint8)(text_color>>16),
        (Uint8)(text_color>>8),(Uint8)text_color);
    SDL_RenderRect(target,&panel);
    SDL_RenderLine(target,x+5.0f,y+1.0f,x+5.0f,y+13.0f);
    float tip=x+(view->compact?14.0f:9.0f);
    float tail=x+(view->compact?10.0f:13.0f);
    SDL_FPoint arrow[]={
        {.x=tail,.y=y+4.0f},{.x=tip,.y=y+7.0f},{.x=tail,.y=y+10.0f}
    };
    SDL_RenderLines(target,arrow,3);
}

static void main_view_draw(void *p){
    main_view_t *view=p;
    SDL_Renderer *target=get_renderer();
    unsigned divider=get_color("color.3");
    unsigned accent=theme_color_or("input.focus_border",get_color("color.2"));
    unsigned hover=theme_color_or("sidebar.hover",get_color("button.highlight"));
    unsigned selected=theme_color_or("sidebar.selected",
        theme_color_or("selector.selected",get_color("button.confirm")));
    unsigned text=get_text_color(TEXT_CONTEXT);
    float seam=view->l.x+view->sidebar_width;
    fill_box(view->l.x,view->l.y,view->sidebar_width,view->l.height,get_color("color.0"));
    fill_box(seam-1.0f,view->l.y,1.0f,view->l.height,divider);

    if(!view->compact){
        sidebar_draw_text(view->brand,view->l.x+16.0f,view->l.y+28.0f,get_text_color(TEXT_TITLE));
        int resizing=view->hover==SIDEBAR_DIVIDER||view->pressed==SIDEBAR_DIVIDER;
        unsigned grip=resizing?accent:theme_color_or("sidebar.grip",get_text_color(TEXT_SUBTITLE));
        float grip_y=view->l.y+view->l.height/2.0f;
        for(int i=-1;i<=1;i++){
            fill_box(seam-5.0f,grip_y+i*5.0f,3.0f,2.0f,grip);
        }
        if(resizing){
            fill_box(seam-1.0f,view->l.y,1.0f,view->l.height,accent);
        }
    }
    sidebar_draw_toggle(view,target,hover,
        sidebar_max_width(view)>=SIDEBAR_MIN_WIDTH?text:get_text_color(TEXT_SUBTITLE));

    static const theme_icon_t icons[]={ICON_PACKAGE,ICON_INSTALLED,ICON_SETTINGS};
    for(sidebar_target_t item=SIDEBAR_EXPLORE;item<SIDEBAR_TOGGLE;item++){
        SDL_FRect box=sidebar_row_box(view,item);
        float center_y=box.y+box.h/2.0f;
        if(view->tabs->now_page==(size_t)item){
            sidebar_fill_round(box,5.0f,selected);
            fill_box(box.x,center_y-8.0f,2.0f,16.0f,accent);
        }else if(view->hover==item){
            sidebar_fill_round(box,5.0f,hover);
        }

        SDL_Texture *icon=get_icon(icons[item]);
        if(icon!=NULL){
            SDL_FRect dst={
                .x=box.x+(view->compact?(box.w-18.0f)/2.0f:12.0f),
                .y=center_y-9.0f,.w=18.0f,.h=18.0f
            };
            SDL_RenderTexture(target,icon,NULL,&dst);
        }
        if(!view->compact){
            sidebar_draw_text(view->labels[item],box.x+40.0f,center_y,text);
        }
    }
}

static int sidebar_contains(const main_view_t *view,SDL_FPoint point){
    SDL_FRect box={.x=view->l.x,.y=view->l.y,.w=view->sidebar_width,.h=view->l.height};
    return SDL_PointInRectFloat(&point,&box);
}

static sidebar_target_t sidebar_hit(const main_view_t *view,SDL_FPoint point){
    if(!sidebar_contains(view,point)){
        return SIDEBAR_NONE;
    }
    if(!view->compact&&point.x>=view->l.x+view->sidebar_width-SIDEBAR_HANDLE_WIDTH){
        return SIDEBAR_DIVIDER;
    }
    SDL_FRect toggle=sidebar_toggle_box(view);
    if(sidebar_max_width(view)>=SIDEBAR_MIN_WIDTH&&SDL_PointInRectFloat(&point,&toggle)){
        return SIDEBAR_TOGGLE;
    }
    for(sidebar_target_t item=SIDEBAR_EXPLORE;item<SIDEBAR_TOGGLE;item++){
        SDL_FRect row=sidebar_row_box(view,item);
        if(SDL_PointInRectFloat(&point,&row)){
            return item;
        }
    }
    return SIDEBAR_NONE;
}

static void sidebar_set_hover(main_view_t *view,sidebar_target_t target){
    view->hover=target;
    if(view->resize_cursor==NULL){
        return;
    }
    if(target==SIDEBAR_DIVIDER){
        if(SDL_GetCursor()!=view->resize_cursor){
            SDL_SetCursor(view->resize_cursor);
        }
    }else if(SDL_GetCursor()==view->resize_cursor){
        SDL_SetCursor(SDL_GetDefaultCursor());
    }
}

static void sidebar_resize(main_view_t *view,float x){
    float max_width=sidebar_max_width(view);
    if(max_width>=SIDEBAR_MIN_WIDTH){
        view->preferred_width=SDL_clamp(SDL_roundf(x-view->l.x+view->drag_offset),
            SIDEBAR_MIN_WIDTH,max_width);
        main_view_update(view);
    }
}

int init_ui_handle_event(const SDL_Event *event){
    main_view_t *view=main_view;
    SDL_Window *window=get_window();
    if(view==NULL||event==NULL||window==NULL||SDL_GetWindowFromEvent(event)!=window){
        return 0;
    }

    if(event->type==SDL_EVENT_WINDOW_FOCUS_LOST){
        view->owns_press=0;
        view->pressed=SIDEBAR_NONE;
        sidebar_set_hover(view,SIDEBAR_NONE);
    }else if(event->type==SDL_EVENT_WINDOW_MOUSE_LEAVE&&view->pressed!=SIDEBAR_DIVIDER){
        sidebar_set_hover(view,SIDEBAR_NONE);
    }else if(event->type==SDL_EVENT_MOUSE_MOTION){
        if(view->pressed==SIDEBAR_DIVIDER){
            sidebar_resize(view,event->motion.x);
            /* 拖住分隔线时，内容区控件不接收悬停。 */
            set_mouse_pos(SDL_min(event->motion.x,view->l.x+view->sidebar_width-1.0f),event->motion.y);
            return 1;
        }
        sidebar_set_hover(view,sidebar_hit(view,(SDL_FPoint){.x=event->motion.x,.y=event->motion.y}));
    }else if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN||event->type==SDL_EVENT_MOUSE_BUTTON_UP){
        if(event->button.button!=SDL_BUTTON_LEFT){
            return 0;
        }
        SDL_FPoint point={.x=event->button.x,.y=event->button.y};
        sidebar_target_t target=sidebar_hit(view,point);
        if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN&&sidebar_contains(view,point)){
            set_mouse_pos(point.x,point.y);
            layout_input_blur();
            view->owns_press=1;
            view->pressed=target;
            sidebar_set_hover(view,target);
            view->drag_offset=view->l.x+view->sidebar_width-point.x;
            return 1;
        }
        if(event->type==SDL_EVENT_MOUSE_BUTTON_UP&&view->owns_press){
            sidebar_target_t pressed=view->pressed;
            view->owns_press=0;
            view->pressed=SIDEBAR_NONE;
            set_mouse_pos(point.x,point.y);
            if(pressed==SIDEBAR_DIVIDER){
                sidebar_resize(view,point.x);
            }else if(pressed==target&&target==SIDEBAR_TOGGLE){
                view->collapsed=!view->collapsed;
                main_view_update(view);
            }else if(pressed==target&&target>=SIDEBAR_EXPLORE&&target<SIDEBAR_TOGGLE){
                widget_tabs_select(view->tabs,(size_t)target);
            }
            sidebar_set_hover(view,sidebar_hit(view,point));
            return 1;
        }
    }
    return 0;
}

static void main_view_clear(void *p){
    main_view_t *view=p;
    sidebar_set_hover(view,SIDEBAR_NONE);
    if(view->resize_cursor!=NULL){
        SDL_DestroyCursor(view->resize_cursor);
    }
    draft_text_clear(view->brand);
    free(view->brand);
    for(size_t i=0;i<SIDEBAR_TOGGLE;i++){
        draft_text_clear(view->labels[i]);
        free(view->labels[i]);
    }
    main_view=NULL;
}

static main_view_t *create_main_view(void){
    main_view_t *view=create_layout(sizeof(*view),get_root_layout(),get_root_w(),get_root_h(),
        main_view_draw,main_view_update,main_view_clear,NULL,make_align(3,3,1,1,0,0,1,1));
    if(view==NULL){
        return NULL;
    }

    view->tabs=widget_create_tabs(&view->l,make_align_free(),NULL,NULL);
    view->preferred_width=get_theme_size("sidebar.width");
    view->hover=SIDEBAR_NONE;
    view->pressed=SIDEBAR_NONE;
    view->resize_cursor=SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_EW_RESIZE);

    TTF_Font *title=obtain_font(get_font(TEXT_SUBTITLE),get_text_size(TEXT_SUBTITLE));
    TTF_Font *font=obtain_font(get_font(TEXT_CONTEXT),get_text_size(TEXT_CONTEXT));
    if(view->tabs!=NULL&&title!=NULL&&font!=NULL){
        view->brand=draft_create_text(make_align_free(),title,(char *)_("Software"),
            SIDEBAR_MIN_WIDTH-62.0f,0.0f,get_text_color(TEXT_TITLE));
        const char *names[]={_("Explore"),_("Installed"),_("Settings")};
        size_t i=0;
        for(;i<SIDEBAR_TOGGLE;i++){
            view->labels[i]=draft_create_text(make_align_free(),font,(char *)names[i],
                SIDEBAR_MIN_WIDTH-60.0f,0.0f,get_text_color(TEXT_CONTEXT));
            if(view->labels[i]==NULL){
                break;
            }
        }
        if(view->brand!=NULL&&i==SIDEBAR_TOGGLE){
            main_view_update(view);
            return view;
        }
    }

    layout_detach(&view->l);
    delete_layout(&view->l);
    return NULL;
}

int init_ui_begin_refresh_packages(void){
    installed_page_t *page=installed_page_view;
    if(page==NULL||page->list==NULL){
        return 0;
    }

    /* 重建会清空列表；先记下当前滚动位置，等卡片重新长回来再由
     * installed_page_update() 恢复（首次加载时位置为 0，不受影响）。 */
    float slide=list_get_slide(page->list);
    if(slide>0.5f){
        page->restore_slide=slide;
    }
    list_clear(page->list);
    free(page->snapshot);
    page->snapshot=NULL;
    page->snapshot_count=0;
    page->snapshot=pacman_package_snapshot(&page->snapshot_count);
    page->scan_index=0;
    page->scan_running=page->snapshot_count>0?1:0;
    if(page->snapshot_count==0){
        page->restore_slide=0.0f;
    }
    if(page->slider!=NULL){
        page->slider->all_height=0.0f;
        widget_slider_set(page->slider,0.0f);
    }
    installed_page_sync_empty(page);
    return 1;
}

int init_ui_refresh_packages_batch(size_t max_items){
    (void)max_items;
    installed_page_t *page=installed_page_view;
    if(page==NULL||page->list==NULL){
        return 0;
    }
    return page->scan_running?1:0;
}

void init_ui_stop_threads(void){
    /* 必须在 sdlgui_quit() 删除布局之前 join，因为页面指针随后会失效。 */
    packages_page_stop(packages_page_view);
}

void init_ui_quit(void){
    packages_page_view=NULL;
    installed_page_view=NULL;
    pacman_quit_all();
}

/* 为固定工具栏设置独立视口，底部只保留正常列表留白。 */
static void page_apply_header(layout_list_t *list){
    list->l.align=make_align_free();
    list->front_offset=0.0f;
    list->back_offset=8.0f;
}

int init_ui(void){
    update_root();
    main_view_t *view=create_main_view();
    if(view==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to create main tabs"));
        return 0;
    }

    packages_page_t *packages_page=create_packages_page();
    installed_page_t *installed_page=create_installed_page();
    layout_rect_t *settings_page=create_layout(sizeof(*settings_page),NULL,0.0f,0.0f,
        settings_page_draw,layout_update,NULL,NULL,make_align_free());
    layout_t *pages[SIDEBAR_TOGGLE]={
        [SIDEBAR_EXPLORE]=(layout_t *)packages_page,
        [SIDEBAR_INSTALLED]=(layout_t *)installed_page,
        [SIDEBAR_SETTINGS]=(layout_t *)settings_page
    };
    if(packages_page==NULL||installed_page==NULL||settings_page==NULL){
        goto fail;
    }

    page_apply_header(packages_page->list);
    page_apply_header(installed_page->list);

    page_label(&packages_page->rect.l,_("Explore"),14.0f,TEXT_TITLE);
    page_label(&installed_page->rect.l,_("Installed"),14.0f,TEXT_TITLE);
    page_label(&settings_page->l,_("Settings"),14.0f,TEXT_TITLE);
    page_label(&settings_page->l,_("Appearance"),72.0f,TEXT_SUBTITLE);
    page_label(&settings_page->l,_("Uses the system light or dark appearance."),100.0f,TEXT_CONTEXT);
    page_label(&settings_page->l,_("Software sources"),154.0f,TEXT_SUBTITLE);
    page_label(&settings_page->l,_("Managed by your package manager configuration."),182.0f,TEXT_CONTEXT);
    page_label(&settings_page->l,"pacman-gui",236.0f,TEXT_SUBTITLE);

    widget_set_tabs(view->tabs,pages,SIDEBAR_TOGGLE);
    if(view->tabs->page_count!=SIDEBAR_TOGGLE){
        goto fail;
    }
    for(size_t i=0;i<SIDEBAR_TOGGLE;i++){
        if(view->tabs->pages[i]!=pages[i]){
            goto fail;
        }
    }

    main_view=view;
    packages_page_view=packages_page;
    installed_page_view=installed_page;
    update_root();
    return 1;

fail:
    for(size_t i=0;i<SIDEBAR_TOGGLE;i++){
        if(pages[i]!=NULL&&pages[i]->parent==NULL){
            delete_layout(pages[i]);
        }
    }
    layout_detach(&view->l);
    delete_layout(&view->l);
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to create main tabs"));
    return 0;
}
