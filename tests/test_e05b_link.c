#include "e05b_link.h"
#include <assert.h>
#include <stdio.h>
static uint16_t samples[E05_CAP_N][3];
static LinkReceive state;
static uint32_t tx_hash,tx_frames[4],tx_bytes;
static void send(uint8_t type,uint8_t *p){
    uint8_t b[SW_MAX_WIRE];SWFrame f;
    uint8_t n=sw_encode(type,0,0,link_boot(4,0),p,b);
    assert(n==sw_len(type)+16u&&sw_decode(b,n-1u,&f)==SW_OK);
    assert(link_receive_data(&state,&f,4));
    ++tx_frames[link_kind(type)];tx_bytes+=n;tx_hash=link_hash(tx_hash,type,p);
}
int main(void){
    uint8_t p[SW_MAX_PAYLOAD]={0};
    link_receive_reset(&state);tx_hash=LINK_HASH_INIT;
    link_marker(p,LINK_BEGIN,4);
    assert(link_marker_valid(p,LINK_BEGIN,4)&&!link_marker_valid(p,LINK_END,4));
    p[5]=3;assert(!link_marker_valid(p,LINK_BEGIN,4));
    link_probe(p,4,12);assert(link_probe_valid(p,4,12)&&!link_probe_valid(p,4,13));
    memset(p,0,sizeof p);send(SW_TELEMETRY,p);send(SW_DIAG,p);
    p[0]=3;
    for(unsigned k=0;k<3;++k)e05_pulse_put(p+4+32*k,k+1,1000+100*k,10,123,1000,999,998,50,123456);
    send(SW_PULSE,p);
    memset(p,0,sizeof p);p[6]=3;sw_put16(p+4,50);send(SW_WAVE,p);
    memset(p,0,sizeof p);p[6]=2;sw_put16(p+4,50);sw_put32(p,150);send(SW_WAVE,p);
    for(unsigned cap=1;cap<=6;++cap){
        for(unsigned k=0;k<E05_CAP_N;++k)for(unsigned c=0;c<3;++c)
            samples[k][c]=(uint16_t)((cap*11+k*17+c*73)&4095);
        for(unsigned off=0;off<E05_CAP_N;){
            unsigned n=e05_capture_pack(p,cap,(cap+1)/2,1000+100*cap,cap%2,off,samples);
            assert(n);send(SW_CAPTURE,p);off+=n;
        }
        assert(!memcmp(samples,state.cap_data,sizeof samples));
    }
    link_marker(p,LINK_END,4);
    for(unsigned k=0;k<4;++k)sw_put32(p+32+4*k,tx_frames[k]);
    sw_put32(p+48,tx_bytes);sw_put32(p+52,3);sw_put32(p+56,5);
    sw_put32(p+64,6*E05_CAP_N);sw_put32(p+68,tx_hash);
    assert(link_receive_end(&state,p,4)&&state.captures==6&&state.wave_samples==5&&state.pulses==3);
    p[68]^=1;assert(!link_receive_end(&state,p,4));
    /* Intentional waveform holes include leading, interior and trailing gaps. */
    link_receive_reset(&state);SWFrame f={.type=SW_WAVE};
    sw_put16(f.p+4,25);f.p[6]=2;sw_put32(f.p,25);
    assert(link_receive_data(&state,&f,3)&&state.wave_gaps==1u);
    sw_put32(f.p,100);assert(link_receive_data(&state,&f,3)&&state.wave_gaps==2u);
    sw_put32(f.p,75);assert(!link_receive_data(&state,&f,3)&&state.bad_wave);
    /* Missing first chunk is rejected before writing reassembly buffer. */
    link_receive_reset(&state);memset(&f,0,sizeof f);f.type=SW_CAPTURE;
    assert(e05_capture_pack(f.p,1,1,1000,1,15,samples));
    assert(!link_receive_data(&state,&f,3)&&state.bad_capture);
    puts("E05B marker/probe, on-wire digest, waveform gaps and capture reassembly PASS");
    return 0;
}
