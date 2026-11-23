/* Test executable only, never packaged. Credentials enter inherited IPC only;
 * output contains result/identity/reason metadata, never credentials or hashes. */
#include "account.h"
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
int main(int argc,char **argv)
{
 if(argc!=2 || getuid()!=0 || chroot(argv[1]) || chdir("/")) return 77;
 int marker=open("/SB_TERMINAL_SYNTHETIC_ACCOUNT_FIXTURE",O_RDONLY);
 if(marker<0) return 78;
 close(marker);
 sbt_account account; sbt_failure failure={SBT_E_UNKNOWN,0};
 int ok=sbt_authenticate(3,&account,&failure);
 printf("{\"ok\":%s,\"reason\":\"%s\",\"stage\":\"%s\",\"errno\":%u,\"uid\":%lu,\"gid\":%lu}\n",
        ok?"true":"false",ok?"OK":sbt_reason_name(failure.reason),ok?"authenticated":sbt_reason_stage(failure.reason),failure.error,
        ok?(unsigned long)account.uid:0,ok?(unsigned long)account.gid:0);
 return 0;
}
