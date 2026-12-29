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

#if defined(__linux__)&&!defined(__ANDROID__)
#define _POSIX_C_SOURCE 200809L
#include "pacman_linux.h"
#include "init.h"
#include "pacman_config.h"
#include <SDL3_ttf/SDL_ttf.h>
#include "../build/package_helper.h"
#include "sdlgui_i18n.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static pacman_t flatpak;
static const char *scopes[]={"--user","--system"};

static char *flatpak_output(const char *const *args){
    return pacman_read_command(args,NULL);
}

/* 空版本列也占一个字段，不能用会跳过连续制表符的 strtok。 */
static char *take_field(char **line,char separator){
    char *value=*line;
    char *end=value?strchr(value,separator):NULL;
    if(end){
        *end='\0';
        *line=end+1;
    }else{
        *line=NULL;
    }
    return value;
}

static int valid_part(const char *part){
    return part&&*part&&*part!='-'&&strpbrk(part,"/ \t\r\n")==NULL;
}

typedef enum { LIST_INSTALLED,LIST_AVAILABLE,LIST_UPDATES }flatpak_mode_t;

static void read_rows(char *data,const char *scope,flatpak_mode_t mode,const char *keyword){
    char *save=NULL;
    for(char *line=strtok_r(data,"\r\n",&save);line;line=strtok_r(NULL,"\r\n",&save)){
        if(pacman_search_is_cancelled()){
            break;
        }
        char *ref=take_field(&line,'\t');
        char *origin=take_field(&line,'\t');
        char *version=take_field(&line,'\t');
        if(strncmp(ref,"app/",4)==0){
            ref+=4;
        }
        char *id=take_field(&ref,'/');
        char *arch=take_field(&ref,'/');
        char *branch=ref;
        if(!valid_part(id)||!valid_part(origin)||!valid_part(arch)||!valid_part(branch)){
            continue;
        }
        if(keyword&&!SDL_strcasestr(id,keyword)&&(!line||!SDL_strcasestr(line,keyword))){
            continue;
        }

        /* 相同 ID 可以跨范围、仓库、架构、分支共存。操作时从这一份
         * 标识还原完整 ref，不让 flatpak 自动选择同名目标。 */
        const char *dot=strrchr(id,'.');
        const char *name=dot&&dot[1]?dot+1:id;
        char variant[1024];
        int n=snprintf(variant,sizeof(variant),"%s/%s/%s/%s",scope+2,origin,arch,branch);
        if(n<0||(size_t)n>=sizeof(variant)){
            continue;
        }
        if(mode==LIST_UPDATES){
            package_t *pkg=pacman_installed_find_variant(&flatpak,name,id,variant);
            if(pkg!=NULL){
                pkg->update_available=1;
                if(version&&*version){
                    free(pkg->new_version);
                    pkg->new_version=strdup(version);
                }
            }
            continue;
        }
        package_t pkg={
            .from=&flatpak,.name=(char *)name,.meta_data=id,.owns_meta_data=1,
            .variant=variant,.version=version&&*version?version:"-",
            .description=line,
            .stat=mode==LIST_INSTALLED?PKG_STAT_INSTALLED:PKG_STAT_NULL
        };
        if(mode==LIST_INSTALLED){
            pkg_add_borrowed(&pkg);
        }else{
            pkg_available_add_borrowed(&pkg);
        }
    }
}

static void flatpak_list(void){
    for(size_t i=0;i<2;i++){
        const char *args[]={"flatpak","list",scopes[i],"--app","--columns=ref,origin,version",NULL};
        char *data=flatpak_output(args);
        if(data){
            read_rows(data,scopes[i],LIST_INSTALLED,NULL);
            free(data);
        }
    }
}

static const char *flatpak_scope_option(const char *key){
    ini_t doc=pacman_config_load("flatpak");
    const char *scope=pacman_config_get(&doc,key,"both");
    const char *option=!strcmp(scope,"user")?scopes[0]:!strcmp(scope,"system")?scopes[1]:NULL;
    ini_unload(&doc);
    return option;
}

