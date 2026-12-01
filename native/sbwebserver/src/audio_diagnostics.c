/* All procfs, mapping and history work runs on a normal-priority sampler.
 * The web/event thread only copies bounded history under a mutex. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "audio_diagnostics.h"
#include "../../common/audio_diag.h"
#include "../../common/audio_diag_redact.h"
#include "../../common/audio_diag_definitions.h"
#include "../../common/audio_cpu.h"
#include "../../common/audio_flow.h"
#include <pthread.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <fcntl.h>
#include <dirent.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <inttypes.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <poll.h>
#include <glob.h>
#define SOURCES 8
#define THREADS 64
#define EVENT_CAPACITY 4096
#define JSON_SIZE (4u * 1024u * 1024u)
#define SESSION_CAPACITY 256
static unsigned producer_versions[SOURCES];
static const char *names[SOURCES] = {"proxy","stream","decoder","aac","mp3","pcm","output","slimproto"};
static const char *metrics[SB_AD_METRICS] = {
 "input_bytes","output_bytes","calls","work_us","sync_errors","corrupt_frames","errors","underruns",
 "missing_frames","recovery_ms","timeouts","decoded_frames","audio_input_bytes","audio_output_bytes","capacity_bytes","used_bytes","min_used_bytes","max_used_bytes",
 "sample_rate","frame_bytes","max_receive_gap_ms","max_send_duration_us","session","active","updated_ms","codec_id","peer_ipv4","peer_port","underrun_start_ms","channels","sample_bits"};
/* Meaningful fields are explicit: an unimplemented metric is JSON null. */
static int supported(unsigned source,unsigned metric) {
 if(producer_versions[source]==2&&(metric==SB_AD_AUDIO_INPUT_BYTES||metric==SB_AD_AUDIO_OUTPUT_BYTES))return 0;
 switch(source) {
 case 0:return metric==SB_AD_AUDIO_INPUT_BYTES||metric==SB_AD_AUDIO_OUTPUT_BYTES||metric==SB_AD_INPUT_BYTES||metric==SB_AD_OUTPUT_BYTES||metric==SB_AD_MAX_GAP_MS||metric==SB_AD_MAX_WRITE_US||metric==SB_AD_SESSION||metric==SB_AD_ACTIVE||metric==SB_AD_UPDATED_MS;
 case 1:return metric==SB_AD_INPUT_BYTES||metric==SB_AD_OUTPUT_BYTES||(metric>=SB_AD_CAPACITY&&metric<=SB_AD_MAX_USED)||metric==SB_AD_MAX_GAP_MS||metric==SB_AD_SESSION||metric==SB_AD_ACTIVE||metric==SB_AD_UPDATED_MS||metric==SB_AD_PEER_IPV4||metric==SB_AD_PEER_PORT;
 case 2:return metric==SB_AD_CALLS||metric==SB_AD_WORK_US||metric==SB_AD_CODEC||metric==SB_AD_TIMEOUTS||metric==SB_AD_UPDATED_MS;
 case 3:return metric==SB_AD_UPDATED_MS||metric==SB_AD_RATE||metric==SB_AD_CHANNELS||metric==SB_AD_SAMPLE_BITS||metric==SB_AD_INPUT_BYTES||metric==SB_AD_SYNC_ERRORS||metric==SB_AD_CORRUPT_FRAMES||metric==SB_AD_ERRORS;
 case 4:return metric==SB_AD_UPDATED_MS||metric==SB_AD_INPUT_BYTES||metric==SB_AD_ERRORS;
 case 5:return metric==SB_AD_DECODED_FRAMES||metric==SB_AD_RATE||(metric>=SB_AD_CAPACITY&&metric<=SB_AD_MAX_USED)||metric==SB_AD_UPDATED_MS;
 case 6:return metric==SB_AD_UNDERRUNS||metric==SB_AD_MISSING_FRAMES||metric==SB_AD_RECOVERY_MS||metric==SB_AD_ERRORS||(metric>=SB_AD_CAPACITY&&metric<=SB_AD_FRAME_BYTES)||metric==SB_AD_UPDATED_MS||metric==SB_AD_UNDERRUN_START_MS||metric==SB_AD_CHANNELS||metric==SB_AD_SAMPLE_BITS;
 case 7:return metric==SB_AD_TIMEOUTS||metric==SB_AD_UPDATED_MS;
 }return 0;
}
typedef struct {
 uint64_t time_ms, session, realtime_ms;
 double rx_bps, tx_bps, cpu_percent, audio_rx_bps, audio_tx_bps, cpu_parts[8];
 int64_t available_kib,total_kib,free_kib,process_rss_kib,reclaimable_kib;
 int32_t compressed, pcm, pcm_frames, pcm_ms;
 uint32_t sync, corrupt, errors, underruns, missing;
 unsigned available;
 int32_t compressed_min,compressed_max,pcm_min,pcm_max,pcm_rate,pcm_frame_bytes,pcm_channels,pcm_sample_bits,codec_id;
 double flow[22];
} Sample;
typedef struct {
 uint32_t pid, incarnation, raw[SB_AD_SLOTS][SB_AD_METRICS];
 uint64_t total[SB_AD_METRICS], baseline[SB_AD_METRICS];
 int64_t rss_kib;
 unsigned available,stale,unsupported,interval_ms,occupancy_window_complete,version;
 const char *failure;
 uint32_t event_cursor[SB_AD_SLOTS];
 int32_t interval_min,interval_max;
 char stream_url[SB_AD_METADATA_WORDS*4],slot_url[SB_AD_SLOTS][SB_AD_METADATA_WORDS*4];
} Source;
typedef struct {uint64_t logical_id,observed_ms;uint32_t pid,incarnation,generation,codec,rate,channels,bits;uint64_t stopped_ms;char url[512],source[32],station[160],control_codec[32];} Session;
typedef struct {uint64_t id,time_us;uint32_t source,slot,type,value,incarnation,pid,generation;} Event;
typedef struct { unsigned pid, tid; uint64_t start, ticks, observed_ms; double cpu; const char *cpu_failure; char name[64]; } Thread;
typedef struct {unsigned pid,tid;uint64_t before_ticks,after_ticks,before_ms,after_ms;const char *reason;} CpuInvalid;
static struct {
 pthread_t thread; pthread_mutex_t lock; pthread_cond_t wake;
 char boot[64];
 int running, stop, condition_monotonic; unsigned count, next, capacity, interval;
 Session sessions[SESSION_CAPACITY];unsigned session_count,session_next;uint64_t session_overwrites;
 Event *events;unsigned event_count,event_next;uint64_t native_event_drops,event_overwrites,event_serial,collector_started;
 Sample *ring; Source sources[SOURCES]; Thread threads[THREADS]; unsigned nthreads;
 struct {uint64_t id,time_us,session;} user_events[256];unsigned user_count,user_next;uint64_t user_serial;
 unsigned stream_pid;
 uint32_t event_generation[SOURCES][SB_AD_SLOTS];
 Thread processes[128];unsigned nprocesses;uint64_t discovered_ms;
 CpuInvalid invalid_cpu[64];unsigned invalid_cpu_count,invalid_cpu_next;uint64_t invalid_cpu_total;
 int control_available,control_active;uint64_t control_generation,control_updated;char control_key[512],control_source[32],control_station[160],control_codec[32],control_url[512],control_state[32];
 uint64_t session, stream_key, last_time, cpu_total, cpu_idle;
} d = {.lock=PTHREAD_MUTEX_INITIALIZER, .wake=PTHREAD_COND_INITIALIZER};
static uint64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000; }
static unsigned option(const char *key, unsigned fallback, unsigned min, unsigned max) {
 const char *s=getenv(key); char *end; unsigned long n;
 if (!s || !*s) return fallback;
 errno=0; n=strtoul(s,&end,10); return errno || *end || n<min || n>max ? fallback : (unsigned)n;
}
/* ABI2 differs only by two counter words per slot. Never reinterpret its
 * auxiliary event/metadata offsets using the newer layout. */
