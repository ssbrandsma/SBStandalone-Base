#ifndef SB_AUDIO_CPU_H
#define SB_AUDIO_CPU_H
#include <stdint.h>
#include <stddef.h>
/* Invalid measurements are rejected, never clamped. Two ticks of quantization
 * plus 10% timing tolerance are allowed; values above capacity+tolerance fail. */
static double sb_cpu_delta(uint64_t old_ticks,uint64_t ticks,uint64_t old_ms,
 uint64_t ms,long hz,unsigned cpus,const char **reason){
 uint64_t elapsed,delta;double maximum;
 *reason="warming_up";if(!old_ms)return -1;
 if(hz<=0||hz>1000000||!cpus){*reason="invalid_clock_frequency";return -1;}
 if(ms<=old_ms||ms-old_ms<50){*reason="invalid_observation_interval";return -1;}
 if(ticks<old_ticks){*reason="counter_regressed";return -1;}
 elapsed=ms-old_ms;delta=ticks-old_ticks;maximum=(double)hz*elapsed/1000*cpus;
 if(delta>maximum*1.10+2){*reason="exceeds_cpu_capacity";return -1;}
 *reason=NULL;return 100000.0*delta/hz/elapsed;
}
#endif
