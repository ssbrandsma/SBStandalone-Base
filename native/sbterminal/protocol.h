/* Version 2 private, inherited-only terminal IPC; derived from WP1. */
#ifndef SB_SBT_PROTOCOL_H
#define SB_SBT_PROTOCOL_H
#include <stdint.h>
#include <stddef.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <grp.h>
#include <dirent.h>
#include <stdlib.h>
#include <limits.h>
#define SBT_DATA 4096u
#define SBT_QUEUE 32768u
#define SBT_HEADER 8u

enum {
	SBT_INPUT = 1,
	SBT_RESIZE = 2,
	SBT_CLOSE = 3,
	SBT_OUTPUT = 4,
	SBT_READY = 5,
	SBT_GROUP = 6,
	SBT_AUTH = 7,
	SBT_DENIED = 8,
	SBT_EXIT = 9
};

static inline int sbt_pipe(int p[2], int nonblock)
{
	if (pipe(p))
		return -1;
	for (int i = 0; i < 2; i++)
		if (fcntl(p[i], F_SETFD, FD_CLOEXEC) < 0 ||
		    (nonblock && fcntl(p[i], F_SETFL, O_NONBLOCK) < 0)) {
			close(p[0]);
			close(p[1]);
			return -1;
		}
	return 0;
}

static inline int sbt_socketpair(int p[2])
{
	if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, p)) {
		if (errno != EINVAL ||
		    socketpair(AF_UNIX, SOCK_SEQPACKET, 0, p))
			return -1;
		if (fcntl(p[0], F_SETFD, FD_CLOEXEC) < 0 ||
		    fcntl(p[1], F_SETFD, FD_CLOEXEC) < 0) {
			close(p[0]);
			close(p[1]);
			return -1;
		}
	}
	return 0;
}

static inline void sbt_u32(unsigned char *p, uint32_t n)
{
	p[0] = (unsigned char)(n >> 24);
	p[1] = (unsigned char)(n >> 16);
	p[2] = (unsigned char)(n >> 8);
	p[3] = (unsigned char)n;
}

static inline uint32_t sbt_get32(const unsigned char *p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
	       ((uint32_t)p[2] << 8) | p[3];
}

static inline size_t
sbt_packet(unsigned char *p, unsigned type, const void *data, size_t n)
{
	memcpy(p, "SBT2", 4);
	p[4] = (unsigned char)type;
	p[5] = 0;
	p[6] = (unsigned char)(n >> 8);
	p[7] = (unsigned char)n;
	if (n)
		memcpy(p + 8, data, n);
	return n + 8;
}

static inline int
sbt_parse(const unsigned char *p, size_t n, unsigned *type, size_t *length)
{
	if (n < 8 || memcmp(p, "SBT2", 4) || p[5])
		return 0;
	*type = p[4];
	*length = ((size_t)p[6] << 8) | p[7];
	return *length <= SBT_DATA && *length + 8 == n;
}

static inline int sbt_nonblock(int fd)
{
	int flags = fcntl(fd, F_GETFL);
	return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) >= 0;
}

/* Single-threaded startup only. Scrub even inherited descriptors above a new
 * lowered RLIMIT_NOFILE; do not depend on close_range (absent on old kernels).
 */
static inline int sbt_close_fds2(int keep, int keep2)
{
	DIR *dir = opendir("/proc/self/fd");
	if (!dir)
		return 0;
	struct dirent *entry;
	int own = dirfd(dir);
	while ((entry = readdir(dir))) {
		char *end;
		long fd = strtol(entry->d_name, &end, 10);
		if (!*end && fd > 2 && fd <= INT_MAX && fd != keep &&
		    fd != keep2 && fd != own)
			close((int)fd);
	}
	closedir(dir);
	return 1;
}

static inline int sbt_close_fds(int keep)
{
	return sbt_close_fds2(keep, -1);
}

/* No silent truncation of datagrams, even for malicious private peers. */
static inline ssize_t sbt_recv(int fd, void *buf, size_t cap)
{
	struct iovec iov = {buf, cap};
	struct msghdr m = {0};
	m.msg_iov = &iov;
	m.msg_iovlen = 1;
	ssize_t n = recvmsg(fd, &m, MSG_DONTWAIT);
	if (n >= 0 && (m.msg_flags & MSG_TRUNC)) {
		errno = EPROTO;
		return -2;
	}
	return n;
}
#endif
