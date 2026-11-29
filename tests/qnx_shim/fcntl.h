/* qnx_shim: fcntl.h subset. */
#ifndef QNX_SHIM_FCNTL_H
#define QNX_SHIM_FCNTL_H

#include <sys/types.h>

#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_CREAT 0x100
#define O_TRUNC 0x200

int open(const char *path, int flags, ...);

#endif
