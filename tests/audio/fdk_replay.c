/* Desktop replay: same FDK configuration and Fill/Decode/conceal ordering as SqueezePlay. */
#include <aacdecoder_lib.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
int main(int argc,char **argv){
 if(argc<3){fprintf(stderr,"usage: fdk_replay input block_bytes [ring_bytes] [initial_rptr]\n");return 2;}
 unsigned block=strtoul(argv[2],0,10),ring=argc>3?strtoul(argv[3],0,10):0,pos=argc>4?strtoul(argv[4],0,10):0;
 if(!block||block>65536||ring&&pos>=ring)return 2;
 FILE *f=fopen(argv[1],"rb");if(!f)return 3;UCHAR *buffer=malloc(block);INT_PCM pcm[8192];HANDLE_AACDECODER decoder=aacDecoder_Open(TT_MP4_ADTS,1);if(!decoder)return 4;
 aacDecoder_SetParam(decoder,AAC_CONCEAL_METHOD,0);aacDecoder_SetParam(decoder,AAC_PCM_MAX_OUTPUT_CHANNELS,2);
 unsigned size=0,valid=0,errors[65536]={0},concealed=0,frames=0,idle=0;uint64_t read_bytes=0,accepted=0;
 for(unsigned iteration=0;iteration<2000000;iteration++){
  if(!valid){unsigned amount=block;if(ring&&amount>ring-pos)amount=ring-pos;size=fread(buffer,1,amount,f);valid=size;read_bytes+=size;if(ring)pos=(pos+size)%ring;}
  if(!size)break;UCHAR *ptr=buffer;unsigned before=valid;AAC_DECODER_ERROR error=aacDecoder_Fill(decoder,&ptr,&size,&valid);accepted+=before-valid;if(error){errors[(unsigned)error&65535]++;break;}
  error=aacDecoder_DecodeFrame(decoder,pcm,8192,0);
  if(error!=AAC_DEC_OK)errors[(unsigned)error&65535]++;
  if(error==AAC_DEC_NOT_ENOUGH_BITS||error==AAC_DEC_TRANSPORT_SYNC_ERROR){if(valid==before&&++idle>10000)break;continue;}
  idle=0;if(IS_DECODE_ERROR(error)){concealed++;error=aacDecoder_DecodeFrame(decoder,pcm,8192,AACDEC_CONCEAL);}
  if(error!=AAC_DEC_OK)break;CStreamInfo *info=aacDecoder_GetStreamInfo(decoder);if(info->frameSize)frames++;
 }
 printf("{\"input_bytes\":%llu,\"accepted_bytes\":%llu,\"remaining_bytes_valid\":%u,\"frames\":%u,\"concealment_calls\":%u,\"block_bytes\":%u,\"ring_bytes\":%u,\"errors\":{",(unsigned long long)read_bytes,(unsigned long long)accepted,valid,frames,concealed,block,ring);
 unsigned count=0;for(unsigned i=0;i<65536;i++)if(errors[i])printf("%s\"0x%04X\":%u",count++?",":"",i,errors[i]);puts("},\"eof_tail_drain_asserted\":false}");
 aacDecoder_Close(decoder);fclose(f);free(buffer);return 0;
}
