/* Included after read_thread: normal-priority collector only. */
static const char *flow_names[]={"pcm","output","decoder","stream","mp3"};
static const char *flow_fields[]={"produced_frames","consumed_frames","alsa_submitted_frames","alsa_accepted_frames","callbacks","planned_silence_frames","missing_silence_frames","discarded_frames","flushes","recoveries","write_calls","write_elapsed_us","input_bytes","output_bytes","recoverable_warnings","fatal_errors","fifo_generation","rptr_bytes","wptr_bytes","used_bytes","capacity_bytes","playback_state_bits","execution_stage","alsa_state","alsa_delay_frames","alsa_available_frames","elapsed_frames_lo","elapsed_frames_hi","sample_rate","frame_bytes","tid","updated_ms","fifo_observed_ms","last_alsa_return","flags","observed_producer_frames","observed_producer_discarded_frames","observed_producer_pid"};
static const char *flow_stages[]={"idle","executing","input_wait","pcm_backpressure","control_wait","fifo_lock_wait","callback","alsa_wait","alsa_write","recovery","open","stopped"};
typedef struct {uint32_t pid,start_lo,start_hi,raw[SB_F_FIELDS],valid[2];uint64_t total[SB_F_FIELDS],observed_ms;double rates[SB_F_FIELDS];int available,stale,fifo_stale,accounting_valid;int64_t accounting_residual;const char *failure;} Flow;
static Flow flows[5];
static int flow_valid(const Flow *f,unsigned field){return !!(f->valid[field/32]&(1u<<(field%32)));}
static int flow_counter(unsigned field){return field<SB_F_COUNTERS||field==SB_F_PEER_PRODUCED||field==SB_F_PEER_DISCARDED;}
static void flows_read(void){
 unsigned i,j;const char *dir=getenv("SB_AUDIO_DIAG_DIR");if(!dir||!*dir)dir="/tmp/sb-audio-diagnostics";
 for(i=0;i<5;i++){
  Flow *f=&flows[i];char path[512];struct stat st;int fd,ok=0,same;sb_flow_region *mapped,copy;Thread identity;uint64_t now=now_ms(),elapsed=0;
  f->available=0;f->failure="producer_file_missing";f->stale=f->fifo_stale=1;for(j=0;j<SB_F_FIELDS;j++)f->rates[j]=-1;
  if(snprintf(path,sizeof path,"%s/%s-flow.bin",dir,flow_names[i])>=(int)sizeof path)continue;
  fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)continue;
  if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&077)||st.st_size!=sizeof copy){close(fd);f->failure="unsafe_file_or_unsupported_abi";continue;}
  mapped=mmap(NULL,sizeof copy,PROT_READ,MAP_SHARED,fd,0);close(fd);if(mapped==MAP_FAILED){f->failure="mapping_failed";continue;}
  for(j=0;j<3;j++){uint32_t seq=sb_ad_atomic_load32(&mapped->sequence,__ATOMIC_ACQUIRE);if(seq&1)continue;memcpy(&copy,mapped,sizeof copy);__sync_synchronize();if(seq==sb_ad_atomic_load32(&mapped->sequence,__ATOMIC_ACQUIRE)){ok=1;break;}}
  munmap(mapped,sizeof copy);if(!ok){f->failure="publication_in_progress";continue;}
  if(copy.magic!=SB_FLOW_MAGIC||copy.version!=SB_FLOW_VERSION){f->failure="unsupported_abi";continue;}
  if(!read_thread(copy.pid,0,&identity)||identity.start!=((uint64_t)copy.start_lo|((uint64_t)copy.start_hi<<32))){f->failure="producer_exited_or_reused";continue;}
  same=f->pid==copy.pid&&f->start_lo==copy.start_lo&&f->start_hi==copy.start_hi;
  f->accounting_valid=0;
  if(i==1&&same&&flows[0].available&&copy.values[SB_F_PEER_PID]==flows[0].pid&&copy.values[SB_F_GENERATION]==f->raw[SB_F_GENERATION]&&copy.values[SB_F_PEER_PID]==f->raw[SB_F_PEER_PID]&&copy.values[SB_F_PEER_PID]&&copy.values[SB_F_FIFO_OBSERVED_MS]!=f->raw[SB_F_FIFO_OBSERVED_MS]&&copy.values[SB_F_FRAME_BYTES]){
   int64_t bytes=(int64_t)copy.values[SB_F_USED]-f->raw[SB_F_USED];
   uint32_t mask=(1u<<SB_F_PEER_PRODUCED%32)|(1u<<SB_F_PEER_DISCARDED%32);
   if((copy.valid_hi&mask)==mask&&bytes%(int64_t)copy.values[SB_F_FRAME_BYTES]==0){
    f->accounting_residual=bytes/copy.values[SB_F_FRAME_BYTES]-(uint32_t)(copy.values[SB_F_PEER_PRODUCED]-f->raw[SB_F_PEER_PRODUCED])+(uint32_t)(copy.values[SB_F_CONSUMED]-f->raw[SB_F_CONSUMED])+(uint32_t)(copy.values[SB_F_DISCARDED]-f->raw[SB_F_DISCARDED])+(uint32_t)(copy.values[SB_F_PEER_DISCARDED]-f->raw[SB_F_PEER_DISCARDED]);f->accounting_valid=1;
   }
  }
  if(same&&f->observed_ms&&now>f->observed_ms)elapsed=now-f->observed_ms;
  f->valid[0]=copy.valid_lo;f->valid[1]=copy.valid_hi;
  f->stale=!flow_valid(f,SB_F_UPDATED_MS)||(uint32_t)((uint32_t)now-copy.values[SB_F_UPDATED_MS])>d.interval*3+2000;
  f->fifo_stale=!flow_valid(f,SB_F_FIFO_OBSERVED_MS)||(uint32_t)((uint32_t)now-copy.values[SB_F_FIFO_OBSERVED_MS])>d.interval*3+2000;
  for(j=0;j<SB_F_FIELDS;j++){
   if(flow_counter(j)){uint32_t delta=same?(uint32_t)(copy.values[j]-f->raw[j]):0;
    if(!same)f->total[j]=copy.values[j];else f->total[j]+=delta;
    if(elapsed>=50&&!f->stale&&flow_valid(f,j))f->rates[j]=1000.0*delta/elapsed;
   }else f->total[j]=copy.values[j];f->raw[j]=copy.values[j];
  }
  f->pid=copy.pid;f->start_lo=copy.start_lo;f->start_hi=copy.start_hi;f->observed_ms=now;f->available=1;f->failure=NULL;
 }
}
static int flow_live(unsigned source,unsigned field){return flows[source].available&&!flows[source].stale&&flow_valid(&flows[source],field);}
typedef struct {char path[256],state[32];uint64_t hw_ptr,app_ptr,observed_ms;double hw_fps;long delay,avail;unsigned rate;int available,pointers_valid;} AlsaProc;
static AlsaProc alsa_proc[4];static unsigned alsa_proc_count;static uint64_t alsa_discovered_ms;
static void alsa_proc_read(Sample *sample){
 unsigned i;uint64_t now=now_ms();
 if(!alsa_discovered_ms||now-alsa_discovered_ms>=5000){unsigned card,pcm,sub;alsa_proc_count=0;
  for(card=0;card<4&&alsa_proc_count<4;card++)for(pcm=0;pcm<4&&alsa_proc_count<4;pcm++)for(sub=0;sub<2&&alsa_proc_count<4;sub++){
   char path[256];snprintf(path,sizeof path,"/proc/asound/card%u/pcm%up/sub%u/status",card,pcm,sub);
   if(!access(path,R_OK)){AlsaProc *a=&alsa_proc[alsa_proc_count++];if(strcmp(a->path,path))memset(a,0,sizeof *a);snprintf(a->path,sizeof a->path,"%s",path);}
  }alsa_discovered_ms=now;}
 for(i=0;i<alsa_proc_count;i++){AlsaProc *a=&alsa_proc[i];char line[256],key[64],path[256];FILE *f;unsigned seen=0;uint64_t old_hw=a->hw_ptr,old_ms=a->observed_ms;
  a->available=0;a->pointers_valid=0;a->hw_fps=-1;f=fopen(a->path,"r");if(!f)continue;
  a->state[0]=0;while(fgets(line,sizeof line,f)){unsigned long long n;
   if(sscanf(line,"state: %31s",a->state)==1)continue;
   if(sscanf(line,"%63s : %llu",key,&n)==2){if(!strcmp(key,"hw_ptr")){a->hw_ptr=n;seen|=1;}else if(!strcmp(key,"appl_ptr")){a->app_ptr=n;seen|=2;}}
   if(sscanf(line,"delay : %ld",&a->delay)==1)continue;
   sscanf(line,"avail : %ld",&a->avail);
  }fclose(f);a->available=1;a->observed_ms=now;a->pointers_valid=seen==3;
  if(a->pointers_valid&&old_ms&&now>old_ms&&a->hw_ptr>=old_hw)a->hw_fps=1000.0*(a->hw_ptr-old_hw)/(now-old_ms);
  snprintf(path,sizeof path,"%s",a->path);{char *last=strrchr(path,'/');if(last)snprintf(last+1,sizeof path-(last+1-path),"hw_params");}
  a->rate=0;f=fopen(path,"r");if(f){while(fgets(line,sizeof line,f))if(sscanf(line,"rate: %u",&a->rate)==1)break;fclose(f);}
 }
 if(alsa_proc_count&&alsa_proc[0].available&&alsa_proc[0].pointers_valid){AlsaProc *a=&alsa_proc[0];sample->flow[18]=a->hw_ptr;sample->flow[19]=a->app_ptr;sample->flow[20]=a->hw_fps;if(a->rate)sample->flow[21]=a->hw_ptr*1000.0/a->rate;}
}
