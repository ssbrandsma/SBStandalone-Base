/* Actual native producer/FIFO code with a controlled memory FIFO, no ALSA. */
#include SB_PCM_SOURCE
#include <assert.h>
struct decode_audio *decode_audio;
u8_t *decode_fifo_buf,*effect_fifo_buf;
bool_t decode_first_buffer=FALSE;
static struct log_category category={NULL,LOG_PRIORITY_WARN};
LOG_CATEGORY *log_audio_decode=&category,*log_audio_codec=&category,*log_audio_output=&category;
void log_category_vlog(struct log_category *c,enum log_priority priority,const char *format,va_list args){(void)c;(void)priority;(void)format;(void)args;}
bool_t streambuf_is_copyright(void){return FALSE;}
static void stop_sink(void){}
int main(void){sample_t samples[32];unsigned i;struct decode_audio_func sink={0};
 assert(sb_flow_memory);decode_audio=calloc(1,sizeof *decode_audio);decode_fifo_buf=calloc(1,4096);assert(decode_audio&&decode_fifo_buf);
 assert(!fifo_init(&decode_audio->fifo,4096,FALSE));sink.stop=stop_sink;decode_audio->f=&sink;decode_audio->track_sample_rate=48000;
 decode_audio_lock();decode_audio->fifo.rptr=decode_audio->fifo.wptr=4080;decode_audio_unlock();
 for(i=0;i<32;i++)samples[i]=i+1;
 decode_output_samples(samples,10,48000);
 assert(sb_flow_values[SB_F_PRODUCED]==10);assert(sb_flow_values[SB_F_USED]==80);assert(sb_flow_values[SB_F_WPTR]==64);
 assert(!memcmp(decode_fifo_buf+4080,samples,16));assert(!memcmp(decode_fifo_buf,(unsigned char*)samples+16,64));
 decode_audio_lock();decode_output_flush();decode_audio_unlock();
 assert(sb_flow_values[SB_F_DISCARDED]==10);assert(sb_flow_values[SB_F_GENERATION]==1);assert(sb_flow_values[SB_F_USED]==0);
 transition_gain_step=FIXED_ONE/16;transition_gain=0;transition_sample_step=16;transition_samples_in_step=0;
 decode_output_samples(samples,16,48000);
 assert(sb_flow_values[SB_F_PRODUCED]==26);assert(sb_flow_values[SB_F_USED]==128);
 decode_audio_lock();decode_output_end();decode_audio_unlock();
 assert(sb_flow_values[SB_F_DISCARDED]==26);assert(sb_flow_values[SB_F_GENERATION]==2);assert(sb_flow_values[SB_F_RPTR]==0&&sb_flow_values[SB_F_WPTR]==0);
 puts("{\"scope\":\"actual native decode_output/FIFO with controlled samples, not hardware\",\"produced_frames\":26,\"discarded_frames\":26,\"generations\":2,\"wrap_and_transition_path\":true}");return 0;
}
