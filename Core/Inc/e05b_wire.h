#ifndef E05B_WIRE_H
#define E05B_WIRE_H
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
enum { SW_SETTINGS=0x35, SW_TELEMETRY=0x36, SW_DIAG=0x33, SW_CONTROL=0x34,
       SW_PULSE=0x37, SW_WAVE=0x38, SW_CAPTURE=0x39, SW_LINK_MARK=0x3a, SW_LINK_PROBE=0x3b, SW_LINK_DUMP=0x3c,
       SW_CAP_MIN=1, SW_CAP_MAX=60000, SW_CAP_DEFAULT=400,
       SW_HEADER=12, SW_MAX_PAYLOAD=110, SW_MAX_RAW=124, SW_MAX_WIRE=128 };
enum { SW_NONE=0, SW_OK, SW_FRAME_ERROR, SW_CRC_ERROR, SW_TYPE_ERROR };
typedef struct { uint8_t type; uint16_t seq; uint32_t uptime,boot; uint8_t p[SW_MAX_PAYLOAD]; } SWFrame;
typedef struct { uint8_t data[SW_MAX_WIRE-1]; uint8_t n; bool discard; uint16_t last; } SWParser;
typedef struct { uint32_t boot,uptime; uint16_t seq; bool seen; } SWPeer;
static inline uint16_t sw_get16(const uint8_t *p){return (uint16_t)(p[0]|((uint16_t)p[1]<<8));}
static inline uint32_t sw_get32(const uint8_t *p){return (uint32_t)sw_get16(p)|((uint32_t)sw_get16(p+2)<<16);}
static inline void sw_put16(uint8_t *p,uint16_t x){p[0]=(uint8_t)x;p[1]=(uint8_t)(x>>8);}
static inline void sw_put32(uint8_t *p,uint32_t x){sw_put16(p,(uint16_t)x);sw_put16(p+2,(uint16_t)(x>>16));}
static inline uint8_t sw_len(uint8_t type){
    switch(type){
#ifdef SW_E10
        case SW_CONTROL:return 64;
#endif
        case SW_SETTINGS:return 18;case SW_TELEMETRY:return 110;case SW_DIAG:return 40;
#ifdef SW_E05_TYPES
        case SW_PULSE:return 100;case SW_WAVE:return 104;case SW_CAPTURE:return 110;
        case SW_LINK_MARK:return 80;case SW_LINK_PROBE:return 16;case SW_LINK_DUMP:return 104;
#endif
        default:return 0;}
}
/* Optional experiment-only arithmetic CRC-CCITT-FALSE byte step.
 * Same initial value, polynomial and byte order as the original loop.
 * Default path remains unchanged; E04B tests all state/byte combinations. */
