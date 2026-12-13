/* 强制包含的 MSVC 适配头：屏蔽 GCC 扩展，补齐项目里缺失的定义。 */
#ifndef PACMAN_MSVC_FORCE_H
#define PACMAN_MSVC_FORCE_H

#if defined(_MSC_VER)
/* sdlgui.h 在函数声明前用了 __attribute__((format(...)))，MSVC 不认识。 */
#define __attribute__(x)
#include <win_compat.h>
/* CDS 的头文件用 GCC 预定义宏声明 size_t。 */
#ifdef _WIN64
#define __SIZE_TYPE__ unsigned __int64
#else
#define __SIZE_TYPE__ unsigned int
#endif
#endif

#endif
