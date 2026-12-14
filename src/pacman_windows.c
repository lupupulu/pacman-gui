#if defined(_WIN32)||defined(TEST_WINGET)
#include <stdlib.h>
#include <string.h>
#include "pacman.h"
#include "sdlgui_i18n.h"

static pacman_t winget;

static char winget_exe[4096]="winget.exe";

#ifdef _WIN32
#include <windows.h>

static char *registry_string(HKEY key,const wchar_t *field){
    wchar_t value[1024];
    DWORD bytes=sizeof(value);
    if(RegGetValueW(key,NULL,field,RRF_RT_REG_SZ,NULL,value,&bytes)!=ERROR_SUCCESS||!value[0]){
        return NULL;
    }
    char text[4096];
    if(!WideCharToMultiByte(CP_UTF8,0,value,-1,text,sizeof(text),NULL,NULL)){
        return NULL;
    }
    return strdup(text);
}

/* 老版 Windows 10 未必有 WinGet。只读取卸载项，绝不直接执行注册表命令。 */
static void registry_list(HKEY hive,REGSAM view,const char *scope){
    HKEY entries;
    if(RegOpenKeyExW(hive,L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall",0,
        KEY_READ|view,&entries)!=ERROR_SUCCESS){
        return;
    }
    for(DWORD i=0;;i++){
        wchar_t key[256];
        DWORD length=SDL_arraysize(key);
        if(RegEnumKeyExW(entries,i,key,&length,NULL,NULL,NULL,NULL)!=ERROR_SUCCESS){
            break;
        }
        HKEY item;
        if(RegOpenKeyExW(entries,key,0,KEY_READ|view,&item)!=ERROR_SUCCESS){
            continue;
        }
        DWORD hidden=0,bytes=sizeof(hidden);
        RegGetValueW(item,NULL,L"SystemComponent",RRF_RT_REG_DWORD,NULL,&hidden,&bytes);
        char *name=hidden?NULL:registry_string(item,L"DisplayName");
        if(name){
            char *version=registry_string(item,L"DisplayVersion");
            char id[1024];
            if(WideCharToMultiByte(CP_UTF8,0,key,-1,id,sizeof(id),NULL,NULL)){
                package_t pkg={.from=&winget,.name=name,.version=version?version:strdup("-"),
                    .meta_data=strdup(id),.owns_meta_data=1,.variant=strdup(scope),
                    .stat=PKG_STAT_INSTALLED,.size=(unsigned long)-1};
                pkg_add(&pkg);
            }else{
                free(name);
                free(version);
            }
        }
        RegCloseKey(item);
    }
    RegCloseKey(entries);
}

static void windows_list(void){
    registry_list(HKEY_CURRENT_USER,0,"user");
    registry_list(HKEY_LOCAL_MACHINE,KEY_WOW64_64KEY,"system/x64");
    registry_list(HKEY_LOCAL_MACHINE,KEY_WOW64_32KEY,"system/x86");
}

static int windows_settings(package_t *pkg){
    (void)pkg;
    return SDL_OpenURL("ms-settings:appsfeatures")?PACMAN_DEFERRED:0;
}

static void windows_search(const char *keyword){
    package_t pkg={.from=&winget,.name=strdup(keyword),.version=strdup("Microsoft Store"),
        .stat=PKG_STAT_NULL,.size=(unsigned long)-1};
    pkg_available_add(&pkg);
}

static int windows_store(package_t *pkg){
    char url[1024]="ms-windows-store://search/?query=";
    size_t n=strlen(url);
    for(const unsigned char *s=(const unsigned char *)pkg->name;*s;s++){
        if(n+4>sizeof(url)){
            return 0;
        }
        SDL_snprintf(url+n,4,"%%%02X",*s);
        n+=3;
    }
    return SDL_OpenURL(url)?PACMAN_DEFERRED:0;
}
#endif

static int winget_init(void){
#ifdef _WIN32
    /* 从用户的应用执行别名启动，避免在当前工作目录中查找同名程序。 */
    const char *root=SDL_getenv("LOCALAPPDATA");
    if(!root||SDL_snprintf(winget_exe,sizeof(winget_exe),"%s\\Microsoft\\WindowsApps\\winget.exe",root)>=(int)sizeof(winget_exe)){
        return 0;
    }
    wchar_t alias[4096];
    if(!MultiByteToWideChar(CP_UTF8,0,winget_exe,-1,alias,SDL_arraysize(alias))||
        GetFileAttributesW(alias)==INVALID_FILE_ATTRIBUTES){
        winget.name="Windows";
        winget.list_installed=windows_list;
        winget.search=windows_search;
        winget.install_package=windows_store;
        winget.update_package=windows_store;
        winget.uninstall_package=windows_settings;
    }
#endif
    return 1;
}

