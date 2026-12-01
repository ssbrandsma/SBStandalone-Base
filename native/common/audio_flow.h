/* Independent pipeline observations. Never changes the shared audio FIFO ABI.
 * One writer per region, protected by existing FIFO locks where applicable.
 * Files are initialized/prefaulted before real-time work; publication is bounded.
 */
#ifndef SB_AUDIO_FLOW_H
#define SB_AUDIO_FLOW_H
#define SB_FLOW_MAGIC 0x53424631u
#define SB_FLOW_VERSION 1u
enum sb_flow_field {
 SB_F_PRODUCED,SB_F_CONSUMED,SB_F_SUBMITTED,SB_F_ACCEPTED,SB_F_CALLBACKS,
 SB_F_PLANNED_SILENCE,SB_F_MISSING_SILENCE,SB_F_DISCARDED,SB_F_FLUSHES,
 SB_F_RECOVERIES,SB_F_WRITE_CALLS,SB_F_WRITE_US,SB_F_INPUT,SB_F_OUTPUT,
 SB_F_WARNINGS,SB_F_FATAL,SB_F_GENERATION,SB_F_RPTR,SB_F_WPTR,SB_F_USED,
 SB_F_CAPACITY,SB_F_STATE,SB_F_STAGE,SB_F_ALSA_STATE,SB_F_DELAY,SB_F_AVAIL,
 SB_F_ELAPSED_LO,SB_F_ELAPSED_HI,SB_F_RATE,SB_F_FRAME_BYTES,SB_F_TID,
 SB_F_UPDATED_MS,SB_F_FIFO_OBSERVED_MS,SB_F_LAST_RETURN,SB_F_FLAGS,
 SB_F_PEER_PRODUCED,SB_F_PEER_DISCARDED,SB_F_PEER_PID,
 SB_F_FIELDS
};
#define SB_F_COUNTERS 16u
enum sb_flow_stage {SB_FS_IDLE,SB_FS_EXECUTING,SB_FS_INPUT_WAIT,SB_FS_PCM_WAIT,
 SB_FS_CONTROL_WAIT,SB_FS_LOCK_WAIT,SB_FS_CALLBACK,SB_FS_ALSA_WAIT,SB_FS_ALSA_WRITE,
 SB_FS_RECOVERY,SB_FS_OPEN,SB_FS_STOPPED};
typedef struct {uint32_t magic,version,pid,start_lo,start_hi,sequence,valid_lo,valid_hi;
 uint32_t values[SB_F_FIELDS];} sb_flow_region;
