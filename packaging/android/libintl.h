#ifndef LIBINTL_H
#define LIBINTL_H

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__)||defined(__clang__)
char *gettext(const char *msgid) __attribute__((format_arg(1)));
char *dgettext(const char *domainname,const char *msgid) __attribute__((format_arg(2)));
#else
char *gettext(const char *msgid);
char *dgettext(const char *domainname,const char *msgid);
#endif
char *bindtextdomain(const char *domainname,const char *dirname);
char *bind_textdomain_codeset(const char *domainname,const char *codeset);
char *textdomain(const char *domainname);

#ifdef __cplusplus
}
#endif

#endif
