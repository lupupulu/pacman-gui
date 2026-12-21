/* SPDX-License-Identifier: LGPL-3.0-or-later */
#define _GNU_SOURCE
#include "pacman_aur.h"
#include "pacman.h"
#include "sdlgui.h"
#include "widget.h"
#include "sdlgui_i18n.h"
#include <alpm.h>
#include <json-c/json.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

#define AUR "https://aur.archlinux.org"
#define PACMAN "/usr/bin/pacman"
#define POLKIT "/usr/bin/pkexec"
#define BATCH 50

static int aur_name(const char *name){
    return alpm_name_valid(name)&&*name!='.';
}

static char *aur_fetch(char *url,SDL_AtomicInt *stop){
    char *args[]={"/usr/bin/curl","-q","-fs","--max-time","12","--max-filesize","1048575",
        "-A","pacman-gui/0.1","--",url,NULL};
    char *text=NULL;
    if(alpm_run_cancelable(args,&text,stop)!=0){
        free(text);
        return NULL;
    }
    return text;
}

static void aur_encode(FILE *out,const char *text){
    for(const unsigned char *s=(const unsigned char *)text;*s;s++){
        fprintf(out,"%%%02X",*s);
    }
}

static const char *aur_field(json_object *pkg,const char *key){
    return json_object_get_string(json_object_object_get(pkg,key));
}

static json_object *aur_rpc(const char *keyword,char **names,size_t count,SDL_AtomicInt *stop){
    char *url=NULL;
    size_t size;
    FILE *out=open_memstream(&url,&size);
    if(!out){
        return NULL;
    }
    if(keyword){
        fputs(AUR "/rpc/v5/search/",out);
        aur_encode(out,keyword);
        fputs("?by=name-desc",out);
    }else{
        fputs(AUR "/rpc/v5/info?",out);
        for(size_t i=0;i<count;i++){
            fputs(i?"&arg%5B%5D=":"arg%5B%5D=",out);
            aur_encode(out,names[i]);
        }
    }
    fclose(out);
    char *text=aur_fetch(url,stop);
    free(url);
    json_object *root=text?json_tokener_parse(text):NULL;
    free(text);
    json_object *rows=json_object_object_get(root,"results");
    if(!json_object_is_type(rows,json_type_array)||json_object_object_get(root,"error")){
        rows=NULL;
    }
    json_object_get(rows);
    json_object_put(root);
    return rows;
}

int pacman_aur_query(const char *keyword,char **names,size_t count,aur_row_t row){
    for(size_t i=0;i<(keyword?1:count);i+=BATCH){
        json_object *rows=aur_rpc(keyword,names?names+i:NULL,SDL_min(BATCH,count-i),NULL);
        if(!rows){
            return 0;
        }
        for(size_t j=0;j<json_object_array_length(rows);j++){
            json_object *pkg=json_object_array_get_idx(rows,j);
            const char *name=aur_field(pkg,"Name");
            const char *version=aur_field(pkg,"Version");
            const char *desc=aur_field(pkg,"Description");
            if(aur_name(name)&&version&&*version){
                row(name,version,desc?desc:"-",!keyword);
            }
        }
        json_object_put(rows);
    }
    return 1;
}

static void aur_header(FILE *out,const char *text){
    const char *keys[]={"Author","Contributor"};
    for(size_t i=0;i<SDL_arraysize(keys);i++){
        char *copy=strdup(text),*cursor=copy,*line;
        int first=1;
        while((line=strsep(&cursor,"\n"))){
            line+=strspn(line," \t\r");
            if(!*line){
                continue;
            }
            if(*line++!='#'){
                break;
            }
            line+=strspn(line," \t");
            char *key=strsep(&line,":");
            key[strcspn(key," \t")]=0;
            if(line&&!strcasecmp(key,keys[i])){
                fprintf(out,"%s%s",first?(i?"Contributors: ":"Author: "):", ",line+strspn(line," \t"));
                first=0;
            }
        }
        if(!first){
            fputc('\n',out);
        }
        free(copy);
    }
}

