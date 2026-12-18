#ifndef PACMAN_I18N_H
#define PACMAN_I18N_H

#include <stddef.h>

typedef struct {
    const char *msgid;
    const char *msgstr;
}pacman_i18n_entry_t;

typedef struct {
    const char *locale;
    const pacman_i18n_entry_t *entries;
    size_t count;
}pacman_i18n_catalog_t;

/* 由 gen_android_locales.py 根据 po 目录中的翻译文件生成。 */
extern const pacman_i18n_catalog_t pacman_i18n_catalogs[];
extern const size_t pacman_i18n_catalog_count;

/* 根据 Android 系统的首选语言选择内嵌的翻译表。 */
void pacman_i18n_init(void);

#endif
