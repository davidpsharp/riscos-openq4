/* RISC OS port, copyright David Sharp 2026 */
/* UnixLib has no getifaddrs: report it unsupported, so openQ4 falls back to its defaults. */
#ifndef RISCOS_COMPAT_IFADDRS_H
#define RISCOS_COMPAT_IFADDRS_H
#include <errno.h>
#include <sys/socket.h>
struct ifaddrs {
	struct ifaddrs *ifa_next;
	char *ifa_name;
	unsigned int ifa_flags;
	struct sockaddr *ifa_addr;
	struct sockaddr *ifa_netmask;
	struct sockaddr *ifa_ifu; /* ifa_dstaddr/ifa_broadaddr: UnixLib's net/if.h has macros of those names */
	void *ifa_data;
};
static inline int getifaddrs(struct ifaddrs **ifap) { *ifap = 0; errno = ENOSYS; return -1; }
static inline void freeifaddrs(struct ifaddrs *ifa) { (void)ifa; }
#endif
