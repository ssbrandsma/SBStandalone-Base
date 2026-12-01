/* Collector retention independent of HTTP polling. */
#include "../../native/sbwebserver/src/audio_diagnostics.c"
#include <assert.h>
int main(void) {
 unsigned i;uint64_t last=0;
 d.capacity=3;d.ring=calloc(d.capacity,sizeof *d.ring);assert(d.ring);
 for(i=0;i<10;i++) {collect();assert(d.count<=3);assert(d.next==(i+1)%3);}
 assert(d.count==3);
 for(i=0;i<3;i++){Sample *s=&d.ring[(d.next+i)%3];assert(s->time_ms>=last);last=s->time_ms;}
 free(d.ring);return 0;
}