#ifdef SB_FLOW_SOURCE
#include <sys/syscall.h>
#ifndef SB_FLOW_EVENT_SLOT
#define SB_FLOW_EVENT_SLOT 1
#endif
static sb_flow_region *sb_flow_memory,*sb_flow_pcm;
static uint32_t sb_flow_values[SB_F_FIELDS],sb_flow_valid[2];
static unsigned sb_flow_runtime_tid_observed;
static void sb_flow_set(unsigned field,uint32_t value){
 if(!sb_flow_memory)return;sb_flow_values[field]=value;sb_flow_valid[field/32]|=1u<<(field%32);
}
static void sb_flow_add(unsigned field,uint32_t value){sb_flow_set(field,sb_flow_values[field]+value);}
static void sb_flow_publish(void){
 unsigned i;uint32_t sequence;if(!sb_flow_memory)return;
 sb_flow_set(SB_F_UPDATED_MS,sb_ad_now_ms());
 sequence=sb_ad_atomic_load32(&sb_flow_memory->sequence,__ATOMIC_RELAXED);
 sb_ad_atomic_store32(&sb_flow_memory->sequence,sequence+1,__ATOMIC_RELEASE);__sync_synchronize();
 for(i=0;i<SB_F_FIELDS;i++)sb_ad_atomic_store32(&sb_flow_memory->values[i],sb_flow_values[i],__ATOMIC_RELAXED);
 sb_ad_atomic_store32(&sb_flow_memory->valid_lo,sb_flow_valid[0],__ATOMIC_RELAXED);
 sb_ad_atomic_store32(&sb_flow_memory->valid_hi,sb_flow_valid[1],__ATOMIC_RELAXED);
 sb_ad_atomic_store32(&sb_flow_memory->sequence,sequence+2,__ATOMIC_RELEASE);
}
static void sb_flow_stage(unsigned stage){
 if(stage!=SB_FS_IDLE&&!sb_flow_runtime_tid_observed&&sb_flow_memory){sb_flow_set(SB_F_TID,(uint32_t)syscall(SYS_gettid));sb_flow_runtime_tid_observed=1;}
 sb_flow_set(SB_F_STAGE,stage);sb_flow_publish();
}
static void sb_flow_fifo(uint32_t rptr,uint32_t wptr,uint32_t size,uint32_t state,uint64_t elapsed,uint32_t rate,uint32_t frame_bytes){
 uint32_t previous_state=sb_flow_values[SB_F_STATE],previous_generation=sb_flow_values[SB_F_GENERATION];
 if(!sb_flow_runtime_tid_observed&&sb_flow_memory){sb_flow_set(SB_F_TID,(uint32_t)syscall(SYS_gettid));sb_flow_runtime_tid_observed=1;}
 sb_flow_set(SB_F_RPTR,rptr);sb_flow_set(SB_F_WPTR,wptr);
 sb_flow_set(SB_F_CAPACITY,size-1);sb_flow_set(SB_F_USED,wptr>=rptr?wptr-rptr:size-rptr+wptr);
 sb_flow_set(SB_F_STATE,state);sb_flow_set(SB_F_ELAPSED_LO,(uint32_t)elapsed);sb_flow_set(SB_F_ELAPSED_HI,(uint32_t)(elapsed>>32));
 sb_flow_set(SB_F_RATE,rate);sb_flow_set(SB_F_FRAME_BYTES,frame_bytes);sb_flow_set(SB_F_FIFO_OBSERVED_MS,sb_ad_now_ms());
 if(sb_flow_pcm&&sb_ad_atomic_load32(&sb_flow_pcm->magic,__ATOMIC_ACQUIRE)==SB_FLOW_MAGIC)
 {sb_flow_set(SB_F_GENERATION,sb_ad_atomic_load32(&sb_flow_pcm->values[SB_F_GENERATION],__ATOMIC_RELAXED));
  sb_flow_set(SB_F_PEER_PRODUCED,sb_ad_atomic_load32(&sb_flow_pcm->values[SB_F_PRODUCED],__ATOMIC_RELAXED));
  sb_flow_set(SB_F_PEER_DISCARDED,sb_ad_atomic_load32(&sb_flow_pcm->values[SB_F_DISCARDED],__ATOMIC_RELAXED));
  sb_flow_set(SB_F_PEER_PID,sb_flow_pcm->pid);}
 if(previous_generation!=sb_flow_values[SB_F_GENERATION])sb_ad_record(SB_FLOW_EVENT_SLOT,2250,sb_flow_values[SB_F_GENERATION]);
 if(previous_state!=state)sb_ad_record(SB_FLOW_EVENT_SLOT,2240,state);
 sb_flow_publish();
}
static void sb_flow_event(unsigned type,unsigned reason){
 sb_ad_record(SB_FLOW_EVENT_SLOT,type,reason);
}
static void sb_flow_reset(unsigned reason){
 sb_flow_add(SB_F_FLUSHES,1);sb_flow_add(SB_F_GENERATION,1);
 sb_ad_record(SB_FLOW_EVENT_SLOT,2100+reason,sb_flow_values[SB_F_GENERATION]);sb_flow_publish();
}
#ifndef SB_FLOW_MANUAL_INIT
#define SB_FLOW_INIT_ATTRIBUTE __attribute__((constructor))
#else
#define SB_FLOW_INIT_ATTRIBUTE
#endif
static void SB_FLOW_INIT_ATTRIBUTE sb_flow_init(void){
 char path[512],tmp[512];const char *dir=getenv("SB_AUDIO_DIAG_DIR");int fd;struct stat st;unsigned i;
 if(!sb_ad_memory||getenv("SB_AUDIO_DIAG_DISABLED"))return;
 if(!dir||!*dir)dir="/tmp/sb-audio-diagnostics";
 if(lstat(dir,&st)||!S_ISDIR(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&077))return;
 if(snprintf(path,sizeof path,"%s/%s-flow.bin",dir,SB_FLOW_SOURCE)>=(int)sizeof path)return;
 if(snprintf(tmp,sizeof tmp,"%s/.%s-flow.tmp",dir,SB_FLOW_SOURCE)>=(int)sizeof tmp)return;
 if(!lstat(tmp,&st)){if(!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||st.st_nlink!=1||(st.st_mode&077))return;if(unlink(tmp))return;}
 fd=open(tmp,O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);if(fd<0)return;
 if(ftruncate(fd,sizeof(sb_flow_region))){close(fd);unlink(tmp);return;}
 sb_flow_memory=mmap(NULL,sizeof *sb_flow_memory,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);close(fd);
 if(sb_flow_memory==MAP_FAILED){sb_flow_memory=NULL;unlink(tmp);return;}
 if(mlock(sb_flow_memory,sizeof *sb_flow_memory)){munmap(sb_flow_memory,sizeof *sb_flow_memory);sb_flow_memory=NULL;unlink(tmp);return;}
 memset(sb_flow_memory,0,sizeof *sb_flow_memory);sb_flow_memory->version=SB_FLOW_VERSION;sb_flow_memory->pid=getpid();
 sb_flow_memory->start_lo=sb_ad_memory->process_start_lo;sb_flow_memory->start_hi=sb_ad_memory->process_start_hi;
 for(i=0;i<SB_F_COUNTERS;i++)if(SB_FLOW_COUNTER_MASK&(1u<<i))sb_flow_set(i,0);
 #ifndef SB_FLOW_PCM_OBSERVER
 sb_flow_set(SB_F_GENERATION,0);
 #endif
 sb_flow_set(SB_F_TID,(uint32_t)syscall(SYS_gettid));sb_flow_stage(SB_FS_IDLE);
 sb_ad_atomic_store32(&sb_flow_memory->magic,SB_FLOW_MAGIC,__ATOMIC_RELEASE);
 if(rename(tmp,path)){munmap(sb_flow_memory,sizeof *sb_flow_memory);sb_flow_memory=NULL;unlink(tmp);return;}
 #ifdef SB_FLOW_PCM_OBSERVER
 if(snprintf(path,sizeof path,"%s/pcm-flow.bin",dir)>=(int)sizeof path)return;
 fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return;
 if(!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==geteuid()&&!(st.st_mode&077)&&st.st_size==sizeof(sb_flow_region)){
  sb_flow_pcm=mmap(NULL,sizeof *sb_flow_pcm,PROT_READ,MAP_SHARED,fd,0);if(sb_flow_pcm==MAP_FAILED)sb_flow_pcm=NULL;
  if(sb_flow_pcm&&mlock(sb_flow_pcm,sizeof *sb_flow_pcm)){munmap(sb_flow_pcm,sizeof *sb_flow_pcm);sb_flow_pcm=NULL;}
 }close(fd);
 #endif
}
#endif
#endif
