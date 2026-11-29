/* qnx_shim: hand-written from the QNX 8.0 lib_ref; types only, see README.md. */
#ifndef QNX_SHIM_SYS_TYPES_H
#define QNX_SHIM_SYS_TYPES_H

#include <stddef.h>
#include <stdint.h>

typedef int32_t pid_t;
typedef int32_t uid_t;
typedef int32_t gid_t;
typedef int64_t off_t;
typedef long ssize_t;
typedef int64_t time_t;
typedef int clockid_t;
typedef int timer_t;
typedef int pthread_t; /* QNX thread IDs are small integers (tid). */
typedef uint32_t useconds_t;
typedef uint32_t mode_t;

#endif