static void aur_credits(FILE *out,const char *base,SDL_AtomicInt *stop){
    char *url=NULL;
    size_t size;
    FILE *query=open_memstream(&url,&size);
    if(!query){
        return;
    }
    fputs(AUR "/cgit/aur.git/plain/PKGBUILD?h=",query);
    aur_encode(query,base);
    fclose(query);
    char *text=aur_fetch(url,stop);
    free(url);
    if(!text){
        return;
    }
    aur_header(out,text);
    free(text);
}

static char *aur_remote_details(char *name,SDL_AtomicInt *stop){
    json_object *rows=aur_rpc(NULL,&name,1,stop);
    json_object *pkg=rows?json_object_array_get_idx(rows,0):NULL;
    const char *base=aur_field(pkg,"PackageBase");
    const char *actual=aur_field(pkg,"Name");
    if(!actual||strcmp(actual,name)){
        json_object_put(rows);
        return NULL;
    }
    char *text=NULL;
    size_t size;
    FILE *out=aur_name(base)?open_memstream(&text,&size):NULL;
    if(out){
        const char *keys[]={"Version","PackageBase","Description","URL","License","Maintainer",
            "Submitter","NumVotes","Popularity","FirstSubmitted","LastModified","OutOfDate",
            "Depends","MakeDepends","CheckDepends","OptDepends","Provides","Conflicts","Replaces","Keywords"};
        for(size_t i=0;i<SDL_arraysize(keys);i++){
            const char *key=keys[i];
            json_object *value=json_object_object_get(pkg,key);
            if(!value){
                continue;
            }
            const char *label=!strcmp(key,"Depends")?"Depends On":!strcmp(key,"OptDepends")?"Optional Deps":
                !strcmp(key,"License")?"Licenses":!strcmp(key,"Conflicts")?"Conflicts With":key;
            if(json_object_is_type(value,json_type_array)){
                size_t n=json_object_array_length(value);
                if(!n){
                    continue;
                }
                fprintf(out,"%s: ",label);
                for(size_t j=0;j<n;j++){
                    fprintf(out,"%s%s",j?", ":"",json_object_get_string(json_object_array_get_idx(value,j)));
                }
                fputc('\n',out);
            }else if(!strcmp(key,"FirstSubmitted")||!strcmp(key,"LastModified")||!strcmp(key,"OutOfDate")){
                time_t t=json_object_get_int64(value);
                struct tm tm;
                char date[32];
                if(gmtime_r(&t,&tm)&&strftime(date,sizeof(date),"%F",&tm)){
                    fprintf(out,"%s: %s\n",label,date);
                }
            }else{
                fprintf(out,"%s: %s\n",label,json_object_get_string(value));
            }
        }
        fprintf(out,"Git: " AUR "/%s.git\n",base);
        aur_credits(out,base,stop);
        fclose(out);
    }
    json_object_put(rows);
    return text;
}

static int aur_utf8(const char *s){
    while(*s){
        if(SDL_StepUTF8(&s,NULL)==0xfffd){
            return 0;
        }
    }
    return 1;
}

static char *aur_read(const char *dir,const char *file){
    char *path=NULL;
    if(asprintf(&path,"%s/%s",dir,file)<0){
        return NULL;
    }
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    free(path);
    if(fd<0){
        return NULL;
    }
    struct stat st;
    char *text=NULL;
    if(!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_size>0&&st.st_size<=1024*1024){
        size_t n=st.st_size;
        text=malloc(n+1);
        if(text){
            text[n]=0;
            if(read(fd,text,n)!=(ssize_t)n||strlen(text)!=n||!aur_utf8(text)){
                free(text);
                text=NULL;
            }
        }
    }
    close(fd);
    return text;
}

