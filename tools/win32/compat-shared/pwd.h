/* MSVC 和 MinGW 的兼容 pwd.h：项目里的 CDS/confc 在实现段直接调用
 * getpwuid/getpwnam 做 ~ 展开，Windows 上没有这些接口。返回 NULL 让调用方
 * 回退到 HOME/USERPROFILE 环境变量；getuid 固定为 0。 */
#ifndef PACMAN_COMPAT_PWD_H
#define PACMAN_COMPAT_PWD_H

#include <stddef.h>

struct passwd{
    char *pw_name;
    char *pw_passwd;
    unsigned pw_uid;
    unsigned pw_gid;
    char *pw_gecos;
    char *pw_dir;
    char *pw_shell;
};

static struct passwd *getpwuid(unsigned uid){
    (void)uid;
    return NULL;
}

static struct passwd *getpwnam(const char *name){
    (void)name;
    return NULL;
}

#ifndef getuid
#define getuid() 0u
#endif

#endif