#ifdef SW_E04_FAST_CRC
static inline uint16_t sw_crc_fast_step(uint16_t c,uint8_t b){
    uint32_t x=(uint32_t)(c>>8)^b;
    x^=x>>4;
    return (uint16_t)(((uint32_t)c<<8)^(x<<12)^(x<<5)^x);
}
#endif
static inline uint16_t sw_crc(const uint8_t *p,uint8_t n){
    uint16_t c=0xffffu;
#ifdef SW_E04_FAST_CRC
    for(uint8_t i=0;i<n;++i)c=sw_crc_fast_step(c,p[i]);
#else
    for(uint8_t i=0;i<n;++i){c^=(uint16_t)p[i]<<8;for(uint8_t j=0;j<8;++j)c=(uint16_t)((c&0x8000u)?((uint32_t)c<<1)^0x1021u:(uint32_t)c<<1);}
#endif
    return c;
}
static inline uint8_t sw_encode(uint8_t type,uint16_t seq,uint32_t uptime,uint32_t boot,const uint8_t *p,uint8_t out[SW_MAX_WIRE]){
    uint8_t len=sw_len(type),raw[SW_MAX_RAW];
    if(!len)return 0;
    raw[0]=type;raw[1]=len;sw_put16(raw+2,seq);sw_put32(raw+4,uptime);sw_put32(raw+8,boot);
    memcpy(raw+SW_HEADER,p,len);uint8_t n=(uint8_t)(SW_HEADER+len);
    sw_put16(raw+n,sw_crc(raw,n));n+=2;
    uint8_t at=1,code_at=0,code=1;
    for(uint8_t i=0;i<n;++i){
        if(raw[i]==0){out[code_at]=code;code_at=at++;code=1;}
        else{out[at++]=raw[i];++code;}
    }
    out[code_at]=code;out[at++]=0;return at;
}
static inline uint8_t sw_decode(const uint8_t *encoded,uint8_t n,SWFrame *f){
    uint8_t raw[SW_MAX_RAW],i=0,k=0;
    if(n>=SW_MAX_WIRE)return SW_FRAME_ERROR;
    while(i<n){
        uint8_t code=encoded[i++];if(!code||(unsigned)(code-1u)>(unsigned)(n-i))return SW_FRAME_ERROR;
        for(uint8_t j=1;j<code;++j){if(k>=sizeof raw||!encoded[i])return SW_FRAME_ERROR;raw[k++]=encoded[i++];}
        if(i<n&&code!=255u){if(k>=sizeof raw)return SW_FRAME_ERROR;raw[k++]=0;}
    }
    if(k<SW_HEADER+2)return SW_FRAME_ERROR;
    if(sw_crc(raw,k-2u)!=sw_get16(raw+k-2u))return SW_CRC_ERROR;
    uint8_t len=sw_len(raw[0]);
    if(!len||raw[1]!=len||k!=SW_HEADER+len+2u)return SW_TYPE_ERROR;
    f->type=raw[0];f->seq=sw_get16(raw+2);f->uptime=sw_get32(raw+4);f->boot=sw_get32(raw+8);memcpy(f->p,raw+SW_HEADER,len);
    return SW_OK;
}
static inline void sw_loss(SWParser *s){s->n=0;s->discard=true;}
static inline uint8_t sw_byte(SWParser *s,uint8_t byte,uint16_t now,SWFrame *f){
    bool gap=s->n&&(uint16_t)(now-s->last)>25u;
    if(gap)sw_loss(s);
    s->last=now;
    if(!byte){
        uint8_t result=s->discard?SW_NONE:s->n?sw_decode(s->data,s->n,f):SW_NONE;
        s->n=0;s->discard=false;return gap?SW_FRAME_ERROR:result;
    }
    if(s->discard)return gap?SW_FRAME_ERROR:SW_NONE;
    if(s->n>=sizeof s->data){sw_loss(s);return SW_FRAME_ERROR;}
    s->data[s->n++]=byte;return SW_NONE;
}
static inline bool sw_peer_accept(SWPeer *p,const SWFrame *f,uint32_t *gaps,bool *changed){
    *changed=!p->seen||p->boot!=f->boot;
    if(!*changed){
        uint16_t d=(uint16_t)(f->seq-p->seq);
        if(!d||d>=32768u||(uint32_t)(f->uptime-p->uptime)>=0x80000000u)return false;
        *gaps+=d-1u;
    }
    p->seen=true;p->boot=f->boot;p->seq=f->seq;p->uptime=f->uptime;return true;
}
static inline bool sw_cap_valid(uint32_t c){return c>=SW_CAP_MIN&&c<=SW_CAP_MAX;}
static inline bool sw_settings_valid(const uint8_t *p){
    uint32_t w=sw_get32(p+8);uint16_t f=sw_get16(p+12),v=sw_get16(p+14);
    return sw_get32(p)!=0&&w>=10&&w<=800000&&f>=5&&f<=20000&&v>=400&&v<=1000&&sw_cap_valid(sw_get16(p+16));
}
static inline bool sw_telemetry_valid(const uint8_t *p){
    uint16_t v=sw_get16(p+26),s=sw_get16(p+28),e=sw_get16(p+30);
    return !((v|s|e)&0xe000u)&&!(s&~v)&&!(e&~v)&&
        (!(p[23]&64u)||sw_cap_valid(sw_get16(p+108)))&&
        (!(p[23]&128u)||(p[23]&64u));
}
#endif
