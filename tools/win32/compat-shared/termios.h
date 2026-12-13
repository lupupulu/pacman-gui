/* Windows 兼容 termios.h：CDS 的终端行编辑在 Windows 上不启用 raw 模式，
 * 这里只提供能编译通过的结构和常量，tcgetattr/tcsetattr 直接失败。 */
#ifndef PACMAN_COMPAT_TERMIOS_H
#define PACMAN_COMPAT_TERMIOS_H

struct termios{
    unsigned c_iflag;
    unsigned c_oflag;
    unsigned c_cflag;
    unsigned c_lflag;
    char c_cc[32];
};

#define ICANON 0x0002
#define ECHO   0x0008
#define ECHOE  0x0010
#define ECHOK  0x0020
#define ECHONL 0x0040
#define TOSTOP 0x0100
#define VMIN   6
#define VTIME  5
#define TCSANOW 0

#if defined(_MSC_VER)
#define PACMAN_TERMIOS_INLINE static __inline
#else
#define PACMAN_TERMIOS_INLINE static inline
#endif

PACMAN_TERMIOS_INLINE int tcgetattr(int fd,struct termios *t){
    (void)fd;
    (void)t;
    return -1;
}

PACMAN_TERMIOS_INLINE int tcsetattr(int fd,int action,const struct termios *t){
    (void)fd;
    (void)action;
    (void)t;
    return -1;
}

#endif
