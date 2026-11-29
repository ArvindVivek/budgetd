/* qnx_shim: dirent.h subset (opendir.html, readdir.html, closedir.html). Only d_name is used. */
#ifndef QNX_SHIM_DIRENT_H
#define QNX_SHIM_DIRENT_H

#include <sys/types.h>

typedef struct __shim_dir DIR;

struct dirent {
    int64_t d_ino;
    off_t d_offset;
    int16_t d_reclen;
    int16_t d_namelen;
    char d_name[1];
};

DIR *opendir(const char *path);
struct dirent *readdir(DIR *dir);
int closedir(DIR *dir);

#endif