/* 按包基和当前分包两层读取，避免混入同一仓库中其他分包的依赖。 */
static int aur_detail_fields(FILE *out,const char *name,char *text,int script){
    const struct {
        const char *key,*label;
    }fields[]={
        {"pkgbase","PackageBase"},{"pkgdesc","Description"},{"url","URL"},
        {"arch","Architecture"},{"license","Licenses"},{"groups","Groups"},
        {"depends","Depends On"},{"makedepends","MakeDepends"},{"checkdepends","CheckDepends"},
        {"optdepends","Optional Deps"},{"provides","Provides"},{"conflicts","Conflicts With"},
        {"replaces","Replaces"}
    };
    char *version=NULL,*release=NULL,*epoch=NULL,*line;
    int selected=1,found=script;
    json_object *values=json_object_new_object();
    struct utsname host;
    int have_arch=uname(&host)==0;
    while((line=strsep(&text,"\n"))){
        if(script&&(*line==' '||*line=='\t')){
            continue;
        }
        line+=strspn(line," \t");
        char *key=strsep(&line,"=");
        if(!line||!*key||*key=='#'){
            continue;
        }
        key[strcspn(key," \t")]=0;
        line+=strspn(line," \t");
        size_t len=strlen(line);
        while(len&&strchr(" \t\r",line[len-1])){
            line[--len]=0;
        }
        if(script){
            /* 仅提取字面量。动态值保留在脚本原文中，不执行 shell。 */
            if(strpbrk(line,"$`")){
                continue;
            }
            if(*line=='('){
                if(line[len-1]!=')'){
                    continue;
                }
                line[len-1]=0;
                line++;
            }else if(*line=='\''||*line=='"'){
                if(len<2||line[len-1]!=*line){
                    continue;
                }
                line[len-1]=0;
                line++;
            }
        }else if(!strcmp(key,"pkgname")){
            selected=!strcmp(line,name);
            found|=selected;
            continue;
        }
        if(!selected||!*line){
            continue;
        }
        if(!strcmp(key,"pkgver")){
            version=line;
        }else if(!strcmp(key,"pkgrel")){
            release=line;
        }else if(!strcmp(key,"epoch")){
            epoch=line;
        }else{
            char *arch=strchr(key,'_');
            if(arch){
                *arch++=0;
                if(!have_arch||strcmp(arch,host.machine)){
                    continue;
                }
            }
            for(size_t i=0;i<SDL_arraysize(fields);i++){
                if(strcmp(fields[i].key,key)){
                    continue;
                }
                const char *label=fields[i].label;
                json_object *items=json_object_object_get(values,label);
                if(!items||!strcmp(key,"pkgdesc")||!strcmp(key,"url")){
                    items=json_object_new_array();
                    json_object_object_add(values,label,items);
                }
                json_object_array_add(items,json_object_new_string(line));
                break;
            }
        }
    }
    if(found){
        if(version){
            fprintf(out,"Version: %s%s%s%s%s\n",epoch?epoch:"",epoch?":":"",
                version,release?"-":"",release?release:"");
        }
        json_object_object_foreach(values,label,items){
            fprintf(out,"%s: ",label);
            for(size_t j=0;j<json_object_array_length(items);j++){
                fprintf(out,"%s%s",j?", ":"",json_object_get_string(json_object_array_get_idx(items,j)));
            }
            fputc('\n',out);
        }
    }
    json_object_put(values);
    return found;
}

/* 批量构建时同一包基共用第一个目标的目录，只查有对应产物记录的目录。 */
static char *aur_detail_script(const char *root,const char *name,char **dir,SDL_AtomicInt *stop){
    if(asprintf(dir,"%s/%s",root,name)<0){
        return NULL;
    }
    char *script=aur_read(*dir,"PKGBUILD");
    if(script){
        return script;
    }
    free(*dir);
    *dir=NULL;
    DIR *folder=opendir(root);
    if(!folder){
        return NULL;
    }
    struct dirent *entry;
    while(!script&&(!stop||!SDL_GetAtomicInt(stop))&&(entry=readdir(folder))){
        if(!aur_name(entry->d_name)||!strcmp(entry->d_name,name)){
            continue;
        }
        char *path=NULL;
        if(asprintf(&path,"%s/%s",root,entry->d_name)<0){
            break;
        }
        char *data=aur_read(path,".git/pacman-gui.json");
        json_object *record=data?json_tokener_parse(data):NULL;
        json_object *archives=json_object_object_get(record,"archives");
        if(json_object_object_get(archives,name)){
            script=aur_read(path,"PKGBUILD");
        }
        json_object_put(record);
        free(data);
        if(script){
            *dir=path;
        }else{
            free(path);
        }
    }
    closedir(folder);
    return script;
}

