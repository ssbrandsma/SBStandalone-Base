#ifndef SB_SBT_LIFECYCLE_H
#define SB_SBT_LIFECYCLE_H
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

/* Kernel session IDs identify ordinary foreground AND background jobs.
 * Deliberately setsid-detached descendants are outside this ownership scope.
 * /proc/<pid>/stat exists on legacy Linux; no pidfd/cgroup dependency. */
static inline void sbt_signal_session(pid_t owner, int sig)
{
	if (owner <= 1)
		return;
	DIR *proc = opendir("/proc");
	if (!proc)
		return;
	struct dirent *entry;
	while ((entry = readdir(proc))) {
		size_t n = strlen(entry->d_name);
		if (!n || n > 10 || strspn(entry->d_name, "0123456789") != n)
			continue;
		char path[64], line[512];
		snprintf(path, sizeof path, "/proc/%.10s/stat", entry->d_name);
		FILE *f = fopen(path, "r");
		if (!f)
			continue;
		char *got = fgets(line, sizeof line, f);
		fclose(f);
		if (!got)
			continue;
		char *end = strrchr(line, ')');
		char state;
		long parent, group, session;
		if (end &&
		    sscanf(end + 2,
			   "%c %ld %ld %ld",
			   &state,
			   &parent,
			   &group,
			   &session) == 4 &&
		    session == (long)owner && group > 1 &&
		    group != (long)getpgrp())
			kill(-(pid_t)group, sig);
	}
	closedir(proc);
}
#endif