static int flatpak_remotes(const char *keyword){
    const char *scope=keyword?flatpak_scope_option("SearchScope"):NULL;
    int ok=1;
    for(size_t i=0;i<2&&!pacman_search_is_cancelled();i++){
        if(scope&&scope!=scopes[i]){
            continue;
        }
        const char *args[]={"flatpak","remotes",scopes[i],"--columns=name,options",NULL};
        char *remotes=flatpak_output(args);
        if(!remotes){
            ok=0;
            continue;
        }
        char *save=NULL;
        for(char *row=strtok_r(remotes,"\r\n",&save);row;row=strtok_r(NULL,"\r\n",&save)){
            char *remote=take_field(&row,'\t');
            if(!valid_part(remote)||(row&&(strstr(row,"no-enumerate")||strstr(row,"disabled")))){
                continue;
            }
            if(pacman_search_is_cancelled()){
                break;
            }
            const char *columns="--columns=ref,origin,version,name";
            const char *search[]={"flatpak","remote-ls",scopes[i],"--app",columns,"--cached","--",remote,NULL};
            const char *updates[]={"flatpak","remote-ls",scopes[i],"--app",columns,"--cached","--updates","--",remote,NULL};
            char *data=flatpak_output(keyword?search:updates);
            /* 启动时仅检查现有缓存，主动搜索才允许补取缺失的索引。 */
            if(!data&&keyword&&!pacman_search_is_cancelled()){
                const char *fetch[]={"flatpak","remote-ls",scopes[i],"--app",columns,"--",remote,NULL};
                data=flatpak_output(fetch);
            }
            if(data){
                read_rows(data,scopes[i],keyword?LIST_AVAILABLE:LIST_UPDATES,keyword);
                free(data);
            }else{
                ok=0;
            }
        }
        free(remotes);
    }
    return ok;
}

static void flatpak_search(const char *keyword){
    flatpak_remotes(keyword);
}

static int flatpak_updates(void){
    return flatpak_remotes(NULL);
}

static int flatpak_query(package_t *pkg){
    package_t *installed=pacman_installed_find_variant(&flatpak,pkg->name,pkg->meta_data,pkg->variant);
    if(!installed||!installed->version){
        return 0;
    }
    char *copy=strdup(installed->version);
    if(!copy){
        return 0;
    }
    pacman_package_set_version(pkg,copy);
    pkg->stat=PKG_STAT_INSTALLED;
    pkg->foreign=0;
    pkg->update_available=0;
    free(pkg->new_version);
    pkg->new_version=NULL;
    return 1;
}

/* 只有目标范围缺少 Flathub 时才询问是否添加仓库，不隐式切换安装范围。 */
static int flatpak_ensure_remote(const char *scope){
    const char *list[]={"flatpak","remotes",scope,"--columns=name",NULL};
    SDL_AtomicInt stop={0};
    char *rows=pacman_read_command(list,&stop);
    if(!rows){
        return 0;
    }
    char *save=NULL;
    for(char *row=strtok_r(rows,"\r\n",&save);row;row=strtok_r(NULL,"\r\n",&save)){
        if(!strcmp(row,"flathub")){
            free(rows);
            return 1;
        }
    }
    free(rows);
    const char *ask[]={"/usr/bin/zenity","--question","--text",!strcmp(scope,"--user")?
        _("Add the Flathub repository for the current user?"):
        _("Add the Flathub repository for all users?"),NULL};
    SDL_Process *prompt=SDL_CreateProcess(ask,false);
    if(!prompt){
        return 0;
    }
    int status=-1;
    SDL_WaitProcess(prompt,true,&status);
    SDL_DestroyProcess(prompt);
    if(status!=0){
        return PACMAN_CANCELLED;
    }
    ini_t doc=pacman_config_load("flatpak");
    const char *add[]={"flatpak","remote-add",scope,"--if-not-exists","flathub",
        pacman_config_get(&doc,"FlathubURL",PACMAN_FLATHUB_URL),NULL};
    SDL_Process *process=SDL_CreateProcess(add,false);
    ini_unload(&doc);
    if(!process){
        return 0;
    }
    status=-1;
    SDL_WaitProcess(process,true,&status);
    SDL_DestroyProcess(process);
    return status==0;
}

static int flatpak_sources(void){
    const char *args[]={"flatpak","update","--appstream","--noninteractive",flatpak_scope_option("UpdateScope"),NULL};
    return pacman_action_execute(args);
}

static int flatpak_all(void){
    const char *args[]={"flatpak","update","--noninteractive",flatpak_scope_option("UpdateScope"),NULL};
    return pacman_action_execute(args);
}

