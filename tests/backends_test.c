#undef NDEBUG
#include <assert.h>
#include <string.h>
#include "pacman.h"

void pacman_register_windows(void);

static void check_readonly(const char *backend,const char *name){
    pacman_t *from=pacman_backend_find((char *)backend);
    assert(from&&!from->official&&!from->install_package&&!from->update_package&&!from->uninstall_package);
    package_t *pkg=pacman_installed_find(from,name);
    assert(pkg&&pkg->stat==PKG_STAT_INSTALLED);
    assert(!pacman_action_start(pkg,PACMAN_ACTION_UNINSTALL));
}

static void run_action(package_t *pkg,pacman_action_t action){
    assert(pacman_action_start(pkg,action));
    Uint64 start=SDL_GetTicks();
    while(!pacman_action_poll()){
        assert(SDL_GetTicks()-start<5000);
        SDL_Delay(1);
    }
}

int main(void){
    assert(SDL_Init(0));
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
    pacman_quit_all();
    SDL_Quit();
    return 0;
}
