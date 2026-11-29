/*
 * qnx_shim: devctl.h. devctl() per devctl.html: returns EOK or an error number.
 * The __DIOF/__DIOT/__DIOTF/__DION macros encode direction, size, class and
 * command; the bit layout below is ours and only has to compile.
 */
#ifndef QNX_SHIM_DEVCTL_H
#define QNX_SHIM_DEVCTL_H

#include <stddef.h>

#define DEVDIR_NONE 0x00000000u
#define DEVDIR_TO 0x80000000u
#define DEVDIR_FROM 0x40000000u
#define DEVDIR_TOFROM (DEVDIR_TO | DEVDIR_FROM)

#define _DCMD_ALL 0x01
#define _DCMD_MISC 0x05
#define _DCMD_PROC 0x0d

#define __DION(class, cmd) ((int)(((class) << 8) + (cmd) + DEVDIR_NONE))
#define __DIOF(class, cmd, data) ((int)((sizeof(data) << 16) + ((class) << 8) + (cmd) + DEVDIR_FROM))
#define __DIOT(class, cmd, data) ((int)((sizeof(data) << 16) + ((class) << 8) + (cmd) + DEVDIR_TO))
#define __DIOTF(class, cmd, data) ((int)((sizeof(data) << 16) + ((class) << 8) + (cmd) + DEVDIR_TOFROM))

int devctl(int fd, int dcmd, void *data, size_t nbytes, int *info);

#endif
