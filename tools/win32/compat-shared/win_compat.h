/* Windows 公共兼容头：强制包含在源码前面，补齐 MSVC/MinGW 都缺的东西。 */
#ifndef PACMAN_WIN_COMPAT_H
#define PACMAN_WIN_COMPAT_H

#include <wchar.h>

#if defined(_MSC_VER)
/* MSVC 的 sys/stat.h 有 struct stat，但没有 mode_t。 */
typedef unsigned short mode_t;
#endif

/* CDS/input 的终端行编辑需要 wcwidth，Linux 由 libc 提供；
 * Windows 上统一走这里的实现，避免 MSVC 缺声明 / 运行库差异。 */
int pacman_wcwidth(wchar_t wc);
#define wcwidth(wc) pacman_wcwidth(wc)

#endif
