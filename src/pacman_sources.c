#define _POSIX_C_SOURCE 200809L
#ifdef HAVE_LIBALPM
#include <SDL3/SDL.h>
#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "pacman_sources.h"
#include "sdlgui_i18n.h"
#include "pacman.h"

#define SOURCE_ROW_HEIGHT 40.0f

static int source_add(layout_list_t *list,void *item){
    if(!item){
        return 0;
    }
    if(!layout_list_add(list,layout_base(item))){
        layout_delete(layout_base(item));
        return 0;
    }
    return 1;
}

static void source_free_list(char **items,size_t count){
    if(!items){
        return;
    }
    for(size_t i=0;i<count;i++){
        SDL_free(items[i]);
    }
    SDL_free(items);
}

static char *source_trim_dup(const char *text){
    if(!text){
        text="";
    }
    const char *start=text;
    while(*start==' '||*start=='\t'||*start=='\r'||*start=='\n'){
        start++;
    }
    const char *end=start+strlen(start);
    while(end>start&&(end[-1]==' '||end[-1]=='\t'||end[-1]=='\r'||end[-1]=='\n')){
        end--;
    }
    size_t n=(size_t)(end-start);
    char *copy=SDL_malloc(n+1);
    if(!copy){
        return NULL;
    }
    memcpy(copy,start,n);
    copy[n]='\0';
    return copy;
}

static int source_append(char **text,size_t *length,size_t *capacity,const char *data,size_t size){
    size_t need=*length+size+1;
    if(need>*capacity){
        size_t next=*capacity?*capacity:256;
        while(next<need){
            next*=2;
        }
        char *grown=SDL_realloc(*text,next);
        if(!grown){
            return 0;
        }
        *text=grown;
        *capacity=next;
    }
    memcpy(*text+*length,data,size);
    *length+=size;
    (*text)[*length]='\0';
    return 1;
}

/* confc 的 INI 文档按名称排序，这里按原文件的段顺序重排，保持仓库优先级。 */
static int source_order_sections(ini_t *doc,char **order,size_t count){
    if(!doc||doc->section_size==0){
        return 1;
    }
    size_t total=doc->section_size;
    ini_section_t *sections=calloc(total,sizeof(*sections));
    unsigned char *used=calloc(total,1);
    if(!sections||!used){
        free(sections);
        free(used);
        return 0;
    }
    size_t out=0;
    for(size_t i=0;i<total;i++){
        if(doc->sections[i].name&&doc->sections[i].name[0]=='\0'){
            sections[out++]=doc->sections[i];
            used[i]=1;
            break;
        }
    }
    for(size_t k=0;k<count;k++){
        for(size_t i=0;i<total;i++){
            if(!used[i]&&doc->sections[i].name&&order[k]&&
                !strcmp(doc->sections[i].name,order[k])){
                sections[out++]=doc->sections[i];
                used[i]=1;
                break;
            }
        }
    }
    for(size_t i=0;i<total;i++){
        if(!used[i]){
            sections[out++]=doc->sections[i];
        }
    }
    free(doc->sections);
    doc->sections=sections;
    free(used);
    return 1;
}

static int source_name_add(char ***names,size_t *count,size_t *capacity,
    const char *start,size_t length){
    while(length&&(*start==' '||*start=='\t')){
        start++;
        length--;
    }
    while(length&&(start[length-1]==' '||start[length-1]=='\t')){
        length--;
    }
    if(!length){
        return 1;
    }
    for(size_t i=0;i<*count;i++){
        if(strlen((*names)[i])==length&&!strncmp((*names)[i],start,length)){
            return 1;
        }
    }
    if(*count==*capacity){
        size_t next=*capacity?*capacity*2:8;
        char **grown=SDL_realloc(*names,next*sizeof(*grown));
        if(!grown){
            return 0;
        }
        *names=grown;
        *capacity=next;
    }
    char *copy=SDL_strndup(start,length);
    if(!copy){
        return 0;
    }
    (*names)[(*count)++]=copy;
    return 1;
}

