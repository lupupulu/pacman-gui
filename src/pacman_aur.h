#ifndef PACMAN_AUR_H
#define PACMAN_AUR_H

#include <SDL3/SDL.h>

int alpm_run_cancelable(char *const argv[],char **output,SDL_AtomicInt *stop);
int alpm_name_valid(const char *name);
typedef void (*aur_row_t)(const char *,const char *,const char *,int);
int pacman_aur_query(const char *keyword,char **names,size_t count,aur_row_t row);
char *pacman_aur_details(char *name,SDL_AtomicInt *stop,char **raw_script);
int pacman_aur_install(char *name);
int pacman_aur_review(const char *dir);

#endif