char *pacman_aur_details(char *name,SDL_AtomicInt *stop,char **raw_script){
    *raw_script=NULL;
    if(!aur_name(name)){
        return NULL;
    }
    const char *home=getenv("HOME");
    char *root=NULL,*dir=NULL,*script=NULL;
    if(home&&*home=='/'&&asprintf(&root,"%s/.cache/pacman-gui",home)>=0){
        script=aur_detail_script(root,name,&dir,stop);
        free(root);
    }
    if(!script){
        return aur_remote_details(name,stop);
    }
    char *info=aur_read(dir,".SRCINFO");
    free(dir);
    char *text=NULL;
    size_t size;
    FILE *out=open_memstream(&text,&size);
    if(out){
        aur_header(out,script);
        if(!info||!aur_detail_fields(out,name,info,0)){
            char *copy=strdup(script);
            if(copy){
                aur_detail_fields(out,name,copy,1);
                free(copy);
            }
        }
        fclose(out);
    }
    free(info);
    *raw_script=script;
    return text;
}

typedef struct {
    TTF_Font *font;
    char **lines;
    size_t count;
} aur_preview_t;

static layout_t *aur_line(size_t index,void *data){
    aur_preview_t *preview=data;
    layout_label_t *label=layout_label_create(NULL,840,26,ALIGN_POS_LEFT,ALIGN_SIZE_FILL_WIDTH,
        ALIGN_POS_LEFT,preview->font,preview->lines[index],theme_get_text_color(TEXT_CONTEXT));
    if(!label){
        return NULL;
    }
    return &label->l;
}

static char *aur_expand_tabs(const char *text){
    size_t size=strlen(text);
    char *copy=malloc(size*4+1);
    if(copy){
        char *out=copy;
        while(*text){
            if(*text=='\t'){
                memcpy(out,"    ",4);
                out+=4;
            }else{
                *out++=*text;
            }
            text++;
        }
        *out=0;
    }
    return copy;
}

static int aur_wrap(aur_preview_t *preview,char *text){
    char *line;
    while((line=strsep(&text,"\n"))){
        do{
            size_t n=0;
            int width;
            if(*line&&(!TTF_MeasureString(preview->font,line,0,810,&width,&n)||!n)){
                return 0;
            }
            if(preview->count%128==0){
                char **lines=realloc(preview->lines,(preview->count+128)*sizeof(*lines));
                if(!lines){
                    return 0;
                }
                preview->lines=lines;
            }
            char *part=strndup(line,n);
            if(!part){
                return 0;
            }
            preview->lines[preview->count++]=part;
            line+=n;
        }while(*line);
    }
    return 1;
}

static void aur_decide(int status,void *data){
    if(status==BUTTON_STATUS_TRIGGER){
        *(int *)data=1;
    }
}