/* 记录 pacman.conf 的段顺序。confc 解析时只按名称排序，写入前需要还原。 */
static int source_header_order(const char *text,char ***names,size_t *count){
    *names=NULL;
    *count=0;
    char **list=NULL;
    size_t n=0,capacity=0;
    const char *p=text?text:"";
    while(*p){
        const char *line=p;
        const char *end=p+strcspn(p,"\r\n");
        const char *next=end;
        if(*next=='\r'){
            next++;
        }
        if(*next=='\n'){
            next++;
        }
        const char *body=line+strspn(line," \t");
        if(body<end&&*body=='['){
            const char *close=body+1;
            while(close<end&&*close!=']'){
                close++;
            }
            if(close<end){
                const char *rest=close+1;
                rest+=strspn(rest," \t");
                if((rest==end||*rest=='#')&&
                    !source_name_add(&list,&n,&capacity,body+1,(size_t)(close-body-1))){
                    source_free_list(list,n);
                    return 0;
                }
            }
        }
        p=next;
    }
    *names=list;
    *count=n;
    return 1;
}

static int source_is_repo_section(const ini_section_t *section){
    return section&&section->name&&*section->name&&strcmp(section->name,"options")!=0;
}

static const char *source_address(ini_section_t *section,const char **key){
    if(!section){
        if(key){
            *key=NULL;
        }
        return NULL;
    }
    const char *value=ini_lookup_from_section(section,"Server");
    if(value){
        if(key){
            *key="Server";
        }
        return value;
    }
    value=ini_lookup_from_section(section,"Include");
    if(value){
        if(key){
            *key="Include";
        }
        return value;
    }
    if(key){
        *key=NULL;
    }
    return NULL;
}

static int source_looks_like_url(const char *value){
    return strstr(value,"://")!=NULL;
}

static int source_looks_like_path(const char *value){
    return value[0]=='/';
}

static ini_section_t **source_repo_list(ini_t *doc,size_t *count){
    size_t n=0;
    if(doc){
        for(size_t i=0;i<doc->section_size;i++){
            if(source_is_repo_section(&doc->sections[i])){
                n++;
            }
        }
    }
    ini_section_t **list=SDL_calloc(n?n:1,sizeof(*list));
    if(!list){
        *count=0;
        return NULL;
    }
    size_t index=0;
    for(size_t i=0;doc&&i<doc->section_size;i++){
        if(source_is_repo_section(&doc->sections[i])){
            list[index++]=&doc->sections[i];
        }
    }
    *count=n;
    return list;
}

static ini_section_t *source_copy_section(ini_t *out,const ini_section_t *src,const char *name){
    ini_section_t section={.name=(char *)(name?name:""),.pair_size=0,.pairs=NULL};
    ini_section_t *dst=ini_add_section(out,&section);
    if(!dst){
        return NULL;
    }
    if(src){
        for(size_t i=0;i<src->pair_size;i++){
            ini_pair_t pair={.key=src->pairs[i].key,.value=src->pairs[i].value};
            ini_add_pair(dst,&pair);
        }
    }
    return dst;
}

static float source_toolbar_height(void){
    float height=theme_get_size("table.toolbar_height");
    return height>0.0f?height:32.0f;
}

static widget_table_t *source_table_create(layout_list_t *list,size_t rows,size_t columns,
    const char *first,const char *second){
    float height=source_toolbar_height()+SOURCE_ROW_HEIGHT*(rows+1);
    widget_table_t *table=widget_table_create(
        NULL,400.0f,height,ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL_WIDTH,
        rows,columns,1,0,1,1,0,1,0,0,0
    );
    if(!table){
        return NULL;
    }
    if(!widget_table_set_horizontal_header(table,0,first)||
        (columns>1&&!widget_table_set_horizontal_header(table,1,second))){
        layout_delete(&table->l);
        return NULL;
    }
    if(!source_add(list,table)){
        return NULL;
    }
    return table;
}

float pacman_sources_table_height(const pacman_sources_t *sources){
    size_t rows=sources&&sources->table?sources->table->rows:0;
    return source_toolbar_height()+SOURCE_ROW_HEIGHT*(rows+1);
}

