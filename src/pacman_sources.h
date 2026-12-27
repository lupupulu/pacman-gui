#ifndef PACMAN_SOURCES_H
#define PACMAN_SOURCES_H

#include "sdlgui.h"
#include "widget.h"
#include "CDS/confc.h"

typedef struct {
    layout_list_t *list;
    char *path;
    char *original;
    char *notes;
    ini_t doc;
    widget_table_t *table;
    int mirrors;
    int missing;
}pacman_sources_t;

typedef struct {
    layout_list_t *list;
    pacman_sources_t *files;
    size_t count;
}pacman_mirrors_t;

int pacman_mirrors_load(pacman_mirrors_t *out,layout_list_t *list,pacman_sources_t *repos,
    const pacman_mirrors_t *previous);
void pacman_mirrors_clear(pacman_mirrors_t *mirrors);
void pacman_mirrors_save(pacman_mirrors_t *mirrors);
layout_t *init_ui_pacman_sources(void);
int pacman_sources_load(pacman_sources_t *sources,layout_list_t *list);
void pacman_sources_clear(pacman_sources_t *sources);
void pacman_sources_save(pacman_sources_t *sources);
float pacman_sources_table_height(const pacman_sources_t *sources);
#endif
