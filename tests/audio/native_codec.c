/* Drives the unmodified native codec callbacks. The PCM sink is intentionally
 * a test sink: this tests actual AAC/MP3 decoding, not ALSA or real-time audio. */
#include "common.h"
#include "audio/streambuf.h"
#include "audio/decode/decode.h"
#include "audio/decode/decode_priv.h"
#include <stdint.h>
#include "audio/sb_audio_diag.h"
#include <unistd.h>
static struct log_category category={NULL,LOG_PRIORITY_WARN};
LOG_CATEGORY *log_audio_decode=&category,*log_audio_codec=&category,*log_audio_output=&category;
u32_t current_decoder_state=DECODE_STATE_RUNNING;
static FILE *input;static uint64_t frames;static unsigned rate,exhausted;
void log_category_vlog(struct log_category *c,enum log_priority priority,const char *format,va_list args){(void)c;(void)priority;vfprintf(stderr,format,args);fputc('\n',stderr);}
size_t streambuf_read(u8_t *buffer,size_t min,size_t max,bool_t *streaming){size_t n=0;(void)min;if(buffer&&max)n=fread(buffer,1,max,input);exhausted=feof(input);if(streaming)*streaming=!exhausted;return n;}
bool_t streambuf_is_icy(void){return FALSE;}
int decode_output_samplerate(void){return 48000;}
void decode_output_samples(sample_t *buffer,u32_t count,int sample_rate){(void)buffer;frames+=count;rate=sample_rate;}
int main(int argc,char **argv){struct decode_module *decoder;void *instance;u8_t params[]={'2',0,0,0};unsigned i,idle=0;uint64_t previous=0;sb_ad_region region;int native_available=0;char diagpath[512];FILE *diag;
 if(argc!=3)return 2;
 input=fopen(argv[2],"rb");if(!input)return 3;
 decoder=!strcmp(argv[1],"aac")?&decode_aac:&decode_mad;instance=decoder->start(params,sizeof params);if(!instance)return 4;
 for(i=0;i<100000;i++){
  decoder->callback(instance);
  if(frames==previous&&exhausted)idle++;else idle=0;
  previous=frames;
  if(idle>=128||(current_decoder_state&DECODE_STATE_ERROR))break;
 }
 decoder->stop(instance);fclose(input);
 if(getenv("SB_AUDIO_DIAG_DIR")){snprintf(diagpath,sizeof diagpath,"%s/%s.bin",getenv("SB_AUDIO_DIAG_DIR"),argv[1]);diag=fopen(diagpath,"rb");if(diag){native_available=fread(&region,1,sizeof region,diag)==sizeof region;fclose(diag);}}
 printf("{\"codec\":\"%s\",\"decoded_frames\":%llu,\"sample_rate\":%u,\"callback_iterations\":%u,\"decoder_state\":%u,\"scope\":\"real native codec with test PCM sink; no ALSA/playback qualification\"",argv[1],(unsigned long long)frames,rate,i,current_decoder_state);
 if(native_available)printf(",\"native_counter_source_available\":true,\"native_input_bytes\":%u,\"native_sync_errors\":%u,\"native_corrupt_frames\":%u,\"native_errors\":%u,\"native_event_count\":%u",region.slots[0].value[SB_AD_INPUT_BYTES],region.slots[0].value[SB_AD_SYNC_ERRORS],region.slots[0].value[SB_AD_CORRUPT_FRAMES],region.slots[0].value[SB_AD_ERRORS],region.slots[0].event_head);
 else printf(",\"native_counter_source_available\":false");
 puts("}");fflush(stdout);
 /* Keep the producer alive so a collector can validate the actual native data. */
 if(getenv("SB_CODEC_HOLD"))getchar();
 return frames?0:5;
}