/* 导出 pacman.conf 的仓库列表。空地址在保存时会被拒绝，避免写出没有源的仓库。 */
static int source_read_repo_rows(pacman_sources_t *sources,char ***names,
    char ***addresses,size_t *count){
    *names=NULL;
    *addresses=NULL;
    *count=0;
    if(!sources->table){
        return 0;
    }
    size_t rows=sources->table->rows;
    char **repo_names=SDL_calloc(rows?rows:1,sizeof(*repo_names));
    char **repo_addresses=SDL_calloc(rows?rows:1,sizeof(*repo_addresses));
    if(!repo_names||!repo_addresses){
        SDL_free(repo_names);
        SDL_free(repo_addresses);
        return 0;
    }
    for(size_t i=0;i<rows;i++){
        const char *name=widget_table_get_cell(sources->table,i,0);
        const char *address=widget_table_get_cell(sources->table,i,1);
        repo_names[i]=source_trim_dup(name);
        repo_addresses[i]=source_trim_dup(address);
        if(!repo_names[i]||!repo_addresses[i]){
            goto fail;
        }
        if(!*repo_names[i]||!*repo_addresses[i]){
            sdlgui_message_fmt(_("Repository name and address cannot be empty"));
            goto fail;
        }
        if(strpbrk(repo_names[i]," \t\r\n[]#")||!strcmp(repo_names[i],"options")){
            sdlgui_message_fmt(_("Invalid repository name"));
            goto fail;
        }
        if(strpbrk(repo_addresses[i],"\r\n")){
            sdlgui_message_fmt(_("Invalid repository address"));
            goto fail;
        }
        for(size_t j=0;j<i;j++){
            if(!strcmp(repo_names[i],repo_names[j])){
                sdlgui_message_fmt(_("Repository names must be unique"));
                goto fail;
            }
        }
    }
    *names=repo_names;
    *addresses=repo_addresses;
    *count=rows;
    return 1;
fail:
    source_free_list(repo_names,rows);
    source_free_list(repo_addresses,rows);
    return 0;
}

static int source_repo_same(pacman_sources_t *sources,char **names,
    char **addresses,size_t rows){
    size_t count=0;
    ini_section_t **repos=source_repo_list(&sources->doc,&count);
    if(count&&!repos){
        return 0;
    }
    int same=count==rows;
    for(size_t i=0;same&&i<rows;i++){
        const char *value=source_address(repos[i],NULL);
        if(strcmp(repos[i]->name,names[i])||!value||strcmp(value,addresses[i])){
            same=0;
        }
    }
    SDL_free(repos);
    return same;
}

static char *source_repo_build(pacman_sources_t *sources,char **names,
    char **addresses,size_t rows,ini_t *out){
    ini_section_t **source_sections=NULL;
    unsigned char *used=NULL;
    char **order=NULL;
    size_t source_count=0;
    memset(out,0,sizeof(*out));
    for(size_t i=0;i<sources->doc.section_size;i++){
        ini_section_t *section=&sources->doc.sections[i];
        if(section->name&&(!*section->name||!strcmp(section->name,"options"))){
            if(!source_copy_section(out,section,section->name)){
                goto fail;
            }
        }
    }
    source_sections=source_repo_list(&sources->doc,&source_count);
    if(source_count&&!source_sections){
        goto fail;
    }
    used=calloc(source_count?source_count:1,1);
    order=SDL_calloc(rows+1,sizeof(*order));
    if(!used||!order){
        goto fail;
    }
    for(size_t i=0;i<rows;i++){
        size_t match=(size_t)-1;
        for(size_t j=0;j<source_count;j++){
            if(!used[j]&&!strcmp(source_sections[j]->name,names[i])){
                match=j;
                break;
            }
        }
        if(match==(size_t)-1&&i<source_count&&!used[i]){
            match=i;
        }
        ini_section_t *section=NULL;
        if(match!=(size_t)-1){
            ini_section_t *source=source_sections[match];
            used[match]=1;
            section=source_copy_section(out,source,names[i]);
            if(!section){
                goto fail;
            }
            const char *key=NULL;
            const char *value=source_address(source,&key);
            if(!value||strcmp(value,addresses[i])){
                const char *write_key=key?key:
                    (source_looks_like_path(addresses[i])?"Include":"Server");
                if(key&&!strcmp(key,"Include")&&source_looks_like_url(addresses[i])){
                    write_key="Server";
                }else if(key&&!strcmp(key,"Server")&&source_looks_like_path(addresses[i])){
                    write_key="Include";
                }
                if(key&&strcmp(write_key,key)){
                    ini_del_pair_from_section(section,key);
                }
                ini_pair_t pair={.key=(char *)write_key,.value=addresses[i]};
                ini_add_pair(section,&pair);
            }
        }else{
            section=source_copy_section(out,NULL,names[i]);
            if(!section){
                goto fail;
            }
            ini_pair_t pair={.key="Server",.value=addresses[i]};
            ini_add_pair(section,&pair);
        }
    }
    order[0]="options";
    for(size_t i=0;i<rows;i++){
        order[i+1]=names[i];
    }
    if(!source_order_sections(out,order,rows+1)){
        goto fail;
    }
    char *rendered=ini_write_to_memory(out);
    if(!rendered){
        goto fail;
    }
    char *next=SDL_strdup(rendered);
    free(rendered);
    if(!next){
        goto fail;
    }
    SDL_free(source_sections);
    free(used);
    SDL_free(order);
    return next;
fail:
    SDL_free(source_sections);
    free(used);
    SDL_free(order);
    ini_unload(out);
    memset(out,0,sizeof(*out));
    return NULL;
}