/* sdlgui 的根布局和事件循环为进程全局状态，审核窗口单独启动。 */
int pacman_aur_review(const char *dir){
    char *script=aur_read(dir,"PKGBUILD");
    char *info=aur_read(dir,".SRCINFO");
    char *text=NULL;
    if(!script||!info||asprintf(&text,"PKGBUILD\n%s\n\n.SRCINFO\n%s",script,info)<0){
        free(script);
        free(info);
        return 1;
    }
    free(script);
    free(info);
    char *expanded=aur_expand_tabs(text);
    free(text);
    if(!expanded){
        return 1;
    }
    sdlgui_i18n_init("pacman-gui");
    sdlgui_init("pacman-gui",920,720,NULL,NULL);
    const char *name=strrchr(dir,'/');
    char title[512];
    snprintf(title,sizeof(title),"%s — %s",_("Review AUR build scripts"),name?name+1:dir);
    SDL_SetWindowTitle(sdlgui_get_window(),title);
    sdlgui_set_min_window_size(880,320);
    layout_root_update();
    aur_preview_t preview={.font=theme_obtain_font("monospace",16)};
    int install=0,cancel=0;
    int ready=preview.font&&aur_wrap(&preview,expanded)&&
        layout_vlist_create(NULL,0,0,ALIGN_POS(ALIGN_CENTER,ALIGN_START,0,12),
            ALIGN_SIZE_OFFSET(-32,-84),0,preview.count,aur_line,&preview,160)&&
        widget_button_create(layout_root_get_layout(),140,ALIGN_POS(ALIGN_END,ALIGN_END,-172,-14),
            ALIGN_SIZE_FIXED,_("Cancel"),aur_decide,&cancel)&&
        widget_button_create(layout_root_get_layout(),140,ALIGN_POS(ALIGN_END,ALIGN_END,-16,-14),
            ALIGN_SIZE_FIXED,_("Install"),aur_decide,&install);
    while(ready&&!cancel&&!install){
        SDL_Event ev;
        while(SDL_PollEvent(&ev)){
            if(ev.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED||ev.type==SDL_EVENT_QUIT||
                (ev.type==SDL_EVENT_KEY_DOWN&&ev.key.key==SDLK_ESCAPE)||!sdlgui_handle_event(&ev)){
                cancel=1;
                break;
            }
        }
        sdlgui_render_frame();
    }
    sdlgui_quit();
    sdlgui_i18n_quit();
    for(size_t i=0;i<preview.count;i++){
        free(preview.lines[i]);
    }
    free(preview.lines);
    free(expanded);
    return cancel?2:install?0:1;
}

/* 事务命令不经过 shell，stdout 与诊断分开，避免把错误消息当作包名。 */
static int aur_run(const char **args,char **output){
    SDL_Process *process=SDL_CreateProcess(args,output!=NULL);
    int status=-1;
    if(process){
        if(output){
            *output=SDL_ReadProcess(process,NULL,&status);
        }else{
            SDL_WaitProcess(process,true,&status);
        }
        SDL_DestroyProcess(process);
    }
    return status;
}

static int aur_selected(json_object *targets,const char *name){
    json_object *value;
    return json_object_object_get_ex(targets,name,&value);
}

/* 只解析仓库提供的静态元数据，确认前不能 source PKGBUILD。 */
static int aur_metadata(char *info,const char *base,json_object *targets,json_object *deps){
    struct utsname host;
    if(uname(&host)){
        return 0;
    }
    int selected=1,valid=0;
    char *line;
    json_object *found=json_object_new_object();
    while((line=strsep(&info,"\n"))){
        line+=strspn(line," \t");
        char *key=strsep(&line,"=");
        if(!line){
            continue;
        }
        key[strcspn(key," \t")]=0;
        line+=strspn(line," \t");
        line[strcspn(line," \t\r")]=0;
        if(!strcmp(key,"pkgbase")){
            valid=!strcmp(line,base);
        }else if(!strcmp(key,"pkgname")){
            selected=aur_selected(targets,line);
            if(selected){
                json_object_object_add(found,line,NULL);
            }
        }else if(selected){
            char *arch=strchr(key,'_');
            if(arch){
                *arch++=0;
                if(strcmp(arch,host.machine)){
                    continue;
                }
            }
            if(strcmp(key,"depends")&&strcmp(key,"makedepends")&&strcmp(key,"checkdepends")){
                continue;
            }
            size_t n=strcspn(line,"=<>");
            char *name=strndup(line,n);
            if(!aur_name(name)||strchr(line,'/')){
                valid=0;
                free(name);
                break;
            }
            if(!aur_selected(targets,name)){
                json_object_object_add(deps,line,NULL);
            }
            free(name);
        }
    }
    valid=valid&&json_object_object_length(found)==json_object_object_length(targets);
    json_object_put(found);
    return valid;
}

static int aur_authorize(const char **args){
    int status=aur_run(args,NULL);
    return status==126?PACMAN_CANCELLED:status==0;
}

