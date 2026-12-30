#undef NDEBUG
#include <assert.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_filesystem.h>
#include <stdio.h>
#include <string.h>
#include "pacman.h"
#include "pacman_homebrew.h"
#include "pacman_linux.h"
#ifdef HAVE_LIBALPM
#include "pacman_alpm.h"
#include "pacman_sources.h"
#endif
#include <stdlib.h>
#include "init.h"
#include "vwindow.h"

void pacman_register_windows(void);

static void check_registry_memory(void){
    pacman_t a={.name="test-a"},b={.name="test-b"};
    char name[]="original",license[]="MIT",id[]="test-id";
    char *licenses[]={license,NULL};
    package_t pkg={
        .from=&a,.name=name,.version="1",.licenses=licenses,
        .meta_data=id,.owns_meta_data=1,.new_version="2"
    };
    assert(pkg_add_borrowed(&pkg));
    package_t *first=pacman_installed_find(&a,"original");
    assert(first&&first->name!=name&&first->licenses[0]!=license&&first->meta_data!=id);
    pkg_available_add_borrowed(&pkg);
    package_t *result=pacman_available_at(0);
    assert(result&&result!=first&&result->name!=first->name);
    name[0]=license[0]=id[0]='X';
    assert(!strcmp(first->licenses[0],"MIT")&&!strcmp(first->meta_data,"test-id"));
    assert(!strcmp(result->name,"original")&&!strcmp(result->new_version,"2"));
    char key[32];
    pkg.name=key;
    for(int i=0;i<512;i++){
        SDL_snprintf(key,sizeof(key),"pkg-%03d",i);
        assert(pkg_add_borrowed(&pkg));
    }
    assert(pacman_installed_find(&a,"original")==first);
    pkg.from=&b;
    assert(pkg_add_borrowed(&pkg));
    package_t *remaining=pacman_installed_find(&b,key);
    assert(remaining);
    pkg_del(first);
    assert(!pacman_installed_find(&a,"original"));
    pkg_del_from(&a);
    assert(pacman_package_count()==1&&!strcmp(remaining->name,key));
    pacman_clear_installed();
    assert(!strcmp(result->version,"1"));
    pacman_available_clear();
}

static void check_readonly(const char *backend,const char *name){
    pacman_t *from=pacman_backend_find((char *)backend);
    assert(from&&!from->official&&!from->install_package&&!from->update_package&&!from->uninstall_package);
    package_t *pkg=pacman_installed_find(from,name);
    assert(pkg&&pkg->stat==PKG_STAT_INSTALLED);
    assert(!pacman_action_start(pkg,PACMAN_ACTION_UNINSTALL));
}

static layout_t *installed_page;

static void run_action(package_t *pkg,pacman_action_t action){
    size_t count=installed_page->son_size;
    assert(pacman_action_start(pkg,action));
    package_t *pin=NULL;
    assert((pacman_action_pin(&pin)!=0)==(action!=PACMAN_ACTION_UNINSTALL));
    assert(pacman_action_matches(pkg));
    if(pin){
        assert(pin!=pkg&&pin->name!=pkg->name&&!strcmp(pin->name,pkg->name));
    }
    sdlgui_render_frame();
    assert(installed_page->son_size==count+(pin!=NULL));
    Uint64 start=SDL_GetTicks();
    while(!pacman_action_poll()){
        assert(SDL_GetTicks()-start<5000);
        SDL_Delay(1);
    }
    sdlgui_render_frame();
    assert(installed_page->son_size==count&&!pacman_action_pin(NULL));
}

/* 控制后台输出的阶段，避免依赖线程调度或真实网络速度。 */
static SDL_AtomicInt stage;

static int test_update(package_t *pkg){
    (void)pkg;
    while(SDL_GetAtomicInt(&stage)==0){
        SDL_Delay(1);
    }
    pacman_action_output("fetch 3",7);
    pacman_action_output("7.5%\r",5);
    while(SDL_GetAtomicInt(&stage)==1){
        SDL_Delay(1);
    }
    pacman_action_output("100%\r",5);
    return PACMAN_CANCELLED;
}

static void wait_progress(int value){
    Uint64 start=SDL_GetTicks();
    while(pacman_action_progress()!=value){
        assert(SDL_GetTicks()-start<5000);
        SDL_Delay(1);
    }
    sdlgui_render_frame();
}

