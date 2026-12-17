#if defined(_WIN32)||defined(TEST_WINGET)
#include <stdlib.h>
#include <string.h>
#include "pacman.h"
#include "sdlgui_i18n.h"

static pacman_t winget,msys2;
static char msys_exe[4096];

static char winget_exe[4096]="winget.exe";

#ifdef _WIN32
#include <windows.h>
static pacman_t registry;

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

/* 独立枚举卸载项，不执行注册表中的命令。 */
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
                package_t pkg={.from=&registry,.name=name,.version=version?version:strdup("-"),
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
    package_t pkg={.from=&registry,.name=strdup(keyword),.version=strdup("Microsoft Store"),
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

static int windows_execute(const char *const *args);

static int winget_sources(void){
    const char *args[]={winget_exe,"source","update","--disable-interactivity",NULL};
    return windows_execute(args);
}

static int winget_all(void){
    const char *args[]={winget_exe,"upgrade","--all","--disable-interactivity",NULL};
    return winget_sources()&&windows_execute(args);
}

static int winget_action(package_t *pkg,const char *operation){
    if(!winget_id(pkg->meta_data)){
        return 0;
    }
    const char *args[]={winget_exe,operation,"--id",pkg->meta_data,"--exact",
        "--source","winget","--disable-interactivity","--interactive",NULL};
    return windows_execute(args);
}

static int windows_execute(const char *const *args){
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
    .name="WinGet",.update=winget_sources,.update_all=winget_all,.official=1,.update_only=1,.list_installed=winget_list,
    .search=winget_query,.install_package=winget_install,.update_package=winget_update,
    .uninstall_package=winget_remove
};

static void msys_list(void){
    const char *args[]={msys_exe,"-Q",NULL};
    SDL_AtomicInt stop={0};
    char *text=pacman_read_command(args,&stop);
    if(!text){
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,_("MSYS2 query failed: %s"),SDL_GetError());
        return;
    }
    char *save=NULL;
    for(char *line=SDL_strtok_r(text,"\r\n",&save);line;line=SDL_strtok_r(NULL,"\r\n",&save)){
        char *version=strchr(line,' ');
        if(!version||version==line||!version[1]){
            continue;
        }
        *version++=0;
        package_t pkg={
            .from=&msys2,.name=strdup(line),.version=strdup(version),
            .stat=PKG_STAT_INSTALLED,.size=(unsigned long)-1
        };
        pkg_add(&pkg);
    }
    free(text);
}

static int msys_sources(void){
    const char *args[]={msys_exe,"-Sy","--noconfirm",NULL};
    return windows_execute(args);
}

static int msys_all(void){
    const char *args[]={msys_exe,"-Syu","--noconfirm",NULL};
    return windows_execute(args);
}

static pacman_t msys2={
    .name="MSYS2",.list_installed=msys_list,.update=msys_sources,.update_all=msys_all
};

#ifdef _WIN32
static pacman_t registry={
    .name="Windows",.list_installed=windows_list
};
#endif

/* 仅使用明确的安装路径，避免从当前目录启动同名程序。 */
static int windows_tool(char *path,size_t size,const char *root,const char *suffix){
    if(!root||!*root){
        return 0;
    }
#ifdef _WIN32
    if(!SDL_isalpha(root[0])||root[1]!=':'||(root[2]!='\\'&&root[2]!='/')){
        return 0;
    }
#endif
    int n=SDL_snprintf(path,size,"%s%s",root,suffix);
#ifdef _WIN32
    /* 应用执行别名是重解析点，无需打开对应的可执行文件。 */
    wchar_t wide[4096];
    if(n<=0||(size_t)n>=size||!MultiByteToWideChar(CP_UTF8,0,path,-1,wide,SDL_arraysize(wide))){
        return 0;
    }
    DWORD flags=GetFileAttributesW(wide);
    return flags!=INVALID_FILE_ATTRIBUTES&&!(flags&FILE_ATTRIBUTE_DIRECTORY);
#else
    SDL_PathInfo info;
    return n>0&&(size_t)n<size&&SDL_GetPathInfo(path,&info)&&info.type==SDL_PATHTYPE_FILE;
#endif
}

void pacman_register_windows(void){
#ifdef _WIN32
    pacman_register(&registry);
    if(windows_tool(winget_exe,sizeof(winget_exe),SDL_getenv("LOCALAPPDATA"),
        "\\Microsoft\\WindowsApps\\winget.exe")){
        pacman_register(&winget);
    }else{
        registry.official=1;
        registry.update_only=1;
        registry.search=windows_search;
        registry.install_package=windows_store;
        registry.update_package=windows_store;
        registry.uninstall_package=windows_settings;
    }
#else
    pacman_register(&winget);
#endif
    const char *root=SDL_getenv("MSYS2_ROOT");
    if(windows_tool(msys_exe,sizeof(msys_exe),root&&*root?root:"C:/msys64","/usr/bin/pacman.exe")||
        windows_tool(msys_exe,sizeof(msys_exe),SDL_getenv("MSYS2_PATH"),"/usr/bin/pacman.exe")){
        pacman_register(&msys2);
    }
}
#endif