static int source_ini_append_pair(ini_section_t *section,const char *key,const char *value){
    size_t key_length=strlen(key);
    size_t value_length=strlen(value);
    char *key_copy=malloc(key_length+1);
    char *value_copy=malloc(value_length+1);
    if(!key_copy||!value_copy){
        free(key_copy);
        free(value_copy);
        return 0;
    }
    memcpy(key_copy,key,key_length+1);
    memcpy(value_copy,value,value_length+1);
    ini_pair_t *pairs=realloc(section->pairs,(section->pair_size+1)*sizeof(*pairs));
    if(!pairs){
        free(key_copy);
        free(value_copy);
        return 0;
    }
    section->pairs=pairs;
    section->pairs[section->pair_size].key=key_copy;
    section->pairs[section->pair_size].value=value_copy;
    section->pair_size++;
    return 1;
}

/* mirrorlist 只有 Server 行，不能整份交给 INI 解析（重复键会被覆盖）。
 * 这里逐行交给 confc 取值，注释和空行原样保留到 notes。 */
static int source_mirror_extract(const char *text,char ***values,size_t *count,char **notes){
    char **list=NULL;
    size_t n=0,capacity=0;
    *values=NULL;
    *count=0;
    if(notes){
        *notes=NULL;
    }
    char *note_text=NULL;
    size_t note_length=0,note_capacity=0;
    const char *p=text?text:"";
    while(*p){
        const char *line=p;
        const char *end=p+strcspn(p,"\r\n");
        const char *next=end;
        if(*next=='\r'){
            next++;
        }
        if(*next=='\n'){
            next++;
        }
        char saved=*end;
        *(char *)end='\0';
        ini_t line_doc=ini_load_from_memory(line);
        const char *value=ini_lookup(&line_doc,"","Server");
        int is_server=value!=NULL&&*value!='\0';
        char *copy=NULL;
        if(is_server){
            copy=source_trim_dup(value);
            if(!copy){
                ini_unload(&line_doc);
                *(char *)end=saved;
                goto fail;
            }
        }
        ini_unload(&line_doc);
        *(char *)end=saved;
        if(is_server){
            if(n==capacity){
                size_t grown_capacity=capacity?capacity*2:8;
                char **grown=SDL_realloc(list,grown_capacity*sizeof(*grown));
                if(!grown){
                    SDL_free(copy);
                    goto fail;
                }
                list=grown;
                capacity=grown_capacity;
            }
            list[n++]=copy;
        }else if(notes){
            if(!source_append(&note_text,&note_length,&note_capacity,line,(size_t)(next-line))){
                goto fail;
            }
        }
        p=next;
    }
    *values=list;
    *count=n;
    if(notes){
        *notes=note_text;
    }
    return 1;
fail:
    source_free_list(list,n);
    SDL_free(note_text);
    return 0;
}

