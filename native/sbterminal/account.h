#ifndef SBT_ACCOUNT_H
#define SBT_ACCOUNT_H
#include <sys/types.h>
#include "diagnostic.h"

typedef struct {
	uid_t uid;
	gid_t gid;
	char name[65], home[512], shell[512];
} sbt_account;

int sbt_authenticate(int fd, sbt_account *account, sbt_failure *failure);
int sbt_enter_account(const sbt_account *account, sbt_failure *failure);
int sbt_platform_supported(void);
#endif
