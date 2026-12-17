#include "e06_buffer.h"
#include <assert.h>
#include <stdio.h>
static E06Fifo q;
static MainDump src;
static E06MainSummary out;
int main(void){
    uint8_t wire[125];memset(wire,0x55,sizeof wire);
    for(unsigned i=0;i<16;++i)assert(e06_offer(&q,wire,sizeof wire));
    assert(e06_used(&q)==2016u&&!e06_offer(&q,wire,sizeof wire)&&q.dropped_frames==1u);
    e06_consume(&q,2000);assert(e06_offer(&q,wire,sizeof wire)&&e06_contiguous(&q)==48u);
    e06_consume(&q,48);assert(e06_contiguous(&q)==94u);e06_consume(&q,94);
    assert(!e06_used(&q)&&q.offered_bytes-q.dropped_bytes==q.accepted_bytes);
    E06Dump d={0};SWFrame f={.type=SW_LINK_DUMP,.boot=DUMP_FORWARD};uint8_t *raw=(uint8_t *)&src;
    uint32_t hash=LINK_HASH_INIT,wh=LINK_HASH_INIT,eh[2]={LINK_HASH_INIT,LINK_HASH_INIT};
    for(unsigned i=0;i<sizeof src;++i){raw[i]=(uint8_t)(i*31u+(i>>4));hash=dump_hash_step(hash,raw[i]);
        if(i>=offsetof(MainDump,windows)&&i<offsetof(MainDump,anchor))wh=dump_hash_step(wh,raw[i]);
        if(i>=offsetof(MainDump,example)&&i<offsetof(MainDump,apply)){unsigned j=(i-offsetof(MainDump,example))/sizeof src.example[0];eh[j]=dump_hash_step(eh[j],raw[i]);}}
    dump_packet(f.p,D_START,0,sizeof src,hash);assert(e06_dump_accept(&d,&out,&f)==D_ACK);
    assert(e06_dump_accept(&d,&out,&f)==D_ACK);
    for(uint32_t off=0;off<sizeof src;){uint32_t n=sizeof src-off;if(n>DUMP_CHUNK)n=DUMP_CHUNK;
        dump_packet(f.p,D_DATA,off,n,hash);memcpy(f.p+20,raw+off,n);
        assert(e06_dump_accept(&d,&out,&f)==D_ACK&&e06_dump_accept(&d,&out,&f)==D_ACK);off+=n;}
    dump_packet(f.p,D_END,sizeof src,0,hash^1u);assert(!e06_dump_accept(&d,&out,&f)&&!d.r.done);
    dump_packet(f.p,D_END,sizeof src,0,hash);assert(e06_dump_accept(&d,&out,&f)==D_DONE&&d.r.done);
    assert(!memcmp(&out,&src,offsetof(MainDump,windows))&&!memcmp(out.anchor,src.anchor,sizeof src.anchor));
    assert(!memcmp(out.apply,src.apply,sizeof src.apply));
    assert(d.r.hash==hash&&d.windows_hash==wh&&d.example_hash[0]==eh[0]&&d.example_hash[1]==eh[1]);
    puts("E06 FIFO wrap/drop/accounting and compact/full-digest result transfer PASS");return 0;
}