static int source_read_mirror_rows(pacman_sources_t *sources,char ***values,size_t *count){
    *values=NULL;
    *count=0;
    if(!sources->table){
        return 0;
    }
    size_t rows=sources->table->rows;
    char **addresses=SDL_calloc(rows?rows:1,sizeof(*addresses));
    if(!addresses){
        return 0;
    }
    for(size_t i=0;i<rows;i++){
        const char *cell=widget_table_get_cell(sources->table,i,0);
        addresses[i]=source_trim_dup(cell);
        if(!addresses[i]){
            goto fail;
        }
        if(!*addresses[i]){
            sdlgui_message_fmt(_("Mirror address cannot be empty"));
            goto fail;
        }
        if(strpbrk(addresses[i],"\r\n")){
            sdlgui_message_fmt(_("Invalid mirror address"));
            goto fail;
        }
    }
    *values=addresses;
    *count=rows;
    return 1;
fail:
    source_free_list(addresses,rows);
    return 0;
}

static int source_mirror_same(const char *old,char **values,size_t count){
    char **loaded=NULL;
    size_t loaded_count=0;
    if(!source_mirror_extract(old,&loaded,&loaded_count,NULL)){
        return 0;
    }
    int same=loaded_count==count;
    for(size_t i=0;same&&i<count;i++){
        if(strcmp(loaded[i],values[i])){
            same=0;
        }
    }
    source_free_list(loaded,loaded_count);
    return same;
}

static char *source_mirror_build(pacman_sources_t *sources,char **values,size_t count){
    ini_t doc={0};
    ini_section_t root={.name=""};
    ini_section_t *section=ini_add_section(&doc,&root);
    if(!section){
        ini_unload(&doc);
        return NULL;
    }
    for(size_t i=0;i<count;i++){
        if(!source_ini_append_pair(section,"Server",values[i])){
            ini_unload(&doc);
            return NULL;
        }
    }
    char *servers=ini_write_to_memory(&doc);
    ini_unload(&doc);
    if(!servers){
        return NULL;
    }
    size_t notes_length=sources->notes?strlen(sources->notes):0;
    size_t servers_length=strlen(servers);
    int gap=notes_length&&count&&sources->notes[notes_length-1]!='\n';
    char *next=SDL_malloc(notes_length+(gap?1:0)+servers_length+1);
    if(!next){
        free(servers);
        return NULL;
    }
    char *dst=next;
    if(notes_length){
        memcpy(dst,sources->notes,notes_length);
        dst+=notes_length;
    }
    if(gap){
        *dst++='\n';
    }
    if(servers_length){
        memcpy(dst,servers,servers_length);
        dst+=servers_length;
    }
    *dst='\0';
    free(servers);
    return next;
}

static int source_disk_current(pacman_sources_t *sources,const char *old){
    char *current=SDL_LoadFile(sources->path,NULL);
    int same=current&&!strcmp(current,old);
    SDL_free(current);
    if(!same){
        sdlgui_message_fmt(_("Configuration changed on disk. Reopen before saving."));
    }
    return same;
}

static int source_backup(const char *path,const char *old){
    const char *home=SDL_getenv("HOME");
    if(!home||!*home){
        home=SDL_GetUserFolder(SDL_FOLDER_HOME);
    }
    char *dir=NULL,*file=NULL;
    int ok=0;
    if(home&&SDL_asprintf(&dir,"%s/.config/pacman-gui/backup/pacman",home)>=0&&
        SDL_CreateDirectory(dir)&&SDL_asprintf(&file,"%s/%s.XXXXXX",dir,strrchr(path,'/')+1)>=0){
        int fd=mkstemp(file);
        if(fd>=0){
            size_t n=strlen(old);
            ok=write(fd,old,n)==(ssize_t)n&&fsync(fd)==0;
            if(close(fd)!=0){
                ok=0;
            }
            if(!ok){
                unlink(file);
            }
        }
    }
    SDL_free(dir);
    SDL_free(file);
    return ok;
}

/* 授权进程只从匿名文件读取数据，避免把配置内容拼入命令。
 * 同目录临时文件继承原权限，替换前再次核对备份内容。 */