static void check_drop_layer(const layout_t *root,int active){
    size_t layers=root->son_size;
    SDL_Event drop={.drop={.type=SDL_EVENT_DROP_BEGIN}};
    if(!init_ui_handle_event(&drop)){
        sdlgui_handle_event(&drop);
    }
    assert(root->son_size==layers+active);
    drop.type=SDL_EVENT_DROP_POSITION;
    if(!init_ui_handle_event(&drop)){
        sdlgui_handle_event(&drop);
    }
    assert(root->son_size==layers+active);
    drop.type=SDL_EVENT_DROP_COMPLETE;
    if(!init_ui_handle_event(&drop)){
        sdlgui_handle_event(&drop);
    }
    assert(root->son_size==layers);
}

static char *inspect_drop(const char *path){
    assert(!strcmp(path,getenv("TEST_INVALID")));
    return SDL_strdup("DropTest");
}

static vwindow_message_box_t *open_drop_prompt(pacman_t *backend){
    char *(*inspect)(const char *)=backend->inspect_file;
    backend->inspect_file=inspect_drop;
    char *path=SDL_strdup(getenv("TEST_INVALID"));
    SDL_Event drop={.drop={.type=SDL_EVENT_DROP_FILE,.data=path}};
    if(!init_ui_handle_event(&drop)){
        sdlgui_handle_event(&drop);
    }
    SDL_free(path);
    backend->inspect_file=inspect;
    layout_window_t *window=sdlgui_window_main();
    assert(sdlgui_window_current()==window&&!pacman_action_busy());
    vwindow_message_box_t *box=window->window_mode==LAYOUT_WINDOW_WIDE?
        (vwindow_message_box_t *)window->next:(vwindow_message_box_t *)window->l.overlay;
    assert(box&&box->confirm&&box->cancel&&strstr(box->message->text.context,"DropTest"));
    return box;
}

static void check_drop_prompt(pacman_t *backend){
    layout_window_t *window=sdlgui_window_main();
    window->forced_window_mode=LAYOUT_WINDOW_NARROW;
    layout_root_resize(900,680);
    vwindow_message_box_t *box=open_drop_prompt(backend);
    assert(vwindow_is_embedded(&box->l));
    box->cancel->callback(BUTTON_STATUS_TRIGGER,box->cancel->data);
    sdlgui_render_frame();
    sdlgui_render_frame();
    assert(!pacman_action_busy()&&!window->l.overlay);

    window->forced_window_mode=LAYOUT_WINDOW_AUTO;
    layout_root_resize(900,680);
    box=open_drop_prompt(backend);
    assert(!vwindow_is_embedded(&box->l));
    vwindow_close(&box->l);
    sdlgui_render_frame();
    assert(!window->next&&!pacman_action_busy());

    box=open_drop_prompt(backend);
    box->confirm->callback(BUTTON_STATUS_TRIGGER,box->confirm->data);
    assert(pacman_action_busy());
}

