#include "strobe_wire.h"
#include <assert.h>
#include <stdio.h>
int main(void){
    assert(sw_crc((const uint8_t*)"123456789",9)==0x29b1);
    uint8_t p[110]={0},w[128];SWFrame f;SWParser parser={0};
    sw_put32(p,1);sw_put32(p+4,0x87654321);sw_put32(p+8,20);sw_put16(p+12,100);sw_put16(p+14,600);sw_put16(p+16,400);
    assert(sw_settings_valid(p));
    sw_put16(p+16,1);assert(sw_settings_valid(p));sw_put16(p+16,60000);assert(sw_settings_valid(p));
    sw_put16(p+16,0);assert(!sw_settings_valid(p));sw_put16(p+16,60001);assert(!sw_settings_valid(p));sw_put16(p+16,400);
    uint8_t n=sw_encode(SW_SETTINGS,1,100,0x12345678,p,w);
    static const uint8_t golden[34]={0x04,0x35,0x12,0x01,0x02,0x64,0x01,0x01,0x06,0x78,0x56,0x34,0x12,0x01,0x01,0x01,0x06,0x21,0x43,0x65,0x87,0x14,0x01,0x01,0x02,0x64,0x07,0x58,0x02,0x90,0x01,0x8a,0xd7,0x00};
    assert(n==34&&memcmp(w,golden,sizeof golden)==0);
    for(uint8_t i=0;i<n-1;++i)assert(sw_byte(&parser,w[i],i,&f)==SW_NONE);
    assert(sw_byte(&parser,0,n-1,&f)==SW_OK&&f.boot==0x12345678&&memcmp(p,f.p,18)==0);
    for(uint8_t k=0;k<3;++k){
        const uint8_t types[]={SW_SETTINGS,SW_TELEMETRY,SW_DIAG};
        uint8_t type=types[k],len=sw_len(type);
        for(uint8_t pattern=0;pattern<4;++pattern){
            for(uint8_t i=0;i<len;++i)p[i]=pattern==0?0:pattern==1?255:pattern==2?i:(uint8_t)(i%3?i:0);
            n=sw_encode(type,65535,0xffffffffu,1,p,w);
            assert(n==len+16&&sw_decode(w,n-1,&f)==SW_OK&&f.type==type&&memcmp(p,f.p,len)==0);
            w[n-2]^=1;assert(sw_decode(w,n-1,&f)!=SW_OK);
        }
    }
    assert(sw_encode(SW_CONTROL,0,0,0,p,w)==0);
    memset(p,0,sizeof p);assert(!sw_settings_valid(p));assert(sw_telemetry_valid(p));
    sw_put16(p+28,1);assert(!sw_telemetry_valid(p));sw_put16(p+26,1);assert(sw_telemetry_valid(p));
    SWPeer peer={0};uint32_t gaps=0;bool changed;
    f.boot=1;f.seq=65535;f.uptime=0xffffffffu;assert(sw_peer_accept(&peer,&f,&gaps,&changed)&&changed);
    f.seq=0;f.uptime=0;assert(sw_peer_accept(&peer,&f,&gaps,&changed)&&!changed&&!gaps);
    assert(!sw_peer_accept(&peer,&f,&gaps,&changed));
    f.seq=3;assert(sw_peer_accept(&peer,&f,&gaps,&changed)&&gaps==2);
    f.boot=2;f.seq=0;assert(sw_peer_accept(&peer,&f,&gaps,&changed)&&changed);
    sw_loss(&parser);assert(sw_byte(&parser,1,0,&f)==SW_NONE);assert(sw_byte(&parser,0,1,&f)==SW_NONE);
    for(unsigned i=0;i<200;++i)(void)sw_byte(&parser,1,2,&f);
    assert(parser.discard);assert(sw_byte(&parser,0,3,&f)==SW_NONE);
    // Partial packet timeout, delimiter recovery, unknown type and malformed bounds.
    n=sw_encode(SW_SETTINGS,1,100,1,p,w);
    assert(sw_byte(&parser,w[0],10,&f)==SW_NONE);
    assert(sw_byte(&parser,w[1],40,&f)==SW_FRAME_ERROR);
    assert(sw_byte(&parser,0,41,&f)==SW_NONE);
    for(uint8_t i=0;i<n-1;++i)assert(sw_byte(&parser,w[i],42,&f)==SW_NONE);
    assert(sw_byte(&parser,0,43,&f)==SW_OK);
    uint8_t fuzz[127];
    uint32_t rnd=0x12345678u;
    for(unsigned pass=0;pass<10000;++pass){
        for(unsigned i=0;i<sizeof fuzz;++i){rnd=rnd*1664525u+1013904223u;fuzz[i]=(uint8_t)(rnd>>24);}
        (void)sw_decode(fuzz,(uint8_t)(pass%128),&f);
    }
    puts("Shared fixed-layout protocol tests passed");return 0;
}
