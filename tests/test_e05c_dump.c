#include "e05c_results.h"
#include <assert.h>
#include <stdio.h>
static MainDump source,dest;
static void frame(SWFrame *f,uint8_t *p,uint32_t boot){
    uint8_t b[SW_MAX_WIRE];uint8_t n=sw_encode(SW_LINK_DUMP,0,0,boot,p,b);
    assert(n==DUMP_PAYLOAD+16u);assert(sw_decode(b,n-1u,f)==SW_OK);
    b[n-2]^=1;SWFrame bad;
    assert(sw_decode(b,n-1u,&bad)!=SW_OK);
}
int main(void){
    uint8_t p[DUMP_PAYLOAD];SWFrame f;DumpRx r={0};
    uint8_t *a=(uint8_t *)&source,*b=(uint8_t *)&dest;uint32_t hash=LINK_HASH_INIT;
    for(unsigned k=0;k<sizeof source;++k){a[k]=(uint8_t)(k*29u+(k>>5));hash=dump_hash_step(hash,a[k]);}
    dump_packet(p,D_SYNC,0,0,0);frame(&f,p,DUMP_FORWARD);
    assert(dump_simple(&f,DUMP_FORWARD,D_SYNC,0,0,0)&&!dump_simple(&f,DUMP_REVERSE,D_SYNC,0,0,0));
    dump_packet(p,D_START,0,sizeof source,hash);frame(&f,p,DUMP_FORWARD);
    assert(dump_accept(&r,b,&f)==D_ACK&&dump_accept(&r,b,&f)==D_ACK&&r.offset==0);
    dump_packet(p,D_DATA,DUMP_CHUNK,DUMP_CHUNK,hash);memcpy(p+20,a+DUMP_CHUNK,DUMP_CHUNK);
    frame(&f,p,DUMP_FORWARD);assert(!dump_accept(&r,b,&f)&&r.offset==0);
    for(uint32_t off=0;off<sizeof source;){
        uint32_t n=sizeof source-off;if(n>DUMP_CHUNK)n=DUMP_CHUNK;
        dump_packet(p,D_DATA,off,n,hash);memcpy(p+20,a+off,n);frame(&f,p,DUMP_FORWARD);
        assert(dump_accept(&r,b,&f)==D_ACK);off+=n;
        assert(r.offset==off&&dump_accept(&r,b,&f)==D_ACK&&r.offset==off);
    }
    assert(!memcmp(a,b,sizeof source)&&r.hash==hash&&!r.done);
    dump_packet(p,D_END,sizeof source,0,hash^1u);frame(&f,p,DUMP_FORWARD);
    assert(!dump_accept(&r,b,&f)&&!r.done);
    dump_packet(p,D_END,sizeof source,0,hash);frame(&f,p,DUMP_FORWARD);
    assert(dump_accept(&r,b,&f)==D_DONE&&r.done&&dump_accept(&r,b,&f)==D_DONE);
    assert(r.errors==2u);
    puts("E05C diagnostic framing, sync, ordered dump, duplicates, hash and CRC PASS");return 0;
}