static int source_replace(const char *path,const char *old,const char *next){
    static const char script[]=
        "import os,sys,tempfile,stat,fcntl\n"
        "p=sys.argv[1]\n"
        "old,new=sys.stdin.buffer.read().split(b'\\0',1)\n"
        "with open(p,'rb') as src:\n"
        " fcntl.flock(src,fcntl.LOCK_EX)\n"
        " s=os.fstat(src.fileno())\n"
        " if not stat.S_ISREG(s.st_mode) or src.read()!=old: sys.exit(2)\n"
        " fd,t=tempfile.mkstemp(dir=os.path.dirname(p))\n"
        " try:\n"
        "  with os.fdopen(fd,'wb') as f:\n"
        "   f.write(new)\n"
        "   f.flush()\n"
        "   os.fchown(fd,s.st_uid,s.st_gid)\n"
        "   os.fchmod(fd,stat.S_IMODE(s.st_mode))\n"
        "   os.fsync(fd)\n"
        "  if not os.path.samestat(s,os.lstat(p)) or open(p,'rb').read()!=old: sys.exit(2)\n"
        "  os.replace(t,p)\n"
        " finally:\n"
        "  if os.path.exists(t): os.unlink(t)\n";
    FILE *stream=tmpfile();
    if(!stream){
        return 0;
    }
    int ok=0;
    if(fputs(old,stream)>=0&&fputc(0,stream)>=0&&fputs(next,stream)>=0&&
        fseek(stream,0,SEEK_SET)==0){
        int fd=fileno(stream);
        char *dir=SDL_strdup(path);
        if(!dir){
            fclose(stream);
            return 0;
        }
        *strrchr(dir,'/')=0;
        int elevate=access(path,W_OK)!=0||access(dir,W_OK)!=0;
        SDL_free(dir);
        pid_t pid=fork();
        if(pid==0){
            if(dup2(fd,STDIN_FILENO)<0){
                _exit(1);
            }
            if(elevate){
                execl("/usr/bin/pkexec","pkexec","/usr/bin/python3","-IS","-c",script,path,(char *)NULL);
            }else{
                execl("/usr/bin/python3","python3","-IS","-c",script,path,(char *)NULL);
            }
            _exit(1);
        }
        int status;
        if(pid>0){
            pid_t result;
            do{
                result=waitpid(pid,&status,0);
            }while(result<0&&errno==EINTR);
            ok=result==pid&&WIFEXITED(status)&&WEXITSTATUS(status)==0;
        }
    }
    fclose(stream);
    return ok;
}

static int source_store(pacman_sources_t *sources,const char *old,const char *next){
    if(!source_backup(sources->path,old)){
        sdlgui_message_fmt(_("Backup failed. Configuration unchanged."));
        return 0;
    }
    if(!source_replace(sources->path,old,next)){
        sdlgui_message_fmt(_("Could not save %s"),sources->path);
        return 0;
    }
    sdlgui_message_fmt(_("Saved %s"),sources->path);
    return 1;
}

static void source_repo_save(pacman_sources_t *sources){
    const char *old=sources->saved?sources->saved:sources->original;
    if(!source_disk_current(sources,old)){
        return;
    }
    char **names=NULL,**addresses=NULL;
    size_t rows=0;
    if(!source_read_repo_rows(sources,&names,&addresses,&rows)){
        return;
    }
    if(source_repo_same(sources,names,addresses,rows)){
        sdlgui_message_fmt(_("No changes"));
        goto done;
    }
    ini_t next_doc={0};
    char *next=source_repo_build(sources,names,addresses,rows,&next_doc);
    if(!next){
        goto done;
    }
    if(!strcmp(next,old)){
        sdlgui_message_fmt(_("No changes"));
        ini_unload(&next_doc);
        SDL_free(next);
        goto done;
    }
    if(source_store(sources,old,next)){
        ini_unload(&sources->doc);
        sources->doc=next_doc;
        next_doc=(ini_t){0};
        SDL_free(sources->saved);
        sources->saved=next;
        next=NULL;
        for(size_t i=0;i<rows;i++){
            widget_table_set_cell(sources->table,i,0,names[i]);
            widget_table_set_cell(sources->table,i,1,addresses[i]);
        }
    }else{
        ini_unload(&next_doc);
        SDL_free(next);
    }
done:
    source_free_list(names,rows);
    source_free_list(addresses,rows);
}

