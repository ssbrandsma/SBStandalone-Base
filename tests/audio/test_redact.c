#define _GNU_SOURCE
#include "../../native/common/audio_diag_redact.h"
#include <assert.h>
#include <stdio.h>
int main(void){char out[4096];
 sb_ad_redact_url("https://user:password@example.com/p3-aac-320?credential=secret#private",out,sizeof out);assert(!strcmp(out,"https://[redacted]@example.com/p3-aac-320?[redacted]"));
 sb_ad_redact_url("https://example.com/token/shortSecret/abcdefgh01234567890123456789/live",out,sizeof out);assert(!strstr(out,"shortSecret")&&!strstr(out,"abcdefgh01234567890123456789"));
 sb_ad_redact_log("Authorization: Bearer SENSITIVE\nURL https://user:pass@example.com/live?opaque=SENSITIVE\nnormal sync error 4096 0\n",out,sizeof out);assert(!strstr(out,"SENSITIVE")&&!strstr(out,"user:pass")&&strstr(out,"normal sync error 4096 0"));
 puts("PASS native URL, opaque path, header/token and log redaction");return 0;
}
