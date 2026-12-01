/* Protocol fixture only. Real callbacks are tested by native_output.c. */
#define SB_AD_SOURCE SB_FLOW_ROLE
#include "../../native/common/audio_diag.h"
#define SB_FLOW_SOURCE SB_FLOW_ROLE
#define SB_FLOW_COUNTER_MASK 65535u
#ifdef SB_FLOW_TEST_OUTPUT
#define SB_FLOW_PCM_OBSERVER 1
#endif
#include "../../native/common/audio_flow.h"
int main(void){char op[32];unsigned a,b,c,e,g,h,k;
 if(!sb_flow_memory)return 2;
 printf("{\"pid\":%u,\"fields\":%u,\"bytes\":%zu}\n",(unsigned)getpid(),SB_F_FIELDS,sizeof(sb_flow_region));fflush(stdout);
 while(scanf("%31s",op)==1){
  if(!strcmp(op,"set")){if(scanf("%u %u",&a,&b)!=2||a>=SB_F_FIELDS)return 3;sb_flow_set(a,b);sb_flow_publish();}
  else if(!strcmp(op,"add")){if(scanf("%u %u",&a,&b)!=2||a>=SB_F_FIELDS)return 3;sb_flow_add(a,b);sb_flow_publish();}
  else if(!strcmp(op,"fifo")){if(scanf("%u %u %u %u %u %u %u",&a,&b,&c,&e,&g,&h,&k)!=7)return 3;sb_flow_fifo(a,b,c,e,g,h,k);}
  else return 3;
  puts("ok");fflush(stdout);
 }return 0;
}
