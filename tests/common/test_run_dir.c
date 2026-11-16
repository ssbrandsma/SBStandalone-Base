/* Validate the shared runtime-directory resolution (SB_RUN_DIR override). */
#include "../../native/common/run_dir.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
	unsetenv("SB_RUN_DIR");
	assert(!strcmp(sb_run_dir(), "/tmp/standalonebase"));
	setenv("SB_RUN_DIR", "", 1);
	assert(!strcmp(sb_run_dir(), "/tmp/standalonebase"));
	setenv("SB_RUN_DIR", "/dev/shm/standalonebase", 1);
	assert(!strcmp(sb_run_dir(), "/dev/shm/standalonebase"));
	setenv("SB_RUN_DIR", "/tmp/custom-run", 1);
	assert(!strcmp(sb_run_dir(), "/tmp/custom-run"));
	puts("run dir resolution passed");
	return 0;
}