static int aur_dependencies(json_object *deps){
    size_t count=json_object_object_length(deps);
    const char **args=calloc(count+9,sizeof(*args));
    if(!args){
        return 0;
    }
    size_t n=0;
    args[n++]=PACMAN;
    args[n++]="-T";
    args[n++]="--";
    json_object_object_foreach(deps,dep,value){
        (void)value;
        args[n++]=dep;
    }
    char *missing=NULL;
    int status=aur_run(args,&missing);
    int result=0;
    if(status==0){
        /* 没有缺失依赖时也先完成授权检查，再执行用户脚本。 */
        result=aur_authorize((const char *[]){POLKIT,PACMAN,"-T",NULL});
    }else if(status==127&&missing){
        n=0;
        args[n++]=POLKIT;
        args[n++]=PACMAN;
        args[n++]="-S";
        args[n++]="--needed";
        args[n++]="--asdeps";
        args[n++]="--noconfirm";
        args[n++]="--";
        char *cursor=missing,*item;
        while((item=strsep(&cursor,"\n"))&&*item){
            if(n>=count+7||!aur_selected(deps,item)){
                goto done;
            }
            item[strcspn(item,"=<>")]=0;
            args[n++]=item;
        }
        args[n]=NULL;
        if(n>7){
            result=aur_authorize(args);
        }
    }
done:
    SDL_free(missing);
    free(args);
    return result;
}

static int aur_same(const char *dir,const char *file,const char *expected){
    char *text=aur_read(dir,file);
    int same=text&&expected&&!strcmp(text,expected);
    free(text);
    return same;
}

/* 只接受 pacman 识别的目标分包。复用时还必须匹配上次构建记录。 */
static json_object *aur_archives(const char *dir,json_object *targets,json_object *record){
    DIR *folder=opendir(dir);
    if(!folder){
        return NULL;
    }
    json_object *files=json_object_new_object();
    struct dirent *entry;
    int valid=1;
    while((entry=readdir(folder))){
        const char *file=entry->d_name;
        if(!strstr(file,".pkg.tar")||strstr(file,".sig")){
            continue;
        }
        char *path=NULL;
        if(asprintf(&path,"%s/%s",dir,file)<0){
            valid=0;
            break;
        }
        struct stat st;
        char *output=NULL;
        if(!lstat(path,&st)&&S_ISREG(st.st_mode)&&
            aur_run((const char *[]){PACMAN,"-Qp","--",path,NULL},&output)==0&&output){
            char *version=output;
            char *name=strsep(&version," ");
            if(version&&aur_selected(targets,name)){
                version[strcspn(version," \r\n")]=0;
                json_object *target=json_object_object_get(targets,name);
                const char *installed=aur_field(target,"installed");
                const char *available=aur_field(target,"available");
                json_object *prior=record?json_object_object_get(record,name):NULL;
                const char *expected=aur_field(prior,"sha256");
                const char *previous=aur_field(prior,"file");
                char *digest=alpm_compute_sha256sum(path);
                if(!*version||(installed&&alpm_pkg_vercmp(version,installed)<=0)||
                    (record&&alpm_pkg_vercmp(version,available)<0)||
                    !digest||(record&&(!expected||!previous||strcmp(previous,file)||strcmp(expected,digest)))||
                    aur_selected(files,name)){
                    valid=0;
                }else{
                    json_object *archive=json_object_new_object();
                    json_object_object_add(archive,"file",json_object_new_string(file));
                    json_object_object_add(archive,"sha256",json_object_new_string(digest));
                    json_object_object_add(files,name,archive);
                }
                free(digest);
            }
        }
        SDL_free(output);
        free(path);
    }
    closedir(folder);
    if(!valid||json_object_object_length(files)!=json_object_object_length(targets)){
        json_object_put(files);
        return NULL;
    }
    return files;
}

static char *aur_revision(const char *dir){
    char *rev=NULL;
    if(aur_run((const char *[]){"/usr/bin/git","-C",dir,"rev-parse","HEAD",NULL},&rev)||!rev||
        strspn(rev,"0123456789abcdef")<40){
        SDL_free(rev);
        return NULL;
    }
    return rev;
}

static int aur_install_files(const char *dir,json_object *targets,json_object *files){
    const char **args=calloc(json_object_object_length(targets)+6,sizeof(*args));
    if(!args){
        return 0;
    }
    args[0]=POLKIT;
    args[1]=PACMAN;
    args[2]="-U";
    args[3]="--noconfirm";
    args[4]="--";
    int n=5,result=0;
    json_object_object_foreach(targets,name,value){
        (void)value;
        char *path=NULL;
        const char *file=aur_field(json_object_object_get(files,name),"file");
        if(!file||asprintf(&path,"%s/%s",dir,file)<0){
            goto done;
        }
        args[n++]=path;
    }
    result=aur_authorize(args);
done:
    while(n>5){
        free((void *)args[--n]);
    }
    free(args);
    return result;
}