/* WinGet 的标题随语言改变。从表头推断列宽，拒绝被省略的 ID。 */
static int cell_width(Uint32 c){
    return (c>=0x1100&&c<=0x115f)||(c>=0x2e80&&c<=0xa4cf)||
        (c>=0xac00&&c<=0xd7a3)||(c>=0xf900&&c<=0xfaff)||
        (c>=0xff01&&c<=0xff60)||c>=0x1f300?2:1;
}

static char *column(char *line,int offset){
    const char *p=line;
    while(*p&&offset>0){
        offset-=cell_width(SDL_StepUTF8(&p,NULL));
    }
    return (char *)p;
}

static int winget_id(const char *id){
    return id&&*id&&*id!='-'&&!strstr(id,"…")&&!strstr(id,"...")&&!strpbrk(id," \t\r\n");
}

static void winget_rows(char *text,int installed){
    char *save=NULL,*header=NULL;
    int id_column=0,version_column=0;
    for(char *line=SDL_strtok_r(text,"\r\n",&save);line;line=SDL_strtok_r(NULL,"\r\n",&save)){
        if(!version_column){
            if(strncmp(line,"--------",8)!=0||!header){
                header=line;
                continue;
            }
            const char *p=header;
            int width=0;
            while(*p){
                Uint32 c=SDL_StepUTF8(&p,NULL);
                width+=cell_width(c);
                if(c==' '&&*p!=' '&&*p){
                    if(!id_column){
                        id_column=width;
                    }else{
                        version_column=width;
                        break;
                    }
                }
            }
            continue;
        }
        char *id=column(line,id_column);
        char *version=column(line,version_column);
        if(id==line||version<=id||!*version||id[-1]!=' '||version[-1]!=' '){
            continue;
        }
        char *end=id;
        while(end>line&&end[-1]==' '){
            *--end=0;
        }
        end=version;
        while(end>id&&end[-1]==' '){
            *--end=0;
        }
        version[strcspn(version," \t")]=0;
        if(!*line||!*version||!winget_id(id)){
            continue;
        }
        package_t pkg={
            .from=&winget,.name=strdup(line),.version=strdup(version),.description=strdup(id),
            .meta_data=strdup(id),.owns_meta_data=1,.size=(unsigned long)-1,
            .stat=installed?PKG_STAT_INSTALLED:PKG_STAT_NULL
        };
        if(installed){
            pkg_add(&pkg);
        }else{
            pkg_available_add(&pkg);
        }
    }
}

static void winget_query(const char *keyword){
    const char *args[]={winget_exe,keyword?"search":"list","--disable-interactivity",
        "--source","winget",keyword?"--query":NULL,keyword,NULL};
    SDL_AtomicInt stop={0};
    char *text=pacman_read_command(args,keyword?NULL:&stop);
    if(text){
        winget_rows(text,!keyword);
        free(text);
    }else{
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,_("WinGet query failed: %s"),SDL_GetError());
    }
}

static void winget_list(void){
    winget_query(NULL);
}

static int winget_action(package_t *pkg,const char *operation){
    if(!winget_id(pkg->meta_data)){
        return 0;
    }
    const char *args[]={winget_exe,operation,"--id",pkg->meta_data,"--exact",
        "--source","winget","--disable-interactivity","--interactive",NULL};
    SDL_Process *process=SDL_CreateProcess(args,false);
    if(!process){
        return 0;
    }
    int status=-1;
    SDL_WaitProcess(process,true,&status);
    SDL_DestroyProcess(process);
    return status==0;
}

static int winget_install(package_t *pkg){
    return winget_action(pkg,"install");
}

static int winget_update(package_t *pkg){
    return winget_action(pkg,"upgrade");
}

static int winget_remove(package_t *pkg){
    return winget_action(pkg,"uninstall");
}

static pacman_t winget={
    .name="WinGet",.init=winget_init,.official=1,.update_only=1,.list_installed=winget_list,
    .search=winget_query,.install_package=winget_install,.update_package=winget_update,
    .uninstall_package=winget_remove
};

pacman_t *pacman_native(void){
    return &winget;
}
#endif
