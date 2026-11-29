/* qnx_shim: sys/wait.h subset. */
#ifndef QNX_SHIM_SYS_WAIT_H
#define QNX_SHIM_SYS_WAIT_H

#include <sys/types.h>

#define WNOHANG 0x40

/* wait.html status macros (POSIX). The bit layout is ours. */
#define WIFEXITED(__s) (((__s) & 0x7f) == 0)
#define WEXITSTATUS(__s) (((__s) >> 8) & 0xff)
#define WIFSIGNALED(__s) (((__s) & 0x7f) != 0 && ((__s) & 0x7f) != 0x7f)
#define WTERMSIG(__s) ((__s) & 0x7f)

pid_t waitpid(pid_t pid, int *status, int options);

#endif