static void check_progress(package_t *user,package_t *system){
    assert(init_ui("assets/icon.svg")&&init_ui_begin_refresh_packages());
    const layout_t *root=layout_root_get();
    widget_sidebar_t *sidebar=NULL;
    for(size_t i=0;i<root->son_size;i++){
        if(layout_is(root->sons[i],WIDGET_SIDEBAR)){
            sidebar=(widget_sidebar_t *)root->sons[i];
            break;
        }
    }
    assert(sidebar!=NULL);
    widget_tabs_t *tabs=widget_sidebar_get_tabs(sidebar);
    assert(tabs->pages[1]->son_size==0&&tabs->pages[2]->son_size==0&&tabs->pages[3]->son_size==0);
    check_drop_layer(root,1);
    widget_tabs_select(tabs,1);
    sdlgui_render_frame();
    check_drop_layer(root,1);
    assert(tabs->pages[1]->son_size==1);
    layout_t *page=tabs->pages[1]->sons[0];
    layout_vlist_t *list=(layout_vlist_t *)page->sons[0];
    size_t children=page->son_size;
    size_t rows=list->count;
    assert(rows==pacman_package_count());

    pacman_t *backend=user->from;
    /* 本地 Flatpak 没有连续进度，显示安装状态并保持进度条隐藏。 */
    check_drop_prompt(backend);
    sdlgui_render_frame();
    assert(page->son_size==children+1);
    layout_t *bundle=page->sons[children];
    widget_progress_t *progress=(widget_progress_t *)bundle->sons[bundle->son_size-2];
    assert(layout_is(progress,WIDGET_PROGRESS)&&!progress->busy&&!progress->l.enable);
    assert(bundle->sons[bundle->son_size-1]->enable);
    Uint64 begin=SDL_GetTicks();
    while(!pacman_action_poll()){
        assert(SDL_GetTicks()-begin<5000);
        SDL_Delay(1);
    }
    sdlgui_render_frame();
    assert(page->son_size==children);
    int (*update)(package_t *)=backend->update_package;
    backend->update_package=test_update;
    assert(pacman_action_start(user,PACMAN_ACTION_UPDATE));
    assert(pacman_action_matches(user)&&!pacman_action_matches(system));
    wait_progress(-1);
    assert(page->son_size==children+1&&list->count==rows-1);
    layout_t *pin=page->sons[children];
    assert(pin->y+pin->height==list->l.y&&pin->width>0);
    widget_progress_t *bar=(widget_progress_t *)pin->sons[pin->son_size-2];
    assert(bar->l.enable&&bar->l.animating&&bar->busy);
    SDL_SetAtomicInt(&stage,1);
    wait_progress(37);
    assert(!bar->busy&&widget_progress_get_value(bar)==0.37f);
    SDL_SetAtomicInt(&stage,2);
    wait_progress(100);
    assert(bar->busy&&bar->l.animating);
    Uint64 start=SDL_GetTicks();
    while(pacman_action_busy()){
        assert(!pacman_action_poll());
        assert(SDL_GetTicks()-start<5000);
        SDL_Delay(1);
    }
    backend->update_package=update;
    sdlgui_render_frame();
    assert(page->son_size==children&&list->count==rows);

    widget_tabs_select(tabs,2);
    sdlgui_render_frame();
    check_drop_layer(root,0);
    layout_list_t *managers=(layout_list_t *)tabs->pages[2]->sons[0]->sons[0];
    assert(managers->sons.size==1);
    layout_t *manager=managers->sons.arr[0];
    size_t count=manager->son_size;
    assert(pacman_maintenance_start(backend,0));
    wait_progress(42);
    assert(manager->son_size==count+2);
    bar=(widget_progress_t *)manager->sons[count];
    assert(!bar->busy&&bar->l.enable&&!manager->sons[1]->enable);
    assert(widget_progress_get_value(bar)==0.42f);
    start=SDL_GetTicks();
    while(!pacman_action_poll()){
        assert(SDL_GetTicks()-start<5000);
        SDL_Delay(1);
    }
    sdlgui_render_frame();
    assert(!bar->l.enable&&manager->sons[1]->enable);
    widget_tabs_select(tabs,1);
    sdlgui_render_frame();
    widget_tabs_select(tabs,3);
    sdlgui_render_frame();
    check_drop_layer(root,0);
    assert(tabs->pages[1]->suspended&&!tabs->pages[1]->active&&!tabs->pages[1]->enable);
    assert(!tabs->pages[3]->suspended&&tabs->pages[3]->active&&tabs->pages[3]->enable);
    init_ui_release_idle_pages(SDL_GetTicks());
    assert(tabs->pages[1]->son_size==1);
    init_ui_release_idle_pages(SDL_GetTicks()+61000);
    assert(tabs->pages[3]->son_size==1);
    assert(!tabs->pages[0]->son_size&&!tabs->pages[1]->son_size&&!tabs->pages[2]->son_size);
    assert(init_ui_begin_refresh_packages());
    widget_tabs_select(tabs,1);
    sdlgui_render_frame();
    assert(!tabs->pages[1]->suspended&&tabs->pages[1]->active&&tabs->pages[1]->enable);
    installed_page=tabs->pages[1]->sons[0];
    assert(((layout_vlist_t *)installed_page->sons[0])->count==rows);
}

static layout_t *test_settings_create(void){
    layout_t *page=layout_create(sizeof(*page),NULL,1,1,NULL,ALIGN_POS_FREE,ALIGN_SIZE_FIXED);
    assert(page);
    page->name="test-settings";
    return page;
}

