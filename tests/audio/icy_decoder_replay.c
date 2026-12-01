/* Offline-only trace around the unchanged firmware AAC callback and exact FDK.
 * PCM is the real native stereo sample_t output, before resampling/ALSA.
 * Input windows emulate the decoder's existing contiguous FIFO extraction.
 */
#include "common.h"
#undef SAMPLE_MIN
#undef SAMPLE_MAX
#include <fdk-aac/aacdecoder_lib.h>
#include <stdint.h>
static FILE *input,*pcm_file,*event_file;
static uint64_t frames,read_bytes;static unsigned rate,exhausted,block,ring,pos,calls,sync_errors,corrupt_errors,conceal_calls;
static AAC_DECODER_ERROR traced_decode(HANDLE_AACDECODER h,INT_PCM *pcm,const INT size,const UINT flags){
 AAC_DECODER_ERROR e=aacDecoder_DecodeFrame(h,pcm,size,flags);CStreamInfo *info=aacDecoder_GetStreamInfo(h);calls++;
 if(flags&AACDEC_CONCEAL)conceal_calls++;
 if(!flags&&e==AAC_DEC_TRANSPORT_SYNC_ERROR)sync_errors++;
 if(!flags&&IS_DECODE_ERROR(e))corrupt_errors++;
 if(e!=AAC_DEC_OK&&e!=AAC_DEC_NOT_ENOUGH_BITS)fprintf(event_file,"{\"decode_call\":%u,\"error\":%u,\"flags\":%u,\"input_read_end\":%llu,\"fdk_total_bytes\":%lld,\"fdk_bad_bytes\":%lld,\"pcm_frames_before\":%llu,\"sample_rate\":%d}\n",calls,(unsigned)e,flags,(unsigned long long)read_bytes,(long long)info->numTotalBytes,(long long)info->numBadBytes,(unsigned long long)frames,info->sampleRate);
 return e;
}
#undef SAMPLE_MIN
#undef SAMPLE_MAX
#define aacDecoder_DecodeFrame traced_decode
#include SB_AAC_SOURCE
#undef aacDecoder_DecodeFrame
static struct log_category category={NULL,LOG_PRIORITY_WARN};
LOG_CATEGORY *log_audio_decode=&category,*log_audio_codec=&category,*log_audio_output=&category;
u32_t current_decoder_state=DECODE_STATE_RUNNING;
void log_category_vlog(struct log_category *c,enum log_priority priority,const char *format,va_list args){(void)c;(void)priority;(void)format;(void)args;}
size_t streambuf_read(u8_t *buffer,size_t min,size_t max,bool_t *streaming){size_t n=0;(void)min;if(max>block)max=block;if(ring&&max>ring-pos)max=ring-pos;if(buffer&&max)n=fread(buffer,1,max,input);read_bytes+=n;if(ring)pos=(pos+n)%ring;exhausted=feof(input);if(streaming)*streaming=!exhausted;return n;}
bool_t streambuf_is_icy(void){return FALSE;}
int decode_output_samplerate(void){return 48000;}
void decode_output_samples(sample_t *buffer,u32_t count,int sample_rate){fwrite(buffer,sizeof(sample_t)*2,count,pcm_file);frames+=count;rate=sample_rate;}
int main(int argc,char **argv){void *instance;u8_t params[]={'2',0,0,0};unsigned i,idle=0;uint64_t previous=0;
 if(argc!=8)return 2;input=fopen(argv[1],"rb");pcm_file=fopen(argv[2],"wb");event_file=fopen(argv[3],"w");if(!input||!pcm_file||!event_file)return 3;block=strtoul(argv[4],0,10);ring=strtoul(argv[5],0,10);pos=strtoul(argv[6],0,10);if(!block||block>4096||(ring&&pos>=ring))return 4;
 /* Final argument is a provenance label, not a decoder configuration switch. */
 instance=decode_aac.start(params,sizeof params);if(!instance)return 5;
 for(i=0;i<2000000;i++){decode_aac.callback(instance);if(frames==previous&&exhausted)idle++;else idle=0;previous=frames;if(idle>=128||(current_decoder_state&DECODE_STATE_ERROR))break;}
 decode_aac.stop(instance);fclose(input);fclose(pcm_file);fclose(event_file);
 printf("{\"frames\":%llu,\"sample_rate\":%u,\"input_bytes\":%llu,\"sync_errors\":%u,\"corrupt_warnings\":%u,\"concealment_calls\":%u,\"decode_calls\":%u,\"callback_iterations\":%u,\"decoder_state\":%u,\"block_bytes\":%u,\"ring_bytes\":%u,\"eof_tail_drain_asserted\":false}\n",(unsigned long long)frames,rate,(unsigned long long)read_bytes,sync_errors,corrupt_errors,conceal_calls,calls,i,current_decoder_state,block,ring);return frames?0:6;
}
