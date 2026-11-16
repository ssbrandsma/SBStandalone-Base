/* Shared runtime-directory resolution. Daemons keep pidfiles, sockets,
 * transient state and rendezvous markers under one directory: the
 * SB_RUN_DIR environment override when set, otherwise the historical
 * /tmp/standalonebase. Per-purpose overrides (SBBASE_PID_FILE and the
 * SB_*_TEST_* fixtures) keep precedence at their own call sites.
 */
#ifndef SB_RUN_DIR_H
#define SB_RUN_DIR_H
#include <stdlib.h>

static inline const char *sb_run_dir(void)
{
	const char *run = getenv("SB_RUN_DIR");
	return (run && *run) ? run : "/tmp/standalonebase";
}
#endif
