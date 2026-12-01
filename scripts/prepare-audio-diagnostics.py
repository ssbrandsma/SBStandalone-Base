#!/usr/bin/env python3
"""Create a reviewable native SqueezePlay instrumentation overlay and patch.

Usage: python scripts/prepare-audio-diagnostics.py --source /path/to/squeezeos-squeezeplay --output /tmp/audio-overlay
Apply audio-diagnostics.patch at that source root, then rebuild SqueezePlay for
Baby/Fab4 with the same compiler/options used for the installed firmware.
Fails closed when source anchors change. Never modifies the source checkout.
"""
import argparse, difflib, hashlib, json
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
PREFIX = 'src/squeezeplay/src/'

def instrument(source):
    result = {}
    def unit(relative, role, replacements):
        path = PREFIX + relative
        original = (source/path).read_text()
        if 'SB_AD_SOURCE' in original:
            raise ValueError(f'{path}: already instrumented')
        changed = original.replace('#include "common.h"', '#include "common.h"\n#define SB_AD_SOURCE "'+role+'"\n#include "audio/sb_audio_diag.h"', 1)
        if role == 'decoder':
            changed = changed.replace('#include "audio/sb_audio_diag.h"', '#include "audio/sb_audio_diag.h"\n#ifdef __linux__\n#include <sys/prctl.h>\n#endif')
            name_anchor = 'LOG_DEBUG(log_audio_decode, "decode_thread_execute");' 
            if changed.count(name_anchor)!=1: raise ValueError('Decoder thread anchor changed')
            changed=changed.replace(name_anchor,name_anchor+'\n#ifdef __linux__\n\tif (sb_ad_memory) prctl(PR_SET_NAME, "audio_decode", 0, 0, 0);\n#endif')
        if role == 'aac':
            changed=changed.replace('#include "audio/sb_audio_diag.h"','#include "audio/sb_audio_diag.h"\n#define SB_CAPTURE_PRODUCER 1\n#include "audio/audio_capture.h"\nstatic uint64_t sb_capture_offset;\nstatic uint32_t sb_capture_session;')
            read_anchor='self->input_ptr = self->input_buffer;'
            if changed.count(read_anchor)!=1: raise ValueError('AAC capture read anchor changed')
            changed=changed.replace(read_anchor,read_anchor+'\n\t\t\tsb_capture_write(0,self->input_buffer,self->bytes_read,sb_capture_offset,0,sb_capture_session);sb_capture_offset+=self->bytes_read;')
            changed=changed.replace('self->input_buffer = malloc(INPUT_BUFFER_SIZE);','sb_capture_offset=0;sb_capture_session++;sb_ad_set(0,SB_AD_SESSION,sb_capture_session);sb_ad_record(0,2241,sb_capture_session);\n\tself->input_buffer = malloc(INPUT_BUFFER_SIZE);')
        if role == 'output':
            changed = changed.replace('#include "audio/sb_audio_diag.h"', '#define SB_AD_MANUAL_INIT 1\n#include "audio/sb_audio_diag.h"')
        if changed == original:
            raise ValueError(f'{path}: common header missing')
        for old, new, expected in replacements:
            count = changed.count(old)
            if count != expected:
                raise ValueError(f'{path}: expected {expected} anchors, got {count}: {old!r}')
            changed = changed.replace(old, new)
        result[path] = (original, changed)
    unit('audio/streambuf.c', 'stream', [
        ('CLOSESOCKET(stream->fd);', 'if (stream->fd == sb_diag_current_fd) sb_ad_set(0,SB_AD_ACTIVE,0);\n\t\tCLOSESOCKET(stream->fd);', 7),
        ('\tstream->fd = fd;', '\tstream->fd = fd;\n\tsb_diag_current_fd=fd;\n\tsb_ad_set(0,SB_AD_PEER_IPV4,ntohl(serv_addr.sin_addr.s_addr));\n\tsb_ad_set(0,SB_AD_PEER_PORT,ntohs(serv_addr.sin_port));', 1),
        ('\tfifo_unlock(&streambuf_fifo);', '\tsb_ad_occupancy(0, STREAMBUF_SIZE - 1, fifo_bytes_used(&streambuf_fifo));\n\tfifo_unlock(&streambuf_fifo);', 18),
        ('\tstreambuf_bytes_received += size;', '\tstreambuf_bytes_received += size;\n\tsb_ad_add(0, SB_AD_INPUT_BYTES, size);', 1),
        ('\t\tstreambuf_bytes_received += n;', '\t\tstreambuf_bytes_received += n;\n\t\tsb_ad_add(0, SB_AD_INPUT_BYTES, n);', 2),
        ('\tfifo_rptr_incby(&streambuf_fifo, sz);', '\tfifo_rptr_incby(&streambuf_fifo, sz);\n\tsb_ad_add(0, SB_AD_OUTPUT_BYTES, sz);', 1),
        ('\tstreambuf_bytes_received = 0;', '\tstreambuf_bytes_received = 0;\n\tsb_ad_add(0, SB_AD_SESSION, 1);\n\tsb_ad_set(0, SB_AD_ACTIVE, 1); sb_ad_record(0,1001,sb_ad_get(0,SB_AD_SESSION));', 1),
    ])
    # Add receive-gap measurement exactly where input bytes have been accepted.
    p=PREFIX+'audio/streambuf.c';old,new=result[p]
    new=new.replace('static u8_t streambuf_buf', 'static int sb_diag_current_fd;\nstatic uint32_t sb_diag_last_receive;\nstatic void sb_diag_receive(void) {\n if (sb_ad_memory) {uint32_t now=sb_ad_now_ms(); if(sb_diag_last_receive) sb_ad_max(0,SB_AD_MAX_GAP_MS,now-sb_diag_last_receive); sb_diag_last_receive=now;}\n}\nstatic u8_t streambuf_buf')
    new=new.replace('sb_ad_add(0, SB_AD_INPUT_BYTES,', 'sb_diag_receive(); sb_ad_add(0, SB_AD_INPUT_BYTES,')
    new=new.replace('sb_diag_receive(); sb_ad_add(0, SB_AD_INPUT_BYTES, size);', 'if(size){sb_diag_receive();} sb_ad_add(0, SB_AD_INPUT_BYTES, size);')
    new=new.replace('sb_diag_receive(); sb_ad_add(0, SB_AD_INPUT_BYTES, n);', 'if(n>0){sb_diag_receive();} sb_ad_add(0, SB_AD_INPUT_BYTES, n);')
    new=new.replace('sb_ad_add(0, SB_AD_SESSION, 1);', 'sb_diag_last_receive=0; sb_ad_add(0, SB_AD_SESSION, 1);')
    result[p]=(old,new)
    unit('audio/decode/decode.c', 'decoder', [
        ('static const struct luaL_Reg decode_f[] = {', 'static int decode_diagnostic_stream(lua_State *L) {sb_ad_stream_url(1,luaL_checkstring(L,2));return 0;}\nstatic int decode_diagnostic_timeout(lua_State *L) { sb_ad_add(1,SB_AD_TIMEOUTS,1);sb_ad_record(1,2300+luaL_optinteger(L,1,0),1); return 0; }\nstatic const struct luaL_Reg decode_f[] = {\n\t{ "diagnosticTimeout", decode_diagnostic_timeout },\n\t{ "diagnosticStream", decode_diagnostic_stream },', 1),
        ('\tdecoder_data = decoder->start(params, num_params);', '\tsb_ad_set(0,SB_AD_CODEC,decoder->id);\n\tdecoder_data = decoder->start(params, num_params);', 1),
        ('\t\t\tdecoder->callback(decoder_data);', '\t\t\tif (sb_ad_memory) {\n\t\t\t\tuint64_t start=sb_ad_now_us();\n\t\t\t\tdecoder->callback(decoder_data);\n\t\t\t\tsb_ad_add(0,SB_AD_CALLS,1);\n\t\t\t\tsb_ad_add(0,SB_AD_WORK_US,(uint32_t)(sb_ad_now_us()-start));\n\t\t\t\tsb_ad_set(0,SB_AD_UPDATED_MS,sb_ad_now_ms());\n\t\t\t} else decoder->callback(decoder_data);', 1),
    ])
    unit('audio/decode/decode_aac.c', 'aac', [
        ('stream_info = aacDecoder_GetStreamInfo(self->heaacdec);', 'stream_info = aacDecoder_GetStreamInfo(self->heaacdec);\n\tsb_ad_set(0,SB_AD_UPDATED_MS,sb_ad_now_ms()); sb_ad_set(0,SB_AD_RATE,stream_info->sampleRate); sb_ad_set(0,SB_AD_CHANNELS,stream_info->numChannels); sb_ad_set(0,SB_AD_SAMPLE_BITS,sizeof(INT_PCM)*8);', 1),
        ('\terr = aacDecoder_Fill(self->heaacdec, &self->input_ptr, &self->bytes_read, &self->bytes_valid);', '\t{ UINT before=self->bytes_valid;\n\terr = aacDecoder_Fill(self->heaacdec, &self->input_ptr, &self->bytes_read, &self->bytes_valid);\n\tsb_ad_add(0,SB_AD_INPUT_BYTES,before-self->bytes_valid); }', 1),
        ('if (err == AAC_DEC_TRANSPORT_SYNC_ERROR) {', 'if (err == AAC_DEC_TRANSPORT_SYNC_ERROR) {\n\t\tsb_ad_add(0,SB_AD_SYNC_ERRORS,1); sb_ad_record(0,1000,err);', 1),
        ('if (IS_DECODE_ERROR(err)) {', 'if (IS_DECODE_ERROR(err)) {\n\t\tsb_ad_add(0,SB_AD_CORRUPT_FRAMES,1); sb_ad_record(0,1000,err);', 1),
        ('\t\tcurrent_decoder_state |= DECODE_STATE_ERROR;', '\t\tsb_ad_add(0,SB_AD_ERRORS,1); sb_ad_record(0,1000,err);\n\t\tcurrent_decoder_state |= DECODE_STATE_ERROR;', 1),
        ('\t\tcurrent_decoder_state |= DECODE_STATE_ERROR | DECODE_STATE_NOT_SUPPORTED ;', '\t\tsb_ad_add(0,SB_AD_ERRORS,1); sb_ad_record(0,1000,err);\n\t\tcurrent_decoder_state |= DECODE_STATE_ERROR | DECODE_STATE_NOT_SUPPORTED ;', 1),
    ])
    unit('audio/decode/decode_mad.c', 'mp3', [
        ('\t\t\t\t    self->stream.this_frame != self->guard_pointer) {', '\t\t\t\t    self->stream.this_frame != self->guard_pointer) {\n\t\t\t\t\tsb_ad_add(0,SB_AD_ERRORS,1); /* excludes ID3 and the normal EOF guard */', 1),
        ('read_num = streambuf_read(read_start, 0, read_max, &streaming);', 'read_num = streambuf_read(read_start, 0, read_max, &streaming);\n\t\t\tsb_ad_add(0,SB_AD_INPUT_BYTES,read_num);', 1),
        ('\t\t\t\tself->state = MAD_STATE_ERROR;', '\t\t\t\tsb_ad_add(0,SB_AD_ERRORS,1);\n\t\t\t\tself->state = MAD_STATE_ERROR;', 1),
    ])
    unit('audio/decode/decode_output.c', 'pcm', [
        ('decode_audio_unlock();', 'sb_ad_occupancy(0,decode_audio->fifo.size-1,fifo_bytes_used(&decode_audio->fifo)); decode_audio_unlock();', 5),
        ('\tunsigned int i;\n\n\t/* Some decoders', '\tunsigned int i;\n\tsb_ad_add(0,SB_AD_DECODED_FRAMES,nsamples); /* decoded frames before resampling */\n\tsb_ad_set(0,SB_AD_RATE,sample_rate);\n\n\t/* Some decoders', 1),
        ('\t\t\tfifo_wptr_incby(&decode_audio->fifo, bytes_write);', '\t\t\tfifo_wptr_incby(&decode_audio->fifo, bytes_write);\n\t\t\tsb_ad_occupancy(0,decode_audio->fifo.size-1,fifo_bytes_used(&decode_audio->fifo));', 1),
    ])
    unit('audio/decode/decode_alsa_backend.c', 'output', [
        ('fifo_rptr_incby(&decode_audio->fifo, SAMPLES_TO_BYTES(frames_write));', 'fifo_rptr_incby(&decode_audio->fifo, SAMPLES_TO_BYTES(frames_write));\n\t\tsb_ad_occupancy(0,decode_audio->fifo.size-1,fifo_bytes_used(&decode_audio->fifo));', 1),
        ('\t/* set real-time properties */', '\tif (state.flags & FLAG_STREAM_PLAYBACK) sb_ad_init();\n\t/* set real-time properties */', 1),
        ('\tdecode_frames = BYTES_TO_SAMPLES(fifo_bytes_used(&decode_audio->fifo));', '\tdecode_frames = BYTES_TO_SAMPLES(fifo_bytes_used(&decode_audio->fifo));\n\tsb_ad_occupancy(0,decode_audio->fifo.size-1,fifo_bytes_used(&decode_audio->fifo));\n\tsb_ad_set(0,SB_AD_RATE,state->pcm_sample_rate);\n\tsb_ad_set(0,SB_AD_FRAME_BYTES,SAMPLES_TO_BYTES(1));\n\tsb_ad_set(0,SB_AD_CHANNELS,2); sb_ad_set(0,SB_AD_SAMPLE_BITS,PCM_SAMPLE_WIDTH());', 1),
        ('\tif (decode_frames < output_frames) {', '\tif (decode_frames < output_frames) {\n\t\tsb_ad_add(0,SB_AD_MISSING_FRAMES,output_frames-decode_frames);\n\t\tif (!(decode_audio->state & DECODE_STATE_UNDERRUN)) {sb_ad_add(0,SB_AD_UNDERRUNS,1);sb_ad_set(0,SB_AD_UNDERRUN_START_MS,sb_ad_now_ms());}', 1),
        ('\t\tdecode_audio->state &= ~DECODE_STATE_UNDERRUN;', '\t\tif (sb_ad_get(0,SB_AD_UNDERRUN_START_MS)) {sb_ad_add(0,SB_AD_RECOVERY_MS,sb_ad_now_ms()-sb_ad_get(0,SB_AD_UNDERRUN_START_MS));sb_ad_set(0,SB_AD_UNDERRUN_START_MS,0);}\n\t\tdecode_audio->state &= ~DECODE_STATE_UNDERRUN;', 1),
        ('\t\t\tLOG_WARN("underrun!!!', '\t\t\tsb_ad_add(0,SB_AD_ERRORS,1); /* ALSA XRUN, distinct from software FIFO shortage */\n\t\t\tLOG_WARN("underrun!!!', 1),
    ])
    path='src/squeezeplay/share/jive/net/SlimProto.lua'
    original=(source/path).read_text()
    anchor='function _handleDisconnect(self, reason)'
    if original.count(anchor)!=1: raise ValueError('SlimProto disconnect anchor changed')
    result[path]=(original,original.replace(anchor,anchor+'\n\tif reason == "timeout" or reason == "inactivity timeout" then\n\t\tlocal diag = require("squeezeplay.decode").diagnosticTimeout\n\t\tif diag then diag(reason == "inactivity timeout" and 1 or 2) end\n\tend'))
    header=ROOT/'native/common/audio_diag.h' 
    result[PREFIX+'audio/sb_audio_diag.h']=('',header.read_text())
    result[PREFIX+'audio/audio_diag_redact.h']=('',(ROOT/'native/common/audio_diag_redact.h').read_text())
    result[PREFIX+'audio/audio_capture.h']=('',(ROOT/'native/common/audio_capture.h').read_text())
    from audio_flow_instrumentation import apply_flow
    apply_flow(result,ROOT,PREFIX)
    for path,(old,new) in list(result.items()):
        if old:
            original=(source/path).read_bytes().decode()
            new=new.replace('\r\n','\n')
            if '\r\n' in original:new=new.replace('\n','\r\n')
            result[path]=(original,new)
    return result

def main():
    a=argparse.ArgumentParser(description=__doc__);a.add_argument('--source',type=Path,required=True);a.add_argument('--output',type=Path,required=True);args=a.parse_args()
    if args.source.resolve()==args.output.resolve() or args.source.resolve() in args.output.resolve().parents:
        a.error('output must be outside the source checkout')
    units=instrument(args.source);args.output.mkdir(parents=True,exist_ok=True)
    patch=[];manifest={}
    for path,(old,new) in units.items():
        out=args.output/path;out.parent.mkdir(parents=True,exist_ok=True);out.write_text(new,newline='\n')
        patch.extend(difflib.unified_diff(old.splitlines(True),new.splitlines(True),fromfile='a/'+path if old else '/dev/null',tofile='b/'+path))
        manifest[path]={'original_sha256':hashlib.sha256(old.encode()).hexdigest(),'instrumented_sha256':hashlib.sha256(new.encode()).hexdigest()}
    (args.output/'audio-diagnostics.patch').write_text(''.join(patch),newline='\n')
    (args.output/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print(f'Prepared {len(units)} native units in {args.output}')
if __name__=='__main__': main()

