#ifndef PACMAN_SOURCES_H
#define PACMAN_SOURCES_H

#include "sdlgui.h"
#include "widget.h"
#include "CDS/confc.h"

typedef struct {
    layout_list_t *list;
    const char *path;
    char *original;
    char *saved;
    char *notes;
    ini_t doc;
    widget_table_t *table;
    int mirrors;
}pacman_sources_t;

layout_t *init_ui_pacman_sources(void);
int pacman_sources_load(pacman_sources_t *sources,layout_list_t *list,int mirrors);
void pacman_sources_clear(pacman_sources_t *sources);
void pacman_sources_save(pacman_sources_t *sources);
float pacman_sources_table_height(const pacman_sources_t *sources);
#endif
