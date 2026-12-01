/* Exact native playback_callback with a controlled software FIFO. The ALSA
 * byte conversion is a declared test adapter; no hardware timing is asserted. */
#define main sb_audio_backend_original_main
#include SB_AUDIO_BACKEND_SOURCE
#undef main
#include <assert.h>
ssize_t snd_pcm_frames_to_bytes(snd_pcm_t *pcm,snd_pcm_sframes_t frames){(void)pcm;return frames*4;}
int main(void){void *memory;unsigned char output_bytes[4096];unsigned i;uint32_t recovered;
 memory=calloc(1,sizeof(struct decode_audio)+DECODE_FIFO_SIZE+EFFECT_FIFO_SIZE);assert(memory);
 decode_init_buffers(memory,FALSE);state.format=SND_PCM_FORMAT_S16_LE;state.pcm_sample_rate=48000;state.flags=FLAG_STREAM_PLAYBACK;
 sb_ad_init();assert(sb_ad_memory);sb_flow_init();assert(sb_flow_memory);
 decode_audio_lock();decode_audio->state=DECODE_STATE_RUNNING;fifo_wptr_incby(&decode_audio->fifo,SAMPLES_TO_BYTES(16));memset(output_bytes,0x7f,sizeof output_bytes);
 playback_callback(&state,output_bytes,64);decode_audio_unlock();
 assert(sb_ad_get(0,SB_AD_UNDERRUNS)==1);assert(sb_ad_get(0,SB_AD_MISSING_FRAMES)==48);
 for(i=16*4;i<64*4;i++)assert(output_bytes[i]==0);
 decode_audio_lock();playback_callback(&state,output_bytes,64);decode_audio_unlock();
 assert(sb_ad_get(0,SB_AD_UNDERRUNS)==1);assert(sb_ad_get(0,SB_AD_MISSING_FRAMES)==112);
 usleep(20000);
 decode_audio_lock();fifo_wptr_incby(&decode_audio->fifo,SAMPLES_TO_BYTES(128));playback_callback(&state,output_bytes,64);decode_audio_unlock();
 recovered=sb_ad_get(0,SB_AD_RECOVERY_MS);assert(recovered>=20);assert(!sb_ad_get(0,SB_AD_UNDERRUN_START_MS));
 decode_audio_lock();decode_audio->state=0;playback_callback(&state,output_bytes,64);decode_audio->state=DECODE_STATE_RUNNING;decode_audio->add_silence_ms=20;playback_callback(&state,output_bytes,64);decode_audio_unlock();
 assert(sb_ad_get(0,SB_AD_UNDERRUNS)==1);assert(sb_ad_get(0,SB_AD_MISSING_FRAMES)==112);
 assert(sb_flow_values[SB_F_CONSUMED]==80);assert(sb_flow_values[SB_F_CALLBACKS]==5);
 assert(sb_flow_values[SB_F_PLANNED_SILENCE]==128);assert(sb_flow_values[SB_F_MISSING_SILENCE]==112);
 assert(sb_flow_values[SB_F_RPTR]==SAMPLES_TO_BYTES(80));
 assert(sb_flow_values[SB_F_USED]==SAMPLES_TO_BYTES(64));
 printf("{\"scope\":\"native playback_callback with controlled FIFO and test ALSA byte-conversion adapter; no hardware qualification\",\"underruns\":%u,\"missing_frames\":%u,\"recovery_ms\":%u,\"paused_and_planned_silence_excluded\":true}\n",sb_ad_get(0,SB_AD_UNDERRUNS),sb_ad_get(0,SB_AD_MISSING_FRAMES),recovered);
 if(getenv("SB_CODEC_HOLD"))getchar();
 return 0;
}
