/* qnx_shim: sys/stat.h subset (stat.html file-type and permission bits). Values are placeholders. */
#ifndef QNX_SHIM_SYS_STAT_H
#define QNX_SHIM_SYS_STAT_H

#include <sys/types.h>

#define S_IFCHR 0020000u
#define S_IRUSR 0000400u
#define S_IWUSR 0000200u
#define S_IRGRP 0000040u
#define S_IROTH 0000004u

#endif
