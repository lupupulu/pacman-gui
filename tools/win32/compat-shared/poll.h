/* Windows 兼容 poll.h：CDS 的终端输入用 poll 等待 stdin，这里返回失败，
 * 调用方会退化成阻塞读。 */
#ifndef PACMAN_COMPAT_POLL_H
#define PACMAN_COMPAT_POLL_H

struct pollfd{
    int fd;
    short events;
    short revents;
};

#define POLLIN  0x0001
#define POLLOUT 0x0004
#define POLLERR 0x0008
#define POLLHUP 0x0010

#if defined(_MSC_VER)
#define PACMAN_POLL_INLINE static __inline
#else
#define PACMAN_POLL_INLINE static inline
#endif

PACMAN_POLL_INLINE int poll(struct pollfd *fds,unsigned long nfds,int timeout){
    (void)fds;
    (void)nfds;
    (void)timeout;
    return -1;
}

#endif
