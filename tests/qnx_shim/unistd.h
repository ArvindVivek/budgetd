/* qnx_shim: unistd.h subset. */
#ifndef QNX_SHIM_UNISTD_H
#define QNX_SHIM_UNISTD_H

#include <sys/types.h>

pid_t fork(void);
pid_t getpid(void);
/* gettid.html: the calling thread's id (QNX 8.0: a pthread-visible tid). */
int gettid(void);
pid_t getppid(void);
_Noreturn void _exit(int status);
int pause(void);
int usleep(useconds_t us);
unsigned sleep(unsigned s);
int close(int fd);
ssize_t read(int fd, void *buf, size_t n);
ssize_t write(int fd, const void *buf, size_t n);
int pipe(int fds[2]);
int execvp(const char *file, char *const argv[]);
int unlink(const char *path);
int ftruncate(int fd, off_t len);
/* alarm.html: alarms are not inherited by fork() children. */
unsigned alarm(unsigned seconds);

#endif
