/* Read-only supplementary inspection for a matching native source/config ABI.
 * Does not load audio, initialize a FIFO, take its mutex or write shared memory.
 * Pointer snapshots are not substituted for independent cumulative counters.
 */
#include "common.h"
#include "audio/decode/decode.h"
#include "audio/decode/decode_priv.h"
#include <sys/shm.h>
#include <signal.h>
#include <time.h>
int main(int argc,char **argv){
 int id,count=argc>1?atoi(argv[1]):1,expected=argc>2?atoi(argv[2]):0,i;struct shmid_ds metadata;
 const struct decode_audio *memory;
 if(count<1||count>120)return 2;
 id=shmget(56833,0,0400);if(id<0||shmctl(id,IPC_STAT,&metadata)){perror("shared audio unavailable");return 3;}
 if(metadata.shm_segsz!=DECODE_AUDIO_BUFFER_SIZE||(expected&&metadata.shm_cpid!=expected)||kill(metadata.shm_cpid,0)){
  puts("{\"available\":false,\"reason\":\"shared FIFO ABI or producer identity mismatch\"}");return 4;
 }
 memory=shmat(id,0,SHM_RDONLY);if(memory==(void*)-1)return 5;
 for(i=0;i<count;i++){
  struct decode_audio a,b;struct timespec t;unsigned attempt;int stable=0;
  for(attempt=0;attempt<5;attempt++){
   memcpy(&a,memory,sizeof a);__sync_synchronize();memcpy(&b,memory,sizeof b);
   if(a.fifo.rptr==b.fifo.rptr&&a.fifo.wptr==b.fifo.wptr&&a.fifo.size==b.fifo.size&&a.state==b.state&&a.elapsed_samples==b.elapsed_samples&&a.track_sample_rate==b.track_sample_rate){stable=1;break;}
  }
  clock_gettime(CLOCK_MONOTONIC,&t);
  if(!stable||a.fifo.size!=DECODE_FIFO_SIZE||a.fifo.rptr>=a.fifo.size||a.fifo.wptr>=a.fifo.size){puts("{\"available\":false,\"reason\":\"concurrent update or unexpected FIFO layout\"}");}
  else {
   unsigned used=a.fifo.wptr>=a.fifo.rptr?a.fifo.wptr-a.fifo.rptr:a.fifo.size-a.fifo.rptr+a.fifo.wptr;
   printf("{\"scope\":\"read-only stable double-read snapshot, not locked transactional accounting\",\"available\":true,\"monotonic_ms\":%llu,\"owner_pid\":%d,\"rptr_bytes\":%u,\"wptr_bytes\":%u,\"used_bytes\":%u,\"capacity_bytes\":%u,\"frame_bytes\":%u,\"native_state_bits\":%u,\"running\":%s,\"elapsed_clock_frames\":%u,\"elapsed_includes_skipped_frames\":true,\"track_sample_rate\":%u,\"skip_ahead_bytes\":%u,\"planned_silence_ms\":%d,\"fifo_generation\":null,\"consumed_frame_counter\":null,\"alsa_accepted_frame_counter\":null}\n",
    (unsigned long long)t.tv_sec*1000+t.tv_nsec/1000000,metadata.shm_cpid,(unsigned)a.fifo.rptr,(unsigned)a.fifo.wptr,used,(unsigned)a.fifo.size-1,(unsigned)SAMPLES_TO_BYTES(1),a.state,a.state&DECODE_STATE_RUNNING?"true":"false",a.elapsed_samples,a.track_sample_rate,(unsigned)a.skip_ahead_bytes,a.add_silence_ms);
  }fflush(stdout);if(i+1<count)sleep(1);
 }shmdt(memory);return 0;
}
