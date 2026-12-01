/* Exercises the actual firmware FIFO and ICY filter with controlled input. */
#include SB_STREAM_SOURCE
#include <assert.h>
static struct log_category category={NULL,LOG_PRIORITY_ERROR};
LOG_CATEGORY *log_audio_decode=&category,*log_audio_codec=&category,*log_audio_output=&category;
u32_t current_decoder_state=0;
void log_category_vlog(struct log_category *c,enum log_priority priority,const char *format,va_list args){(void)c;(void)priority;(void)format;(void)args;}
void decode_queue_metadata(enum metadata_type type,u8_t *metadata,size_t n){(void)type;(void)metadata;(void)n;}
int main(int argc,char **argv){FILE *input,*output;unsigned block;int eof=0;unsigned char result[4096];unsigned loops=0;size_t total=0;
 if(argc!=6)return 2;input=fopen(argv[1],"rb");output=fopen(argv[2],"wb");if(!input||!output)return 3;block=strtoul(argv[3],0,10);if(!block||block>65536)return 4;
 fifo_init(&streambuf_fifo,STREAMBUF_SIZE,FALSE);streambuf_fifo.rptr=streambuf_fifo.wptr=strtoul(argv[4],0,10)%STREAMBUF_SIZE;icy_meta_interval=strtoul(argv[5],0,10);icy_meta_remaining=icy_meta_interval;streambuf_streaming=TRUE;
 while(loops++<4000000){size_t free_bytes,amount,n;fifo_lock(&streambuf_fifo);free_bytes=fifo_bytes_free(&streambuf_fifo);amount=fifo_bytes_until_wptr_wrap(&streambuf_fifo);if(amount>free_bytes)amount=free_bytes;if(amount>block)amount=block;
  if(!eof&&amount){n=fread(streambuf_buf+streambuf_fifo.wptr,1,amount,input);fifo_wptr_incby(&streambuf_fifo,n);if(!n)eof=1;}
  n=icy_meta_interval ? streambuf_icy_filter(result,0,sizeof result,NULL) : streambuf_fast_read(result,0,sizeof result,NULL);fifo_unlock(&streambuf_fifo);if(n){fwrite(result,1,n,output);total+=n;}else if(eof)break;
 }
 fclose(input);fclose(output);fifo_lock(&streambuf_fifo);printf("{\"output_bytes\":%lu,\"iterations\":%u,\"remaining_fifo_bytes\":%lu}\n",(unsigned long)total,loops,(unsigned long)fifo_bytes_used(&streambuf_fifo));return loops>=4000000?5:0;
}
