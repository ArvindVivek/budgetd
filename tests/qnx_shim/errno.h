/* qnx_shim: errno.h. Names from the QNX 8.0 lib_ref; values are placeholders. */
#ifndef QNX_SHIM_ERRNO_H
#define QNX_SHIM_ERRNO_H

extern int *__get_errno_ptr(void);
#define errno (*__get_errno_ptr())

#define EOK 0
#define EPERM 1
#define ENOENT 2
#define ESRCH 3
#define EINTR 4
#define EIO 5
#define E2BIG 7
#define EBADF 9
#define EAGAIN 11
#define ENOMEM 12
#define EACCES 13
#define EFAULT 14
#define EBUSY 16
#define EEXIST 17
#define ENODEV 19
#define EINVAL 22
#define ENOTTY 25 /* devctl.html: the command does not apply to this device */
#define ENOSPC 28
#define ERANGE 34
#define ENOTSUP 48
#define ENOSYS 89
#define ETIMEDOUT 260

#endif