static int flatpak_action(package_t *pkg,const char *action){
    if(!pkg||!valid_part(pkg->meta_data)||!pkg->variant||strlen(pkg->variant)>=1024){
        return 0;
    }
    char variant[1024];
    strcpy(variant,pkg->variant);
    char *part=variant;
    char *scope=take_field(&part,'/');
    char *remote=take_field(&part,'/');
    char *arch=take_field(&part,'/');
    if((strcmp(scope,"user")&&strcmp(scope,"system"))||!valid_part(remote)||
       !valid_part(arch)||!valid_part(part)){
        return 0;
    }
    char ref[1536];
    int n=snprintf(ref,sizeof(ref),"app/%s/%s/%s",pkg->meta_data,arch,part);
    if(n<0||(size_t)n>=sizeof(ref)){
        return 0;
    }
    const char *args[]={"flatpak",action,strcmp(scope,"user")==0?"--user":"--system",
        "--app","--noninteractive","--",ref,NULL,NULL};
    if(strcmp(action,"install")==0){
        if(!strcmp(remote,"flathub")){
            int result=flatpak_ensure_remote(args[2]);
            if(result!=1){
                return result;
            }
        }
        args[6]=remote;
        args[7]=ref;
    }
    return pacman_action_execute(args);
}

/* Flatpak 是可选依赖。GObject 类型注册后需保留库，避免重复加载时类型失效。 */
static char *flatpak_bundle_info(const char *path,char **ref,char **commit){
    static SDL_SharedObject *library;
    size_t len=strlen(path);
    if(len<=8||strcmp(path+len-8,".flatpak")){
        return NULL;
    }
    if(!library){
        library=SDL_LoadObject("libflatpak.so.0");
    }
    if(!library){
        return NULL;
    }
    void *(*new_file)(const char *)=(void *(*)(const char *))SDL_LoadFunction(library,"g_file_new_for_path");
    void *(*new_bundle)(void *,void *)=(void *(*)(void *,void *))SDL_LoadFunction(library,"flatpak_bundle_ref_new");
    const char *(*get_name)(void *)=(const char *(*)(void *))SDL_LoadFunction(library,"flatpak_ref_get_name");
    void (*unref)(void *)=(void (*)(void *))SDL_LoadFunction(library,"g_object_unref");
    if(!new_file||!new_bundle||!get_name||!unref){
        return NULL;
    }
    void *file=new_file(path);
    if(!file){
        return NULL;
    }
    void *bundle=new_bundle(file,NULL);
    unref(file);
    if(!bundle){
        return NULL;
    }
    const char *id=get_name(bundle);
    char *name=id?SDL_strdup(id):NULL;
    if(ref&&commit){
        const char *(*format)(void *)=(const char *(*)(void *))SDL_LoadFunction(library,"flatpak_ref_format_ref_cached");
        const char *(*revision)(void *)=(const char *(*)(void *))SDL_LoadFunction(library,"flatpak_ref_get_commit");
        if(format&&revision&&format(bundle)&&revision(bundle)){
            *ref=SDL_strdup(format(bundle));
            *commit=SDL_strdup(revision(bundle));
        }
    }
    unref(bundle);
    return name;
}

static char *flatpak_inspect_file(const char *path){
    return flatpak_bundle_info(path,NULL,NULL);
}

static int flatpak_install_file(const char *path){
    const char *args[]={"flatpak","install","--user","--bundle","--noninteractive","--no-related","--",path,NULL};
    if(getenv("PACMAN_GUI_DRY_RUN")||pacman_action_execute(args)){
        return 1;
    }

    /* 重复导入同一构建时 Flatpak 返回失败。只在完整引用和提交均匹配时视作已完成。 */
    char *ref=NULL,*commit=NULL;
    char *name=flatpak_bundle_info(path,&ref,&commit);
    int installed=0;
    if(name&&ref&&commit){
        SDL_AtomicInt stop={0};
        const char *query[]={"flatpak","info","--user","--show-commit","--",ref,NULL};
        char *current=pacman_read_command(query,&stop);
        if(current){
            current[strcspn(current,"\r\n")]=0;
            installed=!strcmp(current,commit);
            free(current);
        }
    }
    SDL_free(name);
    SDL_free(ref);
    SDL_free(commit);
    return installed;
}

static int flatpak_install(package_t *pkg){
    return flatpak_action(pkg,"install");
}

static int flatpak_update(package_t *pkg){
    return flatpak_action(pkg,"update");
}

