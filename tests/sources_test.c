#include "../src/pacman_sources.c"
#include <assert.h>

int pacman_action_busy(void){
    return 0;
}

int pacman_installed_ready(void){
    return 1;
}

static void check_file(const char *path,const char *expected){
    char *content=SDL_LoadFile(path,NULL);
    assert(content&&!strcmp(content,expected));
    SDL_free(content);
}

static void clear_mirrors(pacman_mirrors_t *mirrors){
    layout_detach(&mirrors->list->l);
    layout_delete(&mirrors->list->l);
    pacman_mirrors_clear(mirrors);
}

static void check_mirrors(const char *dir){
    char config[1024],first[1024],second[1024],missing[1024],text[8192];
    snprintf(config,sizeof(config),"%s/repos.conf",dir);
    snprintf(first,sizeof(first),"%s/first",dir);
    snprintf(second,sizeof(second),"%s/second",dir);
    snprintf(missing,sizeof(missing),"%s/new-list",dir);
    snprintf(text,sizeof(text),
        "[options]\nInclude=/ignore\n[core]\nInclude=%s\nInclude=%s\n"
        "[extra]\nInclude=%s\n[custom]\nServer=https://example.org\n",
        first,second,first
    );
    assert(SDL_SaveFile(config,text,strlen(text)));
    const char *a="Server=https://a\nServer=https://b\n";
    const char *b="SigLevel=Required\nServer=https://c\n";
    assert(SDL_SaveFile(first,a,strlen(a))&&SDL_SaveFile(second,b,strlen(b)));
    layout_list_t *list=layout_list_create(NULL,600,400,ALIGN_POS_FREE,ALIGN_SIZE_FIXED,0,NULL);
    pacman_sources_t repos={0};
    assert(source_load_file(&repos,list,0,config));
    assert(repos.table->column_weights[1]==3.0f);
    pacman_mirrors_t mirrors={0},next={0};
    layout_list_t *view=layout_list_create(NULL,600,400,ALIGN_POS_FREE,ALIGN_SIZE_FIXED,0,NULL);
    assert(pacman_mirrors_load(&mirrors,view,&repos,NULL));
    assert(mirrors.count==2&&view->sons.size==4);
    assert(!strcmp(mirrors.files[0].path,first)&&!strcmp(mirrors.files[1].path,second));
    assert(mirrors.files[0].table->column_weights[1]==4.0f);
    assert(!strcmp(widget_table_get_cell(mirrors.files[1].table,0,0),"SigLevel"));
    assert(widget_table_set_cell(mirrors.files[0].table,1,1,"https://edited"));
    assert(widget_table_insert_row(repos.table,3));
    assert(widget_table_set_cell(repos.table,3,0,"new"));
    assert(widget_table_set_cell(repos.table,3,1,missing));
    view=layout_list_create(NULL,600,400,ALIGN_POS_FREE,ALIGN_SIZE_FIXED,0,NULL);
    assert(pacman_mirrors_load(&next,view,&repos,&mirrors));
    clear_mirrors(&mirrors);
    assert(next.count==3&&next.files[2].missing&&access(missing,F_OK)!=0);
    assert(!strcmp(widget_table_get_cell(next.files[0].table,1,1),"https://edited"));
    pacman_sources_save(&repos);
    char *saved=SDL_LoadFile(config,NULL);
    assert(saved&&strstr(saved,"[new]\nInclude=")&&strstr(saved,second));
    SDL_free(saved);
    widget_table_t *table=next.files[2].table;
    assert(table&&widget_table_insert_row(table,0));
    assert(widget_table_set_cell(table,0,1,"https://new"));
    pacman_mirrors_save(&next);
    check_file(first,"Server=https://a\nServer=https://edited\n");
    check_file(second,b);
    check_file(missing,"Server=https://new\n");
    assert(!next.files[2].missing);
    assert(widget_table_remove_row(repos.table,3));
    view=layout_list_create(NULL,600,400,ALIGN_POS_FREE,ALIGN_SIZE_FIXED,0,NULL);
    assert(pacman_mirrors_load(&mirrors,view,&repos,&next));
    assert(mirrors.count==2);
    clear_mirrors(&next);
    clear_mirrors(&mirrors);

    char pattern[1100],conflict[1100];
    snprintf(pattern,sizeof(pattern),"%s/[fs]*",dir);
    snprintf(conflict,sizeof(conflict),"%s/conflict",dir);
    assert(widget_table_set_cell(repos.table,0,1,pattern));
    assert(widget_table_set_cell(repos.table,1,1,conflict));
    view=layout_list_create(NULL,600,400,ALIGN_POS_FREE,ALIGN_SIZE_FIXED,0,NULL);
    assert(pacman_mirrors_load(&mirrors,view,&repos,NULL));
    assert(mirrors.count==3&&mirrors.files[2].missing);
    table=mirrors.files[2].table;
    assert(widget_table_insert_row(table,0)&&widget_table_set_cell(table,0,1,"https://new"));
    assert(SDL_SaveFile(conflict,"external",8));
    pacman_mirrors_save(&mirrors);
    check_file(conflict,"external");
    clear_mirrors(&mirrors);
    layout_detach(&list->l);
    layout_delete(&list->l);
    pacman_sources_clear(&repos);
}

