/* SPDX-License-Identifier: LGPL-3.0-or-later */
#ifndef PACMAN_CONFIG_H
#define PACMAN_CONFIG_H

#include "CDS/confc.h"

#define PACMAN_AUR_URL "https://aur.archlinux.org"
#define PACMAN_FLATHUB_URL "https://flathub.org/repo/flathub.flatpakrepo"

ini_t pacman_config_load(const char *backend);
int pacman_config_save(const char *backend,ini_t *doc);
const char *pacman_config_get(ini_t *doc,const char *key,const char *fallback);
int pacman_config_valid(const char *key,const char *value);
int pacman_config_env_name(const char *key);

#endif
