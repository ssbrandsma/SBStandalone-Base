/* Native audio telemetry ABI. No audio data, URLs or credentials are stored.
 * Producers initialize outside playback, then update aligned 32-bit atomics.
 * This deliberately avoids 64-bit atomic library locks on ARMv5/ARMv6.
 */
#ifndef SB_AUDIO_DIAG_H
#define SB_AUDIO_DIAG_H
#include <stdint.h>
#include <time.h>
#define SB_AD_VERSION 3
#define SB_AD_BUILD "audio-diag-3"
/* GCC 4.4 / ARM EABI: aligned 32-bit accesses are indivisible. Metadata
 * publication uses the legacy GCC full barrier; no RMW/64-bit atomics. */
#if __GNUC__ * 100 + __GNUC_MINOR__ < 407
#define __ATOMIC_RELAXED 0
#define __ATOMIC_ACQUIRE 1
#define __ATOMIC_RELEASE 2
static inline uint32_t sb_ad_atomic_load32(const uint32_t *p, int order) {
 uint32_t n=*(const volatile uint32_t *)p;
 if(order==__ATOMIC_ACQUIRE)__sync_synchronize();
 return n;
}
static inline void sb_ad_atomic_store32(uint32_t *p,uint32_t n,int order) {
 if(order==__ATOMIC_RELEASE)__sync_synchronize();
 *(volatile uint32_t *)p=n;
}
#else
#define sb_ad_atomic_load32 __atomic_load_n
#define sb_ad_atomic_store32 __atomic_store_n
#endif
#define SB_AD_SLOTS 8
#define SB_AD_EVENT_SLOTS 256
#define SB_AD_BUCKETS 8
#define SB_AD_METADATA_WORDS 128
enum sb_ad_metric {
 SB_AD_INPUT_BYTES, SB_AD_OUTPUT_BYTES, SB_AD_CALLS, SB_AD_WORK_US,
 SB_AD_SYNC_ERRORS, SB_AD_CORRUPT_FRAMES, SB_AD_ERRORS, SB_AD_UNDERRUNS,
 SB_AD_MISSING_FRAMES, SB_AD_RECOVERY_MS, SB_AD_TIMEOUTS, SB_AD_DECODED_FRAMES, SB_AD_AUDIO_INPUT_BYTES, SB_AD_AUDIO_OUTPUT_BYTES,
 /* All preceding fields are wrapping counters; following fields are gauges. */
 SB_AD_COUNTERS,
 SB_AD_CAPACITY = SB_AD_COUNTERS, SB_AD_USED, SB_AD_MIN_USED, SB_AD_MAX_USED,
 SB_AD_RATE, SB_AD_FRAME_BYTES, SB_AD_MAX_GAP_MS, SB_AD_MAX_WRITE_US,
 SB_AD_SESSION, SB_AD_ACTIVE, SB_AD_UPDATED_MS, SB_AD_CODEC, SB_AD_PEER_IPV4, SB_AD_PEER_PORT, SB_AD_UNDERRUN_START_MS, SB_AD_CHANNELS, SB_AD_SAMPLE_BITS, SB_AD_METRICS
};
typedef struct {uint32_t ready, sequence, time_lo, time_hi, type, value;} sb_ad_event_entry;
typedef struct {uint32_t epoch, min_used, max_used;} sb_ad_bucket;
typedef struct {
 uint32_t value[SB_AD_METRICS];
 uint32_t event_head, metadata_sequence, metadata[SB_AD_METADATA_WORDS];
 sb_ad_bucket buckets[SB_AD_BUCKETS];
 sb_ad_event_entry events[SB_AD_EVENT_SLOTS];
} sb_ad_slot;
typedef struct {
 uint32_t version, pid, started_ms, interval_ms, process_start_lo, process_start_hi;
 sb_ad_slot slots[SB_AD_SLOTS];
} sb_ad_region;
static inline uint32_t sb_ad_now_ms(void) {
 struct timespec t = {0,0}; clock_gettime(CLOCK_MONOTONIC, &t);
 return (uint32_t)((uint64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000);
}
static inline uint64_t sb_ad_now_us(void) {
 struct timespec t = {0,0}; clock_gettime(CLOCK_MONOTONIC, &t);
 return (uint64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}
#if defined(SB_AD_SOURCE)
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include "audio_diag_redact.h"
static sb_ad_region *sb_ad_memory;
static inline void sb_ad_set(unsigned slot, unsigned metric, uint32_t n) {
 if (sb_ad_memory) sb_ad_atomic_store32(&sb_ad_memory->slots[slot].value[metric], n, __ATOMIC_RELAXED);
}
static inline uint32_t sb_ad_get(unsigned slot, unsigned metric) {
 return sb_ad_memory ? sb_ad_atomic_load32(&sb_ad_memory->slots[slot].value[metric], __ATOMIC_RELAXED) : 0;
}
/* Called from Lua/control context, never from an audio callback. */
static inline void sb_ad_stream_url(unsigned slot,const char *url) {
 char clean[SB_AD_METADATA_WORDS*4];unsigned i;uint32_t sequence,word;
 if(!sb_ad_memory)return;
 memset(clean,0,sizeof clean);sb_ad_redact_url(url,clean,sizeof clean);
 sequence=sb_ad_atomic_load32(&sb_ad_memory->slots[slot].metadata_sequence,__ATOMIC_RELAXED);
 sb_ad_atomic_store32(&sb_ad_memory->slots[slot].metadata_sequence,sequence+1,__ATOMIC_RELEASE);
 __sync_synchronize();
 for(i=0;i<SB_AD_METADATA_WORDS;i++){memcpy(&word,clean+i*4,4);sb_ad_atomic_store32(&sb_ad_memory->slots[slot].metadata[i],word,__ATOMIC_RELAXED);}
 sb_ad_atomic_store32(&sb_ad_memory->slots[slot].metadata_sequence,sequence+2,__ATOMIC_RELEASE);
 sb_ad_set(slot,SB_AD_UPDATED_MS,sb_ad_now_ms());
}
static inline void sb_ad_record(unsigned slot, unsigned type, uint32_t value) {
 sb_ad_slot *s;sb_ad_event_entry *e;uint32_t seq;uint64_t us;
 if(!sb_ad_memory)return;
 s=&sb_ad_memory->slots[slot];seq=sb_ad_atomic_load32(&s->event_head,__ATOMIC_RELAXED)+1;
 e=&s->events[seq%SB_AD_EVENT_SLOTS];us=sb_ad_now_us();
 sb_ad_set(slot,SB_AD_UPDATED_MS,(uint32_t)(us/1000));
 sb_ad_atomic_store32(&e->ready,0,__ATOMIC_RELEASE);
 __sync_synchronize();
 sb_ad_atomic_store32(&e->sequence,seq,__ATOMIC_RELAXED);
 sb_ad_atomic_store32(&e->time_lo,(uint32_t)us,__ATOMIC_RELAXED);
 sb_ad_atomic_store32(&e->time_hi,(uint32_t)(us>>32),__ATOMIC_RELAXED);
 sb_ad_atomic_store32(&e->type,type,__ATOMIC_RELAXED);
 sb_ad_atomic_store32(&e->value,value,__ATOMIC_RELAXED);
 sb_ad_atomic_store32(&e->ready,1,__ATOMIC_RELEASE);
 sb_ad_atomic_store32(&s->event_head,seq,__ATOMIC_RELEASE);
}
static inline void sb_ad_add(unsigned slot, unsigned metric, uint32_t n) {
 if (sb_ad_memory) sb_ad_atomic_store32(&sb_ad_memory->slots[slot].value[metric], sb_ad_get(slot, metric) + n, __ATOMIC_RELAXED);
 if(n && ((metric>=SB_AD_SYNC_ERRORS&&metric<=SB_AD_TIMEOUTS)))sb_ad_record(slot,metric,n);
}
/* Each slot's extrema have one writer (or an existing pipeline lock). */
static inline void sb_ad_max(unsigned slot, unsigned metric, uint32_t n) {
 if (n > sb_ad_get(slot, metric)) sb_ad_set(slot, metric, n);
}
static inline void sb_ad_occupancy(unsigned slot, uint32_t capacity, uint32_t used) {
 if (!sb_ad_memory) return;
 {
  uint64_t us=sb_ad_now_us();uint32_t epoch=(uint32_t)(us/1000/sb_ad_memory->interval_ms);
  sb_ad_bucket *b=&sb_ad_memory->slots[slot].buckets[epoch%SB_AD_BUCKETS];
  if(sb_ad_atomic_load32(&b->epoch,__ATOMIC_RELAXED)!=epoch){
   sb_ad_atomic_store32(&b->epoch,UINT32_MAX,__ATOMIC_RELEASE);
   __sync_synchronize();
   sb_ad_atomic_store32(&b->min_used,used,__ATOMIC_RELAXED);sb_ad_atomic_store32(&b->max_used,used,__ATOMIC_RELAXED);
   sb_ad_atomic_store32(&b->epoch,epoch,__ATOMIC_RELEASE);
  }else{
   if(used<sb_ad_atomic_load32(&b->min_used,__ATOMIC_RELAXED))sb_ad_atomic_store32(&b->min_used,used,__ATOMIC_RELAXED);
   if(used>sb_ad_atomic_load32(&b->max_used,__ATOMIC_RELAXED))sb_ad_atomic_store32(&b->max_used,used,__ATOMIC_RELAXED);
  }
 }
 sb_ad_set(slot, SB_AD_CAPACITY, capacity); sb_ad_set(slot, SB_AD_USED, used);
 if (used < sb_ad_get(slot, SB_AD_MIN_USED)) sb_ad_set(slot, SB_AD_MIN_USED, used);
 sb_ad_max(slot, SB_AD_MAX_USED, used);
 sb_ad_set(slot, SB_AD_UPDATED_MS, sb_ad_now_ms());
}
/* Runs before playback, never in an audio callback.
 * Creates/verifies a private directory owned by the service user.
 * SB_AUDIO_DIAG_DISABLED disables instrumentation before process startup. */
#ifndef SB_AD_MANUAL_INIT
#define SB_AD_INIT_ATTRIBUTE __attribute__((constructor))
#else
#define SB_AD_INIT_ATTRIBUTE
#endif
static void SB_AD_INIT_ATTRIBUTE sb_ad_init(void) {
 const char *dir = getenv("SB_AUDIO_DIAG_DIR"); char path[512],temporary[512]; int fd; unsigned i;
 if (getenv("SB_AUDIO_DIAG_DISABLED")) return;
 if (!dir || !*dir) dir = "/tmp/sb-audio-diagnostics";
 {struct stat st; if (mkdir(dir,0700) && errno != EEXIST) return;
  if (lstat(dir,&st) || !S_ISDIR(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 077) != 0) return;}
 if (snprintf(path, sizeof path, "%s/%s.bin", dir, SB_AD_SOURCE) >= (int)sizeof path) return;
 /* A reserved staging name bounds crash leftovers to one file per producer.
  * Producers are single-instance services; no audio thread reaches this path. */
 if (snprintf(temporary,sizeof temporary,"%s/.%s.tmp",dir,SB_AD_SOURCE) >= (int)sizeof temporary)return;
 {struct stat st;if(!lstat(temporary,&st)){
   if(!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||st.st_nlink!=1||(st.st_mode&077))return;
   if(unlink(temporary))return;
  }else if(errno!=ENOENT)return;}
 fd = open(temporary, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
 if (fd < 0) return;
 fcntl(fd,F_SETFD,FD_CLOEXEC);
 { struct stat st; if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || st.st_nlink != 1 || (st.st_mode & 077)) { close(fd);unlink(temporary);return; } }
 if (ftruncate(fd, sizeof(sb_ad_region))) { close(fd);unlink(temporary);return; }
 sb_ad_memory = mmap(NULL, sizeof(sb_ad_region), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
 close(fd);
 if (sb_ad_memory == MAP_FAILED) { sb_ad_memory = NULL;unlink(temporary);return; }
 if (mlock(sb_ad_memory,sizeof *sb_ad_memory)) {sb_ad_atomic_store32(&sb_ad_memory->version,0,__ATOMIC_RELEASE);munmap(sb_ad_memory,sizeof *sb_ad_memory);sb_ad_memory=NULL;unlink(temporary);return;}
 sb_ad_atomic_store32(&sb_ad_memory->version,0,__ATOMIC_RELEASE);
 memset(sb_ad_memory, 0, sizeof *sb_ad_memory);
 sb_ad_memory->interval_ms=1000;
 {const char *option=getenv("SB_AUDIO_DIAG_INTERVAL_MS");char *end;unsigned long n;
  if(option){n=strtoul(option,&end,10);if(!*end&&n>=250&&n<=60000)sb_ad_memory->interval_ms=(uint32_t)n;}}
 for(i=0;i<SB_AD_SLOTS;i++){unsigned j;for(j=0;j<SB_AD_BUCKETS;j++)sb_ad_memory->slots[i].buckets[j].epoch=UINT32_MAX;}
 {
  char statline[2048],statpath[64],*cursor,*end;FILE *f;uint64_t ticks=0;unsigned field;
  snprintf(statpath,sizeof statpath,"/proc/%u/stat",(unsigned)getpid());f=fopen(statpath,"r");
  if(f){if(fgets(statline,sizeof statline,f)){cursor=strrchr(statline,')');if(cursor){cursor+=2;for(field=3;field<=22;field++){end=strchr(cursor,' ');if(field==22)ticks=strtoull(cursor,NULL,10);if(!end)break;cursor=end+1;}}}fclose(f);}
  sb_ad_memory->process_start_lo=(uint32_t)ticks;sb_ad_memory->process_start_hi=(uint32_t)(ticks>>32);
 }
 sb_ad_memory->pid = getpid(); sb_ad_memory->started_ms = sb_ad_now_ms();
 for (i = 0; i < SB_AD_SLOTS; ++i) sb_ad_memory->slots[i].value[SB_AD_MIN_USED] = UINT32_MAX;
 sb_ad_atomic_store32(&sb_ad_memory->version, SB_AD_VERSION, __ATOMIC_RELEASE);
 if(rename(temporary,path)){munmap(sb_ad_memory,sizeof *sb_ad_memory);sb_ad_memory=NULL;unlink(temporary);}
}
#endif
#endif