static int flatpak_remove(package_t *pkg){
    return flatpak_action(pkg,"uninstall");
}

/* 详情页不借用搜索注册表中的字符串，刷新或重新搜索时仍可使用。 */
typedef struct {
    layout_t l;
    layout_tab_t *scroll;
    char *name,*id,*variant,*version,*description,*fields;
    draft_texture_t *icon,*preview;
    float inset;
    SDL_Thread *thread;
    SDL_AtomicInt done,stop;
    float width,scale;
    int installed;
}flatpak_page_t;

static int SDLCALL flathub_load(void *data){
    flatpak_page_t *page=data;
    const char *args[]={"/usr/bin/python3","-I","-c",package_helper,"flathub",page->id,NULL};
    page->fields=pacman_read_command(args,&page->stop);
    SDL_SetAtomicInt(&page->done,1);
    return 0;
}

static void flatpak_scope(flatpak_page_t *page,const char *scope){
    const char *suffix=strchr(page->variant,'/');
    char variant[1024];
    if(!suffix||snprintf(variant,sizeof(variant),"%s%s",scope,suffix)>=(int)sizeof(variant)){
        return;
    }
    package_t pkg={.from=&flatpak,.name=page->name,.variant=variant,.meta_data=page->id,.version=page->version};
    package_t *installed=pacman_installed_ready()?
        pacman_installed_find_variant(&flatpak,page->name,page->id,variant):NULL;
    if(!pacman_action_start(installed?installed:&pkg,installed?PACMAN_ACTION_UPDATE:PACMAN_ACTION_INSTALL)){
        sdlgui_message_fmt(_("Cannot start package operation"));
    }
}

static void flatpak_system_click(int status,void *data){
    if(status==BUTTON_STATUS_TRIGGER){
        flatpak_scope(data,"system");
    }
}

static void flatpak_user_click(int status,void *data){
    if(status==BUTTON_STATUS_TRIGGER){
        flatpak_scope(data,"user");
    }
}

static void flathub_open(int status,void *data){
    if(status==BUTTON_STATUS_TRIGGER){
        flatpak_page_t *page=data;
        char url[1200];
        snprintf(url,sizeof(url),"https://flathub.org/apps/%s",page->id);
        SDL_OpenURL(url);
    }
}

typedef struct {
    layout_t l;
    draft_texture_t *texture; /* 由详情页持有 */
}flatpak_picture_t;

static int picture_event(void *p,layout_event_t ev,...){
    flatpak_picture_t *pic=p;
    if(ev==LAYOUT_EV_UPDATE){
        layout_update(p);
        return 0;
    }
    if(ev==LAYOUT_EV_DRAW){
        draft_texture_t image=*pic->texture;
        image.owns_texture=0;
        image.x=pic->l.x;
        image.y=pic->l.y;
        image.width=pic->l.width;
        image.height=pic->l.height;
        draft_draw_texture(&image);
        return 0;
    }
    return LAYOUT_EVENT_UNHANDLED;
}

static float picture_add(flatpak_page_t *page,draft_texture_t *texture,float x,float y,float width){
    if(!texture||width<=0){
        return 0;
    }
    float height=width*texture->height/texture->width;
    flatpak_picture_t *pic=layout_create(sizeof(*pic),&page->scroll->to_draw,width,height,
        picture_event,ALIGN_POS(ALIGN_START,ALIGN_START,x,y),ALIGN_SIZE_FIXED);
    if(!pic){
        return 0;
    }
    pic->texture=texture;
    return height;
}

/* 图片附在文本末尾，解码就地完成。渲染器资源只在主线程创建和销毁。 */
static draft_texture_t *picture_decode(char *hex){
    if(!hex){
        return NULL;
    }
    size_t length=strlen(hex);
    if(!length||length%2||length>4194304){
        return NULL;
    }
    for(size_t i=0;i<length;i+=2){
        int hi=hex[i]>='a'?hex[i]-'a'+10:hex[i]-'0';
        int lo=hex[i+1]>='a'?hex[i+1]-'a'+10:hex[i+1]-'0';
        if(hi<0||lo<0||hi>15||lo>15){
            return NULL;
        }
        hex[i/2]=(char)(hi*16+lo);
    }
    /* 远程图片只接受 PNG，避免通用解码器加载其他格式。 */
    if(length<16||memcmp(hex,"\x89PNG\r\n\x1a\n",8)!=0){
        return NULL;
    }
    return draft_texture_from_memory(ALIGN_POS_FREE,ALIGN_SIZE_FIXED,hex,length/2,0,0);
}

