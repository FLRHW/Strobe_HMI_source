#define E06_FIFO_N 4096u
#include "e06_buffer.h"
#include <assert.h>
#include <stdio.h>
static E06Fifo q;
int main(void){
    uint8_t frame[125];memset(frame,0x55,sizeof frame);
    e06_reset(&q);
    /* 32 complete frames survive a USB stall (twice previous capacity). */
    for(unsigned i=0;i<32;++i)assert(e06_offer(&q,frame,sizeof frame));
    assert(e06_used(&q)==4032&&q.peak==4032);
    assert(!e06_offer(&q,frame,sizeof frame));
    assert(q.dropped_frames==1&&q.dropped_bytes==126);
    /* drain wrapped queue in small chunks; verify byte order and delimiter */
    for(unsigned j=0;j<100;++j){
        while(e06_used(&q)>3500u){
            uint32_t n=e06_contiguous(&q);if(n>111)n=111;
            for(uint32_t i=0;i<n;i++)assert(q.buf[(q.tail+i)&(E06_FIFO_N-1)]==((q.accepted_bytes+i)%126==125?0:0x55));
            e06_consume(&q,n);
        }
        assert(e06_offer(&q,frame,sizeof frame));
    }
    while(e06_used(&q)){
        uint32_t n=e06_contiguous(&q);
        for(uint32_t i=0;i<n;i++)assert(q.buf[(q.tail+i)&(E06_FIFO_N-1)]==((q.accepted_bytes+i)%126==125?0:0x55));
        e06_consume(&q,n);
    }
    assert(q.offered_bytes==q.accepted_bytes+q.dropped_bytes);
    e06_reset(&q);assert(!e06_used(&q)&&!q.dropped_frames&&!q.peak&&!q.accepted_bytes);
    q.head=q.tail=UINT32_MAX-10u;assert(e06_offer(&q,frame,sizeof frame)&&e06_used(&q)==126);
    e06_consume(&q,126);assert(!e06_used(&q));
    puts("E28 4 KiB USB FIFO stall, ordering, drop, reset, and wrap PASS");
}
