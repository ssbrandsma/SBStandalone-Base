/* Opt-in bounded compressed payload capture. No filesystem work in capture_write.
 * Enable SB_AUDIO_CAPTURE_READY=1 before producer startup to prefault/lock storage.
 * Control and exports are handled by the desktop SSH tool. Disabled by default. */
#ifndef SB_AUDIO_CAPTURE_H
#define SB_AUDIO_CAPTURE_H
#define SB_CAP_MAGIC 0x53424331u
#define SB_CAP_RECORDS 96u
#define SB_CAP_BYTES 4096u
typedef struct {uint32_t magic,version,generation,armed,limit,duration_ms,started_ms,reserved;} sb_cap_control;
typedef struct {uint32_t ready,generation,connection,session,offset_lo,offset_hi,time_lo,time_hi,length;unsigned char data[SB_CAP_BYTES];} sb_cap_record;
typedef struct {uint32_t magic,version,pid,capacity,next,dropped,start_lo,start_hi;sb_cap_record records[SB_CAP_RECORDS];} sb_cap_region;
#ifdef SB_CAPTURE_PRODUCER
static sb_cap_control *sb_cap_ctl;
static sb_cap_region *sb_cap_regions[2];
static void *sb_cap_map(const char *name,size_t size){
 char path[512];const char *dir=getenv("SB_AUDIO_DIAG_DIR");int fd;struct stat st;void *p;
 if(!dir||!*dir)dir="/tmp/sb-audio-diagnostics";
 if(lstat(dir,&st)||!S_ISDIR(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&077))return NULL;
 if(snprintf(path,sizeof path,"%s/capture-%s.bin",dir,name)>=(int)sizeof path)return NULL;
 fd=open(path,O_RDWR|O_CREAT|O_NOFOLLOW|O_CLOEXEC,0600);if(fd<0)return NULL;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||st.st_nlink!=1||(st.st_mode&077)){close(fd);return NULL;}
 if(st.st_size!=(off_t)size&&ftruncate(fd,size)){close(fd);return NULL;}
 p=mmap(NULL,size,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);close(fd);if(p==MAP_FAILED)return NULL;
 if(mlock(p,size)){munmap(p,size);return NULL;}return p;
}
static void __attribute__((constructor)) sb_capture_init(void){
 const char *enabled=getenv("SB_AUDIO_CAPTURE_READY");unsigned i,count=1;
 #ifdef SB_CAPTURE_PROXY
 const char *names[]={"proxy-in","proxy-out"};count=2;
 #else
 const char *names[]={"decoder-ingress"};
 #endif
 if(!enabled||strcmp(enabled,"1")||!sb_ad_memory||getenv("SB_AUDIO_DIAG_DISABLED"))return;
 sb_cap_ctl=sb_cap_map("control",sizeof *sb_cap_ctl);if(!sb_cap_ctl)return;
 for(i=0;i<count;i++){sb_cap_region *p=sb_cap_map(names[i],sizeof *p);if(!p)continue;
 memset(p,0,sizeof *p);p->version=1;p->pid=getpid();p->capacity=SB_CAP_RECORDS;
 if(sb_ad_memory){p->start_lo=sb_ad_memory->process_start_lo;p->start_hi=sb_ad_memory->process_start_hi;}
 sb_ad_atomic_store32(&p->magic,SB_CAP_MAGIC,__ATOMIC_RELEASE);sb_cap_regions[i]=p;
 }
}
static void sb_capture_record(unsigned stage,const void *bytes,size_t size,uint64_t offset,uint32_t connection,uint32_t session,unsigned kind){
 sb_cap_region *region=sb_cap_regions[stage];const unsigned char *data=bytes;uint32_t generation,limit;
 if(!region||!sb_cap_ctl||!sb_ad_atomic_load32(&sb_cap_ctl->armed,__ATOMIC_ACQUIRE)||sb_cap_ctl->magic!=SB_CAP_MAGIC)return;
 generation=sb_cap_ctl->generation;limit=sb_cap_ctl->limit;if(limit>SB_CAP_RECORDS)limit=SB_CAP_RECORDS;
 if(!sb_cap_ctl->duration_ms||sb_cap_ctl->duration_ms>30000||(uint32_t)(sb_ad_now_ms()-sb_cap_ctl->started_ms)>sb_cap_ctl->duration_ms)return;
 while(size){uint32_t index,n=(uint32_t)(size>SB_CAP_BYTES?SB_CAP_BYTES:size);sb_cap_record *record;uint64_t time;
 #ifdef SB_CAPTURE_PROXY
 index=__sync_fetch_and_add(&region->next,1);
 #else
 index=region->next;sb_ad_atomic_store32(&region->next,index+1,__ATOMIC_RELAXED);
 #endif
 if(index>=limit){sb_ad_atomic_store32(&region->dropped,1,__ATOMIC_RELAXED);return;}
 record=&region->records[index];sb_ad_atomic_store32(&record->ready,0,__ATOMIC_RELEASE);__sync_synchronize();
 time=sb_ad_now_us();record->generation=generation;record->connection=connection;record->session=session;record->offset_lo=(uint32_t)offset;record->offset_hi=(uint32_t)(offset>>32);record->time_lo=(uint32_t)time;record->time_hi=(uint32_t)(time>>32);record->length=n;memcpy(record->data,data,n);
 sb_ad_atomic_store32(&record->ready,kind,__ATOMIC_RELEASE);data+=n;size-=n;offset+=n;
 }
}
static void sb_capture_write(unsigned stage,const void *bytes,size_t size,uint64_t offset,uint32_t connection,uint32_t session){sb_capture_record(stage,bytes,size,offset,connection,session,1);}
#endif
#endif
