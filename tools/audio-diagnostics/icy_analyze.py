#!/usr/bin/env python3
"""Correlate actual replay errors with captured ICY positions and ADTS frames."""
import argparse,bisect,json,pathlib,statistics,hashlib

def stats(values):
 return {'count':len(values),'mean':statistics.mean(values),'median':statistics.median(values),'minimum':min(values),'maximum':max(values)} if values else None

def analyze(capture,decoder,destination):
 d=json.loads((capture/'capture.json').read_text());audio=(capture/'audio.aac').read_bytes();body=(capture/'body.bin').read_bytes();frames=[];at=0;elapsed=0
 rates=[96000,88200,64000,48000,44100,32000,24000,22050,16000,12000,11025,8000,7350]
 while at+7<=len(audio):
  assert audio[at]==255 and audio[at+1]&0xf6==0xf0,('non-ADTS bytes in stripped stream',at)
  size=((audio[at+3]&3)<<11)|(audio[at+4]<<3)|(audio[at+5]>>5);assert size>=7
  if at+size>len(audio):break
  rate=rates[(audio[at+2]>>2)&15];samples=1024*((audio[at+6]&3)+1)
  frames.append({'start':at,'end':at+size,'start_ms':elapsed,'duration_ms':samples*1000/rate});elapsed+=samples*1000/rate;at+=size
 blocks=d['metadata_blocks'];offsets=[b['body_offset'] for b in blocks];audio_starts=[f['start'] for f in frames]
 # Verify captured HTTP wire was not chunked, and the decoded body matches it.
 wire=(capture/'hop-0.wire').read_bytes();headers,separator,wire_body=wire.partition(b'\r\n\r\n');assert separator and wire_body==body
 assert not d['hops'][0]['http_client_dechunks']
 annotated=[]
 for b in blocks:
  i=bisect.bisect_right(audio_starts,b['audio_offset'])-1;f=frames[min(i,len(frames)-1)]
  annotated.append({k:b[k] for k in ['body_offset','audio_offset','length_byte','metadata_bytes','complete']}|{'adts_frame_start':f['start'],'adts_frame_end':f['end'],'adts_frame_start_ms':f['start_ms']})
 events=[json.loads(line) for line in (decoder/'direct_upstream_raw-4096-0-0.events.jsonl').read_text().splitlines()];correlation=[]
 for e in events:
  i=bisect.bisect_right(offsets,e['fdk_total_bytes'])-1;assert i>=0
  b=annotated[i];distance=e['fdk_total_bytes']-b['body_offset'];assert distance<2048,(e,b)
  correlation.append(e|{'metadata_index':i,'metadata_body_offset':b['body_offset'],'metadata_audio_offset':b['audio_offset'],'bytes_after_metadata_length_byte_at_fdk_report':distance,'metadata_adts_frame_start_ms':b['adts_frame_start_ms']})
 sync=[e for e in correlation if e['error']==0x1001];corrupt=[e for e in correlation if 0x4000<=e['error']<=0x4fff];assert sync and len(sync)==len(corrupt)
 assert [e['metadata_index'] for e in sync]==list(range(len(sync)));assert [e['metadata_index'] for e in corrupt]==list(range(len(corrupt)))
 delta=[b['metadata_adts_frame_start_ms']-a['metadata_adts_frame_start_ms'] for a,b in zip(sync,sync[1:])];pcm_delta=[(b['pcm_frames_before']-a['pcm_frames_before'])*1000/48000 for a,b in zip(sync,sync[1:])]
 # Map to supplied byte cadence, not offline execution wall time.
 result={'scope':'Captured byte offsets and actual FDK numTotalBytes error positions. ADTS frame media times are derived from parsed headers, not device wall-clock event measurements. FDK reports a consumed-byte position, not the exact offending byte.','captured_body_bytes':len(body),'stripped_audio_bytes':len(audio),'icy_metaint':d['icy_metaint'],'metadata_blocks':len(blocks),'metadata_plus_length_bytes':len(body)-len(audio),'complete_adts_frames':len(frames),'complete_adts_bytes':at,'incomplete_final_adts_bytes':len(audio)-at,'complete_adts_duration_ms':elapsed,'complete_adts_mean_bitrate_bps':at*8/(elapsed/1000),'unmodified_live_http_wire_body_equals_capture':True,'live_chunked_transfer':False,'sync_errors':len(sync),'corrupt_warnings':len(corrupt),'sync_metadata_indices':[e['metadata_index'] for e in sync],'sync_byte_distance_after_metadata':stats([e['bytes_after_metadata_length_byte_at_fdk_report'] for e in sync]),'sync_cadence_encoded_adts_frame_ms':stats(delta),'sync_cadence_decoded_pcm_timeline_ms':stats(pcm_delta),'nominal_320kbps_interval_ms':16384*8/320000*1000,'supplied_measured_321_06kbps_interval_ms':16384*8/321060*1000,'unprocessed_final_metadata_blocks':len(blocks)-len(sync),'eof_limitation':'Native callback stops on finite EOF without draining every FDK-buffered access unit. The last metadata boundary has no observed decoded error in this 4096-byte profile; it is not evidence that the final metadata is harmless.','metadata_boundaries':annotated,'error_correlations':correlation}
 destination.mkdir(parents=True,exist_ok=True);(destination/'byte-offset-analysis.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps({k:v for k,v in result.items() if k not in ['metadata_boundaries','error_correlations','sync_metadata_indices']},indent=2))
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--capture',type=pathlib.Path,required=True);p.add_argument('--decoder',type=pathlib.Path,required=True);p.add_argument('--output',type=pathlib.Path,required=True);a=p.parse_args();analyze(a.capture,a.decoder,a.output)