/* 先写临时文件，避免异常退出时留下半条构建记录。 */
static int aur_record(const char *path,const char *revision,json_object *files){
    char *tmp=NULL;
    if(asprintf(&tmp,"%s.XXXXXX",path)<0){
        return 0;
    }
    json_object *data=json_object_new_object();
    json_object_object_add(data,"revision",json_object_new_string(revision));
    json_object_object_add(data,"archives",json_object_get(files));
    int fd=mkstemp(tmp);
    int ok=0;
    if(fd>=0){
        ok=json_object_to_fd(fd,data,JSON_C_TO_STRING_PLAIN)==0;
        if(close(fd)||!ok||rename(tmp,path)){
            unlink(tmp);
            ok=0;
        }
    }
    json_object_put(data);
    free(tmp);
    return ok;
}

static int aur_build(const char *base,json_object *targets){
    const char *home=getenv("HOME");
    const char *first=NULL;
    json_object_object_foreach(targets,name,value){
        (void)value;
        first=name;
        break;
    }
    if(!first||!home||*home!='/'){
        return 0;
    }
    char *root=NULL,*dir=NULL,*tmp=NULL,*url=NULL,*record=NULL,*dest=NULL;
    char *script=NULL,*info=NULL,*copy=NULL,*rev=NULL;
    json_object *deps=json_object_new_object(),*files=NULL,*saved=NULL,*archives=NULL;
    int lock=-1,result=0,cleanup=0;
    if(asprintf(&root,"%s/.cache/pacman-gui",home)<0||!SDL_CreateDirectory(root)||
        asprintf(&dir,"%s/%s",root,first)<0||asprintf(&tmp,"%s/.clone-XXXXXX",root)<0||
        asprintf(&url,AUR "/%s.git",base)<0||asprintf(&record,"%s/.git/pacman-gui.json",dir)<0||
        asprintf(&dest,"PKGDEST=%s",dir)<0){
        goto done;
    }
    lock=open(root,O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(lock<0||flock(lock,LOCK_EX|LOCK_NB)||!mkdtemp(tmp)){
        goto done;
    }
    cleanup=1;
    if(aur_run((const char *[]){"/usr/bin/env","GIT_TERMINAL_PROMPT=0","/usr/bin/timeout","120",
        "/usr/bin/git","-c","core.hooksPath=/dev/null","clone","--depth=1","--",url,tmp,NULL},NULL)){
        goto done;
    }
    script=aur_read(tmp,"PKGBUILD");
    info=aur_read(tmp,".SRCINFO");
    rev=aur_revision(tmp);
    if(!script||!script[strspn(script," \t\r\n")]||!info||!rev||!(copy=strdup(info))||
        !aur_metadata(copy,base,targets,deps)){
        goto done;
    }

    struct stat st;
    if(!lstat(dir,&st)){
        /* 只替换本程序创建的构建目录，避免误删用户已有目录。 */
        if(!S_ISDIR(st.st_mode)||!(saved=json_object_from_file(record))){
            goto done;
        }
        archives=json_object_object_get(saved,"archives");
        const char *built=aur_field(saved,"revision");
        if(aur_same(dir,".SRCINFO",info)&&aur_same(dir,"PKGBUILD",script)&&
            archives&&built&&!strcmp(built,rev)){
            files=aur_archives(dir,targets,archives);
        }
        if(!files&&renameat2(AT_FDCWD,tmp,AT_FDCWD,dir,RENAME_EXCHANGE)){
            goto done;
        }
    }else{
        if(rename(tmp,dir)){
            goto done;
        }
        cleanup=0;
    }
    if(!files&&!aur_record(record,rev,NULL)){
        goto done;
    }
    int status=aur_run((const char *[]){"/proc/self/exe","--aur-review",dir,NULL},NULL);
    if(status){
        result=status==2?PACMAN_CANCELLED:0;
        goto done;
    }
    if(!aur_same(dir,"PKGBUILD",script)||!aur_same(dir,".SRCINFO",info)){
        goto done;
    }
    if(files){
        json_object_put(files);
        files=aur_archives(dir,targets,archives);
    }else{
        result=aur_dependencies(deps);
        if(result!=1){
            goto done;
        }
        result=0;
        if(!aur_same(dir,"PKGBUILD",script)||!aur_same(dir,".SRCINFO",info)||
            aur_run((const char *[]){"/usr/bin/env","-C",dir,dest,"/usr/bin/makepkg","--noconfirm",NULL},NULL)){
            goto done;
        }
        files=aur_archives(dir,targets,NULL);
        if(files&&!aur_record(record,rev,files)){
            goto done;
        }
    }
    if(files){
        result=aur_install_files(dir,targets,files);
    }
done:
    if(cleanup){
        aur_run((const char *[]){"/usr/bin/rm","-rf","--",tmp,NULL},NULL);
    }
    if(lock>=0){
        close(lock);
    }
    free(root);
    free(dir);
    free(tmp);
    free(url);
    free(record);
    free(dest);
    free(script);
    free(info);
    free(copy);
    SDL_free(rev);
    json_object_put(deps);
    json_object_put(files);
    json_object_put(saved);
    return result;
}

static int aur_collect(json_object *groups,char **names,char **versions,size_t count){
    SDL_AtomicInt stop={0};
    json_object *rows=aur_rpc(NULL,names,count,&stop);
    if(!rows){
        return 0;
    }
    int valid=1;
    for(size_t i=0;i<json_object_array_length(rows);i++){
        json_object *pkg=json_object_array_get_idx(rows,i);
        const char *name=aur_field(pkg,"Name");
        const char *base=aur_field(pkg,"PackageBase");
        const char *version=aur_field(pkg,"Version");
        size_t j=0;
        while(name&&j<count&&strcmp(names[j],name)){
            j++;
        }
        if(!name||j==count||!aur_name(base)||!version||!*version){
            valid=0;
            break;
        }
        if(versions&&alpm_pkg_vercmp(version,versions[j])<=0){
            continue;
        }
        json_object *targets=json_object_object_get(groups,base);
        if(!targets){
            targets=json_object_new_object();
            json_object_object_add(groups,base,targets);
        }
        json_object *target=json_object_new_object();
        json_object_object_add(target,"available",json_object_new_string(version));
        if(versions){
            json_object_object_add(target,"installed",json_object_new_string(versions[j]));
        }
        json_object_object_add(targets,name,target);
    }
    json_object_put(rows);
    return valid;
}

int pacman_aur_install(char *name){
    if(geteuid()==0||(name&&!aur_name(name))){
        return 0;
    }
    json_object *groups=json_object_new_object();
    int result=0;
    char *installed=NULL;
    if(name){
        if(!aur_collect(groups,&name,NULL,1)||!json_object_object_length(groups)){
            goto done;
        }
    }else{
        SDL_AtomicInt stop={0};
        char *args[]={PACMAN,"-Qm","--color","never",NULL};
        int status=alpm_run_cancelable(args,&installed,&stop);
        if(status||!installed||strlen(installed)>=1024*1024){
            result=status==1&&installed&&!*installed;
            goto done;
        }
        char *names[BATCH],*versions[BATCH],*cursor=installed,*line;
        size_t count=0;
        while((line=strsep(&cursor,"\n"))&&*line){
            names[count]=strsep(&line," ");
            if(!aur_name(names[count])||!line||!*line){
                goto done;
            }
            versions[count++]=line;
            if(count==BATCH){
                if(!aur_collect(groups,names,versions,count)){
                    goto done;
                }
                count=0;
            }
        }
        if(count&&!aur_collect(groups,names,versions,count)){
            goto done;
        }
    }
    result=1;
    json_object_object_foreach(groups,base,targets){
        result=aur_build(base,targets);
        if(result!=1){
            break;
        }
    }
done:
    free(installed);
    json_object_put(groups);
    return result;
}
