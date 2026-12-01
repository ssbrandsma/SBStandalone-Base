#include <stdint.h>
#include <assert.h>
#include "../../native/common/audio_cpu.h"
int main(void){const char *why;double n;
 n=sb_cpu_delta(100,200,1000,2000,100,1,&why);assert(n==100&&!why);
 n=sb_cpu_delta(200,200,2000,3000,100,1,&why);assert(n==0&&!why);
 assert(sb_cpu_delta(0,15000,1000,2000,100,1,&why)<0&&why);
 assert(sb_cpu_delta(99,100,1000,1001,100,1,&why)<0&&why);
 assert(sb_cpu_delta(100,1,1000,2000,100,1,&why)<0&&why);
 assert(sb_cpu_delta(100,200,1000,2000,0,1,&why)<0&&why);
 assert(sb_cpu_delta(100,200,0,1000,100,1,&why)<0&&why);
 assert(sb_cpu_delta(100,200,2000,1000,100,1,&why)<0&&why);
 n=sb_cpu_delta(100,200,1000,3000,100,1,&why);assert(n==50&&!why);
 return 0;
}
