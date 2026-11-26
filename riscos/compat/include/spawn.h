/* RISC OS port, copyright David Sharp 2026 */
/* UnixLib has no posix_spawn: report it unsupported (openQ4 only uses it to start tools). */
#ifndef RISCOS_COMPAT_SPAWN_H
#define RISCOS_COMPAT_SPAWN_H
#include <errno.h>
#include <sys/types.h>
typedef struct { int unused; } posix_spawn_file_actions_t;
typedef struct { int unused; } posix_spawnattr_t;
static inline int posix_spawnp(pid_t *pid, const char *file, const posix_spawn_file_actions_t *fa,
	const posix_spawnattr_t *attr, char *const argv[], char *const envp[])
{ (void)pid; (void)file; (void)fa; (void)attr; (void)argv; (void)envp; return ENOSYS; }
static inline int posix_spawn(pid_t *pid, const char *path, const posix_spawn_file_actions_t *fa,
	const posix_spawnattr_t *attr, char *const argv[], char *const envp[])
{ return posix_spawnp(pid, path, fa, attr, argv, envp); }
#endif
