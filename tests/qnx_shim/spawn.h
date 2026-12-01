/* spawn.h - shim for <spawn.h> on QNX 8.0. Only what budget.c uses.
 * POSIX_SPAWN_HOLD and posix_spawnattr_setxflags are QNX extensions; the
 * value is copied from the SDP 8.0 header (checked 2026-11-30). */
#ifndef QNX_SHIM_SPAWN_H
#define QNX_SHIM_SPAWN_H

#include <sys/types.h>
#include <stdint.h>

typedef struct { int _shim; } posix_spawnattr_t;
typedef struct { int _shim; } posix_spawn_file_actions_t;

#define POSIX_SPAWN_HOLD 0x00008000 /* hold the new process before its first instruction */

int posix_spawnattr_init(posix_spawnattr_t *attr);
int posix_spawnattr_destroy(posix_spawnattr_t *attr);
int posix_spawnattr_setxflags(posix_spawnattr_t *attr, uint32_t flags);
int posix_spawnp(pid_t *pid, const char *file, const posix_spawn_file_actions_t *fa,
                 const posix_spawnattr_t *attr, char *const argv[], char *const envp[]);

#endif
