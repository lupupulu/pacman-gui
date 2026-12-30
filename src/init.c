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
#include <ctype.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sdlgui.h"
#include "CDS/input.h"
#include "widget.h"
#include "vwindow.h"
#include "sdlgui_app.h"
#include "pacman.h"
#include "init.h"
#include "pacman_config.h"
#ifdef HAVE_LIBALPM
#include "pacman_sources.h"
#endif

#define PAGE_MARGIN 16.0f
#define PAGE_TITLE_HEIGHT 56.0f
#define PAGE_SEARCH_TOP 52.0f
#define PAGE_SEARCH_BOTTOM 12.0f
/* 搜索页最多显示的结果数；卡片由虚拟列表按需生成。 */
#define EXPLORE_CARD_LIMIT 300
/* 停止输入多久后才发起后端搜索，避免每敲一个字符都起一个 brew 进程 */
#define PACKAGES_SEARCH_DELAY 350
/* 通过 pacman.c 的统一包视图生成列表。 */
static layout_list_t *package_list_create(layout_t *parent){
    layout_list_t *list=layout_list_create(
        parent,
        0.0f,
        0.0f,
        ALIGN_POS_CENTER,ALIGN_SIZE_FILL,
        0,
        NULL
    );
    if(list==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to create package list"));
        return NULL;
    }
    return list;
}

static layout_vlist_t *package_vlist_create(layout_t *parent,
    layout_vlist_item_func create_item,void *data){
    layout_vlist_t *list=layout_vlist_create(
        parent,
        0.0f,
        0.0f,
        ALIGN_POS_CENTER,ALIGN_SIZE_FILL,
        0,
        0,
        create_item,
        data,
        1
    );
    if(list==NULL){
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to create package virtual list"));
        return NULL;
    }
    return list;
}

static void page_apply_vlist_header(layout_vlist_t *list){
    list->l.align_pos=ALIGN_POS_FREE;
    list->l.align_size=ALIGN_SIZE_FIXED;
    list->front_offset=0.0f;
    list->back_offset=8.0f;
}

/* 只生成视口附近两屏左右的卡片，避免大量包同时创建纹理和按钮。 */
static void package_vlist_update_limit(layout_vlist_t *list){
    if(list==NULL){
        return;
    }
    float height=list->l.height;
    if(height<=0.0f){
        return;
    }
    size_t visible=(size_t)SDL_ceilf(height/PACKAGE_CARD_HEIGHT);
    if(visible==0){
        visible=1;
    }
    size_t max_generated=visible*2;
    if(max_generated<4){
        max_generated=4;
    }
    layout_vlist_set_max_generated(list,max_generated);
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
    layout_t *list,widget_slider_t *slider){
    float header_height=page_header_height(search);
    if(search!=NULL){
        search->l.x=rect->l.x+PAGE_MARGIN;
        search->l.y=rect->l.y+PAGE_SEARCH_TOP;
        search->l.width=SDL_max(0.0f,rect->l.width-PAGE_MARGIN*2.0f);
    }
    if(list!=NULL){
        list->x=rect->l.x;
        list->y=rect->l.y+header_height;
        list->width=rect->l.width;
        list->height=SDL_max(0.0f,rect->l.height-header_height);
    }
    if(slider!=NULL&&list!=NULL){
        slider->l.align_pos=ALIGN_POS_FREE;
        slider->l.align_size=ALIGN_SIZE_FIXED;
        slider->l.x=rect->l.x+rect->l.width-theme_get_size("slider.width")-3.0f;
        slider->l.y=list->y+4.0f;
        slider->l.width=theme_get_size("slider.width");
        slider->l.height=SDL_max(0.0f,list->height-8.0f);
    }
}

static void fill_box(float x,float y,float width,float height,unsigned color){
    layout_rect_t box={.l={.x=x,.y=y,.width=width,.height=height},.color=color};
    layout_rect_draw(&box);
}

static void page_draw(layout_rect_t *rect,float height){
    /* KDE 的页面标题区与内容同底色，只用一条细分隔线。 */
    rect->color=theme_get_color("color.1");
    layout_rect_draw(rect);
    fill_box(rect->l.x,rect->l.y,rect->l.width,height,theme_get_color("button.normal"));
    fill_box(rect->l.x,rect->l.y+height-1.0f,rect->l.width,1.0f,theme_get_color("divider"));
}

static layout_label_t *page_label(layout_t *parent,const char *text,float y,
    theme_text_t level){
    return layout_label_create(parent,1.0f,28.0f,
        ALIGN_POS(ALIGN_CENTER,ALIGN_START,0.0f,y),ALIGN_SIZE(ALIGN_OFFSET,ALIGN_FIXED,-PAGE_MARGIN*2.0f,0),
        ALIGN_POS_LEFT,theme_obtain_font(theme_get_font(level),theme_get_text_size(level)),
        text,theme_get_text_color(level));
}

typedef struct {
    layout_label_t *heading;
    widget_checkbox_t **rows;
    size_t count;
}filter_group_t;

typedef struct {
    layout_t l;
    filter_group_t source;
    filter_group_t reason;
}package_filters_t;

static package_filters_t *filters=NULL;

static int package_filter_matches(const package_t *package){
    if(filters==NULL){
        return 1;
    }
    filter_group_t *source=&filters->source;
    if(!source->rows[0]->on){
        const char *name=pacman_package_source_name(package);
        size_t i=1;
        for(;i<source->count;i++){
            widget_checkbox_t *row=source->rows[i];
            if(row->on&&strcmp(row->text->context,name)==0){
                break;
            }
        }
        if(i==source->count){
            return 0;
        }
    }
    filter_group_t *reason=&filters->reason;
    return reason->rows[0]->on||(package->stat==PKG_STAT_INSTALLED&&
        (size_t)package->reason<reason->count&&reason->rows[package->reason]->on);
}

/* ---- packages 页：搜索可安装包 ---- */

