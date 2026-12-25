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

int main(int argc,char **argv){
    assert(argc==2);
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(),"HOME",argv[1],1);
    sdlgui_init("test",700,500,NULL,NULL);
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
    assert(!strcmp(widget_table_get_horizontal_header(table,0),"Repositories"));
    assert(!strcmp(widget_table_get_horizontal_header(table,1),"Address"));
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
    assert(table&&table->rows==2&&table->columns==1);
    assert(table->allow_rows);
    assert(!strcmp(widget_table_get_horizontal_header(table,0),"Address"));
    assert(!strcmp(widget_table_get_cell(table,0,0),"https://a/$repo"));
    assert(!strcmp(widget_table_get_cell(table,1,0),"https://b/$repo"));
    layout_list_update(list);
    pacman_sources_save(&sources);
    check_file(path,mirrors);

    assert(widget_table_set_cell(table,0,0,"https://c/$repo"));
    assert(widget_table_set_cell(table,1,0,"https://d/$repo"));
    assert(widget_table_insert_row(table,2));
    assert(widget_table_set_cell(table,2,0,"https://e/$repo"));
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
    sdlgui_quit();
    return 0;
}
