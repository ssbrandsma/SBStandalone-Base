#include "protocol.h"
#include <assert.h>
int main(void){
    unsigned char p[WP1_DATA+8],numbers[4];unsigned type;size_t n;
    size_t size=wp1_packet(p,WP1_INPUT,"abc",3);
    assert(size==11&&wp1_parse(p,size,&type,&n)&&type==WP1_INPUT&&n==3);
    assert(!wp1_parse(p,size-1,&type,&n));
    p[0]='X';assert(!wp1_parse(p,size,&type,&n));p[0]='S';
    p[5]=1;assert(!wp1_parse(p,size,&type,&n));p[5]=0;
    p[6]=255;p[7]=255;assert(!wp1_parse(p,size,&type,&n));
    wp1_u32(numbers,0x10203040u);assert(wp1_get32(numbers)==0x10203040u);
    size=wp1_packet(p,WP1_CLOSE,NULL,0);assert(wp1_parse(p,size,&type,&n)&&!n);
    return 0;
}