int main(int argc,char **argv){
    assert(argc==2);
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(),"HOME",argv[1],1);
    sdlgui_init("test",700,500,NULL,NULL,"pacman-gui");
    char path[1024];
    snprintf(path,sizeof(path),"%s/pacman.conf",argv[1]);
    const char *old=
        "[options]\n"
        "Architecture=auto\n"
        "# note\n"
        "[core]\n"
        "Include=/etc/pacman.d/mirrorlist\n"
        "[extra]\n"
        "Server=https://a/$repo\n";
    assert(SDL_SaveFile(path,old,strlen(old)));
    layout_list_t *list=layout_list_create(NULL,600,400,ALIGN_POS_FREE,ALIGN_SIZE_FIXED,0,NULL);
    pacman_sources_t sources={0};
    assert(source_load_file(&sources,list,0,path));
    widget_table_t *table=sources.table;
    assert(table&&table->rows==2&&table->columns==2);
    assert(table->allow_rows);
    assert(!strcmp(widget_table_get_horizontal_header(table,0),_("Repositories")));
    assert(!strcmp(widget_table_get_horizontal_header(table,1),_("Address")));
    assert(!strcmp(widget_table_get_cell(table,0,0),"core"));
    assert(!strcmp(widget_table_get_cell(table,0,1),"/etc/pacman.d/mirrorlist"));
    assert(!strcmp(widget_table_get_cell(table,1,0),"extra"));
    assert(!strcmp(widget_table_get_cell(table,1,1),"https://a/$repo"));
    assert(pacman_sources_table_height(&sources)>0.0f);
    layout_list_update(list);
    pacman_sources_save(&sources);
    check_file(path,old);

    assert(widget_table_insert_row(table,2));
    assert(widget_table_set_cell(table,2,0,"custom"));
    assert(widget_table_set_cell(table,2,1,"https://c/$repo/os/$arch"));
    pacman_sources_save(&sources);
    const char *added=
        "[options]\n"
        "Architecture=auto\n"
        "[core]\n"
        "Include=/etc/pacman.d/mirrorlist\n"
        "[extra]\n"
        "Server=https://a/$repo\n"
        "[custom]\n"
        "Server=https://c/$repo/os/$arch\n";
    check_file(path,added);

    assert(widget_table_set_cell(table,0,1,"https://core/$repo/os/$arch"));
    pacman_sources_save(&sources);
    check_file(path,
        "[options]\n"
        "Architecture=auto\n"
        "[core]\n"
        "Server=https://core/$repo/os/$arch\n"
        "[extra]\n"
        "Server=https://a/$repo\n"
        "[custom]\n"
        "Server=https://c/$repo/os/$arch\n");
    assert(widget_table_set_cell(table,0,1,"/etc/pacman.d/mirrorlist"));
    pacman_sources_save(&sources);
    check_file(path,added);

    assert(widget_table_remove_row(table,0));
    pacman_sources_save(&sources);
    const char *removed=
        "[options]\n"
        "Architecture=auto\n"
        "[extra]\n"
        "Server=https://a/$repo\n"
        "[custom]\n"
        "Server=https://c/$repo/os/$arch\n";
    check_file(path,removed);

    assert(widget_table_set_cell(table,0,0,"extra2"));
    pacman_sources_save(&sources);
    const char *renamed=
        "[options]\n"
        "Architecture=auto\n"
        "[extra2]\n"
        "Server=https://a/$repo\n"
        "[custom]\n"
        "Server=https://c/$repo/os/$arch\n";
    check_file(path,renamed);

    assert(SDL_SaveFile(path,"external\n",9));
    pacman_sources_save(&sources);
    check_file(path,"external\n");

    layout_detach(&list->l);
    layout_delete(&list->l);
    pacman_sources_clear(&sources);

    sources=(pacman_sources_t){0};
    list=layout_list_create(NULL,600,400,ALIGN_POS_FREE,ALIGN_SIZE_FIXED,0,NULL);
    snprintf(path,sizeof(path),"%s/mirrorlist",argv[1]);
    const char *mirrors="# Region\r\n# comment\nServer = https://a/$repo\nServer = https://b/$repo\n";
    assert(SDL_SaveFile(path,mirrors,strlen(mirrors)));
    assert(source_load_file(&sources,list,1,path));
    table=sources.table;
    assert(table&&table->rows==2&&table->columns==2);
    assert(table->allow_rows);
    assert(!strcmp(widget_table_get_horizontal_header(table,0),_("Directive")));
    assert(!strcmp(widget_table_get_cell(table,0,1),"https://a/$repo"));
    assert(!strcmp(widget_table_get_cell(table,1,1),"https://b/$repo"));
    layout_list_update(list);
    pacman_sources_save(&sources);
    check_file(path,mirrors);

    assert(widget_table_set_cell(table,0,1,"https://c/$repo"));
    assert(widget_table_set_cell(table,1,1,"https://d/$repo"));
    assert(widget_table_insert_row(table,2));
    assert(widget_table_set_cell(table,2,1,"https://e/$repo"));
    pacman_sources_save(&sources);
    check_file(path,"# Region\r\n# comment\n"
        "Server=https://c/$repo\n"
        "Server=https://d/$repo\n"
        "Server=https://e/$repo\n");

    assert(widget_table_remove_row(table,1));
    pacman_sources_save(&sources);
    check_file(path,"# Region\r\n# comment\n"
        "Server=https://c/$repo\n"
        "Server=https://e/$repo\n");
    layout_detach(&list->l);
    layout_delete(&list->l);
    pacman_sources_clear(&sources);
    check_mirrors(argv[1]);
    sdlgui_quit();
    return 0;
}
