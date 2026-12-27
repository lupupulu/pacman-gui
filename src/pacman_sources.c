#define _POSIX_C_SOURCE 200809L
#ifdef HAVE_LIBALPM
#include <SDL3/SDL.h>
#include <stdio.h>
#include <errno.h>
#include <glob.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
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

/* confc 整份读取会合并同名键。按行解析并顺序追加，保留多个 Include 和 Server。 */
static int source_parse(pacman_sources_t *sources){
    ini_section_t *section=NULL;
    size_t length=0,capacity=0;
    for(const char *p=sources->original;*p;){
        const char *end=p+strcspn(p,"\r\n");
        const char *next=end;
        if(*next=='\r'){
            next++;
        }
        if(*next=='\n'){
            next++;
        }
        char *line=SDL_strndup(p,end-p);
        if(!line){
            return 0;
        }
        char *body=line+strspn(line," \t");
        char *equals=strchr(body,'=');
        if(equals){
            for(char *q=body;q<equals;q++){
                if(*q=='\t'){
                    *q=' ';
                }
            }
        }
        ini_t part=ini_load_from_memory(body);
        SDL_free(line);
        int ok=1;
        if(part.section_size){
            ini_section_t *src=&part.sections[0];
            if(!section||*src->name){
                ini_section_t header={.name=src->name};
                section=ini_add_section(&sources->doc,&header);
                ok=section!=NULL;
            }
            for(size_t i=0;ok&&i<src->pair_size;i++){
                ok=source_ini_append_pair(section,src->pairs[i].key,src->pairs[i].value);
            }
        }else if(sources->mirrors){
            ok=source_append(&sources->notes,&length,&capacity,p,next-p);
        }
        ini_unload(&part);
        if(!ok){
            return 0;
        }
        p=next;
    }
    char **order=NULL;
    size_t count=0;
    int ok=source_header_order(sources->original,&order,&count)&&
        source_order_sections(&sources->doc,order,count);
    source_free_list(order,count);
    return ok;
}

