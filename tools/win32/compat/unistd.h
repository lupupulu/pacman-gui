/* MSVC 兼容层：sdlgui/CDS 用到 POSIX 名字，映射到 MSVC 的 _xxx 版本。 */
#ifndef PACMAN_COMPAT_UNISTD_H
#define PACMAN_COMPAT_UNISTD_H
#include <io.h>
#include <process.h>
#include <stdlib.h>

#ifndef R_OK
#define R_OK 4
#endif

#ifndef _SSIZE_T_DEFINED
typedef long long ssize_t;
#endif

#define access _access
#define open   _open
#define close  _close
#define read   _read
#define write  _write
#define isatty _isatty
#endif