typedef struct {uint32_t event_head,metadata_sequence,metadata[SB_AD_METADATA_WORDS];sb_ad_bucket buckets[SB_AD_BUCKETS];sb_ad_event_entry events[SB_AD_EVENT_SLOTS];} SlotAux;
static const uint32_t *region_values(const sb_ad_region *r,unsigned slot){return (const uint32_t *)((const unsigned char *)r+24+slot*(sizeof(sb_ad_slot)-(r->version==2?8:0)));}
static const SlotAux *region_aux(const sb_ad_region *r,unsigned slot){return (const SlotAux *)(region_values(r,slot)+SB_AD_METRICS-(r->version==2?2:0));}
static void native_details(unsigned index,const sb_ad_region *r) {
 Source *s=&d.sources[index];unsigned slot,j;uint64_t now=now_ms();
 uint64_t first=d.last_time?d.last_time/r->interval_ms:(now>=r->interval_ms?now/r->interval_ms-1:0),last=now/r->interval_ms;
 s->interval_ms=r->interval_ms;s->interval_min=s->interval_max=-1;s->occupancy_window_complete=last>=first&&last-first<=SB_AD_BUCKETS;
 for(slot=0;slot<SB_AD_SLOTS;slot++) {
  const SlotAux *aux=region_aux(r,slot);const uint32_t *values=region_values(r,slot);
  uint32_t seq1=sb_ad_atomic_load32(&aux->metadata_sequence,__ATOMIC_ACQUIRE),seq2;
  char text[SB_AD_METADATA_WORDS*4];
  if(!(seq1&1)&&seq1){
   for(j=0;j<SB_AD_METADATA_WORDS;j++){uint32_t word=sb_ad_atomic_load32(&aux->metadata[j],__ATOMIC_RELAXED);memcpy(text+j*4,&word,4);}
   __sync_synchronize();seq2=sb_ad_atomic_load32(&aux->metadata_sequence,__ATOMIC_ACQUIRE);text[sizeof text-1]=0;
   if(seq1==seq2){sb_ad_redact_url(text,s->slot_url[slot],sizeof s->slot_url[slot]);if(slot==0||index==2||sb_ad_atomic_load32(&values[SB_AD_ACTIVE-(r->version==2?2:0)],__ATOMIC_RELAXED))sb_ad_redact_url(text,s->stream_url,sizeof s->stream_url);}
  }
  for(j=0;j<SB_AD_BUCKETS;j++) {
   const sb_ad_bucket *b=&aux->buckets[j];uint32_t epoch=sb_ad_atomic_load32(&b->epoch,__ATOMIC_ACQUIRE);
   uint32_t min=sb_ad_atomic_load32(&b->min_used,__ATOMIC_RELAXED),max=sb_ad_atomic_load32(&b->max_used,__ATOMIC_RELAXED);
   __sync_synchronize();
   if(s->occupancy_window_complete&&epoch!=UINT32_MAX&&epoch>=first&&epoch<last&&min<=max&&epoch==sb_ad_atomic_load32(&b->epoch,__ATOMIC_ACQUIRE)){
    if(s->interval_min<0||min<(uint32_t)s->interval_min)s->interval_min=min;
    if(s->interval_max<0||max>(uint32_t)s->interval_max)s->interval_max=max;
   }
  }
  {uint32_t head=sb_ad_atomic_load32(&aux->event_head,__ATOMIC_ACQUIRE),distance=head-s->event_cursor[slot],n;
   if(distance>SB_AD_EVENT_SLOTS){d.native_event_drops+=distance-SB_AD_EVENT_SLOTS;distance=SB_AD_EVENT_SLOTS;}
   for(n=distance;n>0;n--){
    uint32_t sequence=head-n+1;const sb_ad_event_entry *e=&aux->events[sequence%SB_AD_EVENT_SLOTS];Event event;
    if(!sb_ad_atomic_load32(&e->ready,__ATOMIC_ACQUIRE)||sb_ad_atomic_load32(&e->sequence,__ATOMIC_RELAXED)!=sequence){d.native_event_drops++;continue;}
    event.time_us=((uint64_t)sb_ad_atomic_load32(&e->time_hi,__ATOMIC_RELAXED)<<32)|sb_ad_atomic_load32(&e->time_lo,__ATOMIC_RELAXED);
    event.source=index;event.slot=slot;event.type=sb_ad_atomic_load32(&e->type,__ATOMIC_RELAXED);event.value=sb_ad_atomic_load32(&e->value,__ATOMIC_RELAXED);event.incarnation=r->started_ms;event.pid=r->pid;
    __sync_synchronize();
    if(!sb_ad_atomic_load32(&e->ready,__ATOMIC_ACQUIRE)||sb_ad_atomic_load32(&e->sequence,__ATOMIC_RELAXED)!=sequence){d.native_event_drops++;continue;}
    if((event.type>=2100&&event.type<=2120)||event.type==2250||event.type==2241)d.event_generation[index][slot]=event.value;
    event.generation=d.event_generation[index][slot];
    if(d.events){event.id=++d.event_serial;d.events[d.event_next]=event;d.event_next=(d.event_next+1)%EVENT_CAPACITY;if(d.event_count<EVENT_CAPACITY)d.event_count++;else d.event_overwrites++;}
   }s->event_cursor[slot]=head;
  }
 }
}
static int read_thread(unsigned,unsigned,Thread *);
static void source_read(unsigned index) {
 Source *s=&d.sources[index]; const char *dir=getenv("SB_AUDIO_DIAG_DIR"); char path[512]; int fd; struct stat st;
 sb_ad_region *r, copy; unsigned i,j; uint64_t gauges[SB_AD_METRICS]={0};
 s->available=0;s->stale=0;s->unsupported=0;s->failure="producer_file_missing";s->interval_min=s->interval_max=-1;s->rss_kib=-1;
 if (!dir || !*dir) dir="/tmp/sb-audio-diagnostics";
 if (snprintf(path,sizeof path,"%s/%s.bin",dir,names[index]) >= (int)sizeof path) return;
 fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC); if(fd<0){if(errno!=ENOENT)s->failure="producer_file_open_failed";return;}
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&077)) {s->failure="unsafe_owner_or_permissions";close(fd);return;}
 if(st.st_size!=sizeof(sb_ad_region)&&st.st_size!=sizeof(sb_ad_region)-SB_AD_SLOTS*8){uint32_t version=0;if(pread(fd,&version,sizeof version,0)==sizeof version)s->version=version;s->unsupported=1;s->failure="incompatible_region_size";close(fd);return;}
 r=mmap(NULL,(size_t)st.st_size,PROT_READ,MAP_SHARED,fd,0);close(fd);if(r==MAP_FAILED){s->failure="mapping_failed";return;}
 s->version=sb_ad_atomic_load32(&r->version,__ATOMIC_ACQUIRE);if((s->version==2&&st.st_size!=sizeof(sb_ad_region)-SB_AD_SLOTS*8)||(s->version==SB_AD_VERSION&&st.st_size!=sizeof(sb_ad_region))){s->unsupported=1;s->failure="version_size_mismatch";munmap(r,(size_t)st.st_size);return;}producer_versions[index]=s->version;s->failure=(s->version!=SB_AD_VERSION&&s->version!=2)?"incompatible_or_uninitialized_version":"producer_exited";
 if(sb_ad_atomic_load32(&r->version,__ATOMIC_ACQUIRE)&&sb_ad_atomic_load32(&r->version,__ATOMIC_ACQUIRE)!=SB_AD_VERSION&&r->version!=2)s->unsupported=1;
 if((sb_ad_atomic_load32(&r->version,__ATOMIC_ACQUIRE)!=SB_AD_VERSION&&r->version!=2) || !r->interval_ms || !r->pid || (kill(r->pid,0) && errno==ESRCH)) {munmap(r,(size_t)st.st_size);return;}
 {Thread identity;s->failure="process_identity_mismatch";if(!read_thread(r->pid,r->pid,&identity)||identity.start!=(((uint64_t)r->process_start_hi<<32)|r->process_start_lo)){munmap(r,(size_t)st.st_size);return;}}
 copy.pid=sb_ad_atomic_load32(&r->pid,__ATOMIC_RELAXED);copy.started_ms=sb_ad_atomic_load32(&r->started_ms,__ATOMIC_RELAXED);
 for(i=0;i<SB_AD_SLOTS;i++)for(j=0;j<SB_AD_METRICS;j++)copy.slots[i].value[j]=(r->version==2&&(j==SB_AD_AUDIO_INPUT_BYTES||j==SB_AD_AUDIO_OUTPUT_BYTES))?0:sb_ad_atomic_load32(region_values(r,i)+j-(r->version==2&&j>SB_AD_AUDIO_OUTPUT_BYTES?2:0),__ATOMIC_RELAXED);
 if((sb_ad_atomic_load32(&r->version,__ATOMIC_ACQUIRE)!=SB_AD_VERSION&&r->version!=2) || copy.pid!=r->pid || copy.started_ms!=r->started_ms) {munmap(r,(size_t)st.st_size);return;}
 if(s->pid!=copy.pid || s->incarnation!=copy.started_ms) {
  s->pid=copy.pid;s->incarnation=copy.started_ms;memset(s->raw,0,sizeof s->raw);memset(s->event_cursor,0,sizeof s->event_cursor);s->stream_url[0]=0;
  memset(d.event_generation[index],0,sizeof d.event_generation[index]);
 }
 native_details(index,r);
 munmap(r,(size_t)st.st_size);r=&copy;
 gauges[SB_AD_MIN_USED]=UINT32_MAX;
 for(i=0;i<SB_AD_SLOTS;i++)for(j=0;j<SB_AD_METRICS;j++) {
  uint32_t n=sb_ad_atomic_load32(&r->slots[i].value[j],__ATOMIC_RELAXED);
  if(j<SB_AD_COUNTERS) s->total[j]+=(uint32_t)(n-s->raw[i][j]);
  else if(j==SB_AD_MIN_USED) {if(n<gauges[j])gauges[j]=n;}
  else if(j==SB_AD_UPDATED_MS){if(n&&(!gauges[j]||(uint32_t)((uint32_t)now_ms()-n)<(uint32_t)((uint32_t)now_ms()-(uint32_t)gauges[j])))gauges[j]=n;}
  else if(j==SB_AD_MAX_USED || j==SB_AD_MAX_GAP_MS || j==SB_AD_MAX_WRITE_US) {if(n>gauges[j])gauges[j]=n;}
  else gauges[j]+=n;
  s->raw[i][j]=n;
 }
 for(j=SB_AD_COUNTERS;j<SB_AD_METRICS;j++)s->total[j]=gauges[j];
 s->available=1;s->failure=NULL;
 {char proc[96];FILE *f;unsigned long long pages=0,resident=0;snprintf(proc,sizeof proc,"/proc/%u/statm",s->pid);f=fopen(proc,"r");if(f){if(fscanf(f,"%llu %llu",&pages,&resident)==2)s->rss_kib=resident*(uint64_t)sysconf(_SC_PAGESIZE)/1024;fclose(f);}}
 if(s->total[SB_AD_UPDATED_MS])s->stale=(uint32_t)((uint32_t)now_ms()-(uint32_t)s->total[SB_AD_UPDATED_MS])>d.interval*3+2000;
}
static void system_read(Sample *s) {
 FILE *f=fopen("/proc/stat","r"); unsigned long long v[8]={0}; uint64_t total=0,idle; unsigned i;
 s->cpu_percent=-1;s->available_kib=s->total_kib=s->free_kib=s->reclaimable_kib=-1;
 if(f) {
  if(fscanf(f,"cpu %llu %llu %llu %llu %llu %llu %llu %llu",v,v+1,v+2,v+3,v+4,v+5,v+6,v+7)==8) {
   for(i=0;i<8;i++)total+=v[i];idle=v[3]+v[4];
   if(d.cpu_total && total>d.cpu_total && idle>=d.cpu_idle && idle-d.cpu_idle<=total-d.cpu_total) s->cpu_percent=100.0*(1.0-(double)(idle-d.cpu_idle)/(total-d.cpu_total));
   d.cpu_total=total;d.cpu_idle=idle;
  } fclose(f);
 }
 f=fopen("/proc/meminfo","r"); if(f) {char line[160],key[64];long long n,buffers=0,cached=0,slab=0,shmem=0;int have=0;
  while(fgets(line,sizeof line,f))if(sscanf(line,"%63[^:]: %lld kB",key,&n)==2){
   if(!strcmp(key,"MemAvailable"))s->available_kib=n;else if(!strcmp(key,"MemFree"))s->free_kib=n;else if(!strcmp(key,"MemTotal"))s->total_kib=n;
   else if(!strcmp(key,"Buffers")){buffers=n;have=1;}else if(!strcmp(key,"Cached")){cached=n;have=1;}else if(!strcmp(key,"SReclaimable"))slab=n;else if(!strcmp(key,"Shmem"))shmem=n;
  }fclose(f);if(s->free_kib>=0&&have){s->reclaimable_kib=s->free_kib+buffers+cached+slab-shmem;if(s->reclaimable_kib<s->free_kib)s->reclaimable_kib=s->free_kib;if(s->total_kib>=0&&s->reclaimable_kib>s->total_kib)s->reclaimable_kib=s->total_kib;}}

}
static int read_thread(unsigned pid,unsigned tid,Thread *t) {
 char path[128],line[2048],*p,*end;FILE *f;unsigned field;uint64_t user=0,system=0;
 if(tid)snprintf(path,sizeof path,"/proc/%u/task/%u/stat",pid,tid);else snprintf(path,sizeof path,"/proc/%u/stat",pid);f=fopen(path,"r");if(!f)return 0;
 if(!fgets(line,sizeof line,f)){fclose(f);return 0;}fclose(f);p=strchr(line,'(');end=strrchr(line,')');if(!p||!end)return 0;
 memset(t,0,sizeof *t);snprintf(t->name,sizeof t->name,"%.*s",(int)(end-p-1),p+1);p=end+2;
 for(field=3;field<=22;field++){end=strchr(p,' ');if(field==14)user=strtoull(p,NULL,10);if(field==15)system=strtoull(p,NULL,10);if(field==22)t->start=strtoull(p,NULL,10);if(!end&&field<22)return 0;p=end?end+1:p;}
 t->pid=pid;t->tid=tid;t->ticks=user+system;t->cpu=-1;t->observed_ms=now_ms();t->cpu_failure="warming_up";return 1;
}
static unsigned process_role(const char *name) {
 if(!strcmp(name,"jive_alsa"))return 1;if(!strcmp(name,"jive")||strstr(name,"squeezeplay"))return 0;
 if(strstr(name,"sbproxy"))return 4;if(strstr(name,"sbbase"))return 5;if(strstr(name,"sbwebserver"))return 6;return 7;
}
static void cpu_invalid(const Thread *old,const Thread *current){
 CpuInvalid *v;if(!current->cpu_failure||!strcmp(current->cpu_failure,"warming_up"))return;
 v=&d.invalid_cpu[d.invalid_cpu_next];*v=(CpuInvalid){current->pid,current->tid,old->ticks,current->ticks,old->observed_ms,current->observed_ms,current->cpu_failure};d.invalid_cpu_next=(d.invalid_cpu_next+1)%64;if(d.invalid_cpu_count<64)d.invalid_cpu_count++;d.invalid_cpu_total++;
}
#include "audio_flow_collector.h"
static void threads_read(uint64_t elapsed,Sample *sample) {
 Thread next[THREADS],process_next[128];unsigned n=0,pn=0,i,k;long hz=sysconf(_SC_CLK_TCK);uint64_t now=now_ms();
 unsigned ids[128],count=0;
 for(i=0;i<8;i++)sample->cpu_parts[i]=-1;
 if(!d.discovered_ms||now-d.discovered_ms>=5000){DIR *proc=opendir("/proc");struct dirent *e;if(proc){while(count<128&&(e=readdir(proc))){unsigned pid=(unsigned)strtoul(e->d_name,NULL,10);if(pid)ids[count++]=pid;}closedir(proc);d.discovered_ms=now;}}
 else for(i=0;i<d.nprocesses;i++)ids[count++]=d.processes[i].pid;
 for(k=0;k<count;k++){
  Thread process;unsigned role;char path[96];DIR *tasks;struct dirent *te;
  if(!read_thread(ids[k],0,&process))continue;role=process_role(process.name);
  for(i=0;i<d.nprocesses;i++)if(d.processes[i].pid==process.pid&&d.processes[i].start==process.start){process.cpu=sb_cpu_delta(d.processes[i].ticks,process.ticks,d.processes[i].observed_ms,process.observed_ms,hz,(unsigned)sysconf(_SC_NPROCESSORS_ONLN),&process.cpu_failure);if(process.cpu<0)cpu_invalid(&d.processes[i],&process);break;}
  if(process.cpu>=0){if(sample->cpu_parts[role]<0)sample->cpu_parts[role]=0;sample->cpu_parts[role]+=process.cpu;}
  process_next[pn++]=process;if(role==7)continue;
  snprintf(path,sizeof path,"/proc/%u/task",process.pid);tasks=opendir(path);if(!tasks)continue;
  while(n<THREADS&&(te=readdir(tasks))){unsigned tid=(unsigned)strtoul(te->d_name,NULL,10);Thread *t=&next[n];if(!tid||!read_thread(process.pid,tid,t))continue;
   for(i=0;i<d.nthreads;i++)if(d.threads[i].pid==t->pid&&d.threads[i].tid==tid&&d.threads[i].start==t->start){t->cpu=sb_cpu_delta(d.threads[i].ticks,t->ticks,d.threads[i].observed_ms,t->observed_ms,hz,1,&t->cpu_failure);if(t->cpu<0)cpu_invalid(&d.threads[i],t);break;}
   if(t->cpu>=0&&(!strcmp(t->name,"audio_decode")||(flows[2].available&&flows[2].pid==process.pid&&flow_valid(&flows[2],SB_F_TID)&&flows[2].raw[SB_F_TID]==tid)||(role==0&&tid==process.pid))){unsigned part=tid!=process.pid?2:3;if(sample->cpu_parts[part]<0)sample->cpu_parts[part]=0;sample->cpu_parts[part]+=t->cpu;}n++;
  }closedir(tasks);
 }
 memcpy(d.processes,process_next,pn*sizeof *process_next);d.nprocesses=pn;memcpy(d.threads,next,n*sizeof *next);d.nthreads=n;
}
static void control_text(struct mg_str json,const char *path,char *out,size_t cap) {
 int length=0,offset=mg_json_get(json,path,&length);size_t used=0;out[0]=0;if(offset<0||length<2||json.buf[offset]!='"')return;
 const unsigned char *p=(const unsigned char *)json.buf+offset+1,*end=p+length-2;
 while(p<end&&used+4<cap){unsigned cp=*p++;
  if(cp==92&&p<end){cp=*p++;if(cp=='u'){
    unsigned value=0;int valid=1;for(unsigned i=0;i<4;i++){if(p>=end){valid=0;break;}unsigned digit=*p++;if(digit>='0'&&digit<='9')digit-='0';else if(digit>='a'&&digit<='f')digit=digit-'a'+10;else if(digit>='A'&&digit<='F')digit=digit-'A'+10;else{valid=0;break;}value=value*16+digit;}if(!valid)break;cp=value;
    if(cp>=0xd800&&cp<=0xdbff&&end-p>=6&&p[0]==92&&p[1]=='u'){unsigned low=0;p+=2;for(unsigned i=0;i<4;i++){unsigned digit=*p++;if(digit>='0'&&digit<='9')digit-='0';else if(digit>='a'&&digit<='f')digit=digit-'a'+10;else if(digit>='A'&&digit<='F')digit=digit-'A'+10;else digit=0;low=low*16+digit;}cp=low>=0xdc00&&low<=0xdfff?0x10000+((cp-0xd800)<<10)+(low-0xdc00):0xfffd;}
    if(cp>=0xd800&&cp<=0xdfff)cp=0xfffd;
    if(cp<0x80)out[used++]=(char)cp;else if(cp<0x800){out[used++]=(char)(0xc0|(cp>>6));out[used++]=(char)(0x80|(cp&63));}else if(cp<0x10000){out[used++]=(char)(0xe0|(cp>>12));out[used++]=(char)(0x80|((cp>>6)&63));out[used++]=(char)(0x80|(cp&63));}else{out[used++]=(char)(0xf0|(cp>>18));out[used++]=(char)(0x80|((cp>>12)&63));out[used++]=(char)(0x80|((cp>>6)&63));out[used++]=(char)(0x80|(cp&63));}continue;
   }else if(cp=='n')cp=10;else if(cp=='r')cp=13;else if(cp=='t')cp=9;else if(cp=='b')cp=8;else if(cp=='f')cp=12;
  }if(cp==0)break;out[used++]=(char)cp;
 }out[used]=0;
}
/* Playback controller observations are independent of native audio producers.
 * Bounded nonblocking loopback request, outside audio threads. No LMS service. */
