#define _GNU_SOURCE
#ifndef SB_AD_SOURCE
#define SB_AD_SOURCE "stream"
#endif
#include "../../native/common/audio_diag.h"
#include <assert.h>
int main(int argc,char **argv) {
 char command[32];unsigned metric,value;
 if(argc>1 && !strcmp(argv[1],"selftest")) {
  if(getenv("SB_AUDIO_DIAG_DISABLED")){assert(!sb_ad_memory);return 0;}
  assert(sb_ad_memory);sb_ad_set(0,SB_AD_INPUT_BYTES,UINT32_MAX-2);sb_ad_add(0,SB_AD_INPUT_BYTES,5);assert(sb_ad_get(0,SB_AD_INPUT_BYTES)==2);
  sb_ad_occupancy(0,1023,100);sb_ad_occupancy(0,1023,50);sb_ad_occupancy(0,1023,200);
  assert(sb_ad_get(0,SB_AD_MIN_USED)==50);assert(sb_ad_get(0,SB_AD_MAX_USED)==200);return 0;
 }
 printf("{\"pid\":%u,\"size\":%zu,\"input\":%u,\"session\":%u,\"sync\":%u,\"underruns\":%u,\"missing\":%u,\"frame_bytes\":%u,\"rate\":%u}\n",getpid(),sizeof(sb_ad_region),SB_AD_INPUT_BYTES,SB_AD_SESSION,SB_AD_SYNC_ERRORS,SB_AD_UNDERRUNS,SB_AD_MISSING_FRAMES,SB_AD_FRAME_BYTES,SB_AD_RATE);fflush(stdout);
 while(scanf("%31s %u %u",command,&metric,&value)==3) {
  if(!strcmp(command,"add"))sb_ad_add(0,metric,value);
  if(!strcmp(command,"set"))sb_ad_set(0,metric,value);
  if(!strcmp(command,"occupancy"))sb_ad_occupancy(0,metric,value);
  if(!strcmp(command,"head")&&sb_ad_memory)sb_ad_atomic_store32(&sb_ad_memory->slots[0].event_head,value,__ATOMIC_RELEASE);
  if(!strcmp(command,"burst")){unsigned k;for(k=0;k<value;k++)sb_ad_add(0,metric,1);}
  if(!strcmp(command,"url"))sb_ad_stream_url(0,"https://user:TOP_SECRET@example.invalid/audio?token=QUERY_SECRET#FRAGMENT_SECRET");
  puts("ok");fflush(stdout);
 }
 return 0;
}