/* 只有设置回调的后端也应能从卡片打开页面，无需登记名称。 */
static void check_settings_callback(void){
    pacman_t backend={.name="test-manager"};
    assert(!layout_manager_create(&backend,backend.name,NULL,NULL));
    backend.init_settings=test_settings_create;
    layout_rect_t *card=layout_manager_create(&backend,backend.name,NULL,NULL);
    layout_t *root=(layout_t *)layout_root_get();
    assert(card&&layout_attach(&card->l,root));
    layout_button_t *open=NULL;
    for(size_t i=0;i<card->l.son_size;i++){
        if(layout_is(card->l.sons[i],LAYOUT_BUTTON)){
            open=(layout_button_t *)card->l.sons[i];
        }
    }
    assert(open&&open->callback);
    open->callback(BUTTON_STATUS_TRIGGER,open->data);
    layout_t *tab=root->overlay;
    assert(tab&&layout_find(tab,"test-settings"));
    layout_detach(tab);
    layout_delete(tab);
    layout_detach(&card->l);
    layout_delete(&card->l);
}

static void check_manager_settings(pacman_t *backend){
    assert(backend->init_settings&&backend->settings_title);
    layout_t *page=backend->init_settings();
    assert(page&&layout_attach(page,(layout_t *)layout_root_get()));
    page->width=900;
    page->height=600;
    sdlgui_render_frame();
    layout_list_t *list=NULL;
    widget_button_t *save=NULL;
    for(size_t i=0;i<page->son_size;i++){
        layout_t *child=page->sons[i];
        if(layout_is(child,WIDGET_BUTTON)){
            save=(widget_button_t *)child;
        }else if(layout_is(child,LAYOUT_LIST)){
            list=(layout_list_t *)child;
        }
    }
    assert(list&&save);
    if(!strcmp(backend->name,"homebrew")){
        widget_table_t *env=(widget_table_t *)list->sons.arr[0];
        assert(layout_is(env,WIDGET_TABLE)&&env->rows==6);
        assert(widget_table_set_cell(env,4,1,getenv("HOME")));
        assert(widget_table_set_cell(env,0,1,"https://test.invalid"));
        assert(widget_table_insert_row(env,6));
        assert(widget_table_set_cell(env,6,0,"PACMAN_TEST_VALUE"));
        assert(widget_table_set_cell(env,6,1,"literal $(false) $HOME"));
        save->callback(BUTTON_STATUS_TRIGGER,save->data);
        pacman_t *brew=backend;
        assert(brew->init());
        brew->list_installed();
        assert(brew->update());
        assert(widget_table_set_cell(env,6,1,"second"));
        save->callback(BUTTON_STATUS_TRIGGER,save->data);
        assert(brew->update_all());
        brew->search("demo");
        assert(brew->check_updates());
        package_t pkg={.from=brew,.name="demo",.meta_data="cask"};
        assert(brew->install_package(&pkg));
        assert(brew->update_package(&pkg));
        assert(brew->uninstall_package(&pkg));
        assert(!getenv("PACMAN_TEST_VALUE"));
    }else{
        if(!strcmp(backend->name,"aur")){
            assert(list->sons.size==8);
            for(size_t i=4;i<=5;i++){
                widget_checkbox_t *check=(widget_checkbox_t *)list->sons.arr[i];
                assert(layout_is(check,WIDGET_CHECKBOX)&&!check->on);
                widget_checkbox_set(check,1);
            }
            widget_input_set_text((widget_input_t *)list->sons.arr[7],"37");
        }else{
            assert(list->sons.size==6);
            widget_selector_set_index((widget_selector_t *)list->sons.arr[3],1);
            widget_selector_set_index((widget_selector_t *)list->sons.arr[5],2);
        }
        save->callback(BUTTON_STATUS_TRIGGER,save->data);
    }
    layout_detach(page);
    layout_delete(page);
}

