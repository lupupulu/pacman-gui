#ifndef PACMAN_AUR_H
#define PACMAN_AUR_H

#include <SDL3/SDL.h>

int alpm_run_cancelable(char *const argv[],char **output,SDL_AtomicInt *stop);
int alpm_name_valid(const char *name);
typedef void (*aur_row_t)(const char *,const char *,const char *,int);
int pacman_aur_query(const char *keyword,char **names,size_t count,aur_row_t row);
char *pacman_aur_details(char *name,SDL_AtomicInt *stop,char **raw_script);
char *pacman_aur_inspect_file(const char *path);
int pacman_aur_install_file(const char *path);
int pacman_aur_install(char *name);
void pacman_aur_review_poll(void);
int pacman_aur_review_event(const SDL_Event *event);
void pacman_aur_review_stop(void);

#endif
