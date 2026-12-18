#include <SDL3/SDL.h>
#include "pacman_i18n.h"

static const pacman_i18n_catalog_t *catalog=NULL;

static int locale_matches(const char *left,const char *right){
    return left!=NULL&&right!=NULL&&SDL_strcasecmp(left,right)==0;
}

static const pacman_i18n_catalog_t *catalog_find(const char *language,const char *country){
    if(language==NULL){
        return NULL;
    }
    char name[64];
    if(country!=NULL&&country[0]!='\0'){
        SDL_snprintf(name,sizeof(name),"%s_%s",language,country);
        for(size_t i=0;i<pacman_i18n_catalog_count;i++){
            if(locale_matches(pacman_i18n_catalogs[i].locale,name)){
                return &pacman_i18n_catalogs[i];
            }
        }
    }
    for(size_t i=0;i<pacman_i18n_catalog_count;i++){
        if(locale_matches(pacman_i18n_catalogs[i].locale,language)){
            return &pacman_i18n_catalogs[i];
        }
    }
    return NULL;
}

void pacman_i18n_init(void){
    catalog=NULL;
    int count=0;
    SDL_Locale **locales=SDL_GetPreferredLocales(&count);
    if(locales==NULL){
        return;
    }
    for(int i=0;i<count;i++){
        SDL_Locale *locale=locales[i];
        if(locale==NULL||locale->language==NULL){
            continue;
        }
        catalog=catalog_find(locale->language,locale->country);
        if(catalog!=NULL){
            break;
        }
    }
    SDL_free(locales);
}

static const char *translate(const char *msgid){
    if(msgid==NULL||catalog==NULL){
        return msgid;
    }
    for(size_t i=0;i<catalog->count;i++){
        if(SDL_strcmp(catalog->entries[i].msgid,msgid)==0){
            return catalog->entries[i].msgstr;
        }
    }
    return msgid;
}

char *gettext(const char *msgid){
    return (char *)translate(msgid);
}

char *dgettext(const char *domainname,const char *msgid){
    (void)domainname;
    return (char *)translate(msgid);
}

char *bindtextdomain(const char *domainname,const char *dirname){
    (void)domainname;
    return (char *)(dirname!=NULL?dirname:"");
}

char *bind_textdomain_codeset(const char *domainname,const char *codeset){
    (void)domainname;
    return (char *)(codeset!=NULL?codeset:"UTF-8");
}

char *textdomain(const char *domainname){
    (void)domainname;
    return "pacman-gui";
}