int main(void){
    sdlgui_init("test",900,680,NULL,NULL,"pacman-gui");
    if(getenv("PACMAN_TEST_MANAGERS")){
        check_settings_callback();
        check_manager_settings(pacman_homebrew());
        check_manager_settings(pacman_flatpak());
        assert(!pacman_flatpak()->inspect_file(getenv("TEST_INVALID")));
#ifdef HAVE_LIBALPM
        assert(pacman_alpm()->init_settings==init_ui_pacman_sources);
        check_manager_settings(pacman_aur());
        assert(!pacman_alpm()->inspect_file(getenv("TEST_INVALID")));
        char *name=pacman_alpm()->inspect_file(getenv("TEST_ARCHIVE"));
        assert(name&&!strcmp(name,"local-demo"));
        SDL_free(name);
#endif
    }
    check_registry_memory();
    assert(pacman_init_all()==3);
    pacman_list_installed_all();
    check_readonly("wine","Wine 示例");
    check_readonly("waydroid","org.example.Mobile");
    assert(!pacman_installed_find(pacman_backend_find("wine"),"Hidden"));

    pacman_t *flatpak=pacman_backend_find("flatpak");
    assert(flatpak);
    package_t *user=pacman_installed_find_variant(flatpak,"App","org.example.App","user/demo/x86_64/stable");
    package_t *system=pacman_installed_find_variant(flatpak,"App","org.example.App","system/demo/x86_64/stable");
    assert(user&&system&&user!=system);
    assert(user->update_available&&!system->update_available);
    assert(user->new_version&&strcmp(user->new_version,"2.0")==0);
    check_progress(user,system);
    pacman_search_all("New Tool");
    assert(pacman_available_count()==1);
    package_t *result=pacman_available_at(0);
    assert(strcmp(result->name,"New")==0);
    assert(strcmp(result->meta_data,"org.example.New")==0);
    run_action(result,PACMAN_ACTION_INSTALL);
    run_action(user,PACMAN_ACTION_UPDATE);
    run_action(system,PACMAN_ACTION_UNINSTALL);
    pacman_search_all("App");
    assert(pacman_available_count()==2);
    assert(strcmp(pacman_available_at(0)->name,"App")==0);
    assert(strcmp(pacman_available_at(1)->name,"App")==0);
    assert(strcmp(pacman_available_at(0)->meta_data,pacman_available_at(1)->meta_data)!=0);
    package_t app={.from=flatpak,.name="QQ",.meta_data="com.qq.QQ",
        .variant="system/flathub/x86_64/stable"};
    run_action(&app,PACMAN_ACTION_INSTALL);
    app.variant="user/flathub/x86_64/stable";
    run_action(&app,PACMAN_ACTION_INSTALL);

    pacman_register_windows();
    pacman_t *winget=pacman_backend_find("WinGet");
    pacman_t *msys=pacman_backend_find("MSYS2");
    assert(winget&&msys);
    msys->list_installed();
    package_t *tool=pacman_installed_find(msys,"bash");
    assert(tool&&!strcmp(tool->version,"5.2-1"));
    assert(!pacman_maintenance_start(pacman_backend_find("wine"),1));
    pacman_t *managers[]={flatpak,msys,winget};
    for(size_t i=0;i<SDL_arraysize(managers);i++){
        for(int all=0;all<=1;all++){
            assert(pacman_maintenance_start(managers[i],all));
            assert(!pacman_maintenance_start(managers[i],all));
            Uint64 start=SDL_GetTicks();
            while(!pacman_action_poll()){
                assert(SDL_GetTicks()-start<5000);
                SDL_Delay(1);
            }
        }
    }
    winget->list_installed();
    package_t *win=pacman_installed_find(winget,"示例 App");
    assert(win&&strcmp(win->meta_data,"Demo.App")==0);
    assert(!pacman_installed_find(winget,"Broken"));
    pacman_available_clear();
    winget->search("Demo Tool");
    assert(pacman_available_count()==1);
    run_action(pacman_available_at(0),PACMAN_ACTION_INSTALL);
    run_action(win,PACMAN_ACTION_UPDATE);
    run_action(win,PACMAN_ACTION_UNINSTALL);
    init_ui_save_state();
    char state_path[1024];
    snprintf(state_path,sizeof(state_path),"%s/.config/pacman-gui/state.toml",getenv("HOME"));
    char *state=SDL_LoadFile(state_path,NULL);
    assert(state&&strstr(state,"sidebar")&&strstr(state,"page")&&strstr(state,"backend_flatpak"));
    SDL_free(state);
    init_ui_stop_threads();
    sdlgui_quit();
    init_ui_quit();
    return 0;
}
