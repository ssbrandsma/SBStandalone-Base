#ifndef SB_CRASH_ARCHIVE_H
#define SB_CRASH_ARCHIVE_H
int sb_crash_archive_run(void);
int sb_crash_archive_open(int create);
int sb_crash_archive_name(const char *name);
#endif