typedef struct {
    layout_rect_t rect;
    layout_vlist_t *list;
    widget_slider_t *slider;
    widget_input_t *search;
    layout_label_t *intro_hint;     /* 还没输入关键词 */
    layout_label_t *searching_hint; /* 正在等后端结果 */
    layout_label_t *empty_hint;     /* 搜索完成但没有结果 */

    char keyword[128];          /* 搜索框当前内容 */
    package_t **results;        /* 当前显示结果的稳定指针快照 */
    size_t results_count;
    package_t **display;        /* 经过筛选后交给虚拟列表的项目 */
    size_t display_count;
    float restore_slide;        /* 新一批结果到达前记下的滚动位置 */
    unsigned long change_time;  /* 最近一次输入时间，用于防抖 */
    int last_progress;          /* 已经消费的搜索进度 */

    unsigned filter_dirty:1;
    unsigned keyword_dirty:1;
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

    /* 同名 formula 和 cask 是两个安装条目，ALPM 的本地条目统一标记为 local。 */
    const char *kind=package->meta_data;
    if(kind!=NULL&&strcmp(kind,"aur")==0){
        kind=NULL;
    }
    package_t *installed=pacman_installed_find_variant(package->from,package->name,kind,package->variant);
    if(installed==NULL){
        /* 之前标记成已安装、但已经被删掉的搜索结果恢复为可安装。
         * AUR 搜索结果靠 meta_data 记住来源，不能退回 pacman。 */
        package->reason=PKG_REASON_UNKNOWN;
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
    package->reason=installed->reason;
    char *version=page_strdup(installed->version);
    if(version!=NULL){
        pacman_package_set_version(package,version);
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

static layout_t *packages_page_create_item(size_t index,void *data){
    packages_page_t *page=data;
    if(page==NULL||page->display==NULL||index>=page->display_count){
        return NULL;
    }
    layout_rect_t *card=layout_package_create(page->display[index]);
    return card!=NULL?&card->l:NULL;
}

static float packages_page_item_extent(size_t index,void *data){
    packages_page_t *page=data;
    if(page==NULL||page->display==NULL||index>=page->display_count){
        return PACKAGE_CARD_HEIGHT;
    }
    return layout_package_height(page->display[index]);
}

/* 先标记已安装状态再筛选，结果限制在页面允许的最大卡片数内。 */
static int packages_page_build_display(packages_page_t *page){
    if(page==NULL||page->list==NULL){
        return 0;
    }
    free(page->display);
    page->display=NULL;
    page->display_count=0;

    size_t capacity=page->results_count<EXPLORE_CARD_LIMIT?
        page->results_count:EXPLORE_CARD_LIMIT;
    if(capacity>0){
        page->display=malloc(capacity*sizeof(*page->display));
        if(page->display==NULL){
            return layout_vlist_reset(page->list,0);
        }
    }
    for(size_t i=0;i<page->results_count&&page->display_count<EXPLORE_CARD_LIMIT;i++){
        package_t *package=page->results[i];
        if(package==NULL){
            continue;
        }
        packages_page_mark_installed(package);
        if(!package_filter_matches(package)){
            continue;
        }
        page->display[page->display_count++]=package;
    }
    if(page->display_count==0){
        free(page->display);
        page->display=NULL;
    }else if(page->display_count<capacity){
        package_t **shrunk=realloc(page->display,
            page->display_count*sizeof(*page->display));
        if(shrunk!=NULL){
            page->display=shrunk;
        }
    }
    return layout_vlist_reset(page->list,page->display_count);
}

/* 清空当前显示结果（新搜索/刷新前用） */
static void packages_page_reset_results(packages_page_t *page){
    if(page==NULL){
        return;
    }
    if(page->list!=NULL){
        layout_vlist_reset(page->list,0);
    }
    free(page->display);
    page->display=NULL;
    page->display_count=0;
    free(page->results);
    page->results=NULL;
    page->results_count=0;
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

    float slide=layout_vlist_get_slide(page->list);
    if(slide>0.5f&&page->results_count>0){
        page->restore_slide=slide;
    }
    layout_vlist_reset(page->list,0);
    free(page->display);
    page->display=NULL;
    page->display_count=0;
    free(page->results);
    page->results=NULL;
    page->results_count=0;

    page->results=pacman_available_snapshot(&page->results_count);
    packages_page_build_display(page);
    if(page->display_count==0){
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

    int empty=page->list==NULL||page->list->count==0;
    int has_keyword=page->keyword[0]!='\0';
    int busy=page->searching||page->keyword_dirty||
        (filters!=NULL&&!filters->reason.rows[0]->on&&!pacman_installed_ready());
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
    page_update_view(&page->rect,page->search,&page->list->l,page->slider);
    package_vlist_update_limit(page->list);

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

    if(page->filter_dirty){
        page->filter_dirty=0;
        page->restore_slide=0.0f;
        packages_page_build_display(page);
    }
    packages_page_sync_hints(page);

    if(page->restore_slide>0.0f&&page->list!=NULL){
        layout_vlist_update(page->list);
        if(page->list->can_be_slided){
            layout_vlist_set_slide(page->list,page->restore_slide);
        }
        page->restore_slide=0.0f;
    }

    float width=page->rect.l.width;
    float hint_y=0.0f;
    if(width>0.0f){
        float area_top=page->search!=NULL?
            page->search->l.y+page->search->l.height:page->rect.l.y+PAGE_TITLE_HEIGHT;
        float area_bottom=page->rect.l.y+page->rect.l.height;
        hint_y=area_top+(area_bottom-area_top)/2.0f-16.0f;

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
        page->slider->all_height=layout_vlist_get_content_height(page->list);
        widget_slider_set(page->slider,layout_vlist_get_slide(page->list));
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
    layout_vlist_set_slide((layout_vlist_t *)data,offset);
}

static layout_label_t *packages_page_hint(layout_t *parent,const char *text){
    layout_label_t *label=layout_label_create(
        parent,
        1.0f,
        32.0f,
        ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
        ALIGN_POS_CENTER,
        theme_obtain_font(theme_get_font(TEXT_SUBTITLE),theme_get_text_size(TEXT_SUBTITLE)),
        text,
        theme_get_text_color(TEXT_SUBTITLE)
    );
    if(label!=NULL){
        label->l.enable=0;
    }
    return label;
}

static void packages_page_clear(void *p){
    packages_page_t *page=p;
    if(page!=NULL){
        free(page->display);
        page->display=NULL;
        page->display_count=0;
        free(page->results);
        page->results=NULL;
        page->results_count=0;
    }
}

static int packages_page_event(void *p,layout_event_t ev,...){
    switch(ev){
    case LAYOUT_EV_DRAW: packages_page_draw(p);return 0;
    case LAYOUT_EV_UPDATE: packages_page_update(p);return 0;
    case LAYOUT_EV_CLEAR: packages_page_clear(p);return 0;
    default: return LAYOUT_EVENT_UNHANDLED;
    }
}

static packages_page_t *packages_page_create(void){
    packages_page_t *page=layout_create(
        sizeof(*page),
        NULL,
        0.0f,
        0.0f,
        packages_page_event,
        ALIGN_POS_FREE,ALIGN_SIZE_FIXED
    );
    if(page==NULL){
        return NULL;
    }

    page->rect.color=theme_get_color("color.1");

    page->list=package_vlist_create(
        (layout_t *)&page->rect.l,packages_page_create_item,page);
    if(page->list==NULL||
       !layout_vlist_set_extent_func(page->list,packages_page_item_extent)){
        layout_delete((layout_t *)page);
        return NULL;
    }

    page->slider=widget_slider_create(
        (layout_t *)&page->rect.l,
        ALIGN_POS_RIGHT,ALIGN_SIZE_FILL_HEIGHT,
        ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
        0.0f,0,
        packages_page_slide,
        page->list
    );
    if(page->slider==NULL){
        layout_delete((layout_t *)page);
        return NULL;
    }

    page->search=widget_search_input_create(
        (layout_t *)&page->rect.l,
        1.0f,
        ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
        _("Search packages to install"),
        packages_page_search_change,
        page,
        packages_page_search_submit,
        page
    );
    if(page->search==NULL){
        layout_delete((layout_t *)page);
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
        layout_delete((layout_t *)page);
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
        /* 窗口关闭时不能无限等外部 pacman 或 AUR 查询 进程：先请求取消，
         * 搜索线程会在命令轮询/后端循环里尽快退出。 */
        pacman_search_cancel();
        pthread_join(page->thread,NULL);
        page->searching=0;
    }
}

/* 枚举结束或包操作完成后，即使下一批搜索还没返回，也要重新筛选已发布的结果。 */
int init_ui_refresh_available_packages(void){
    packages_page_t *page=packages_page_view;
    if(page==NULL||page->list==NULL||page->keyword_dirty){
        return 0;
    }
    if(page->searching){
        page->filter_dirty=1;
    }else{
        packages_page_rebuild_results(page);
    }
    return 1;
}

typedef struct {
    layout_rect_t rect;
    layout_vlist_t *list;
    widget_slider_t *slider;
    widget_input_t *search;
    layout_label_t *empty_hint;
    layout_rect_t *pinned;
    unsigned pin_id;

    char filter[128];      /* 当前过滤词，空串表示不过滤 */
    package_t **snapshot;  /* 当前已加载包的稳定指针快照 */
    size_t snapshot_count;
    package_t **display;   /* 经过过滤和置顶排除后交给虚拟列表的项目 */
    size_t display_count;
    float restore_slide;   /* 整表重建前记下的滚动位置，重建完成后恢复 */

    unsigned filter_dirty:1;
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

    if(package->variant&&package->meta_data&&SDL_strcasestr(package->meta_data,filter)){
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

static layout_t *installed_page_create_item(size_t index,void *data){
    installed_page_t *page=data;
    if(page==NULL||page->display==NULL||index>=page->display_count){
        return NULL;
    }
    layout_rect_t *card=layout_package_create(page->display[index]);
    return card!=NULL?&card->l:NULL;
}

static float installed_page_item_extent(size_t index,void *data){
    installed_page_t *page=data;
    if(page==NULL||page->display==NULL||index>=page->display_count){
        return PACKAGE_CARD_HEIGHT;
    }
    return layout_package_height(page->display[index]);
}

/* 每次快照或筛选变化时重建显示数组；卡片本身仍由虚拟列表按需生成。 */
static int installed_page_build_display(installed_page_t *page){
    if(page==NULL||page->list==NULL){
        return 0;
    }
    free(page->display);
    page->display=NULL;
    page->display_count=0;

    if(page->snapshot!=NULL&&page->snapshot_count>0){
        page->display=malloc(page->snapshot_count*sizeof(*page->display));
        if(page->display==NULL){
            return layout_vlist_reset(page->list,0);
        }
        for(size_t i=0;i<page->snapshot_count;i++){
            package_t *package=page->snapshot[i];
            if(package==NULL||(page->pinned&&pacman_action_matches(package))||
                !package_name_matches(package,page->filter)||!package_filter_matches(package)){
                continue;
            }
            page->display[page->display_count++]=package;
        }
        if(page->display_count==0){
            free(page->display);
            page->display=NULL;
        }else if(page->display_count<page->snapshot_count){
            package_t **shrunk=realloc(page->display,
                page->display_count*sizeof(*page->display));
            if(shrunk!=NULL){
                page->display=shrunk;
            }
        }
    }
    return layout_vlist_reset(page->list,page->display_count);
}

static void installed_page_sync_empty(installed_page_t *page){
    if(page==NULL||page->empty_hint==NULL){
        return;
    }

    int filtering=page->filter[0]!='\0'||
        (filters!=NULL&&(!filters->source.rows[0]->on||!filters->reason.rows[0]->on));
    int empty=page->list==NULL||page->list->count==0;
    page->empty_hint->l.enable=!page->pinned&&filtering&&empty&&pacman_installed_ready();
}

static void installed_page_draw(void *p){
    installed_page_t *page=p;
    if(page!=NULL){
        page_draw(&page->rect,page_header_height(page->search));
    }
}

/* 临时卡片独立于滚动列表和筛选条件。后台只操作副本，搜索重建不会使它失效。 */
static void installed_page_sync_pin(installed_page_t *page){
    package_t *package=NULL;
    unsigned id=pacman_action_pin(&package);
    if(id!=page->pin_id){
        if(page->pinned){
            layout_detach(&page->pinned->l);
            layout_delete(&page->pinned->l);
            page->pinned=NULL;
        }
        page->pin_id=id;
        if(package){
            page->pinned=layout_package_create(package);
            if(page->pinned&&!layout_attach(&page->pinned->l,&page->rect.l)){
                layout_delete(&page->pinned->l);
                page->pinned=NULL;
            }
        }
        /* 去掉原位置的重复项，取消操作也要恢复原列表。 */
        float slide=layout_vlist_get_slide(page->list);
        if(slide>0.5f){
            page->restore_slide=slide;
        }
        installed_page_build_display(page);
    }
    if(page->pinned){
        layout_t *pin=&page->pinned->l;
        layout_t *list=&page->list->l;
        pin->x=list->x;
        pin->y=list->y;
        pin->width=list->width;
        list->y+=pin->height;
        list->height=SDL_max(0.0f,list->height-pin->height);
        if(page->slider){
            page->slider->l.y=list->y+4.0f;
            page->slider->l.height=SDL_max(0.0f,list->height-8.0f);
        }
    }
}

static void installed_page_update(void *p){
    installed_page_t *page=p;
    if(page==NULL){
        return;
    }

    layout_update(&page->rect.l);
    page_update_view(&page->rect,page->search,&page->list->l,page->slider);

    installed_page_sync_pin(page);

    /* 过滤词变化时重建显示数组；重建放在这里而不是回调里，
     * 避免在遍历子布局的过程中删除列表项。 */
    if(page->filter_dirty){
        page->filter_dirty=0;
        page->restore_slide=0.0f;   /* 换过滤词是重新浏览，不恢复旧位置 */
        installed_page_build_display(page);
    }

    package_vlist_update_limit(page->list);
    installed_page_sync_empty(page);

    /* 整表重建后内容长度立即确定，直接恢复原来的滚动位置。 */
    if(page->restore_slide>0.0f&&page->list!=NULL){
        layout_vlist_update(page->list);
        if(page->list->can_be_slided){
            layout_vlist_set_slide(page->list,page->restore_slide);
        }
        page->restore_slide=0.0f;
    }

    float width=page->rect.l.width;
    if(width>0.0f){
        if(page->empty_hint!=NULL&&page->search!=NULL){
            float area_top=page->search->l.y+page->search->l.height;
            float area_bottom=page->rect.l.y+page->rect.l.height;
            page->empty_hint->l.x=page->rect.l.x+PAGE_MARGIN;
            page->empty_hint->l.y=area_top+(area_bottom-area_top)/2.0f-16.0f;
            page->empty_hint->l.width=width-PAGE_MARGIN*2.0f;
            page->empty_hint->l.height=32.0f;
        }
    }

    if(page->list!=NULL&&page->slider!=NULL){
        page->slider->all_height=layout_vlist_get_content_height(page->list);
        widget_slider_set(page->slider,layout_vlist_get_slide(page->list));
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
    layout_vlist_set_slide((layout_vlist_t *)data,offset);
}

static void installed_page_clear(void *p){
    installed_page_t *page=p;
    if(page!=NULL){
        free(page->display);
        page->display=NULL;
        page->display_count=0;
        free(page->snapshot);
        page->snapshot=NULL;
        page->snapshot_count=0;
    }
}

static int installed_page_event(void *p,layout_event_t ev,...){
    switch(ev){
    case LAYOUT_EV_DRAW: installed_page_draw(p);return 0;
    case LAYOUT_EV_UPDATE: installed_page_update(p);return 0;
    case LAYOUT_EV_CLEAR: installed_page_clear(p);return 0;
    default: return LAYOUT_EVENT_UNHANDLED;
    }
}

static installed_page_t *installed_page_create(void){
    installed_page_t *page=layout_create(
        sizeof(*page),
        NULL,
        0.0f,
        0.0f,
        installed_page_event,
        ALIGN_POS_FREE,ALIGN_SIZE_FIXED
    );
    if(page==NULL){
        return NULL;
    }

    page->rect.color=theme_get_color("color.1");

    page->list=package_vlist_create(
        (layout_t *)&page->rect.l,installed_page_create_item,page);
    if(page->list==NULL||
       !layout_vlist_set_extent_func(page->list,installed_page_item_extent)){
        layout_delete((layout_t *)page);
        return NULL;
    }

    page->slider=widget_slider_create(
        (layout_t *)&page->rect.l,
        ALIGN_POS_RIGHT,ALIGN_SIZE_FILL_HEIGHT,
        ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
        layout_vlist_get_content_height(page->list),0,
        installed_page_slide,
        page->list
    );
    if(page->slider==NULL){
        layout_delete((layout_t *)page);
        return NULL;
    }

    /* 搜索框和空状态提示在列表之后创建，绘制时会盖住滚动到顶部的卡片 */
    page->search=widget_search_input_create(
        (layout_t *)&page->rect.l,
        1.0f,
        ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
        _("Search installed packages"),
        installed_page_search_change,
        page,
        NULL,
        NULL
    );
    if(page->search==NULL){
        layout_delete((layout_t *)page);
        return NULL;
    }
    widget_input_set_max_bytes(page->search,sizeof(page->filter)-1);

    page->empty_hint=layout_label_create(
        (layout_t *)&page->rect.l,
        1.0f,
        32.0f,
        ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
        ALIGN_POS_CENTER,
        theme_obtain_font(theme_get_font(TEXT_SUBTITLE),theme_get_text_size(TEXT_SUBTITLE)),
        _("No matching packages"),
        theme_get_text_color(TEXT_SUBTITLE)
    );
    if(page->empty_hint==NULL){
        layout_delete((layout_t *)page);
        return NULL;
    }
    page->empty_hint->l.enable=0;

    return page;
}

static void package_filters_refresh(void){
    if(packages_page_view){
        packages_page_view->filter_dirty=1;
    }
    if(installed_page_view){
        installed_page_view->filter_dirty=1;
    }
}

static void package_filter_changed(int on,void *data){
    filter_group_t *group=data;
    /* 只有最后一个未选项被勾上时，才需要重新点亮全选框。 */
    for(size_t i=1;on&&i<group->count;i++){
        on=group->rows[i]->on;
    }
    widget_checkbox_set(group->rows[0],on);
    package_filters_refresh();
}

static void package_filter_select_all(int on,void *data){
    filter_group_t *group=data;
    for(size_t i=1;i<group->count;i++){
        widget_checkbox_set(group->rows[i],on);
    }
    package_filters_refresh();
}

/* 在所有筛选项上叠加侧栏底色，让标题、文字和选中背景一起淡出。 */
static void package_filters_fade_draw(void *p){
    layout_rect_t *fade=p;
    widget_sidebar_t *sidebar=(widget_sidebar_t *)fade->l.parent->parent;
    if(sidebar->controls_alpha<255){
        fade->color=(theme_get_color("color.0")&0xFFFFFF00u)|(255-sidebar->controls_alpha);
        layout_rect_draw(fade);
    }
}

static float package_filter_layout(filter_group_t *group,float y,float height){
    group->heading->l.align_pos.vertical_offset=y;
    y+=22.0f;
    for(size_t i=0;i<group->count;i++){
        layout_t *row=layout_base(group->rows[i]);
        row->align_pos.vertical_offset=y;
        row->height=height;
        y+=height;
    }
    return y;
}

static void package_filters_update(void *p){
    package_filters_t *panel=p;
    widget_sidebar_t *sidebar=(widget_sidebar_t *)panel->l.parent;
    int visible=sidebar->tabs->now_page<2;
    for(size_t i=0;i<panel->l.son_size;i++){
        panel->l.sons[i]->enable=visible;
    }
    if(visible){
        size_t rows=panel->source.count+panel->reason.count;
        float height=SDL_clamp(SDL_floorf((panel->l.height-50.0f)/(float)rows),16.0f,26.0f);
        float y=package_filter_layout(&panel->source,0.0f,height);
        package_filter_layout(&panel->reason,y+6.0f,height);
    }
}

static void package_filters_clear(void *p){
    package_filters_t *panel=p;
    free(panel->source.rows);
    free(panel->reason.rows);
}

static int package_filter_group(layout_t *panel,filter_group_t *group,TTF_Font *font,
    const char *title,const char *const *items,size_t count){
    group->count=count;
    group->rows=calloc(count,sizeof(*group->rows));
    group->heading=layout_label_create(
        panel,1.0f,22.0f,ALIGN_POS_TOP_LEFT,
        ALIGN_SIZE_FILL_WIDTH,ALIGN_POS_LEFT,font,title,theme_get_text_color(TEXT_SUBTITLE)
    );
    if(!group->rows||!group->heading){
        return 0;
    }
    group->heading->text.center_ink=1;
    draft_text_clear(&group->heading->text);
    for(size_t i=0;i<count;i++){
        widget_checkbox_t *row=widget_checkbox_create(
            panel,ALIGN_POS(ALIGN_START,ALIGN_START,4.0f,0),ALIGN_SIZE(ALIGN_OFFSET,ALIGN_FIXED,-4.0f,0),
            i==0?package_filter_select_all:package_filter_changed,group
        );
        if(!row||!widget_checkbox_set_text(row,items[i])){
            return 0;
        }
        row->on=1;
        row->progress=1.0f;
        group->rows[i]=row;
    }
    return 1;
}

static int package_filters_event(void *p,layout_event_t ev,...){
    switch(ev){
    case LAYOUT_EV_UPDATE: package_filters_update(p);return 0;
    case LAYOUT_EV_CLEAR: package_filters_clear(p);return 0;
    default: return LAYOUT_EVENT_UNHANDLED;
    }
}

static int package_filters_fade_event(void *p,layout_event_t ev,...){
    switch(ev){
    case LAYOUT_EV_DRAW: package_filters_fade_draw(p);return 0;
    case LAYOUT_EV_UPDATE: layout_update(p);return 0;
    default: return LAYOUT_EVENT_UNHANDLED;
    }
}

static package_filters_t *package_filters_create(widget_sidebar_t *sidebar){
    TTF_Font *font=theme_obtain_font(theme_get_font(TEXT_CONTEXT),theme_get_text_size(TEXT_CONTEXT));
    size_t backends=pacman_backend_count();
    const char **sources=calloc(backends+1,sizeof(*sources));
    if(sources==NULL||font==NULL){
        free(sources);
        return NULL;
    }
    size_t count=0;
    sources[count++]=_("All sources");
    for(size_t i=0;i<backends;i++){
        const char *name=pacman_backend_at(i)->name;
        sources[count++]=strcmp(name,"alpm")==0?"pacman":name;
    }

    package_filters_t *panel=layout_create(sizeof(*panel),&sidebar->l,132.0f,1.0f,
        package_filters_event,ALIGN_POS_FREE,ALIGN_SIZE_FIXED);
    if(panel!=NULL){
        const char *reasons[]={
            [PKG_REASON_UNKNOWN]=_("All packages"),
            [PKG_REASON_EXPLICIT]=_("Explicit installs"),
            [PKG_REASON_DEPENDENCY]=_("Dependencies")
        };
        int ready=package_filter_group(&panel->l,&panel->source,font,_("Package source"),sources,count)&&
            package_filter_group(&panel->l,&panel->reason,font,_("Installation reason"),
                reasons,sizeof(reasons)/sizeof(reasons[0]));
        layout_t *fade=layout_create(
            sizeof(layout_rect_t),&panel->l,0.0f,0.0f,
            package_filters_fade_event,ALIGN_POS_CENTER,ALIGN_SIZE_FILL
        );
        if(!ready||fade==NULL){
            layout_detach(&panel->l);
            layout_delete(&panel->l);
            panel=NULL;
        }else{
            fade->draw_last=1;
            fade->active=0;
        }
    }
    free(sources);
    return panel;
}

static widget_sidebar_t *main_sidebar=NULL;

static layout_rect_t *drop_layer;
static void package_drop(const SDL_Event *event,void *data);

int init_ui_handle_event(const SDL_Event *event){
#ifndef SDLGUI_HAS_DROP_CALLBACK
    /* 兼容仍使用旧版 sdlgui 的构建，主循环已按窗口过滤事件。 */
    if(event->type>=SDL_EVENT_DROP_FILE&&event->type<=SDL_EVENT_DROP_POSITION){
        package_drop(event,NULL);
        return 1;
    }
#endif
    return widget_sidebar_handle_event(main_sidebar,event);
}

int init_ui_begin_refresh_packages(void){
    installed_page_t *page=installed_page_view;
    if(!page){
        /* 尚未打开或已经回收，首次显示时读取最新快照。 */
        return main_sidebar!=NULL;
    }

    /* 重建会清空列表；先记下当前滚动位置，等卡片重新长回来再由
     * installed_page_update() 恢复（首次加载时位置为 0，不受影响）。 */
    float slide=layout_vlist_get_slide(page->list);
    if(slide>0.5f){
        page->restore_slide=slide;
    }
    layout_vlist_reset(page->list,0);
    free(page->display);
    page->display=NULL;
    page->display_count=0;
    free(page->snapshot);
    page->snapshot=NULL;
    page->snapshot_count=0;
    page->snapshot=pacman_package_snapshot(&page->snapshot_count);
    installed_page_build_display(page);
    if(page->display_count==0){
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
    return 0;
}

void init_ui_stop_threads(void){
    /* 必须在 sdlgui_quit() 删除布局之前 join，因为页面指针随后会失效。 */
    packages_page_stop(packages_page_view);
}

void init_ui_quit(void){
    filters=NULL;
    main_sidebar=NULL;
    drop_layer=NULL;
    packages_page_view=NULL;
    installed_page_view=NULL;
    pacman_quit_all();
}

/* 为固定工具栏设置独立视口，底部只保留正常列表留白。 */
static void page_apply_header(layout_list_t *list){
    list->l.align_pos=ALIGN_POS_FREE;
    list->l.align_size=ALIGN_SIZE_FIXED;
    list->front_offset=0.0f;
    list->back_offset=8.0f;
}

typedef struct {
    layout_rect_t rect;
    draft_texture_t *icon;
}information_page_t;

static int information_page_event(void *p,layout_event_t ev,...){
    information_page_t *page=p;
    layout_t *l=&page->rect.l;
    switch(ev){
    case LAYOUT_EV_DRAW:
        page_draw(&page->rect,PAGE_TITLE_HEIGHT);
        if(page->icon!=NULL){
            page->icon->x=l->x+(l->width-page->icon->width)/2.0f;
            page->icon->y=l->y+(l->height+PAGE_TITLE_HEIGHT)/2.0f-128.0f;
            draft_draw_texture(page->icon);
        }
        return 0;
    case LAYOUT_EV_UPDATE: layout_update(p);return 0;
    case LAYOUT_EV_CLEAR:
        if(page->icon!=NULL){
            draft_texture_clear(page->icon);
            free(page->icon);
        }
        return 0;
    default: return LAYOUT_EVENT_UNHANDLED;
    }
}

static int information_page_create_content(information_page_t *page,const char *icon_path){
    layout_t *parent=&page->rect.l;
    /* 主题图标会按文字颜色着色，应用图标需要保留原色。 */
    page->icon=draft_texture_from_file(ALIGN_POS_FREE,ALIGN_SIZE_FIXED,icon_path,96,96);
    if(page->icon==NULL){
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,_("Icon load failed: %s"),SDL_GetError());
    }

    char version[128],license[128],author[128];
    SDL_snprintf(version,sizeof(version),_("Version: %s"),SDL_GetAppMetadataProperty(SDL_PROP_APP_METADATA_VERSION_STRING));
    SDL_snprintf(license,sizeof(license),_("License: %s"),"LGPL-3.0-or-later");
    SDL_snprintf(author,sizeof(author),_("Author: %s"),"Zhang Cw");
    const char *name=SDL_GetAppMetadataProperty(SDL_PROP_APP_METADATA_NAME_STRING);
    const char *lines[]={
        name?_(name):"",
        version,license,author,"github.com/lupupulu/pacman-gui"
    };
    /* 相对于标题栏下方的内容中心定位，图标缺失时只居中文字。 */
    float y=PAGE_TITLE_HEIGHT/2.0f+(page->icon!=NULL?-2.0f:-56.0f);
    for(size_t i=0;i<SDL_arraysize(lines);i++){
        theme_text_t level=i==0?TEXT_TITLE:TEXT_CONTEXT;
        layout_label_t *label=layout_label_create(
            parent,1.0f,28.0f,
            ALIGN_POS(ALIGN_CENTER,ALIGN_CENTER,0.0f,y),ALIGN_SIZE_FILL_WIDTH,
            ALIGN_POS_CENTER,theme_obtain_font(theme_get_font(level),theme_get_text_size(level)),
            lines[i],theme_get_text_color(level)
        );
        if(label==NULL){
            return 0;
        }
        y+=i==0?32.0f:28.0f;
    }
    return 1;
}

typedef struct {
    layout_rect_t rect;
    layout_list_t *list;
    widget_slider_t *slider;
    float restore_slide;
}maintenance_page_t;

static const char *manager_name(pacman_t *backend){
    if(!strcmp(backend->name,"aur")){
        return "AUR";
    }
    return strcmp(backend->name,"alpm")==0?"pacman":backend->name;
}

static void maintenance_run(pacman_t *backend,int all){
    if(!pacman_installed_ready()||pacman_action_busy()){
        sdlgui_message_fmt(_("Please wait for the current operation to finish"));
        return;
    }
    const char *name=manager_name(backend);
    if(pacman_maintenance_start(backend,all)){
        sdlgui_message_fmt(_("Updating %s…"),name);
    }else{
        sdlgui_message_fmt(_("Could not start update for %s"),name);
    }
}

static void sources_click(int status,void *data){
    if(status==BUTTON_STATUS_TRIGGER){
        maintenance_run(data,0);
    }
}

static void upgrade_click(int status,void *data){
    if(status==BUTTON_STATUS_TRIGGER){
        maintenance_run(data,1);
    }
}

static int maintenance_event(void *p,layout_event_t ev,...){
    maintenance_page_t *page=p;
    if(ev==LAYOUT_EV_UPDATE){
        layout_update(p);
        page_update_view(&page->rect,NULL,&page->list->l,page->slider);
        if(page->restore_slide>0&&page->list->l.height>0){
            layout_list_update(page->list);
            layout_list_set_slide(page->list,page->restore_slide);
            page->restore_slide=0;
        }
        if(page->slider){
            page->slider->all_height=layout_list_get_content_height(page->list);
            widget_slider_set(page->slider,layout_list_get_slide(page->list));
        }
        return 0;
    }
    if(ev==LAYOUT_EV_DRAW){
        page_draw(&page->rect,PAGE_TITLE_HEIGHT);
        return 0;
    }
    return LAYOUT_EVENT_UNHANDLED;
}

static void maintenance_slide(float offset,void *data){
    layout_list_set_slide((layout_list_t *)data,offset);
}

#if defined(__APPLE__)||(defined(__linux__)&&!defined(__ANDROID__))
typedef struct {
    const char *key;
    const char *label;
    int checkbox;
    const char *fallback; /* NULL 表示范围选择器。 */
}manager_field_t;

typedef struct {
    maintenance_page_t page;
    const char *backend;
    widget_table_t *env;
    const manager_field_t *fields;
    size_t count;
    struct {
        widget_input_t *input;
        widget_checkbox_t *check;
        widget_selector_t *scope;
    }controls[];
}manager_settings_t;

static const char *scope_names[]={"both","user","system"};

static int manager_add(manager_settings_t *settings,void *item){
    if(!item){
        return 0;
    }
    layout_t *l=layout_base(item);
    if(!layout_list_add(settings->page.list,l)){
        layout_detach(l);
        layout_delete(l);
        return 0;
    }
    return 1;
}

static int manager_label(manager_settings_t *settings,const char *text){
    return manager_add(settings,layout_label_create(
        NULL,1,42,ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL_WIDTH,ALIGN_POS_LEFT,
        theme_obtain_font(theme_get_font(TEXT_CONTEXT),theme_get_text_size(TEXT_CONTEXT)),
        text,theme_get_text_color(TEXT_CONTEXT)
    ));
}

static int manager_environment(manager_settings_t *settings,ini_t *doc){
    static const char *defaults[]={
        "HOMEBREW_API_DOMAIN","HOMEBREW_BOTTLE_DOMAIN","HOMEBREW_BREW_GIT_REMOTE",
        "HOMEBREW_CORE_GIT_REMOTE","HOMEBREW_PREFIX","HOMEBREW_NO_AUTO_UPDATE"
    };
    ini_section_t *section=ini_lookup_section(doc,"environment");
    size_t count=section?section->pair_size:SDL_arraysize(defaults);
    widget_table_t *table=widget_table_create(
        NULL,400,40*(count+1),ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL_WIDTH,
        count,2,1,0,1,1,0,0,0
    );
    if(!manager_add(settings,table)){
        return 0;
    }
    settings->env=table;
    if(!widget_table_set_horizontal_header(table,0,_("Environment variable"))||
        !widget_table_set_horizontal_header(table,1,_("Value"))||
        !widget_table_set_column_weight(table,0,2)||!widget_table_set_column_weight(table,1,3)){
        return 0;
    }
    for(size_t i=0;i<count;i++){
        const char *key=section?section->pairs[i].key:defaults[i];
        const char *value=section?section->pairs[i].value:(!strcmp(key,"HOMEBREW_NO_AUTO_UPDATE")?"1":"");
        if(!widget_table_set_cell(table,i,0,key)||!widget_table_set_cell(table,i,1,value)){
            return 0;
        }
    }
    return 1;
}

static int manager_fields(manager_settings_t *settings,ini_t *doc){
    if(!settings->fields){
        return manager_environment(settings,doc);
    }
    for(size_t i=0;i<settings->count;i++){
        const manager_field_t *spec=&settings->fields[i];
        if(spec->checkbox){
            widget_checkbox_t *check=widget_checkbox_create(
                NULL,ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL_WIDTH,NULL,NULL
            );
            if(!manager_add(settings,check)||!widget_checkbox_set_text(check,_(spec->label))){
                return 0;
            }
            widget_checkbox_set(check,!strcmp(pacman_config_get(doc,spec->key,"0"),"1"));
            settings->controls[i].check=check;
            continue;
        }
        if(!manager_label(settings,_(spec->label))){
            return 0;
        }
        if(spec->fallback){
            const char *value=pacman_config_get(doc,spec->key,spec->fallback);
            widget_input_t *field=widget_input_create(
                NULL,400,ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL_WIDTH,NULL,NULL,NULL,NULL,NULL
            );
            if(!manager_add(settings,field)){
                return 0;
            }
            widget_input_set_text(field,value);
            settings->controls[i].input=field;
        }else{
            widget_selector_t *scope=widget_selector_create(
                NULL,ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FIXED,92,NULL,NULL,
                _("Both"),_("User"),_("System"),NULL
            );
            if(!manager_add(settings,scope)){
                return 0;
            }
            const char *value=pacman_config_get(doc,spec->key,"both");
            for(size_t j=0;j<SDL_arraysize(scope_names);j++){
                if(!strcmp(value,scope_names[j])){
                    widget_selector_set_index(scope,j);
                }
            }
            settings->controls[i].scope=scope;
        }
    }
    return 1;
}

static void manager_save(int status,void *data){
    if(status!=BUTTON_STATUS_TRIGGER){
        return;
    }
    manager_settings_t *settings=data;
    widget_table_t *table=settings->env;
    ini_t doc={0};
    ini_section_t header={.name=table?"environment":"settings"};
    ini_section_t *section=ini_add_section(&doc,&header);
    int ok=section!=NULL;
    for(size_t i=0;ok&&i<(table?table->rows:settings->count);i++){
        const char *key,*value;
        if(table){
            key=widget_table_get_cell(table,i,0);
            value=widget_table_get_cell(table,i,1);
            if(!*key&&!*value){
                continue;
            }
            if(!pacman_config_env_name(key)||strpbrk(value,"\r\n#")||
                ini_lookup_from_section(section,key)){
                sdlgui_message_fmt(_("Invalid or duplicate environment variable in row %zu"),i+1);
                ini_unload(&doc);
                return;
            }
        }else{
            key=settings->fields[i].key;
            value=settings->controls[i].check?(settings->controls[i].check->on?"1":"0"):
                settings->controls[i].input?widget_input_get_text(settings->controls[i].input):
                scope_names[settings->controls[i].scope->now_button];
            if(!pacman_config_valid(key,value)){
                sdlgui_message_fmt(!strcmp(key,"Timeout")?_("Enter a timeout between 1 and 999 seconds"):
                    _("Enter a valid HTTPS URL"));
                ini_unload(&doc);
                return;
            }
        }
        ini_pair_t pair={.key=(char *)key,.value=(char *)value};
        ini_add_pair(section,&pair);
        ok=ini_lookup_from_section(section,key)!=NULL;
    }
    if(ok&&pacman_config_save(settings->backend,&doc)){
        sdlgui_message_fmt(_("Settings saved"));
    }else{
        sdlgui_message_fmt(_("Could not save settings"));
    }
    ini_unload(&doc);
}

static int manager_settings_event(void *p,layout_event_t ev,...){
    manager_settings_t *settings=p;
    if(ev==LAYOUT_EV_UPDATE&&settings->env){
        float bar=theme_get_size("table.toolbar_height");
        settings->env->l.height=40*(settings->env->rows+1)+(bar>0?bar:32);
    }
    int result=maintenance_event(p,ev);
    if(ev==LAYOUT_EV_UPDATE&&!settings->env){
        layout_t *list=&settings->page.list->l;
        list->x+=PAGE_MARGIN;
        list->width=SDL_max(0.0f,list->width-2*PAGE_MARGIN);
        for(size_t i=0;i<settings->count;i++){
            widget_selector_t *scope=settings->controls[i].scope;
            float width=SDL_min(92.0f,list->width/3);
            if(scope&&width>0&&scope->item_width!=width){
                widget_selector_set_item_width(scope,width);
            }
        }
    }
    return result;
}

static layout_t *manager_settings_create(const char *backend,const manager_field_t *fields,size_t count){
    manager_settings_t *settings=layout_create(
        sizeof(*settings)+count*sizeof(*settings->controls),NULL,0,0,
        manager_settings_event,ALIGN_POS_FREE,ALIGN_SIZE_FIXED
    );
    if(!settings){
        return NULL;
    }
    settings->backend=backend;
    settings->fields=fields;
    settings->count=count;
    maintenance_page_t *page=&settings->page;
    layout_t *parent=&page->rect.l;
    page->list=package_list_create(parent);
    if(!page->list){
        goto fail;
    }
    page_apply_header(page->list);
    page->slider=widget_slider_create(
        parent,ALIGN_POS_RIGHT,ALIGN_SIZE_FILL_HEIGHT,
        ALIGN_POS_FREE,ALIGN_SIZE_FIXED,0,0,maintenance_slide,page->list
    );
    char path[512];
    char *dir=sdlgui_app_get_dir(SDLGUI_APP_CONFIG,NULL,0);
    if(dir){
        SDL_snprintf(path,sizeof(path),"%s/%s.ini",dir,backend);
        SDL_free(dir);
    }else{
        SDL_snprintf(path,sizeof(path),"%s.ini",backend);
    }
    layout_label_t *label=page_label(parent,path,14,TEXT_CONTEXT);
    if(!label||!page->slider||!widget_button_create(
        parent,88,ALIGN_POS(ALIGN_END,ALIGN_START,-14,8),ALIGN_SIZE_FIXED,
        _("Save"),manager_save,settings
    )){
        goto fail;
    }
    label->l.align_pos=ALIGN_POS(ALIGN_START,ALIGN_START,14,14);
    label->l.align_size=ALIGN_SIZE(ALIGN_OFFSET,ALIGN_FIXED,-130,0);
    label->fade_end=1;
    ini_t doc=pacman_config_load(backend);
    int ok=manager_fields(settings,&doc);
    ini_unload(&doc);
    if(ok){
        return parent;
    }
fail:
    layout_delete(parent);
    return NULL;
}

#ifdef HAVE_LIBALPM
layout_t *init_ui_aur_settings(void){
    static const manager_field_t fields[]={
        {.key="ApiURL",.label="AUR API URL",.fallback=PACMAN_AUR_URL},
        {.key="GitURL",.label="AUR Git URL",.fallback=PACMAN_AUR_URL},
        {.key="InstallDebug",.label="Install debug packages",.checkbox=1},
        {.key="RemoveDebug",.label="Remove debug packages",.checkbox=1},
        {.key="Timeout",.label="Request timeout (seconds)",.fallback="12"}
    };
    return manager_settings_create("aur",fields,SDL_arraysize(fields));
}
#endif

layout_t *init_ui_homebrew_settings(void){
    return manager_settings_create("homebrew",NULL,0);
}

layout_t *init_ui_flatpak_settings(void){
    static const manager_field_t fields[]={
        {.key="FlathubURL",.label="Flathub repository URL",.fallback=PACMAN_FLATHUB_URL},
        {.key="SearchScope",.label="Search scope"},
        {.key="UpdateScope",.label="Bulk update scope"}
    };
    return manager_settings_create("flatpak",fields,SDL_arraysize(fields));
}
#endif

static layout_t *maintenance_create(void){
    maintenance_page_t *page=layout_create(sizeof(*page),NULL,0,0,
        maintenance_event,ALIGN_POS_FREE,ALIGN_SIZE_FIXED);
    if(!page){
        return NULL;
    }
    page->list=package_list_create(&page->rect.l);
    if(!page->list||!page_label(&page->rect.l,_("Packages"),14,TEXT_TITLE)){
        goto fail;
    }
    page_apply_header(page->list);
    int count=0;
    for(size_t i=0;i<pacman_backend_count();i++){
        pacman_t *backend=pacman_backend_at(i);
        if(!backend->update&&!backend->update_all&&!backend->init_settings){
            continue;
        }
        layout_rect_t *card=layout_manager_create(backend,manager_name(backend),sources_click,upgrade_click);
        if(!card){
            goto fail;
        }
        if(!layout_list_add(page->list,&card->l)){
            layout_delete(&card->l);
            goto fail;
        }
        count++;
    }
    page->slider=widget_slider_create(
        &page->rect.l,ALIGN_POS_RIGHT,ALIGN_SIZE_FILL_HEIGHT,
        ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
        layout_list_get_content_height(page->list),0,
        maintenance_slide,page->list
    );
    if(!page->slider){
        goto fail;
    }
    if(!count){
        page_label(&page->rect.l,_("No package updates supported"),72,TEXT_CONTEXT);
    }
    return &page->rect.l;
fail:
    layout_delete(&page->rect.l);
    return NULL;
}

#ifdef HAVE_LIBALPM
typedef struct {
    layout_rect_t rect;
    pacman_sources_t repos;
    pacman_mirrors_t mirrors;
    widget_slider_t *slider;
    size_t tab;
    int refresh;
}sources_page_t;

static int sources_refresh_mirrors(sources_page_t *page){
    layout_list_t *list=package_list_create(&page->rect.l);
    if(!list){
        return 0;
    }
    pacman_mirrors_t next={0};
    if(!pacman_mirrors_load(&next,list,&page->repos,&page->mirrors)){
        layout_detach(&list->l);
        layout_delete(&list->l);
        pacman_mirrors_clear(&next);
        return 0;
    }
    page_apply_header(list);
    list->l.enable=list->l.active=page->tab==0;
    if(page->mirrors.list){
        layout_t *old=&page->mirrors.list->l;
        layout_detach(old);
        layout_delete(old);
        pacman_mirrors_clear(&page->mirrors);
    }
    page->mirrors=next;
    if(page->slider&&page->tab==0){
        page->slider->data=list;
    }
    return 1;
}

static void sources_select(size_t now,size_t from,void *data){
    sources_page_t *page=data;
    (void)from;
    layout_input_blur();
    page->tab=now;
    page->repos.list->l.enable=page->repos.list->l.active=now!=0;
    page->mirrors.list->l.enable=page->mirrors.list->l.active=now==0;
    page->slider->data=now?page->repos.list:page->mirrors.list;
    if(!now){
        page->refresh=1;
    }
}

static void sources_save(int status,void *data){
    sources_page_t *page=data;
    if(status!=BUTTON_STATUS_TRIGGER){
        return;
    }
    if(page->tab){
        pacman_sources_save(&page->repos);
        page->refresh=1;
    }else{
        pacman_mirrors_save(&page->mirrors);
    }
}

static int sources_event(void *p,layout_event_t ev,...){
    sources_page_t *page=p;
    if(ev==LAYOUT_EV_CLEAR){
        pacman_sources_clear(&page->repos);
        pacman_mirrors_clear(&page->mirrors);
        return 0;
    }
    if(ev==LAYOUT_EV_UPDATE){
        /* 鼠标派发结束后再替换列表，避免遍历期间释放子布局。 */
        if(page->refresh){
            page->refresh=0;
            if(!sources_refresh_mirrors(page)){
                sdlgui_message_fmt(_("Could not refresh mirror files"));
            }
        }
        if(page->repos.table){
            page->repos.table->l.height=pacman_sources_table_height(&page->repos);
        }
        for(size_t i=0;i<page->mirrors.count;i++){
            pacman_sources_t *file=&page->mirrors.files[i];
            if(file->table){
                file->table->l.height=pacman_sources_table_height(file);
            }
        }
        layout_update(p);
        layout_list_t *list=page->tab?page->repos.list:page->mirrors.list;
        page_update_view(&page->rect,NULL,&list->l,page->slider);
        page->slider->all_height=layout_list_get_content_height(list);
        widget_slider_set(page->slider,layout_list_get_slide(list));
        return 0;
    }
    if(ev==LAYOUT_EV_DRAW){
        page_draw(&page->rect,PAGE_TITLE_HEIGHT);
        return 0;
    }
    return LAYOUT_EVENT_UNHANDLED;
}

layout_t *init_ui_pacman_sources(void){
    sources_page_t *page=layout_create(sizeof(*page),NULL,0,0,
        sources_event,ALIGN_POS_FREE,ALIGN_SIZE_FIXED);
    if(!page){
        return NULL;
    }
    layout_t *parent=&page->rect.l;
    layout_list_t *repos=package_list_create(parent);
    if(!repos||!pacman_sources_load(&page->repos,repos)||!sources_refresh_mirrors(page)){
        goto fail;
    }
    page_apply_header(repos);
    repos->l.enable=repos->l.active=0;
    page->slider=widget_slider_create(
        parent,ALIGN_POS_RIGHT,ALIGN_SIZE_FILL_HEIGHT,
        ALIGN_POS_FREE,ALIGN_SIZE_FIXED,0,0,maintenance_slide,page->mirrors.list
    );
    widget_selector_t *tabs=widget_selector_create(
        parent,ALIGN_POS(ALIGN_START,ALIGN_START,14,8),ALIGN_SIZE_FIXED,120,
        sources_select,page,_("Mirrors"),_("Repositories"),NULL
    );
    if(!page->slider||!tabs||!widget_button_create(
        parent,88,ALIGN_POS(ALIGN_END,ALIGN_START,-14,8),ALIGN_SIZE_FIXED,
        _("Save"),sources_save,page
    )){
        goto fail;
    }
    return parent;
fail:
    layout_delete(parent);
    return NULL;
}
#endif

enum {
    PAGE_EXPLORE,
    PAGE_INSTALLED,
    PAGE_MAINTENANCE,
    PAGE_INFORMATION,
    PAGE_COUNT
};

typedef struct {
    layout_t l;
    pacman_t *backend;
    char *name;
    char path[];
}package_prompt_t;

static package_prompt_t *pending_prompt;

/* 直接关闭独立窗口不会触发按钮回调，交给消息框的布局树回收请求。 */
static int package_prompt_event(void *p,layout_event_t ev,...){
    package_prompt_t *prompt=p;
    if(ev==LAYOUT_EV_CLEAR){
        SDL_free(prompt->name);
        if(pending_prompt==prompt){
            pending_prompt=NULL;
        }
    }
    return 0;
}

static void package_prompt_decide(vwindow_message_box_t *box,int confirm){
    package_prompt_t *prompt=box->data;
    if(confirm&&!pacman_file_start(prompt->backend,prompt->name,prompt->path)){
        sdlgui_window_set_current(sdlgui_window_main());
        sdlgui_message_fmt(_("Failed to install %s"),prompt->name);
    }
}

static int package_prompt_open(pacman_t *backend,char *name,const char *path){
    char *message=NULL;
    if(SDL_asprintf(&message,_("Install %s using %s? Only install packages you trust.\n\n%s"),
        name,backend->name,path)<0){
        return 0;
    }
    vwindow_message_box_t *box=vwindow_message_box_create(
        layout_root_get(),_("Install local package"),message,_("Cancel"),_("Install"),
        package_prompt_decide,NULL
    );
    SDL_free(message);
    if(!box){
        return 0;
    }
    if(vwindow_is_embedded(&box->l)){
        box->l.subwindow.delete_on_close=1;
    }
    layout_window_t *previous=sdlgui_window_current();
    size_t size=strlen(path)+1;
    if(vwindow_set_current(&box->l)){
        pending_prompt=layout_create(
            sizeof(*pending_prompt)+size,vwindow_root(&box->l),0,0,
            package_prompt_event,ALIGN_POS_FREE,ALIGN_SIZE_FIXED
        );
        sdlgui_window_set_current(previous);
    }
    if(!pending_prompt){
        vwindow_close(&box->l);
        return 0;
    }
    pending_prompt->backend=backend;
    pending_prompt->name=name;
    memcpy(pending_prompt->path,path,size);
    box->data=pending_prompt;
    return 1;
}

static void package_drop_file(const char *path){
    SDL_PathInfo info;
    if(pending_prompt||!pacman_installed_ready()||pacman_action_busy()){
        sdlgui_message_fmt(_("Please wait for the current operation to finish"));
        return;
    }
    if(path&&*path=='/'&&SDL_GetPathInfo(path,&info)&&info.type==SDL_PATHTYPE_FILE){
        for(size_t i=0;i<pacman_backend_count();i++){
            pacman_t *backend=pacman_backend_at(i);
            if(!backend->inspect_file||!backend->install_file){
                continue;
            }
            char *name=backend->inspect_file(path);
            if(!name){
                continue;
            }
            if(!package_prompt_open(backend,name,path)){
                sdlgui_message_fmt(_("Failed to install %s"),name);
                SDL_free(name);
            }
            return;
        }
    }
    sdlgui_message_fmt(_("Unsupported or invalid package file"));
}

static void package_drop(const SDL_Event *event,void *data){
    (void)data;
    if(!main_sidebar){
        return;
    }
    size_t page=main_sidebar->tabs->now_page;
    int active=page==PAGE_EXPLORE||page==PAGE_INSTALLED;
    if(active&&(event->type==SDL_EVENT_DROP_BEGIN||event->type==SDL_EVENT_DROP_POSITION)){
        if(!drop_layer){
            drop_layer=layout_rect_create(layout_root_get(),0,0,ALIGN_POS_CENTER,ALIGN_SIZE_FILL,
                (theme_get_color("color.1")&0xffffff00u)|0xe8);
            if(drop_layer){
                layout_label_create(drop_layer,1,48,ALIGN_POS_CENTER,ALIGN_SIZE_FILL_WIDTH,
                    ALIGN_POS_CENTER,theme_obtain_font(theme_get_font(TEXT_TITLE),theme_get_text_size(TEXT_TITLE)),
                    _("Drop here to install"),theme_get_text_color(TEXT_TITLE));
            }
        }
        return;
    }
    if(drop_layer){
        layout_detach(&drop_layer->l);
        layout_delete(&drop_layer->l);
        drop_layer=NULL;
    }
    if(active&&event->type==SDL_EVENT_DROP_FILE){
        package_drop_file(event->drop.data);
    }
}

typedef struct {
    layout_t l;
    layout_t *content;
    size_t index;
    Uint64 suspended_at;
    char text[128];
    float slide;
    char *icon_path;
    int pending_search;
}page_slot_t;

static layout_t *page_content_create(page_slot_t *slot){
    if(slot->index==PAGE_MAINTENANCE){
        layout_t *content=maintenance_create();
        if(content){
            maintenance_page_t *page=(maintenance_page_t *)content;
            page->restore_slide=slot->slide;
        }
        return content;
    }
    if(slot->index==PAGE_INFORMATION){
        information_page_t *page=layout_create(
            sizeof(*page),NULL,0,0,information_page_event,ALIGN_POS_FREE,ALIGN_SIZE_FIXED
        );
        if(!page){
            return NULL;
        }
        if(!page_label(&page->rect.l,_("Information"),14,TEXT_TITLE)||
            !information_page_create_content(page,slot->icon_path)){
            layout_delete(&page->rect.l);
            return NULL;
        }
        return &page->rect.l;
    }
    if(slot->index==PAGE_INSTALLED){
        installed_page_t *page=installed_page_create();
        if(!page){
            return NULL;
        }
        page_apply_vlist_header(page->list);
        page_label(&page->rect.l,_("Installed"),14,TEXT_TITLE);
        SDL_strlcpy(page->filter,slot->text,sizeof(page->filter));
        widget_input_set_text(page->search,page->filter);
        page->restore_slide=slot->slide;
        return &page->rect.l;
    }
    packages_page_t *page=packages_page_create();
    if(!page){
        return NULL;
    }
    page_apply_vlist_header(page->list);
    page_label(&page->rect.l,_("Explore"),14,TEXT_TITLE);
    if(slot->text[0]||slot->pending_search){
        SDL_strlcpy(page->keyword,slot->text,sizeof(page->keyword));
        widget_input_set_text(page->search,page->keyword);
        if(slot->pending_search){
            page->keyword_dirty=1;
        }else{
            page->restore_slide=slot->slide;
            packages_page_rebuild_results(page);
        }
    }
    return &page->rect.l;
}

/* tabs 只持有轻量占位布局。首次进入时再创建控件和纹理。 */
static int page_slot_event(void *p,layout_event_t ev,...){
    page_slot_t *slot=p;
    if(ev==LAYOUT_EV_SUSPEND){
        va_list args;
        va_start(args,ev);
        int suspended=va_arg(args,int);
        va_end(args);
        slot->l.enable=!suspended;
        if(suspended){
            slot->suspended_at=SDL_GetTicks();
        }
        return 0;
    }
    if(ev==LAYOUT_EV_CLEAR){
        free(slot->icon_path);
        return 0;
    }
    if(ev!=LAYOUT_EV_UPDATE){
        return LAYOUT_EVENT_UNHANDLED;
    }
    layout_update(p);
    if(slot->content){
        return 0;
    }
    layout_t *content=page_content_create(slot);
    if(!content||!layout_attach(content,&slot->l)){
        if(content){
            layout_delete(content);
        }
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to create page"));
        return 0;
    }
    slot->content=content;
    content->align_pos=ALIGN_POS_CENTER;
    content->align_size=ALIGN_SIZE_FILL;
    if(slot->index==PAGE_INSTALLED){
        installed_page_view=(installed_page_t *)content;
        init_ui_begin_refresh_packages();
    }else if(slot->index==PAGE_EXPLORE){
        packages_page_view=(packages_page_t *)content;
    }
    return 0;
}

/* 仅在事件遍历之外释放隐藏页。后台搜索仍引用页面时必须等待它结束。 */
void init_ui_release_idle_pages(Uint64 now){
    if(!main_sidebar){
        return;
    }
    widget_tabs_t *tabs=main_sidebar->tabs;
    for(size_t i=0;i<PAGE_COUNT;i++){
        page_slot_t *slot=(page_slot_t *)tabs->pages[i];
        if(!slot->l.suspended||!slot->content||now<slot->suspended_at||now-slot->suspended_at<60000){
            continue;
        }
        if(i==PAGE_EXPLORE){
            packages_page_t *page=packages_page_view;
            if(page->searching&&!pacman_search_done()){
                continue;
            }
            if(page->searching){
                pthread_join(page->thread,NULL);
                page->searching=0;
            }
            slot->pending_search=page->keyword_dirty;
            SDL_strlcpy(slot->text,page->keyword,sizeof(slot->text));
            slot->slide=layout_vlist_get_slide(page->list);
            packages_page_view=NULL;
        }else if(i==PAGE_INSTALLED){
            installed_page_t *page=installed_page_view;
            SDL_strlcpy(slot->text,page->filter,sizeof(slot->text));
            slot->slide=layout_vlist_get_slide(page->list);
            installed_page_view=NULL;
        }else if(i==PAGE_MAINTENANCE){
            maintenance_page_t *page=(maintenance_page_t *)slot->content;
            slot->slide=layout_list_get_slide(page->list);
        }
        layout_detach(slot->content);
        layout_delete(slot->content);
        slot->content=NULL;
    }
}

#define UI_STATE_FILE "state.toml"
#define UI_STATE_LEGACY_FILE "state.conf"

static void ui_state_apply(widget_sidebar_t *sidebar,size_t page,int collapsed){
    filter_group_t *source=&filters->source;
    for(size_t i=1;i<source->count;i++){
        if(!source->rows[i]->on){
            source->rows[0]->on=0;
            source->rows[0]->progress=0.0f;
            break;
        }
    }
    widget_tabs_select(sidebar->tabs,page);
    widget_sidebar_set_collapsed(sidebar,collapsed,0);
}

static void ui_state_load_legacy(widget_sidebar_t *sidebar){
    char *dir=sdlgui_app_get_dir(SDLGUI_APP_CONFIG,NULL,0);
    char *path=NULL;
    char *text=NULL;
    if(dir&&SDL_asprintf(&path,"%s/%s",dir,UI_STATE_LEGACY_FILE)>=0){
        text=SDL_LoadFile(path,NULL);
    }
    SDL_free(dir);
    SDL_free(path);
    if(!text){
        return;
    }

    filter_group_t *source=&filters->source;
    int collapsed=sidebar->collapsed;
    size_t page=sidebar->tabs->now_page;
    char *next=NULL;
    for(char *line=SDL_strtok_r(text,"\r\n",&next);line;line=SDL_strtok_r(NULL,"\r\n",&next)){
        char *value=strchr(line,'=');
        if(!value){
            continue;
        }
        *value++='\0';
        if(strcmp(line,"page")==0){
            char *end=NULL;
            unsigned long index=strtoul(value,&end,10);
            if(end!=value&&!*end&&index<PAGE_COUNT){
                page=index;
            }
            continue;
        }
        if(strcmp(value,"0")!=0&&strcmp(value,"1")!=0){
            continue;
        }
        int on=*value=='1';
        if(strcmp(line,"sidebar")==0){
            collapsed=!on;
        }else if(strncmp(line,"backend.",8)==0){
            /* 使用注册名匹配，新增的后端保留默认勾选状态。 */
            for(size_t i=1;i<source->count;i++){
                if(strcmp(line+8,pacman_backend_at(i-1)->name)==0){
                    source->rows[i]->on=on;
                    source->rows[i]->progress=on;
                    break;
                }
            }
        }
    }
    SDL_free(text);
    ui_state_apply(sidebar,page,collapsed);
}

static void ui_state_load(widget_sidebar_t *sidebar){
    if(!config_add(UI_STATE_FILE,0)){
        ui_state_load_legacy(sidebar);
        return;
    }

    filter_group_t *source=&filters->source;
    int collapsed=sidebar->collapsed;
    size_t page=sidebar->tabs->now_page;
    int64_t saved_page=config_take_integer(config_find_a(UI_STATE_FILE,"page"));
    if(saved_page>=0&&saved_page<PAGE_COUNT){
        page=(size_t)saved_page;
    }
    int sidebar_on=config_take_boolean(config_find_a(UI_STATE_FILE,"sidebar"));
    if(sidebar_on>=0){
        collapsed=!sidebar_on;
    }
    for(size_t i=1;i<source->count;i++){
        char key[128];
        SDL_snprintf(key,sizeof(key),"backend_%s",pacman_backend_at(i-1)->name);
        int on=config_take_boolean(config_find_a(UI_STATE_FILE,key));
        if(on>=0){
            source->rows[i]->on=on;
            source->rows[i]->progress=on;
        }
    }
    config_sub(UI_STATE_FILE);

    ui_state_apply(sidebar,page,collapsed);
}

void init_ui_save_state(void){
    if(!main_sidebar){
        return;
    }
    int added=config_add(UI_STATE_FILE,1);
    int saved=added;
    if(saved){
        saved=config_set(UI_STATE_FILE,"sidebar",main_sidebar->collapsed?"false":"true");
    }
    if(saved){
        char value[32];
        SDL_snprintf(value,sizeof(value),"%zu",main_sidebar->tabs->now_page);
        saved=config_set(UI_STATE_FILE,"page",value);
    }
    if(saved){
        filter_group_t *source=&filters->source;
        for(size_t i=1;saved&&i<source->count;i++){
            char key[128];
            SDL_snprintf(key,sizeof(key),"backend_%s",pacman_backend_at(i-1)->name);
            saved=config_set(UI_STATE_FILE,key,source->rows[i]->on?"true":"false");
        }
    }
    if(added){
        int sub=config_sub(UI_STATE_FILE);
        saved=saved&&sub;
    }
    if(!saved){
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,_("Failed to save UI state: %s"),SDL_GetError());
    }
}

int init_ui(const char *icon_path){
    layout_root_update();
    widget_sidebar_item_t navigation[PAGE_COUNT]={
        {.text=_("Explore"),.icon="package"},
        {.text=_("Installed"),.icon="installed"},
        {.text=_("Packages"),.icon="update"},
        {.text=_("Information"),.icon="info"}
    };
    size_t count=sizeof(navigation)/sizeof(navigation[0]);
    widget_sidebar_t *sidebar=NULL;
    for(size_t i=0;i<count;i++){
        page_slot_t *slot=layout_create(
            sizeof(*slot),NULL,0,0,page_slot_event,ALIGN_POS_FREE,ALIGN_SIZE_FIXED
        );
        if(!slot){
            goto fail;
        }
        navigation[i].layout=&slot->l;
        slot->index=i;
        if(i==PAGE_INFORMATION&&icon_path){
            slot->icon_path=page_strdup(icon_path);
            if(!slot->icon_path){
                goto fail;
            }
        }
    }

    sidebar=widget_sidebar_create(
        layout_root_get(),ALIGN_POS_CENTER,ALIGN_SIZE_FILL,
        400.0f,_("Software"),navigation,count
    );
    if(!sidebar){
        goto fail;
    }

    filters=package_filters_create(sidebar);
    if(filters==NULL){
        goto fail;
    }
    sidebar->controls=&filters->l;
    main_sidebar=sidebar;
#ifdef SDLGUI_HAS_DROP_CALLBACK
    sdlgui_set_drop_callback(package_drop,NULL);
#endif
    ui_state_load(sidebar);
    layout_root_update();
    return 1;

fail:
    if(sidebar){
        layout_detach(&sidebar->l);
        layout_delete(&sidebar->l);
    }else{
        for(size_t i=0;i<count;i++){
            if(navigation[i].layout){
                layout_delete(navigation[i].layout);
            }
        }
    }
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to create main tabs"));
    return 0;
}