static void control_read(void) {
 int fd,flags;struct sockaddr_in addr;struct pollfd wait;char data[12288],*body;size_t used=0;uint64_t deadline=now_ms()+30;struct mg_str json;
 char source[32],station[160],identity[160],codec[32],url[512],state[32],key[512];double gen=0;bool active=false;
 d.control_available=0;fd=socket(AF_INET,SOCK_STREAM,0);if(fd<0)return;flags=fcntl(fd,F_GETFL);if(flags<0||fcntl(fd,F_SETFL,flags|O_NONBLOCK)<0){close(fd);return;}memset(&addr,0,sizeof addr);addr.sin_family=AF_INET;addr.sin_port=htons(9000);addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
 if(connect(fd,(struct sockaddr *)&addr,sizeof addr)&&errno!=EINPROGRESS){close(fd);return;}wait.fd=fd;wait.events=POLLOUT;
 if(poll(&wait,1,10)<=0){close(fd);return;}
 {const char request[]="GET /api/nowplaying HTTP/1.0\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";if(send(fd,request,sizeof request-1,MSG_NOSIGNAL)!=(ssize_t)(sizeof request-1)){close(fd);return;}}
 wait.events=POLLIN;while(used<sizeof data-1&&now_ms()<deadline){ssize_t n=recv(fd,data+used,sizeof data-1-used,0);if(n>0){used+=n;continue;}if(!n)break;if(errno!=EAGAIN&&errno!=EWOULDBLOCK)break;if(poll(&wait,1,2)<=0)continue;}close(fd);data[used]=0;body=strstr(data,"\r\n\r\n");if(!body||strncmp(data,"HTTP/1.",7)||strncmp(data+9,"200",3))return;json=mg_str(body+4);
 if(!mg_json_get_num(json,"$.generation",&gen)||!mg_json_get_bool(json,"$.active",&active))return;
 #define CONTROL_TEXT(dst,path) control_text(json,path,dst,sizeof dst)
 CONTROL_TEXT(source,"$.source");CONTROL_TEXT(station,"$.station.name");CONTROL_TEXT(codec,"$.track.audio.codec");CONTROL_TEXT(url,"$.station.stream_url");CONTROL_TEXT(state,"$.state");CONTROL_TEXT(identity,"$.station.id");if(!identity[0])CONTROL_TEXT(identity,"$.track.id");if(!codec[0])CONTROL_TEXT(codec,"$.station.audio.codec");
 if(!strcmp(state,"stopped")||!strcmp(state,"failed")||!strcmp(state,"idle"))active=false;
 #undef CONTROL_TEXT
 /* Codec spelling/late discovery must not manufacture a station session. */
 snprintf(key,sizeof key,"%s|%s",source,identity[0]?identity:station);
 d.control_available=1;d.control_updated=now_ms();
 if(active&&(!d.control_active||strcmp(key,d.control_key)||(codec[0]&&d.control_codec[0]&&strcasecmp(codec,d.control_codec)))){if(d.control_active&&d.session_count)d.sessions[(d.session_next+SESSION_CAPACITY-1)%SESSION_CAPACITY].stopped_ms=now_ms();d.session++;for(unsigned i=0;i<SOURCES;i++)memcpy(d.sources[i].baseline,d.sources[i].total,sizeof d.sources[i].baseline);}
 if(!active&&d.control_active&&d.session_count)d.sessions[(d.session_next+SESSION_CAPACITY-1)%SESSION_CAPACITY].stopped_ms=now_ms();
 d.control_active=active;d.control_generation=(uint64_t)gen;snprintf(d.control_key,sizeof d.control_key,"%s",key);snprintf(d.control_source,sizeof d.control_source,"%s",source);snprintf(d.control_station,sizeof d.control_station,"%s",station);snprintf(d.control_codec,sizeof d.control_codec,"%s",codec);snprintf(d.control_state,sizeof d.control_state,"%s",state);sb_ad_redact_url(url,d.control_url,sizeof d.control_url);
}
static void collect(void) {
 Sample s={0};uint64_t before[SOURCES][SB_AD_COUNTERS];unsigned i,j;uint64_t elapsed;
 s.time_ms=now_ms();elapsed=d.last_time?s.time_ms-d.last_time:0;
 for(i=0;i<SOURCES;i++) {for(j=0;j<SB_AD_COUNTERS;j++)before[i][j]=d.sources[i].total[j];source_read(i);if(d.sources[i].available&&!d.sources[i].stale)s.available|=1u<<i;}
 flows_read();
 for(i=0;i<22;i++)s.flow[i]=-1;
 {unsigned source[]={0,1,1,1,3,3},field[]={SB_F_PRODUCED,SB_F_CONSUMED,SB_F_SUBMITTED,SB_F_ACCEPTED,SB_F_INPUT,SB_F_OUTPUT};
 for(i=0;i<6;i++)if(flow_live(source[i],field[i]))s.flow[i]=flows[source[i]].rates[field[i]];}
 if(flow_live(2,SB_F_STAGE))s.flow[6]=flows[2].raw[SB_F_STAGE];
 if(flow_live(1,SB_F_STAGE))s.flow[7]=flows[1].raw[SB_F_STAGE];
 if(flow_live(1,SB_F_STATE)&&!flows[1].fifo_stale)s.flow[8]=flows[1].raw[SB_F_STATE];
 if(flow_live(1,SB_F_ELAPSED_LO)&&!flows[1].fifo_stale&&flows[1].raw[SB_F_RATE])s.flow[9]=1000.0*((uint64_t)flows[1].raw[SB_F_ELAPSED_LO]|((uint64_t)flows[1].raw[SB_F_ELAPSED_HI]<<32))/flows[1].raw[SB_F_RATE];
 {unsigned field[]={SB_F_GENERATION,SB_F_RPTR,SB_F_WPTR,SB_F_ALSA_STATE,SB_F_DELAY,SB_F_AVAIL};for(i=0;i<6;i++)if(flow_live(1,field[i])&&(i>=3||!flows[1].fifo_stale))s.flow[10+i]=(int32_t)flows[1].raw[field[i]];}
 if(flow_live(1,SB_F_FIFO_OBSERVED_MS))s.flow[16]=(uint32_t)((uint32_t)now_ms()-flows[1].raw[SB_F_FIFO_OBSERVED_MS]);
 if(flow_live(1,SB_F_ACCEPTED))s.flow[17]=flows[1].total[SB_F_ACCEPTED];
 control_read();
 {Source *stream=&d.sources[1];uint64_t key=((uint64_t)stream->incarnation<<32)^stream->total[SB_AD_SESSION];
  if(!d.control_updated && stream->available && (stream->total[SB_AD_SESSION]||stream->total[SB_AD_ACTIVE]) && (key!=d.stream_key||d.stream_pid!=stream->pid)) {d.stream_key=key;d.stream_pid=stream->pid;d.session++;for(i=0;i<SOURCES;i++)memcpy(d.sources[i].baseline,d.sources[i].total,sizeof d.sources[i].baseline);}
 }
 s.session=d.session;
 {Session *info=NULL;
  if(d.session_count)info=&d.sessions[(d.session_next+SESSION_CAPACITY-1)%SESSION_CAPACITY];
  if(d.session&&(!info||info->logical_id!=d.session)){
   info=&d.sessions[d.session_next];memset(info,0,sizeof *info);info->logical_id=d.session;info->observed_ms=s.time_ms;
   info->pid=d.sources[1].pid;info->incarnation=d.sources[1].incarnation;info->generation=d.sources[1].total[SB_AD_SESSION];
   d.session_next=(d.session_next+1)%SESSION_CAPACITY;if(d.session_count<SESSION_CAPACITY)d.session_count++;else d.session_overwrites++;
  }
  if(info){if(d.control_available&&d.control_active){snprintf(info->source,sizeof info->source,"%s",d.control_source);snprintf(info->station,sizeof info->station,"%s",d.control_station);snprintf(info->control_codec,sizeof info->control_codec,"%s",d.control_codec);}
   const char *url=d.sources[2].stream_url[0]?d.sources[2].stream_url:d.sources[0].stream_url;
   if(d.control_available&&d.control_url[0])url=d.control_url;snprintf(info->url,sizeof info->url,"%s",url);info->codec=d.sources[2].total[SB_AD_CODEC];info->rate=d.sources[6].total[SB_AD_RATE];info->channels=d.sources[6].total[SB_AD_CHANNELS];info->bits=d.sources[6].total[SB_AD_SAMPLE_BITS];}
 }
 {struct timespec real;clock_gettime(CLOCK_REALTIME,&real);s.realtime_ms=(uint64_t)real.tv_sec*1000+real.tv_nsec/1000000;}
 s.pcm_rate=d.sources[6].available&&!d.sources[6].stale?(int32_t)d.sources[6].total[SB_AD_RATE]:-1;
 s.pcm_frame_bytes=d.sources[6].available&&!d.sources[6].stale?(int32_t)d.sources[6].total[SB_AD_FRAME_BYTES]:-1;
 s.pcm_channels=d.sources[6].available&&!d.sources[6].stale?(int32_t)d.sources[6].total[SB_AD_CHANNELS]:-1;
 s.pcm_sample_bits=d.sources[6].available&&!d.sources[6].stale?(int32_t)d.sources[6].total[SB_AD_SAMPLE_BITS]:-1;
 s.codec_id=d.sources[2].available?(int32_t)d.sources[2].total[SB_AD_CODEC]:-1;
 if(!s.pcm_rate)s.pcm_rate=-1;if(!s.pcm_frame_bytes)s.pcm_frame_bytes=-1;if(!s.pcm_channels)s.pcm_channels=-1;if(!s.pcm_sample_bits)s.pcm_sample_bits=-1;if(!s.codec_id)s.codec_id=-1;
 s.compressed_min=d.sources[1].interval_min;s.compressed_max=d.sources[1].interval_max;
 s.pcm_min=d.sources[6].interval_min;s.pcm_max=d.sources[6].interval_max;
 if(d.sources[5].interval_min>=0&&(s.pcm_min<0||d.sources[5].interval_min<s.pcm_min))s.pcm_min=d.sources[5].interval_min;
 if(d.sources[5].interval_max>=0&&d.sources[5].interval_max>s.pcm_max)s.pcm_max=d.sources[5].interval_max;
 {unsigned net=d.sources[0].available&&(d.sources[0].total[SB_AD_ACTIVE]||d.sources[0].total[SB_AD_INPUT_BYTES]!=before[0][SB_AD_INPUT_BYTES])?0:1;s.rx_bps=s.tx_bps=-1;
  if(d.sources[net].available&&elapsed) {s.rx_bps=(d.sources[net].total[SB_AD_INPUT_BYTES]-before[net][SB_AD_INPUT_BYTES])*8000.0/elapsed;s.tx_bps=net==0?(d.sources[0].total[SB_AD_OUTPUT_BYTES]-before[0][SB_AD_OUTPUT_BYTES])*8000.0/elapsed:-1;}
 }
 s.audio_rx_bps=s.audio_tx_bps=-1;
 if(d.sources[0].available&&d.sources[0].version>=3&&elapsed){s.audio_rx_bps=(d.sources[0].total[SB_AD_AUDIO_INPUT_BYTES]-before[0][SB_AD_AUDIO_INPUT_BYTES])*8000.0/elapsed;s.audio_tx_bps=(d.sources[0].total[SB_AD_AUDIO_OUTPUT_BYTES]-before[0][SB_AD_AUDIO_OUTPUT_BYTES])*8000.0/elapsed;}
 s.compressed=d.sources[1].available&&!d.sources[1].stale&&d.sources[1].total[SB_AD_CAPACITY]?(int32_t)d.sources[1].total[SB_AD_USED]:-1;
 s.pcm=d.sources[6].available&&!d.sources[6].stale&&d.sources[6].total[SB_AD_CAPACITY]?(int32_t)d.sources[6].total[SB_AD_USED]:-1;s.pcm_frames=s.pcm_ms=-1;
 /* A live output loop can be blocked outside its FIFO observation. Do not
  * refresh an old occupancy merely because ALSA/state events are still live. */
 if(flows[1].available){s.pcm=flow_live(1,SB_F_USED)&&!flows[1].fifo_stale?(int32_t)flows[1].raw[SB_F_USED]:-1;
  if(flows[1].fifo_stale)s.pcm_min=s.pcm_max=-1;
 }
 if(s.pcm>=0&&d.sources[6].total[SB_AD_FRAME_BYTES]&&d.sources[6].total[SB_AD_RATE]) {s.pcm_frames=s.pcm/d.sources[6].total[SB_AD_FRAME_BYTES];s.pcm_ms=(int64_t)s.pcm_frames*1000/d.sources[6].total[SB_AD_RATE];}
 s.sync=d.sources[3].total[SB_AD_SYNC_ERRORS]-before[3][SB_AD_SYNC_ERRORS];s.corrupt=d.sources[3].total[SB_AD_CORRUPT_FRAMES]-before[3][SB_AD_CORRUPT_FRAMES];
 for(i=0;i<SOURCES;i++)s.errors+=d.sources[i].total[SB_AD_ERRORS]-before[i][SB_AD_ERRORS];
 s.underruns=d.sources[6].total[SB_AD_UNDERRUNS]-before[6][SB_AD_UNDERRUNS];s.missing=d.sources[6].total[SB_AD_MISSING_FRAMES]-before[6][SB_AD_MISSING_FRAMES];
 if (!elapsed) s.sync=s.corrupt=s.errors=s.underruns=s.missing=0;
 system_read(&s);
 s.process_rss_kib=0;
 {unsigned measured_pids=0;
 for(i=0;i<SOURCES;i++){unsigned k;int duplicate=0;if(!d.sources[i].available||d.sources[i].rss_kib<0)continue;for(k=0;k<i;k++)if(d.sources[k].available&&d.sources[k].pid==d.sources[i].pid)duplicate=1;if(!duplicate){s.process_rss_kib+=d.sources[i].rss_kib;measured_pids++;}}
 if(!measured_pids)s.process_rss_kib=-1;}
 alsa_proc_read(&s);threads_read(elapsed,&s);d.last_time=s.time_ms;d.ring[d.next]=s;d.next=(d.next+1)%d.capacity;if(d.count<d.capacity)d.count++;
}
static void *sampler(void *unused) {
 (void)unused;pthread_mutex_lock(&d.lock);
 while(!d.stop) {uint64_t deadline;collect();deadline=now_ms()+d.interval;
  while(!d.stop&&now_ms()<deadline){struct timespec until;uint64_t remaining=deadline-now_ms();int rc;
   clock_gettime(d.condition_monotonic?CLOCK_MONOTONIC:CLOCK_REALTIME,&until);
   until.tv_sec+=remaining/1000;until.tv_nsec+=(remaining%1000)*1000000L;if(until.tv_nsec>=1000000000L){until.tv_sec++;until.tv_nsec-=1000000000L;}
   rc=pthread_cond_timedwait(&d.wake,&d.lock,&until);
   if(rc&&rc!=ETIMEDOUT){struct timespec pause={0,10000000};pthread_mutex_unlock(&d.lock);nanosleep(&pause,NULL);pthread_mutex_lock(&d.lock);}
  }
 }
 pthread_mutex_unlock(&d.lock);return NULL;
}
void audio_diagnostics_init(void) {
 unsigned retention; pthread_condattr_t attr;pthread_attr_t thread_attr;int created;FILE *boot;
 d.collector_started=now_ms();
 strcpy(d.boot,"unknown");boot=fopen("/proc/sys/kernel/random/boot_id","r");if(boot){if(fgets(d.boot,sizeof d.boot,boot))d.boot[strcspn(d.boot,"\r\n")]=0;fclose(boot);}if(strspn(d.boot,"0123456789abcdef-")!=strlen(d.boot))strcpy(d.boot,"unknown");
 if(getenv("SB_AUDIO_DIAG_DISABLED"))return;
 d.interval=option("SB_AUDIO_DIAG_INTERVAL_MS",1000,250,60000);retention=option("SB_AUDIO_DIAG_HISTORY_SECONDS",900,60,3600);
 d.capacity=(retention*1000+d.interval-1)/d.interval;if(d.capacity>3600)d.capacity=3600;
 pthread_cond_destroy(&d.wake);pthread_condattr_init(&attr);d.condition_monotonic=pthread_condattr_setclock(&attr,CLOCK_MONOTONIC)==0;pthread_cond_init(&d.wake,&attr);pthread_condattr_destroy(&attr);
 d.ring=calloc(d.capacity,sizeof *d.ring);d.events=calloc(EVENT_CAPACITY,sizeof *d.events);if(!d.ring||!d.events){free(d.ring);free(d.events);d.ring=NULL;d.events=NULL;d.capacity=0;return;}
 pthread_attr_init(&thread_attr);pthread_attr_setstacksize(&thread_attr,128u*1024u);
 created=pthread_create(&d.thread,&thread_attr,sampler,NULL);pthread_attr_destroy(&thread_attr);
 if(created){free(d.ring);free(d.events);d.events=NULL;d.ring=NULL;d.capacity=0;return;}d.running=1;
}
void audio_diagnostics_free(void) {if(!d.running)return;pthread_mutex_lock(&d.lock);d.stop=1;pthread_cond_signal(&d.wake);pthread_mutex_unlock(&d.lock);pthread_join(d.thread,NULL);free(d.ring);free(d.events);d.events=NULL;d.ring=NULL;d.running=0;}
typedef struct {char *p;size_t n;int failed;} Json;
static void add(Json *b,const char *fmt,...) {int n;va_list ap;if(b->failed)return;va_start(ap,fmt);n=vsnprintf(b->p+b->n,JSON_SIZE-b->n,fmt,ap);va_end(ap);if(n<0||(size_t)n>=JSON_SIZE-b->n){b->failed=1;return;}b->n+=n;}
static void quoted(Json *b,const char *s) {
 add(b,"\"");while(*s){unsigned char c=(unsigned char)*s++;
  if(c=='"'||c==92)add(b,"%c%c",92,c);else if(c<32)add(b,"%cu%04x",92,c);
  else if(c<128)add(b,"%c",c);else{
   const unsigned char *head=(const unsigned char *)s-1;unsigned length=c>=0xc2&&c<=0xdf?2:c>=0xe0&&c<=0xef?3:c>=0xf0&&c<=0xf4?4:0,cp=c&(length==2?31:length==3?15:7);int valid=length!=0;
   for(unsigned k=1;valid&&k<length;k++){if((head[k]&0xc0)!=0x80)valid=0;else cp=(cp<<6)|(head[k]&63);}
   if(valid&&((length==3&&cp<0x800)||(length==4&&cp<0x10000)||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff)))valid=0;
   if(valid){add(b,"%.*s",(int)length,head);s+=length-1;}else add(b,"%cuFFFD",92);
  }
 }add(b,"\"");
}