static ini_pair_t *source_address(ini_section_t *section){
    for(size_t i=0;i<section->pair_size;i++){
        ini_pair_t *pair=&section->pairs[i];
        if(!strcmp(pair->key,"Include")||!strcmp(pair->key,"Server")){
            return pair;
        }
    }
    return NULL;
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

/* 名称匹配优先，重命名时按原行号保留该仓库的附加指令。 */
static ini_section_t *source_take_repo(ini_section_t **sections,size_t count,size_t row,const char *name){
    for(size_t i=0;i<count;i++){
        if(sections[i]&&!strcmp(sections[i]->name,name)){
            row=i;
            break;
        }
    }
    if(row>=count){
        return NULL;
    }
    ini_section_t *section=sections[row];
    sections[row]=NULL;
    return section;
}

static ini_section_t *source_copy_section(ini_t *out,const ini_section_t *src,const char *name){
    ini_section_t section={.name=(char *)(name?name:""),.pair_size=0,.pairs=NULL};
    ini_section_t *dst=ini_add_section(out,&section);
    if(!dst){
        return NULL;
    }
    if(src){
        for(size_t i=0;i<src->pair_size;i++){
            if(!source_ini_append_pair(dst,src->pairs[i].key,src->pairs[i].value)){
                return NULL;
            }
        }
    }
    return dst;
}

static float source_toolbar_height(void){
    float height=theme_get_size("table.toolbar_height");
    return height>0.0f?height:32.0f;
}

static widget_table_t *source_table_create(layout_list_t *list,size_t rows,int mirrors){
    float height=source_toolbar_height()+SOURCE_ROW_HEIGHT*(rows+1);
    widget_table_t *table=widget_table_create(
        NULL,400.0f,height,ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL_WIDTH,
        rows,2,1,0,1,1,0,0,0
    );
    if(!table){
        return NULL;
    }
    if(!widget_table_set_horizontal_header(table,0,mirrors?_("Directive"):_("Repositories"))||
        !widget_table_set_horizontal_header(table,1,mirrors?_("Value"):_("Address"))||
        !widget_table_set_column_weight(table,1,mirrors?4.0f:3.0f)){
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
    if(!repos){
        return 0;
    }
    int same=count==rows;
    for(size_t i=0;same&&i<rows;i++){
        ini_pair_t *pair=source_address(repos[i]);
        if(strcmp(repos[i]->name,names[i])||!pair||strcmp(pair->value,addresses[i])){
            same=0;
        }
    }
    SDL_free(repos);
    return same;
}

static char *source_repo_build(pacman_sources_t *sources,char **names,
    char **addresses,size_t rows,ini_t *out){
    ini_section_t **source_sections=NULL;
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
    order=SDL_calloc(rows+1,sizeof(*order));
    if(!source_sections||!order){
        goto fail;
    }
    for(size_t i=0;i<rows;i++){
        ini_section_t *src=source_take_repo(source_sections,source_count,i,names[i]);
        ini_section_t *section=source_copy_section(out,NULL,names[i]);
        if(!section){
            goto fail;
        }
        ini_pair_t *address=src?source_address(src):NULL;
        const char *key=source_looks_like_path(addresses[i])?"Include":"Server";
        for(size_t j=0;src&&j<src->pair_size;j++){
            ini_pair_t *pair=&src->pairs[j];
            if(pair==address&&strcmp(pair->value,addresses[i])){
                if(!source_ini_append_pair(section,key,addresses[i])){
                    goto fail;
                }
            }else if(!source_ini_append_pair(section,pair->key,pair->value)){
                goto fail;
            }
        }
        if(!address&&!source_ini_append_pair(section,key,addresses[i])){
            goto fail;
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
    SDL_free(order);
    return next;
fail:
    SDL_free(source_sections);
    SDL_free(order);
    ini_unload(out);
    memset(out,0,sizeof(*out));
    return NULL;
}

static int source_disk_current(pacman_sources_t *sources,const char *old){
    struct stat st;
    int exists=lstat(sources->path,&st)==0;
    int absent=!exists&&errno==ENOENT;
    size_t length=0;
    char *current=!sources->missing&&exists&&S_ISREG(st.st_mode)?SDL_LoadFile(sources->path,&length):NULL;
    int same=sources->missing?absent:current&&length==strlen(old)&&!memcmp(current,old,length);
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
static int source_replace(const char *path,const char *old,const char *next,int create){
    static const char script[]=
        "import os,sys,tempfile,stat,fcntl\n"
        "p=sys.argv[1]\n"
        "old,new=sys.stdin.buffer.read().split(b'\\0',1)\n"
        "if sys.argv[2]=='create':\n"
        " fd,t=tempfile.mkstemp(dir=os.path.dirname(p))\n"
        " try:\n"
        "  with os.fdopen(fd,'wb') as f:\n"
        "   f.write(new)\n"
        "   f.flush()\n"
        "   os.fchmod(fd,0o644)\n"
        "   os.fsync(fd)\n"
        "  os.link(t,p)\n"
        " finally:\n"
        "  os.unlink(t)\n"
        " sys.exit(0)\n"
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
        char *slash=strrchr(dir,'/');
        slash[slash==dir?1:0]=0;
        const char *mode=create?"create":"replace";
        int elevate=(!create&&access(path,W_OK)!=0)||access(dir,W_OK|X_OK)!=0;
        SDL_free(dir);
        pid_t pid=fork();
        if(pid==0){
            if(dup2(fd,STDIN_FILENO)<0){
                _exit(1);
            }
            if(elevate){
                execl("/usr/bin/pkexec","pkexec","/usr/bin/python3","-IS","-c",script,path,mode,(char *)NULL);
            }else{
                execl("/usr/bin/python3","python3","-IS","-c",script,path,mode,(char *)NULL);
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
    if(!sources->missing&&!source_backup(sources->path,old)){
        sdlgui_message_fmt(_("Backup failed. Configuration unchanged."));
        return 0;
    }
    if(!source_replace(sources->path,old,next,sources->missing)){
        sdlgui_message_fmt(_("Could not save %s"),sources->path);
        return 0;
    }
    sources->missing=0;
    sdlgui_message_fmt(_("Saved %s"),sources->path);
    return 1;
}

static void source_repo_save(pacman_sources_t *sources){
    const char *old=sources->original;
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
        SDL_free(sources->original);
        sources->original=next;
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

/* 段名单独占一行，重复配置项按文件顺序显示。 */
static size_t source_mirror_rows(const ini_t *doc){
    size_t rows=0;
    for(size_t i=0;i<doc->section_size;i++){
        const ini_section_t *section=&doc->sections[i];
        rows+=section->pair_size+(*section->name!=0);
    }
    return rows;
}

static int source_mirror_cell(widget_table_t *table,size_t row,const char *key,const char *value,int fill){
    if(fill){
        return widget_table_set_cell(table,row,0,key)&&widget_table_set_cell(table,row,1,value);
    }
    return !strcmp(widget_table_get_cell(table,row,0),key)&&
        !strcmp(widget_table_get_cell(table,row,1),value);
}

static int source_mirror_sync(const pacman_sources_t *file,int fill){
    if(file->table->rows!=source_mirror_rows(&file->doc)){
        return 0;
    }
    size_t row=0;
    for(size_t i=0;i<file->doc.section_size;i++){
        ini_section_t *section=&file->doc.sections[i];
        if(*section->name){
            char *header=NULL;
            if(SDL_asprintf(&header,"[%s]",section->name)<0){
                return 0;
            }
            int ok=source_mirror_cell(file->table,row++,header,"",fill);
            SDL_free(header);
            if(!ok){
                return 0;
            }
        }
        for(size_t j=0;j<section->pair_size;j++){
            ini_pair_t *pair=&section->pairs[j];
            if(!source_mirror_cell(file->table,row++,pair->key,pair->value,fill)){
                return 0;
            }
        }
    }
    return 1;
}

static char *source_mirror_build(pacman_sources_t *file){
    char *text=SDL_strdup(file->notes?file->notes:"");
    if(!text){
        return NULL;
    }
    size_t length=strlen(text),capacity=length+1;
    if(length&&text[length-1]!='\n'&&!source_append(&text,&length,&capacity,"\n",1)){
        SDL_free(text);
        return NULL;
    }
    for(size_t i=0;i<file->table->rows;i++){
        char *key=source_trim_dup(widget_table_get_cell(file->table,i,0));
        char *value=source_trim_dup(widget_table_get_cell(file->table,i,1));
        if(!key||!value){
            SDL_free(key);
            SDL_free(value);
            SDL_free(text);
            return NULL;
        }
        size_t n=strlen(key);
        int header=n>2&&key[0]=='['&&key[n-1]==']'&&!*value;
        int valid=!strpbrk(key,"=\r\n#")&&!strpbrk(value,"\r\n#")&&
            (header||(!strpbrk(key,"[] \t")&&(*value||(*key&&strcmp(key,"Server")&&strcmp(key,"Include")))));
        const char *name=*key?key:"Server";
        int ok=valid&&source_append(&text,&length,&capacity,name,strlen(name))&&
            (!*value||(source_append(&text,&length,&capacity,"=",1)&&
            source_append(&text,&length,&capacity,value,strlen(value))))&&
            source_append(&text,&length,&capacity,"\n",1);
        SDL_free(key);
        SDL_free(value);
        if(!ok){
            sdlgui_message_fmt(_("Invalid entry in %s, row %zu"),file->path,i+1);
            SDL_free(text);
            return NULL;
        }
    }
    return text;
}

static void source_mirror_save(pacman_sources_t *file){
    char *text=source_mirror_build(file);
    if(!text){
        return;
    }
    pacman_sources_t next={.original=text,.mirrors=1};
    if(!source_parse(&next)||source_mirror_rows(&next.doc)!=file->table->rows){
        sdlgui_message_fmt(_("Could not save %s"),file->path);
    }else if(source_disk_current(file,file->original)&&source_store(file,file->original,text)){
        next.path=file->path;
        file->path=NULL;
        next.table=file->table;
        next.list=file->list;
        pacman_sources_clear(file);
        *file=next;
        source_mirror_sync(file,1);
        return;
    }
    pacman_sources_clear(&next);
}

static int source_can_create(const char *path){
    struct stat st;
    if(lstat(path,&st)==0||errno!=ENOENT){
        return 0;
    }
    const char *slash=strrchr(path,'/');
    if(!slash||!slash[1]){
        return 0;
    }
    char *dir=SDL_strndup(path,slash==path?1:(size_t)(slash-path));
    struct statvfs fs;
    int ok=dir&&stat(dir,&st)==0&&S_ISDIR(st.st_mode)&&statvfs(dir,&fs)==0&&
        !(fs.f_flag&ST_RDONLY)&&strlen(slash+1)<=fs.f_namemax;
    SDL_free(dir);
    return ok;
}

static int source_label(layout_list_t *list,const char *text){
    return source_add(list,layout_label_create(
        NULL,400,36,ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL_WIDTH,ALIGN_POS_LEFT,
        theme_obtain_font(theme_get_font(TEXT_CONTEXT),theme_get_text_size(TEXT_CONTEXT)),
        text,theme_get_text_color(TEXT_CONTEXT)
    ));
}

static int source_load(pacman_sources_t *sources,layout_list_t *list,int mirrors,
    const char *path,const pacman_sources_t *draft){
    sources->list=list;
    sources->path=SDL_strdup(path);
    sources->mirrors=mirrors;
    if(!sources->path){
        return 0;
    }
    size_t length=0;
    struct stat st;
    if(draft){
        sources->missing=draft->missing;
        length=strlen(draft->original);
        sources->original=SDL_strdup(draft->original);
    }else if(stat(path,&st)==0&&S_ISREG(st.st_mode)){
        sources->original=SDL_LoadFile(path,&length);
    }else if(mirrors&&source_can_create(path)){
        sources->missing=1;
        sources->original=SDL_strdup("");
    }
    if(!sources->original||strlen(sources->original)!=length){
        return source_add(list,widget_item_create_raw(
            NULL,0,path,_("Cannot read configuration"),WIDGET_ITEM_WITH_BUTTON,NULL
        ));
    }
    if(!source_parse(sources)){
        return 0;
    }
    if(mirrors){
        size_t rows=draft?draft->table->rows:source_mirror_rows(&sources->doc);
        if(!source_label(list,path)){
            return 0;
        }
        sources->table=source_table_create(list,rows,1);
        if(!sources->table){
            return 0;
        }
        if(!draft){
            return source_mirror_sync(sources,1);
        }
        for(size_t i=0;i<rows;i++){
            if(!source_mirror_cell(sources->table,i,widget_table_get_cell(draft->table,i,0),
                widget_table_get_cell(draft->table,i,1),1)){
                return 0;
            }
        }
        return 1;
    }
    size_t rows=0;
    for(size_t i=0;i<sources->doc.section_size;i++){
        rows+=source_is_repo_section(&sources->doc.sections[i]);
    }
    sources->table=source_table_create(list,rows,0);
    if(!sources->table){
        return 0;
    }
    size_t row=0;
    for(size_t i=0;i<sources->doc.section_size;i++){
        ini_section_t *section=&sources->doc.sections[i];
        if(!source_is_repo_section(section)){
            continue;
        }
        ini_pair_t *address=source_address(section);
        if(!widget_table_set_cell(sources->table,row,0,section->name)||
            !widget_table_set_cell(sources->table,row,1,address?address->value:"")){
            return 0;
        }
        row++;
    }
    return 1;
}

static int source_load_file(pacman_sources_t *sources,layout_list_t *list,int mirrors,const char *path){
    return source_load(sources,list,mirrors,path,NULL);
}

int pacman_sources_load(pacman_sources_t *sources,layout_list_t *list){
    return source_load_file(sources,list,0,"/etc/pacman.conf");
}

void pacman_sources_clear(pacman_sources_t *sources){
    if(!sources){
        return;
    }
    SDL_free(sources->path);
    SDL_free(sources->original);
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
        if(!source_mirror_sync(sources,0)){
            source_mirror_save(sources);
        }
    }else{
        source_repo_save(sources);
    }
}

static int source_collect_pattern(char ***paths,size_t *count,size_t *capacity,const char *path){
    if(!path||!*path){
        return 1;
    }
    if(!strpbrk(path,"*?[")){
        return source_name_add(paths,count,capacity,path,strlen(path));
    }
    glob_t matches={0};
    int status=glob(path,0,NULL,&matches);
    int ok=status==0||status==GLOB_NOMATCH;
    for(size_t i=0;ok&&i<matches.gl_pathc;i++){
        const char *match=matches.gl_pathv[i];
        ok=source_name_add(paths,count,capacity,match,strlen(match));
    }
    globfree(&matches);
    return ok;
}

static int source_collect_path(char ***paths,size_t *count,size_t *capacity,
    const char *config,const char *path){
    if(source_looks_like_path(path)){
        return source_collect_pattern(paths,count,capacity,path);
    }
    const char *slash=strrchr(config,'/');
    if(!slash||!*path){
        return 1;
    }
    char *absolute=NULL;
    if(SDL_asprintf(&absolute,"%.*s/%s",(int)(slash-config),config,path)<0){
        return 0;
    }
    int ok=source_collect_pattern(paths,count,capacity,absolute);
    SDL_free(absolute);
    return ok;
}

/* 使用当前表格而非磁盘快照，仓库尚未保存时也能编辑新引用的文件。 */
static int source_collect_paths(pacman_sources_t *repos,char ***paths,size_t *count){
    size_t capacity=0,n=0;
    ini_section_t **sections=source_repo_list(&repos->doc,&n);
    if(!sections){
        return 0;
    }
    int ok=1;
    for(size_t i=0;ok&&repos->table&&i<repos->table->rows;i++){
        char *address=source_trim_dup(widget_table_get_cell(repos->table,i,1));
        if(!address){
            ok=0;
            break;
        }
        const char *name=widget_table_get_cell(repos->table,i,0);
        ini_section_t *section=source_take_repo(sections,n,i,name);
        ini_pair_t *first=section?source_address(section):NULL;
        if(source_looks_like_path(address)||(first&&!strcmp(first->key,"Include")&&
            !strcmp(address,first->value))){
            ok=source_collect_path(paths,count,&capacity,repos->path,address);
        }
        SDL_free(address);
        if(section){
            for(size_t j=0;ok&&j<section->pair_size;j++){
                ini_pair_t *pair=&section->pairs[j];
                if(pair!=first&&!strcmp(pair->key,"Include")){
                    ok=source_collect_path(paths,count,&capacity,repos->path,pair->value);
                }
            }
        }
    }
    SDL_free(sections);
    return ok;
}

int pacman_mirrors_load(pacman_mirrors_t *out,layout_list_t *list,pacman_sources_t *repos,
    const pacman_mirrors_t *previous){
    char **paths=NULL;
    size_t count=0;
    out->list=list;
    int ok=source_collect_paths(repos,&paths,&count);
    if(ok&&!count){
        ok=source_label(list,_("No mirror files referenced by repositories"));
    }else if(ok){
        out->files=SDL_calloc(count,sizeof(*out->files));
        ok=out->files!=NULL;
    }
    for(size_t i=0;ok&&i<count;i++){
        const pacman_sources_t *draft=NULL;
        for(size_t j=0;previous&&j<previous->count;j++){
            const pacman_sources_t *old=&previous->files[j];
            if(!strcmp(old->path,paths[i])&&old->table&&!source_mirror_sync(old,0)){
                draft=old;
                break;
            }
        }
        ok=source_load(&out->files[out->count++],list,1,paths[i],draft);
    }
    source_free_list(paths,count);
    return ok;
}

void pacman_mirrors_clear(pacman_mirrors_t *mirrors){
    for(size_t i=0;i<mirrors->count;i++){
        pacman_sources_clear(&mirrors->files[i]);
    }
    SDL_free(mirrors->files);
    *mirrors=(pacman_mirrors_t){0};
}

void pacman_mirrors_save(pacman_mirrors_t *mirrors){
    int changed=0;
    for(size_t i=0;i<mirrors->count;i++){
        pacman_sources_t *file=&mirrors->files[i];
        if(file->table&&!source_mirror_sync(file,0)){
            changed=1;
            pacman_sources_save(file);
        }
    }
    if(!changed){
        sdlgui_message_fmt(_("No changes"));
    }
}
#endif