static void source_mirror_save(pacman_sources_t *sources){
    const char *old=sources->saved?sources->saved:sources->original;
    if(!source_disk_current(sources,old)){
        return;
    }
    char **values=NULL;
    size_t count=0;
    if(!source_read_mirror_rows(sources,&values,&count)){
        return;
    }
    if(source_mirror_same(old,values,count)){
        sdlgui_message_fmt(_("No changes"));
        goto done;
    }
    char *next=source_mirror_build(sources,values,count);
    if(!next){
        goto done;
    }
    if(!strcmp(next,old)){
        sdlgui_message_fmt(_("No changes"));
        SDL_free(next);
        goto done;
    }
    if(source_store(sources,old,next)){
        SDL_free(sources->saved);
        sources->saved=next;
        next=NULL;
        for(size_t i=0;i<count;i++){
            widget_table_set_cell(sources->table,i,0,values[i]);
        }
    }else{
        SDL_free(next);
    }
done:
    source_free_list(values,count);
}

static int source_load_file(pacman_sources_t *sources,layout_list_t *list,int mirrors,const char *path){
    size_t length=0;
    sources->list=list;
    sources->path=path;
    sources->mirrors=mirrors;
    char *text=SDL_LoadFile(sources->path,&length);
    if(!text||strlen(text)!=length){
        SDL_free(text);
        sources->original=NULL;
        widget_item_t *item=widget_item_create_raw(NULL,0,sources->path,
            _("Cannot read configuration"),WIDGET_ITEM_TAB,NULL);
        return source_add(list,item);
    }
    sources->original=text;
    if(mirrors){
        char **values=NULL;
        size_t count=0;
        if(!source_mirror_extract(text,&values,&count,&sources->notes)){
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to read configuration"));
            return 0;
        }
        widget_table_t *table=source_table_create(list,count,1,_("Address"),NULL);
        if(!table){
            source_free_list(values,count);
            return 0;
        }
        sources->table=table;
        for(size_t i=0;i<count;i++){
            if(!widget_table_set_cell(table,i,0,values[i])){
                source_free_list(values,count);
                return 0;
            }
        }
        source_free_list(values,count);
        return 1;
    }
    sources->doc=ini_load_from_memory(text);
    char **order=NULL;
    size_t order_count=0;
    if(source_header_order(text,&order,&order_count)){
        if(!source_order_sections(&sources->doc,order,order_count)){
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to order sections"));
        }
    }else{
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to read section order"));
    }
    source_free_list(order,order_count);
    size_t rows=0;
    for(size_t i=0;i<sources->doc.section_size;i++){
        if(source_is_repo_section(&sources->doc.sections[i])){
            rows++;
        }
    }
    widget_table_t *table=source_table_create(list,rows,2,_("Repositories"),_("Address"));
    if(!table){
        return 0;
    }
    sources->table=table;
    size_t row=0;
    for(size_t i=0;i<sources->doc.section_size&&row<rows;i++){
        ini_section_t *section=&sources->doc.sections[i];
        if(!source_is_repo_section(section)){
            continue;
        }
        const char *address=source_address(section,NULL);
        if(!widget_table_set_cell(table,row,0,section->name)||
            !widget_table_set_cell(table,row,1,address?address:"")){
            return 0;
        }
        row++;
    }
    return 1;
}

int pacman_sources_load(pacman_sources_t *sources,layout_list_t *list,int mirrors){
    return source_load_file(sources,list,mirrors,
        mirrors?"/etc/pacman.d/mirrorlist":"/etc/pacman.conf");
}

void pacman_sources_clear(pacman_sources_t *sources){
    if(!sources){
        return;
    }
    SDL_free(sources->original);
    SDL_free(sources->saved);
    SDL_free(sources->notes);
    ini_unload(&sources->doc);
    memset(sources,0,sizeof(*sources));
}

void pacman_sources_save(pacman_sources_t *sources){
    if(!sources||!sources->original||!sources->table||
        pacman_action_busy()||!pacman_installed_ready()){
        sdlgui_message_fmt(_("Configuration unavailable or operation in progress"));
        return;
    }
    if(sources->mirrors){
        source_mirror_save(sources);
    }else{
        source_repo_save(sources);
    }
}
#endif