static void flatpak_media(flatpak_page_t *page){
    char *line=page->fields;
    while(line&&*line){
        if(!strncmp(line,"icon\t",5)||!strncmp(line,"preview\t",8)){
            char *media=line;
            if(line!=page->fields){
                line[-1]=0;
            }
            while(media&&*media){
                char *value=take_field(&media,'\n');
                char *key=take_field(&value,'\t');
                if(!strcmp(key,"icon")){
                    page->icon=picture_decode(value);
                }else if(!strcmp(key,"preview")){
                    page->preview=picture_decode(value);
                }
            }
            if(line==page->fields){
                *line=0;
            }
            break;
        }
        line=strchr(line,'\n');
        if(line){
            line++;
        }
    }
}

static float flatpak_text(flatpak_page_t *page,float y,const char *text,theme_text_t style){
    TTF_Font *font=theme_obtain_font(theme_get_font(style),theme_get_text_size(style));
    if(font&&!TTF_FontHasGlyph(font,0x4e2d)){
        TTF_Font *fallback=theme_obtain_font("Noto Sans CJK SC",theme_get_text_size(style));
        if(fallback&&fallback!=font&&TTF_FontHasGlyph(fallback,0x4e2d)){
            TTF_AddFallbackFont(font,fallback);
        }
    }
    float width=page->width-48-page->inset;
    int w,h;
    if(!font||!text||!*text||width<1||
        !TTF_GetStringSizeWrapped(font,text,0,(int)(width*page->scale),&w,&h)){
        return y;
    }
    float height=SDL_ceilf(h/page->scale)+4;
    layout_label_t *label=layout_label_create(
        &page->scroll->to_draw,width,height,ALIGN_POS(ALIGN_START,ALIGN_START,24+page->inset,y),
        ALIGN_SIZE_FIXED,ALIGN_POS_TOP_LEFT,font,text,theme_get_text_color(style)
    );
    package_detail_text(label);
    return y+height+6;
}

static void flatpak_build(flatpak_page_t *page){
    layout_tab_clear(page->scroll);
    if(page->icon&&page->width>=325){
        picture_add(page,page->icon,24,12,72);
        page->inset=88;
    }
    float y=flatpak_text(page,12,page->id,TEXT_TITLE);
    y=flatpak_text(page,y,page->variant,TEXT_SUBTITLE);
    y=flatpak_text(page,y,page->version,TEXT_CONTEXT);
    page->inset=0;
    y=SDL_max(100.0f,y);
    const char *user=getenv("USER");
    char label[256];
    snprintf(label,sizeof(label),page->installed&1?_("Update for %s"):_("Install for %s"),
        user&&*user?user:_("current user"));
    float width=SDL_min(210.0f,page->width-48);
    widget_button_create(&page->scroll->to_draw,110,ALIGN_POS(ALIGN_START,ALIGN_START,24,y),
        ALIGN_SIZE_FIXED,page->installed&2?_("Update"):_("Install"),flatpak_system_click,page);
    float x=144;
    if(page->width<width+168){
        x=24;
        y+=42;
    }
    widget_button_create(&page->scroll->to_draw,width,ALIGN_POS(ALIGN_START,ALIGN_START,x,y),
        ALIGN_SIZE_FIXED,label,flatpak_user_click,page);
    y+=50;
    int wide=page->width>=570;
    widget_button_create(&page->scroll->to_draw,175,ALIGN_POS(ALIGN_START,ALIGN_START,wide?366:24,wide?y-50:y),
        ALIGN_SIZE_FIXED,_("View on Flathub"),flathub_open,page);
    y=flatpak_text(page,wide?y:y+52,page->description,TEXT_SUBTITLE);
    if(page->preview){
        float w=SDL_min(550.0f,page->width-48);
        y+=picture_add(page,page->preview,(page->width-w)/2,y,w)+12;
    }
    if(page->thread||!page->fields){
        flatpak_text(page,y,page->thread?_("Loading package information…"):
            _("Additional package information unavailable"),TEXT_CONTEXT);
        return;
    }
    const struct {const char *key,*label;} titles[]={
        {"permission",_("Sandbox permissions")},{"name",_("Application")},{"developer_name",_("Developer")},{"summary",_("Summary")},
        {"contributors",_("Contributors")},{"project_license",_("License")},{"runtime",_("Runtime")},{"description",_("Description")},
        {"homepage",_("Homepage")},{"release",_("Release")},{"changes",_("Changes")},
        {"download_size",_("Download size")},{"installed_size",_("Installed size")},
        {"arches",_("Architecture")},{"branch",_("Branch")},{"categories",_("Categories")}
    };
    char *copy=strdup(page->fields),*cursor=copy;
    while(cursor&&*cursor){
        char *line=take_field(&cursor,'\n');
        char *key=take_field(&line,'\t');
        for(size_t i=0;line&&i<SDL_arraysize(titles);i++){
            if(!strcmp(key,titles[i].key)){
                y=flatpak_text(page,y+6,titles[i].label,TEXT_SUBTITLE);
                y=flatpak_text(page,y,line,TEXT_CONTEXT);
                break;
            }
        }
    }
    free(copy);
}

