#ifndef SBT_POLICY_H
#define SBT_POLICY_H
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <limits.h>
#include "diagnostic.h"

static inline int sbt_trusted_parents(const char *path)
{
	char parent[PATH_MAX];
	if (!path || path[0] != '/' || strlen(path) >= sizeof parent)
		return 0;
	strcpy(parent, path);
	for (char *p = parent + 1;; p++) {
		if (*p != '/' && *p != 0)
			continue;
		char saved = *p;
		*p = 0;
		struct stat st;
		/* The last component is the file; every containing directory,
		 * including root, must exclude unprivileged replacement. */
		const char *directory = saved ? parent : "/";
		if (stat(directory, &st) || !S_ISDIR(st.st_mode) ||
		    st.st_uid != 0 || (st.st_mode & 0022))
			return 0;
		*p = saved;
		if (!saved)
			return 1;
	}
}

static inline int sbt_trusted(const char *path, int secret)
{
	struct stat st;
	char resolved[PATH_MAX];
	return !stat(path, &st) && S_ISREG(st.st_mode) && st.st_uid == 0 &&
	       !(st.st_mode & 0022) && (!secret || !(st.st_mode & 0007)) &&
	       sbt_trusted_parents(path) && realpath(path, resolved) &&
	       sbt_trusted_parents(resolved);
}

static inline sbt_reason sbt_platform_reason(void)
{
	/* Refuse generic/PAM hosts: this adapter is for the verified
	 * local-files SqueezeOS login configuration. Unsupported policy fails
	 * closed. */
	char link[128];
	ssize_t n = readlink("/bin/login", link, sizeof link - 1);
	if (n < 0)
		return SBT_E_ENV_LOGIN;
	link[n] = 0;
	const char *base = strrchr(link, '/');
	base = base ? base + 1 : link;
	if (strcmp(base, "busybox"))
		return SBT_E_ENV_LOGIN;
	if (!sbt_trusted("/etc/squeezeos.version", 0))
		return SBT_E_ENV_VERSION;
	if (!sbt_trusted("/etc/passwd", 0))
		return SBT_E_ENV_PASSWD;
	if (access("/etc/pam.d/login", F_OK) == 0 ||
	    access("/etc/pam.conf", F_OK) == 0)
		return SBT_E_ENV_PAM;
	FILE *nss = fopen("/etc/nsswitch.conf", "r");
	if (nss) {
		char line[512];
		int ok = sbt_trusted("/etc/nsswitch.conf", 0);
		while (fgets(line, sizeof line, nss)) {
			char *colon = strchr(line, ':');
			if (!colon)
				continue;
			*colon = 0;
			char *key = line + strspn(line, " \t");
			char *tail = colon;
			while (tail > key &&
			       (tail[-1] == ' ' || tail[-1] == '\t'))
				*--tail = 0;
			if (!strcmp(key, "passwd") || !strcmp(key, "shadow") ||
			    !strcmp(key, "group")) {
				char *value = colon + 1;
				value += strspn(value, " \t");
				char *end = value + strcspn(value, "#\r\n");
				while (end > value &&
				       (end[-1] == ' ' || end[-1] == '\t'))
					end--;
				*end = 0;
				if (strcmp(value, "files"))
					ok = 0;
			}
		}
		fclose(nss);
		if (!ok)
			return SBT_E_ENV_NSS;
	} else if (errno != ENOENT)
		return SBT_E_ENV_NSS;
	return SBT_OK;
}

static inline int sbt_platform_policy(void)
{
	return sbt_platform_reason() == SBT_OK;
}

/* Observed factory SqueezeOS profile, not a generic relaxation of shadow
 * trust. Read permission is not a BusyBox account-denial policy. Accept the
 * factory 0644 file only on this verified profile, with unchanged ownership,
 * canonical-parent integrity and no group/world write access. Never chmod it.
 */
static inline int sbt_shadow_trusted(void)
{
	if (sbt_trusted("/etc/shadow", 1))
		return 1;
	struct stat st;
	if (!sbt_trusted("/etc/shadow", 0) || lstat("/etc/shadow", &st) ||
	    !S_ISREG(st.st_mode) || st.st_gid != 0 ||
	    (st.st_mode & 07777) != 0644 ||
	    !sbt_trusted("/etc/squeezeos.version", 0))
		return 0;
	FILE *f = fopen("/etc/squeezeos.version", "r");
	if (!f)
		return 0;
	char version[80];
	int ok = fgets(version, sizeof version, f) != NULL;
	fclose(f);
	if (!ok)
		return 0;
	version[strcspn(version, "\r\n")] = 0;
	return !strcmp(version, "9.0.2 r17160");
}

#endif
