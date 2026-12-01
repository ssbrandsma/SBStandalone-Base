"""Fail-closed independent FIFO/ALSA observations; no audio algorithm changes."""
from pathlib import Path
def apply_flow(result,root,prefix):
    def edit(file,role,mask,changes,manual=False):
        path=prefix+'audio/'+file;old,text=result[path]
        header='#include "audio/sb_audio_diag.h"'
        add=f'\n#define SB_FLOW_SOURCE "{role}"\n#define SB_FLOW_COUNTER_MASK ({mask})\n'
        if role=='decoder':add+='#define SB_FLOW_EVENT_SLOT 0\n' # UI timeout/control events retain their separate slot 1.
        if manual:add+='#define SB_FLOW_MANUAL_INIT 1\n#define SB_FLOW_PCM_OBSERVER 1\n'
        add+='#include "audio/audio_flow.h"\n'
        text=text.replace(header,header+add,1)
        for anchor,replacement,count in changes:
            if text.count(anchor)!=count:raise ValueError(f'Flow anchor changed: {file}: {anchor!r}: {text.count(anchor)} != {count}')
            text=text.replace(anchor,replacement)
        result[path]=(old,text)
    snap='sb_flow_fifo(decode_audio->fifo.rptr,decode_audio->fifo.wptr,decode_audio->fifo.size,decode_audio->state,decode_audio->elapsed_samples,decode_audio->track_sample_rate,SAMPLES_TO_BYTES(1));'
    edit('decode/decode_output.c','pcm','(1u<<SB_F_PRODUCED)|(1u<<SB_F_DISCARDED)|(1u<<SB_F_FLUSHES)',[
        ('fifo_wptr_incby(&decode_audio->fifo, bytes_read);','fifo_wptr_incby(&decode_audio->fifo, bytes_read); sb_flow_add(SB_F_PRODUCED,BYTES_TO_SAMPLES(bytes_read));',1),
        ('fifo_wptr_incby(&decode_audio->fifo, bytes_write);','fifo_wptr_incby(&decode_audio->fifo, bytes_write); sb_flow_add(SB_F_PRODUCED,BYTES_TO_SAMPLES(bytes_write));',1),
        ('void decode_output_end(void) {','void decode_output_end(void) {\n\tsb_flow_reset(1);',1),
        ('void decode_output_flush(void) {','void decode_output_flush(void) {\n\tsb_flow_reset(2);',1),
        ('\tdecode_audio->fifo.rptr = 0;','\tsb_flow_add(SB_F_DISCARDED,BYTES_TO_SAMPLES(fifo_bytes_used(&decode_audio->fifo)));\n\tdecode_audio->fifo.rptr = 0;',1),
        ('decode_audio->fifo.wptr = decode_audio->track_start_point;','sb_flow_add(SB_F_DISCARDED,BYTES_TO_SAMPLES((decode_audio->fifo.wptr+decode_audio->fifo.size-decode_audio->track_start_point)%decode_audio->fifo.size));\n\t\tdecode_audio->fifo.wptr = decode_audio->track_start_point;',1),
        ('decode_audio->fifo.rptr = decode_audio->fifo.wptr;','sb_flow_add(SB_F_DISCARDED,BYTES_TO_SAMPLES(fifo_bytes_used(&decode_audio->fifo)));\n\t\tdecode_audio->fifo.rptr = decode_audio->fifo.wptr;',1),
        ('decode_audio->fifo.wptr -= skip;','decode_audio->fifo.wptr -= skip; sb_flow_reset(3);',1),
        ('decode_audio->fifo.wptr -= crossfadeBytes;','decode_audio->fifo.wptr -= crossfadeBytes; sb_flow_reset(4);',1),
        ('decode_audio_unlock();',snap+' decode_audio_unlock();',5),
        ('decode_audio->sync_elapsed_timestamp = 0;','decode_audio->sync_elapsed_timestamp = 0;\n\t'+snap,1),
        ('\n}\n\n\n/* Apply track gain','\n\t'+snap+'\n}\n\n\n/* Apply track gain',1),
    ])
    edit('decode/decode.c','decoder','1u<<SB_F_CALLBACKS',[
        ('LOG_DEBUG(log_audio_decode, "decode_thread_execute");','LOG_DEBUG(log_audio_decode, "decode_thread_execute");\n\tsb_flow_set(SB_F_TID,(uint32_t)syscall(SYS_gettid));',1),
        ('*delay = DECODE_MAX_INTERVAL;','sb_flow_stage(SB_FS_IDLE);\n\t\t*delay = DECODE_MAX_INTERVAL;',1),
        ('*delay = DECODE_WAIT_INTERVAL;','sb_flow_stage(SB_FS_INPUT_WAIT);\n\t\t*delay = DECODE_WAIT_INTERVAL;',1),
        ('\tstate = decode_audio->state;','\tstate = decode_audio->state; sb_flow_set(SB_F_STATE,state);',1),
        ('\t\t*delay = 0;','\t\tsb_flow_stage(SB_FS_EXECUTING);\n\t\t*delay = 0;',1),
        ('*delay = ((max_samples * 1000) / sample_rate) + 1;','sb_flow_stage(SB_FS_PCM_WAIT);\n\t\t*delay = ((max_samples * 1000) / sample_rate) + 1;',1),
        ('\tdecoder_data = decoder->start(params, num_params);','\tsb_flow_reset(10); sb_flow_event(2200,decoder->id);\n\tdecoder_data = decoder->start(params, num_params);',1),
        ('\t\t\tif (sb_ad_memory) {','\t\t\tsb_flow_stage(SB_FS_CALLBACK);sb_flow_add(SB_F_CALLBACKS,1);\n\t\t\tif (sb_ad_memory) {',1),
        ('max_samples = decoder->samples(decoder_data);','max_samples = decoder->samples(decoder_data);sb_flow_stage(SB_FS_LOCK_WAIT);',1),
    ])
    # Decoder lock count is checked above against the pinned source; timers continue
    # publishing even when no decode callback can run because the PCM FIFO is full.
    edit('streambuf.c','stream','(1u<<SB_F_INPUT)|(1u<<SB_F_OUTPUT)|(1u<<SB_F_FLUSHES)',[
        ('\tstreambuf_fifo.rptr = 0;','\tsb_flow_reset(20);\n\tstreambuf_fifo.rptr = 0;',1),
        ('sb_ad_add(0, SB_AD_INPUT_BYTES, size);','sb_ad_add(0, SB_AD_INPUT_BYTES, size);sb_flow_add(SB_F_INPUT,size);',1),
        ('sb_ad_add(0, SB_AD_INPUT_BYTES, n);','sb_ad_add(0, SB_AD_INPUT_BYTES, n);if(n>0)sb_flow_add(SB_F_INPUT,n);',2),
        ('sb_ad_add(0, SB_AD_OUTPUT_BYTES, sz);','sb_ad_add(0, SB_AD_OUTPUT_BYTES, sz);sb_flow_add(SB_F_OUTPUT,sz);',1),
        ('\tfifo_unlock(&streambuf_fifo);','\tsb_flow_fifo(streambuf_fifo.rptr,streambuf_fifo.wptr,streambuf_fifo.size,streambuf_streaming,0,0,1);\n\tfifo_unlock(&streambuf_fifo);',18),
        ('sb_diag_last_receive=0; sb_ad_add(0, SB_AD_SESSION, 1);','sb_flow_event(2221,sb_ad_get(0,SB_AD_SESSION)+1); sb_diag_last_receive=0; sb_ad_add(0, SB_AD_SESSION, 1);',1),
    ])
    edit('decode/decode_mad.c','mp3','(1u<<SB_F_WARNINGS)|(1u<<SB_F_FATAL)|(1u<<SB_F_CALLBACKS)|(1u<<SB_F_INPUT)',[
        ('if (mad_frame_decode(&self->frame, &self->stream)) {','sb_flow_add(SB_F_CALLBACKS,1);sb_flow_stage(SB_FS_CALLBACK);\n\t\tif (mad_frame_decode(&self->frame, &self->stream)) {',1),
        ('sb_ad_add(0,SB_AD_INPUT_BYTES,read_num);','sb_ad_add(0,SB_AD_INPUT_BYTES,read_num);sb_flow_add(SB_F_INPUT,read_num);',1),
        ('sb_ad_add(0,SB_AD_ERRORS,1); /* excludes ID3 and the normal EOF guard */','sb_ad_add(0,SB_AD_ERRORS,1); sb_flow_add(SB_F_WARNINGS,1);sb_ad_record(0,1100,self->stream.error);sb_flow_publish(); /* recoverable; no fabricated frame-loss count */',1),
        ('LOG_WARN(log_audio_codec, "Unrecoverable frame error %d", self->stream.error);','sb_flow_add(SB_F_FATAL,1);sb_ad_record(0,1101,self->stream.error);sb_flow_publish();\n\t\t\t\tLOG_WARN(log_audio_codec, "Unrecoverable frame error %d", self->stream.error);',1),
    ])
    out_snap='sb_flow_fifo(decode_audio->fifo.rptr,decode_audio->fifo.wptr,decode_audio->fifo.size,decode_audio->state,decode_audio->elapsed_samples,state->pcm_sample_rate,SAMPLES_TO_BYTES(1));'
    edit('decode/decode_alsa_backend.c','output','(1u<<SB_F_CONSUMED)|(1u<<SB_F_SUBMITTED)|(1u<<SB_F_ACCEPTED)|(1u<<SB_F_CALLBACKS)|(1u<<SB_F_PLANNED_SILENCE)|(1u<<SB_F_MISSING_SILENCE)|(1u<<SB_F_DISCARDED)|(1u<<SB_F_RECOVERIES)|(1u<<SB_F_WRITE_CALLS)|(1u<<SB_F_WRITE_US)',[
        ('if (state.flags & FLAG_STREAM_PLAYBACK) sb_ad_init();','if (state.flags & FLAG_STREAM_PLAYBACK) {sb_ad_init();sb_flow_init();}',1),
        ('\tASSERT_AUDIO_LOCKED();','\tASSERT_AUDIO_LOCKED();\n\tsb_flow_add(SB_F_CALLBACKS,1);sb_flow_set(SB_F_FLAGS,state->flags);sb_flow_stage(SB_FS_CALLBACK);\n\t'+out_snap,1),
        ('\t\tmemset(output_buffer, 0, PCM_FRAMES_TO_BYTES(output_frames));','\t\tsb_flow_add(SB_F_PLANNED_SILENCE,output_frames);\n\t\tmemset(output_buffer, 0, PCM_FRAMES_TO_BYTES(output_frames));',1),
        ('\t\tmemset(output_buffer, 0, PCM_FRAMES_TO_BYTES(add_frames));','\t\tsb_flow_add(SB_F_PLANNED_SILENCE,add_frames);\n\t\tmemset(output_buffer, 0, PCM_FRAMES_TO_BYTES(add_frames));',1),
        ('sb_ad_add(0,SB_AD_MISSING_FRAMES,output_frames-decode_frames);','sb_ad_add(0,SB_AD_MISSING_FRAMES,output_frames-decode_frames);sb_flow_add(SB_F_MISSING_SILENCE,output_frames-decode_frames);',1),
        ('fifo_rptr_incby(&decode_audio->fifo, SAMPLES_TO_BYTES(wrap_frames));','fifo_rptr_incby(&decode_audio->fifo, SAMPLES_TO_BYTES(wrap_frames));sb_flow_add(SB_F_DISCARDED,wrap_frames);',1),
        ('fifo_rptr_incby(&decode_audio->fifo, SAMPLES_TO_BYTES(skip_frames));','fifo_rptr_incby(&decode_audio->fifo, SAMPLES_TO_BYTES(skip_frames));sb_flow_add(SB_F_DISCARDED,skip_frames);',1),
        ('fifo_rptr_incby(&decode_audio->fifo, SAMPLES_TO_BYTES(frames_write));','fifo_rptr_incby(&decode_audio->fifo, SAMPLES_TO_BYTES(frames_write));sb_flow_add(SB_F_CONSUMED,frames_write);',1),
        ('\t\tdecode_frames -= frames_write;','\t\tdecode_frames -= frames_write;\n\t\t'+out_snap,1),
        ('\t\tpcm_state = snd_pcm_state(state->pcm);','\t\tsb_flow_stage(SB_FS_EXECUTING);\n\t\tpcm_state = snd_pcm_state(state->pcm);sb_flow_set(SB_F_ALSA_STATE,pcm_state);',1),
        ('\n\t\tavail = snd_pcm_avail_update(state->pcm);','\n\t\tavail = snd_pcm_avail_update(state->pcm);sb_flow_set(SB_F_AVAIL,(uint32_t)avail);sb_flow_publish();',1),
        ('if ((err = snd_pcm_wait(state->pcm, 500)) < 0)', 'sb_flow_stage(SB_FS_ALSA_WAIT);\n\t\t\t\tif ((err = snd_pcm_wait(state->pcm, 500)) < 0)',1),
        ('\t\t\t\tdecode_audio_lock();','\t\t\t\tsb_flow_stage(SB_FS_LOCK_WAIT);\n\t\t\t\tdecode_audio_lock();',1),
        ('delay = snd_pcm_status_get_delay(status);','delay = snd_pcm_status_get_delay(status);sb_flow_set(SB_F_DELAY,delay);',1),
        ('\t\t\t\tdecode_audio_unlock();','\t\t\t\t'+out_snap+'\n\t\t\t\tdecode_audio_unlock();',1),
        ('commitres = snd_pcm_mmap_commit(state->pcm, offset, frames);','sb_flow_add(SB_F_SUBMITTED,frames);sb_flow_add(SB_F_WRITE_CALLS,1);sb_flow_stage(SB_FS_ALSA_WRITE);\n\t\t\t\t{uint64_t started=sb_ad_now_us();commitres = snd_pcm_mmap_commit(state->pcm, offset, frames);sb_flow_add(SB_F_WRITE_US,(uint32_t)(sb_ad_now_us()-started));}\n\t\t\t\tif(commitres>0)sb_flow_add(SB_F_ACCEPTED,commitres);sb_flow_set(SB_F_LAST_RETURN,(uint32_t)commitres);sb_flow_publish();',1),
        ('commitres = snd_pcm_writei(state->pcm, buf, frames);','sb_flow_add(SB_F_SUBMITTED,frames);sb_flow_add(SB_F_WRITE_CALLS,1);sb_flow_stage(SB_FS_ALSA_WRITE);\n\t\t\t\t{uint64_t started=sb_ad_now_us();commitres = snd_pcm_writei(state->pcm, buf, frames);sb_flow_add(SB_F_WRITE_US,(uint32_t)(sb_ad_now_us()-started));}\n\t\t\t\tif(commitres>0)sb_flow_add(SB_F_ACCEPTED,commitres);sb_flow_set(SB_F_LAST_RETURN,(uint32_t)commitres);sb_flow_publish();',1),
        ('\t\t\tdo_open = 0;','\t\t\tsb_flow_stage(SB_FS_OPEN);sb_flow_event(2230,do_open);\n\t\t\tdo_open = 0;',1),
    ],manual=True)
    path=prefix+'audio/decode/decode_alsa_backend.c';old,text=result[path]
    import re
    text,n=re.subn(r'if \(\(err = snd_pcm_recover\(state->pcm, ([^\n]+?), 1\)\) < 0\)',r'sb_flow_add(SB_F_RECOVERIES,1);sb_flow_stage(SB_FS_RECOVERY);sb_flow_event(2231,(uint32_t)(\1));\n\t\t\tif ((err = snd_pcm_recover(state->pcm, \1, 1)) < 0)',text)
    if n!=7:raise ValueError(f'Expected seven playback recoveries, got {n}')
    result[path]=(old,text)
    result[prefix+'audio/audio_flow.h']=('',(root/'native/common/audio_flow.h').read_text())