static int flatpak_page_event(void *p,layout_event_t ev,...){
    flatpak_page_t *page=p;
    if(ev==LAYOUT_EV_CLEAR){
        if(page->thread){
            SDL_SetAtomicInt(&page->stop,1);
            SDL_WaitThread(page->thread,NULL);
        }
        free(page->name);
        free(page->variant);
        free(page->id);
        free(page->version);
        free(page->description);
        draft_texture_clear(page->icon);
        free(page->icon);
        draft_texture_clear(page->preview);
        free(page->preview);
        free(page->fields);
        return 0;
    }
    if(ev!=LAYOUT_EV_UPDATE){
        return LAYOUT_EVENT_UNHANDLED;
    }
    layout_update(p);
    int ready=page->thread&&SDL_GetAtomicInt(&page->done);
    if(ready){
        SDL_WaitThread(page->thread,NULL);
        page->thread=NULL;
        flatpak_media(page);
    }
    int installed=page->installed;
    if(pacman_installed_ready()){
        installed=0;
        for(size_t i=0;i<2;i++){
            char variant[1024];
            snprintf(variant,sizeof(variant),"%s%s",scopes[i]+2,strchr(page->variant,'/'));
            if(pacman_installed_find_variant(&flatpak,page->name,page->id,variant)){
                installed|=1<<i;
            }
        }
    }
    if(ready||page->width!=page->l.width||page->scale!=sdlgui_get_scale()||installed!=page->installed){
        page->installed=installed;
        page->width=page->l.width;
        page->scale=sdlgui_get_scale();
        float offset=page->scroll->now;
        flatpak_build(page);
        page->scroll->now=offset;
    }
    return 0;
}

static layout_t *flatpak_details(package_t *pkg){
    const char *remote=pkg&&pkg->variant?strchr(pkg->variant,'/'):NULL;
    if(!remote||strncmp(remote,"/flathub/",9)||!valid_part(pkg->meta_data)){
        return NULL;
    }
    flatpak_page_t *page=layout_create(sizeof(*page),NULL,1,1,flatpak_page_event,
        ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL);
    if(!page){
        return NULL;
    }
    page->name=strdup(pkg->name);
    page->id=strdup(pkg->meta_data);
    page->variant=strdup(pkg->variant);
    page->version=strdup(pkg->version?pkg->version:"-");
    page->description=pkg->description?strdup(pkg->description):NULL;
    page->scroll=layout_tab_create(page,1,1,ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL,0.0,NULL);
    if(!page->name||!page->id||!page->variant||!page->scroll){
        layout_delete(&page->l);
        return NULL;
    }
    page->thread=SDL_CreateThread(flathub_load,"flathub-info",page);
    return &page->l;
}

static pacman_t flatpak={
    .create_description=flatpak_details,
    .init_settings=init_ui_flatpak_settings,
    .settings_title="Flatpak settings",
    .inspect_file=flatpak_inspect_file,.install_file=flatpak_install_file,
    .name="flatpak",.update=flatpak_sources,.update_all=flatpak_all,.official=1,.update_only=1,.list_installed=flatpak_list,
    .query_installed=flatpak_query,.search=flatpak_search,.check_updates=flatpak_updates,.install_package=flatpak_install,
    .update_package=flatpak_update,.uninstall_package=flatpak_remove
};

pacman_t *pacman_flatpak(void){
    return &flatpak;
}
#endif