static int eq(struct mg_str s,const char *t){return s.len==strlen(t)&&!memcmp(s.buf,t,s.len);}
static void flows_json(Json *b){
 unsigned i,j;add(b,",\"pipeline_flow\":{\"abi\":%u,\"stage_names\":[",SB_FLOW_VERSION);
 for(i=0;i<sizeof flow_stages/sizeof flow_stages[0];i++){if(i)add(b,",");quoted(b,flow_stages[i]);}add(b,"],\"sources\":{");
 for(i=0;i<5;i++){Flow *f=&flows[i];add(b,"%s\"%s\":{\"available\":%s,\"pid\":%u,\"observed_ms\":%"PRIu64",\"state\":",i?",":"",flow_names[i],f->available?"true":"false",f->pid,f->observed_ms);quoted(b,!f->available?"unavailable":f->stale?"stale":"live");add(b,",\"failure_reason\":");if(f->failure)quoted(b,f->failure);else add(b,"null");
  add(b,",\"fifo_snapshot_state\":");quoted(b,!f->available?"unavailable":!flow_valid(f,SB_F_FIFO_OBSERVED_MS)?"unsupported":f->fifo_stale?"stale":"valid");
  add(b,",\"accounting_residual_frames\":");if(f->available&&!f->fifo_stale&&f->accounting_valid)add(b,"%"PRId64,f->accounting_residual);else add(b,"null");
  add(b,",\"metrics\":{");for(j=0;j<SB_F_FIELDS;j++){int fifo=j>=SB_F_RPTR&&j<=SB_F_CAPACITY;add(b,"%s\"%s\":{\"state\":",j?",":"",flow_fields[j]);quoted(b,!f->available?"unavailable":!flow_valid(f,j)?"unsupported":f->stale||fifo&&f->fifo_stale?"stale":"valid");add(b,",\"value\":");
   if(!f->available||!flow_valid(f,j))add(b,"null");else if(j==SB_F_DELAY||j==SB_F_AVAIL||j==SB_F_LAST_RETURN)add(b,"%d",(int32_t)f->raw[j]);else add(b,"%"PRIu64,f->total[j]);
   add(b,",\"per_second\":");if(flow_counter(j)&&f->rates[j]>=0)add(b,"%.3f",f->rates[j]);else add(b,"null");add(b,"}");}add(b,"}}");
 }add(b,"},\"alsa_devices\":[");for(i=0;i<alsa_proc_count;i++){AlsaProc *a=&alsa_proc[i];add(b,"%s{\"path\":",i?",":"");quoted(b,a->path);add(b,",\"available\":%s,\"state\":",a->available?"true":"false");quoted(b,a->state);add(b,",\"observed_ms\":%"PRIu64",\"sample_rate\":%u,\"pointers_valid\":%s,\"hw_ptr_frames\":%"PRIu64",\"app_ptr_frames\":%"PRIu64",\"delay_frames\":%ld,\"available_frames\":%ld,\"hw_frames_per_second\":%.3f}",a->observed_ms,a->rate,a->pointers_valid?"true":"false",a->hw_ptr,a->app_ptr,a->delay,a->avail,a->hw_fps);}add(b,"],\"definitions\":{\"frames\":\"A stereo sample pair; FIFO frame_bytes describes internal storage, ALSA frame counts are device frames.\",\"counters\":\"First 16 fields and observed producer frames/discards are wrapping native uint32 counters extended by the collector per process identity.\",\"fifo_generation\":\"Producer resets/rewinds; consumer observes the separate producer region under the existing audio FIFO lock. No shared audio ABI change.\",\"accounting_residual_frames\":\"Delta occupancy minus produced plus consumed plus explicit discarded frames between coherent consumer observations. Null on startup, generation/identity change, or stale FIFO observation.\",\"alsa_devices\":\"Actual procfs playback status, at most four devices; history uses the first path, whose identity is listed here. Regressing hardware pointers invalidate the rate rather than guessing wrap/reset.\",\"state_bits\":\"Unmodified native DECODE_STATE bitmask; execution stages identify input wait, PCM backpressure, lock wait and ALSA wait/write.\"}}");
}
static int metric_unobserved(const Source *s,unsigned j) {
 return (j==SB_AD_MIN_USED&&s->total[j]==UINT32_MAX)||(j>=SB_AD_CAPACITY&&j<=SB_AD_MAX_USED&&!s->total[SB_AD_CAPACITY])||((j==SB_AD_RATE||j==SB_AD_FRAME_BYTES||j==SB_AD_CODEC||j==SB_AD_UPDATED_MS||j==SB_AD_PEER_IPV4||j==SB_AD_PEER_PORT||j==SB_AD_CHANNELS||j==SB_AD_SAMPLE_BITS)&&!s->total[j]);
}
static const char *metric_state(const Source *s,unsigned i,unsigned j) {
 if(s->unsupported||!supported(i,j))return "unsupported";
 if(!s->available)return "unavailable";
 if(metric_unobserved(s,j))return "unobserved";
 if(j>=SB_AD_COUNTERS&&s->stale)return "stale";
 return s->total[j]?"measured":"measured_zero";
}
static void first_line(const char *path,char *out,size_t capacity) {
 FILE *f=fopen(path,"r");out[0]=0;if(f){if(fgets(out,(int)capacity,f))out[strcspn(out,"\r\n")]=0;fclose(f);}
}
static void report_context(Json *b) {
 char text[4096],clean[4096];FILE *f;size_t n;
 {struct timespec before,real,after;clock_gettime(CLOCK_MONOTONIC,&before);clock_gettime(CLOCK_REALTIME,&real);clock_gettime(CLOCK_MONOTONIC,&after);
 add(b,",\"clock_anchor\":{\"monotonic_before_us\":%"PRIu64",\"realtime_unix_ms\":%"PRIu64",\"monotonic_after_us\":%"PRIu64"}",(uint64_t)before.tv_sec*1000000+before.tv_nsec/1000,(uint64_t)real.tv_sec*1000+real.tv_nsec/1000000,(uint64_t)after.tv_sec*1000000+after.tv_nsec/1000);}
 add(b,",\"native_metric_definitions\":%s",SB_AUDIO_METRIC_DEFINITIONS);
 add(b,",\"instrumentation_version\":%u,\"instrumentation_build\":",SB_AD_VERSION);quoted(b,SB_AD_BUILD);
 first_line("/etc/squeezeos.version",text,sizeof text);add(b,",\"firmware_version\":");if(*text)quoted(b,text);else add(b,"null");
 add(b,",\"hardware_platform\":");
 f=fopen("/proc/cpuinfo","r");clean[0]=0;if(f){while(fgets(text,sizeof text,f))if(!strncmp(text,"Hardware",8)){char *colon=strchr(text,':');if(colon){colon++;while(*colon==' '||*colon=='\t')colon++;colon[strcspn(colon,"\r\n")]=0;snprintf(clean,sizeof clean,"%s",colon);break;}}fclose(f);}
 if(*clean)quoted(b,clean);else add(b,"null");
 add(b,",\"build_manifest_json\":");f=fopen("/usr/share/jive/applets/StandaloneBase/audio-firmware-manifest.json","rb");
 if(f){n=fread(text,1,sizeof text-1,f);text[n]=0;if(!feof(f))add(b,"null");else quoted(b,text);fclose(f);}else add(b,"null");
 add(b,",\"stream_url\":");if(d.sources[2].stream_url[0])quoted(b,d.sources[2].stream_url);else if(d.sources[0].stream_url[0])quoted(b,d.sources[0].stream_url);else add(b,"null");
 add(b,",\"configuration\":{\"clock\":\"CLOCK_MONOTONIC\",\"sampling_interval_ms\":%u,\"history_capacity\":%u,\"native_event_slots_per_producer_slot\":%u,\"event_capacity\":%u,\"occupancy_bucket_count\":%u,\"freshness_threshold_ms\":%u}",d.interval,d.capacity,SB_AD_EVENT_SLOTS,EVENT_CAPACITY,SB_AD_BUCKETS,d.interval*3+2000);
 add(b,",\"metric_definitions\":{\"null\":\"unsupported, unavailable or unobserved; inspect metric_state\",\"history_negative\":\"unavailable or stale observation\",\"event_clock\":\"native CLOCK_MONOTONIC microseconds; independent of HTTP/sample time\",\"event_type_1000\":\"raw FDK decoder error code\",\"event_types_4_to_10\":\"sync_errors,corrupt_frames,errors,underruns,missing_frames,recovery_ms,timeouts increments\",\"input_bytes\":\"actual accepted response/decoder input bytes; transport framing/retransmissions excluded\",\"rss_kib\":\"procfs resident pages * kernel page size / 1024; historical producer_rss_sum_kib counts unique live producer PIDs and is not physical unique memory\",\"work_us\":\"decoder callback wall time, including waits\",\"pcm_frames\":\"software FIFO bytes divided by native internal frame_bytes\",\"pcm_ms\":\"pcm_frames * 1000 / native output sample_rate\",\"interval_extrema\":\"mutation observations in completed monotonic buckets; producer interval_ms defines boundaries; PCM combines decoder writer and output reader\",\"cpu_percent\":\"procfs busy tick delta / total tick delta * 100\",\"available_memory_kib\":\"kernel MemAvailable only; null/negative if unsupported\",\"reclaimable_estimate_kib\":\"MemFree + Buffers + Cached + supported SReclaimable - supported Shmem, clamped to [MemFree,MemTotal]; heuristic, not kernel MemAvailable\",\"audio_throughput\":\"Successful audio MIME responses and HLS media segment input; actual audio MIME/frame output. Includes concurrent audio responses. Total proxy bodies are separate. Rates use measured CLOCK_MONOTONIC elapsed milliseconds.\",\"process_cpu_percent\":\"procfs process user+system tick delta / CLK_TCK / actual elapsed seconds *100; one CPU. Main and decoder threads are subsets of Jive total, not additive. Discovery every 5s, max128 processes/64 relevant threads.\",\"playback_sessions\":\"Standalone Base controller observations at sampling resolution; native socket generation fallback when controller unavailable. Codec/station/source changes start sessions; stops close them.\",\"starvation_classification\":\"correlation only; scheduler latency and hardware DMA occupancy are not measured, so root cause cannot be proven unambiguously\"}");
}
static int user_mark(struct mg_connection *c,struct mg_http_message *m){
 if(!eq(m->uri,"/api/audio-diagnostics/mark"))return 0;
 if(!eq(m->method,"POST")){mg_http_reply(c,405,"Allow: POST\r\n","{}");return 1;}
 pthread_mutex_lock(&d.lock);uint64_t time=now_ms()*1000,id=++d.user_serial;unsigned slot=d.user_next;d.user_events[slot].id=id;d.user_events[slot].time_us=time;d.user_events[slot].session=d.session;d.user_next=(slot+1)%256;if(d.user_count<256)d.user_count++;pthread_mutex_unlock(&d.lock);
 mg_http_reply(c,201,"Content-Type: application/json; charset=utf-8\r\nCache-Control: no-store\r\n","{\"id\":%"PRIu64",\"time_us\":%"PRIu64",\"type\":\"audible_stutter\"}",id,time);return 1;
}
int audio_diagnostics_handle(struct mg_connection *c,struct mg_http_message *m) {
 if(user_mark(c,m))return 1;
 char query[64]; uint64_t since=0,after_event=0,after_user=0;
 Json b={0};unsigned i,j,emitted=0,report=eq(m->uri,"/api/audio-diagnostics/report");struct utsname u;
 if(!report&&!eq(m->uri,"/api/audio-diagnostics"))return 0;
 if(!eq(m->method,"GET")){mg_http_reply(c,405,"Allow: GET\r\n","{}");return 1;}
 if (!report && mg_http_get_var(&m->query,"since_ms",query,sizeof query)>0) {char *end;since=strtoull(query,&end,10);if(*end)since=0;}
 if (!report && mg_http_get_var(&m->query,"after_event",query,sizeof query)>0) {char *end;after_event=strtoull(query,&end,10);if(*end)after_event=0;}
 if(!report&&mg_http_get_var(&m->query,"after_user_event",query,sizeof query)>0)after_user=strtoull(query,NULL,10);
 {struct mg_connection *pending;size_t queued=0;for(pending=c->mgr->conns;pending;pending=pending->next)queued+=pending->send.len;
 if(c->send.len||queued>JSON_SIZE){mg_http_reply(c,503,"Connection: close\r\nCache-Control: no-store\r\n","{\"error\":\"diagnostic output busy\"}");c->is_draining=1;return 1;}}
 b.p=malloc(JSON_SIZE);if(!b.p){mg_http_reply(c,503,"","{}");return 1;}
 pthread_mutex_lock(&d.lock);
 if(after_event>d.event_serial)after_event=0;
 add(&b,"{\"boot_id\":\"%s\",\"collector_id\":\"%u-%"PRIu64"\",\"event_cursor\":%"PRIu64",\"schema\":2,\"enabled\":%s,\"interval_ms\":%u,\"capacity\":%u,\"history_bytes\":%zu,\"session\":%"PRIu64",\"monotonic_ms\":%"PRIu64",\"sources\":{",d.boot,(unsigned)getpid(),d.collector_started,d.event_serial,d.running?"true":"false",d.interval,d.capacity,d.capacity*sizeof(Sample),d.session,now_ms());
 for(i=0;i<SOURCES;i++) {
  Source *s=&d.sources[i];add(&b,"%s\"%s\":{\"available\":%s,\"state\":\"%s\",\"producer_interval_ms\":%u,\"occupancy_window_complete\":%s,\"rss_kib\":%"PRId64",\"pid\":%u,\"incarnation_ms\":%u,\"cumulative\":{",i?",":"",names[i],s->available?"true":"false",s->unsupported?"unsupported_abi":!s->available?"unavailable":s->stale?"stale":"live",s->interval_ms,s->occupancy_window_complete?"true":"false",s->rss_kib,s->pid,s->incarnation);
  for(j=0;j<SB_AD_METRICS;j++) {
   add(&b,"%s\"%s\":",j?",":"",metrics[j]);
   if(!s->pid||!supported(i,j)||metric_unobserved(s,j))add(&b,"null");else add(&b,"%"PRIu64,s->total[j]);
  }
  add(&b,"},\"producer_version\":%u,\"last_update_ms\":%"PRIu64",\"failure_reason\":",s->version,s->total[SB_AD_UPDATED_MS]);if(s->failure)quoted(&b,s->failure);else add(&b,"null");add(&b,",\"session_counters\":{");for(j=0;j<SB_AD_COUNTERS;j++) {add(&b,"%s\"%s\":",j?",":"",metrics[j]);if(!s->pid||!supported(i,j))add(&b,"null");else add(&b,"%"PRIu64,s->total[j]-s->baseline[j]);}add(&b,"},\"metric_state\":{");for(j=0;j<SB_AD_METRICS;j++){add(&b,"%s\"%s\":",j?",":"",metrics[j]);quoted(&b,metric_state(s,i,j));}add(&b,"}}");
 }
 add(&b,"},\"session_id\":\"%s-%u-%u-%"PRIu64"\",\"columns\":[\"monotonic_ms\",\"session\",\"rx_bps\",\"tx_bps\",\"cpu_percent\",\"compressed_bytes\",\"pcm_bytes\",\"pcm_frames\",\"pcm_ms\",\"sync_errors\",\"corrupt_frames\",\"errors\",\"underruns\",\"missing_frames\",\"available_memory_kib\",\"source_mask\",\"compressed_min_bytes\",\"compressed_max_bytes\",\"pcm_min_bytes\",\"pcm_max_bytes\",\"memory_total_kib\",\"memory_free_kib\",\"producer_rss_sum_kib\",\"realtime_unix_ms\",\"pcm_sample_rate_hz\",\"pcm_frame_bytes\",\"pcm_channels\",\"pcm_sample_bits\",\"codec_id\",\"audio_rx_bps\",\"audio_tx_bps\",\"reclaimable_estimate_kib\",\"cpu_jive_percent\",\"cpu_output_percent\",\"cpu_decoder_percent\",\"cpu_ui_main_percent\",\"cpu_proxy_percent\",\"cpu_base_percent\",\"cpu_web_percent\",\"cpu_other_processes_percent\",\"pcm_produced_fps\",\"pcm_consumed_fps\",\"alsa_submitted_fps\",\"alsa_accepted_fps\",\"compressed_input_bytes_per_second\",\"compressed_consumed_bytes_per_second\",\"decoder_stage\",\"output_stage\",\"playback_state_bits\",\"playback_elapsed_ms\",\"fifo_generation\",\"fifo_rptr_bytes\",\"fifo_wptr_bytes\",\"alsa_state\",\"alsa_delay_frames\",\"alsa_available_frames\",\"fifo_observation_age_ms\",\"alsa_accepted_frames\",\"alsa_hw_ptr_frames\",\"alsa_app_ptr_frames\",\"alsa_hardware_fps\",\"alsa_hardware_clock_ms\"],\"history\":[",d.boot,(unsigned)getpid(),(unsigned)d.collector_started,d.session);
 for(i=0;i<d.count;i++) {Sample *s=&d.ring[(d.next+d.capacity-d.count+i)%d.capacity];if(s->time_ms<=since)continue;add(&b,"%s[%"PRIu64",%"PRIu64",%.2f,%.2f,%.2f,%d,%d,%d,%d,%u,%u,%u,%u,%u,%"PRId64",%u,%d,%d,%d,%d,%"PRId64",%"PRId64",%"PRId64",%"PRIu64",%d,%d,%d,%d,%d]",emitted++?",":"",s->time_ms,s->session,s->rx_bps,s->tx_bps,s->cpu_percent,s->compressed,s->pcm,s->pcm_frames,s->pcm_ms,s->sync,s->corrupt,s->errors,s->underruns,s->missing,s->available_kib,s->available,s->compressed_min,s->compressed_max,s->pcm_min,s->pcm_max,s->total_kib,s->free_kib,s->process_rss_kib,s->realtime_ms,s->pcm_rate,s->pcm_frame_bytes,s->pcm_channels,s->pcm_sample_bits,s->codec_id);b.n--;add(&b,",%.2f,%.2f,%"PRId64,s->audio_rx_bps,s->audio_tx_bps,s->reclaimable_kib);for(unsigned part=0;part<8;part++)add(&b,",%.2f",s->cpu_parts[part]);for(unsigned part=0;part<22;part++)add(&b,",%.3f",s->flow[part]);add(&b,"]");}
 add(&b,"]");flows_json(&b);add(&b,",\"threads\":[");for(i=0;i<d.nthreads;i++){Thread *t=&d.threads[i];add(&b,"%s{\"pid\":%u,\"tid\":%u,\"cpu_percent\":%.2f,\"ticks\":%"PRIu64",\"name\":",i?",":"",t->pid,t->tid,t->cpu,t->ticks);quoted(&b,t->name);add(&b,",\"observed_ms\":%"PRIu64",\"cpu_state\":",t->observed_ms);quoted(&b,t->cpu>=0?"valid":"unavailable");add(&b,",\"cpu_failure_reason\":");if(t->cpu_failure)quoted(&b,t->cpu_failure);else add(&b,"null");add(&b,"}");}add(&b,"]");
 add(&b,",\"proxy_connections\":[");for(i=0;i<SB_AD_SLOTS;i++){Source *proxy=&d.sources[0];add(&b,"%s{\"slot\":%u,\"active\":%s,\"active_audio\":%s,\"generation\":%u,\"slot_lifetime_input_bytes\":%u,\"slot_lifetime_output_bytes\":%u,\"slot_lifetime_audio_input_bytes\":%u,\"slot_lifetime_audio_output_bytes\":%u,\"last_audio_url\":",i?",":"",i,proxy->available&&proxy->raw[i][SB_AD_ACTIVE]?"true":"false",proxy->available&&proxy->raw[i][SB_AD_ACTIVE]&&proxy->slot_url[i][0]?"true":"false",proxy->raw[i][SB_AD_SESSION],proxy->raw[i][SB_AD_INPUT_BYTES],proxy->raw[i][SB_AD_OUTPUT_BYTES],proxy->raw[i][SB_AD_AUDIO_INPUT_BYTES],proxy->raw[i][SB_AD_AUDIO_OUTPUT_BYTES]);quoted(&b,proxy->slot_url[i]);add(&b,"}");}add(&b,"]");
 add(&b,",\"process_cpu_discovery_interval_ms\":5000,\"process_cpu_capacity\":128,\"processes\":[");for(i=0;i<d.nprocesses;i++){Thread *process=&d.processes[i];add(&b,"%s{\"pid\":%u,\"start_ticks\":%"PRIu64",\"cpu_percent\":%.2f,\"name\":",i?",":"",process->pid,process->start,process->cpu);quoted(&b,process->name);add(&b,",\"observed_ms\":%"PRIu64",\"cpu_state\":",process->observed_ms);quoted(&b,process->cpu>=0?"valid":"unavailable");add(&b,",\"cpu_failure_reason\":");if(process->cpu_failure)quoted(&b,process->cpu_failure);else add(&b,"null");add(&b,"}");}add(&b,"]");
 add(&b,",\"session_metadata_overwrites\":%"PRIu64",\"sessions\":[",d.session_overwrites);
 for(i=0;i<d.session_count;i++){Session *info=&d.sessions[(d.session_next+SESSION_CAPACITY-d.session_count+i)%SESSION_CAPACITY];add(&b,"%s{\"logical_id\":%"PRIu64",\"first_observed_ms\":%"PRIu64",\"native_pid\":%u,\"native_incarnation_ms\":%u,\"generation\":%u,\"codec_id\":%u,\"last_observed_output_rate\":%u,\"channels\":%u,\"sample_bits\":%u,\"url\":",i?",":"",info->logical_id,info->observed_ms,info->pid,info->incarnation,info->generation,info->codec,info->rate,info->channels,info->bits);if(info->url[0])quoted(&b,info->url);else add(&b,"null");add(&b,",\"stopped_ms\":%"PRIu64",\"source\":",info->stopped_ms);quoted(&b,info->source);add(&b,",\"station\":");quoted(&b,info->station);add(&b,",\"codec_label\":");quoted(&b,info->control_codec);add(&b,"}");}add(&b,"]");
 add(&b,",\"playback_control\":{\"available\":%s,\"active\":%s,\"last_update_ms\":%"PRIu64",\"state\":",d.control_available?"true":"false",d.control_active?"true":"false",d.control_updated);quoted(&b,d.control_state);add(&b,",\"source\":");quoted(&b,d.control_source);add(&b,",\"station\":");quoted(&b,d.control_station);add(&b,",\"codec\":");quoted(&b,d.control_codec);add(&b,"}");
 add(&b,",\"native_event_drops\":%"PRIu64",\"event_overwrites\":%"PRIu64",\"events\":[",d.native_event_drops,d.event_overwrites);
 {unsigned count=0;uint64_t now=now_ms(),window=(uint64_t)d.capacity*d.interval,cutoff=now>window?now-window:0;
 for(i=0;i<d.event_count;i++){Event *e=&d.events[(d.event_next+EVENT_CAPACITY-d.event_count+i)%EVENT_CAPACITY];if(e->time_us/1000<cutoff||(!report&&e->id<=after_event))continue;
 add(&b,"%s{\"id\":%"PRIu64",\"time_us\":%"PRIu64",\"source\":\"%s\",\"slot\":%u,\"producer_incarnation_ms\":%u,\"producer_pid\":%u,\"type\":%u,\"value\":%u,\"playback_generation\":%u}",count++?",":"",e->id,e->time_us,names[e->source],e->slot,e->incarnation,e->pid,e->type,e->value,e->generation);}}
 add(&b,"]");
 add(&b,",\"user_event_cursor\":%"PRIu64",\"user_events\":[",d.user_serial);for(i=0,emitted=0;i<d.user_count;i++){unsigned slot=(d.user_next+256-d.user_count+i)%256;if(!report&&d.user_events[slot].id<=after_user)continue;add(&b,"%s{\"id\":%"PRIu64",\"time_us\":%"PRIu64",\"session\":%"PRIu64",\"type\":\"audible_stutter\"}",emitted++?",":"",d.user_events[slot].id,d.user_events[slot].time_us,d.user_events[slot].session);}add(&b,"]");
 add(&b,",\"cpu_accounting\":{\"clock_ticks_per_second\":%ld,\"online_cpus\":%ld,\"minimum_interval_ms\":50,\"capacity_tolerance_percent\":10,\"quantization_tolerance_ticks\":2,\"invalid_samples\":\"unavailable, never clamped\"}",sysconf(_SC_CLK_TCK),sysconf(_SC_NPROCESSORS_ONLN));
 add(&b,",\"invalid_cpu_sample_total\":%"PRIu64",\"invalid_cpu_samples\":[",d.invalid_cpu_total);for(i=0;i<d.invalid_cpu_count;i++){CpuInvalid *v=&d.invalid_cpu[(d.invalid_cpu_next+64-d.invalid_cpu_count+i)%64];add(&b,"%s{\"pid\":%u,\"tid\":%u,\"before_ticks\":%"PRIu64",\"after_ticks\":%"PRIu64",\"before_ms\":%"PRIu64",\"after_ms\":%"PRIu64",\"reason\":",i?",":"",v->pid,v->tid,v->before_ticks,v->after_ticks,v->before_ms,v->after_ms);quoted(&b,v->reason);add(&b,"}");}add(&b,"]");
 if(report)report_context(&b);else{add(&b,",\"instrumentation_version\":%u,\"stream_url\":",SB_AD_VERSION);const char *url=d.sources[2].stream_url[0]?d.sources[2].stream_url:d.sources[0].stream_url;if(*url)quoted(&b,url);else add(&b,"null");}
 pthread_mutex_unlock(&d.lock);
 add(&b,",\"limitations\":[\"Negative history values and null metrics mean unavailable; available describes the producer, not support for every metric.\",\"Proxy throughput includes ordinary HTTP response bodies and HLS manifests/segments; it excludes HTTP/TLS framing and retransmissions.\",\"Receive gaps are body callback delivery gaps and may include downstream backpressure. Send duration includes syscall time, not only blocked time.\",\"Current min/max fields are lifetime extrema; history carries completed-bucket extrema. Session attribution has sampler resolution; native events have measured timestamps.\",\"Old kernels without MemAvailable report available memory as unavailable.\",\"SlimProto source counts standalone transport deadlines; decoder timeouts count patched Lua client timeout disconnects.\"]");
 if(report) {char log[32769],redacted[32769];FILE *f;size_t n=0;long log_size=-1;int log_available=0;if(!uname(&u)){add(&b,",\"system\":");snprintf(log,sizeof log,"%s %s %s %s",u.sysname,u.release,u.version,u.machine);quoted(&b,log);}
  f=fopen(getenv("SB_LOG_MESSAGES_PATH")?getenv("SB_LOG_MESSAGES_PATH"):"/var/log/messages","rb");if(f){log_available=1;if(!fseek(f,0,SEEK_END)){long size=ftell(f);log_size=size;if(size>0&& !fseek(f,size>32768?size-32768:0,SEEK_SET)){if(size>32768){int ch;while((ch=fgetc(f))!=EOF&&ch!='\n');}n=fread(log,1,32768,f);}}fclose(f);}log[n]=0;add(&b,",\"messages_tail\":");sb_ad_redact_log(log,redacted,sizeof redacted);quoted(&b,redacted);add(&b,",\"log_availability\":{\"messages_available\":%s,\"source_bytes\":%ld,\"read_bytes\":%zu,\"truncated\":%s}",log_available?"true":"false",log_size,n,log_size>(long)n?"true":"false");
 }
 add(&b,"}");
 if(b.failed)mg_http_reply(c,503,"Cache-Control: no-store\r\n","{\"error\":\"report capacity exceeded\"}");
 else mg_http_reply(c,200,report?"Content-Type: application/json; charset=utf-8\r\nCache-Control: no-store\r\nContent-Disposition: attachment; filename=audio-diagnostics.json\r\n":"Content-Type: application/json; charset=utf-8\r\nCache-Control: no-store\r\n","%s",b.p);
 free(b.p);return 1;
}
