/* RISC OS port, copyright David Sharp 2026 */
/* UnixLib has no statvfs: report it unsupported (free space is then unknown). */
#ifndef RISCOS_COMPAT_STATVFS_H
#define RISCOS_COMPAT_STATVFS_H
#include <errno.h>
struct statvfs {
	unsigned long f_bsize, f_frsize;
	unsigned long long f_blocks, f_bfree, f_bavail, f_files, f_ffree, f_favail;
	unsigned long f_fsid, f_flag, f_namemax;
};
static inline int statvfs(const char *path, struct statvfs *buf) { (void)path; (void)buf; errno = ENOSYS; return -1; }
#endif
