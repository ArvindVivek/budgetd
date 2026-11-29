/* qnx_shim: sys/wait.h subset. */
#ifndef QNX_SHIM_SYS_WAIT_H
#define QNX_SHIM_SYS_WAIT_H

#include <sys/types.h>

#define WNOHANG 0x40

pid_t waitpid(pid_t pid, int *status, int options);

#endif
