/* E05B test-only bidirectional framing and HMI receive verification. */
#ifndef E05B_LINK_H
#define E05B_LINK_H
#define SW_E05_LINK 1
#define SW_E05_TYPES 1
#define SW_E04_FAST_CRC 1
#include "e05_wire.h"
#define LINK_MAGIC 0x35424c4bu
#define LINK_HASH_INIT 2166136261u
#define LINK_PROFILES 5u
enum {LINK_BEGIN=1,LINK_END=2,LINK_READY=3,LINK_REPORT=4};
typedef struct {uint32_t baud,pulses,stride,pairs,drop,probe_hz;} LinkProfile;
static const LinkProfile link_profiles[LINK_PROFILES]={
    {115200,400,0,0,0,10},{1000000,400,50,4,0,100},
    {1000000,600,50,6,0,100},{1000000,600,25,6,1,100},
    {1000000,3,50,3,0,100}
};
static inline uint32_t link_boot(uint32_t id,int reverse){return 0xe05b0000u+id+(reverse?0x100u:0u);}
static inline uint32_t link_hash(uint32_t h,uint8_t type,const uint8_t *p){
    h=(h^type)*16777619u;
    for(unsigned i=0;i<sw_len(type);++i)h=(h^p[i])*16777619u;
    return h;
}
static inline int link_kind(uint8_t t){
    switch(t){case SW_TELEMETRY:case SW_DIAG:return 0;case SW_PULSE:return 1;
        case SW_WAVE:return 2;case SW_CAPTURE:return 3;default:return -1;}
}
static inline void link_marker(uint8_t *p,uint8_t op,uint32_t id){
    const LinkProfile *q=&link_profiles[id];
    memset(p,0,80);sw_put32(p,LINK_MAGIC);p[4]=op;p[5]=(uint8_t)id;
    sw_put32(p+8,q->baud);sw_put32(p+12,q->pulses);sw_put32(p+16,q->stride);
    sw_put32(p+20,q->pairs);sw_put32(p+24,q->drop);sw_put32(p+28,q->probe_hz);
}
static inline int link_marker_valid(const uint8_t *p,uint8_t op,uint32_t id){
    if(id>=LINK_PROFILES||sw_get32(p)!=LINK_MAGIC||p[4]!=op||p[5]!=id||p[7])return 0;
    const LinkProfile *q=&link_profiles[id];
    return sw_get32(p+8)==q->baud&&sw_get32(p+12)==q->pulses&&
        sw_get32(p+16)==q->stride&&sw_get32(p+20)==q->pairs&&
        sw_get32(p+24)==q->drop&&sw_get32(p+28)==q->probe_hz;
}
static inline void link_probe(uint8_t *p,uint32_t id,uint32_t serial){
    sw_put32(p,LINK_MAGIC);sw_put32(p+4,id);sw_put32(p+8,serial);sw_put32(p+12,~serial);
}
static inline int link_probe_valid(const uint8_t *p,uint32_t id,uint32_t serial){
    return sw_get32(p)==LINK_MAGIC&&sw_get32(p+4)==id&&
        sw_get32(p+8)==serial&&sw_get32(p+12)==~serial;
}
typedef struct {
    uint32_t frames[4],bytes,pulses,wave_samples,wave_gaps,capture_samples,captures,hash;
    uint32_t bad_payload,bad_pulse,bad_wave,bad_capture,report_mismatch;
    uint32_t next_wave,cap_offset,cap_id,cap_pulse,cap_anchor,cap_rising,last_rise_pulse,last_rise_anchor;
    uint16_t cap_data[E05_CAP_N][3];
} LinkReceive;
static inline void link_receive_reset(LinkReceive *r){memset(r,0,sizeof *r);r->hash=LINK_HASH_INIT;}
static inline int link_receive_data(LinkReceive *r,const SWFrame *f,uint32_t id){
    int kind=link_kind(f->type);
    if(kind<0){++r->bad_payload;return 0;}
    const uint8_t *p=f->p;const LinkProfile *q=&link_profiles[id];
#ifdef SW_E07_SHADOW
    if(kind==0?(f->type==SW_TELEMETRY&&id?
        (!sw_telemetry_valid(p)||!e05_zero(p+24,84)||p[22]!=0u||
         (!e05_zero(p,24)&&(p[23]&0xc7u)!=0xc7u)):
        (!e05_zero(p,sw_len(f->type)))):(!e05_payload_valid(f->type,p))) 
#else
    if(kind==0?(!e05_zero(p,sw_len(f->type))):(!e05_payload_valid(f->type,p)))
#endif
{
        ++r->bad_payload;return 0;
    }
    ++r->frames[kind];r->bytes+=sw_len(f->type)+16u;r->hash=link_hash(r->hash,f->type,p);
    if(kind==1){
        for(unsigned k=0;k<p[0];++k){
            const uint8_t *v=p+4u+k*E05_PULSE_BYTES;
            if(sw_get32(v)!=r->pulses+1u||r->pulses>=q->pulses)++r->bad_pulse;
            ++r->pulses;
        }
    }else if(kind==2){
        uint32_t s=sw_get32(p),step=sw_get16(p+4),n=p[6];
        if(!q->stride||step!=q->stride||s<r->next_wave||(s-r->next_wave)%step)++r->bad_wave;
        else r->wave_gaps+=(s-r->next_wave)/step;
        r->next_wave=s+n*step;r->wave_samples+=n;
    }else if(kind==3){
        uint32_t cap=sw_get32(p),pulse=sw_get32(p+4),anchor=sw_get32(p+8),off=sw_get16(p+12),n=p[14],rise=p[15];
        if(!r->cap_offset){
            if(off||cap!=r->captures+1u||!pulse||pulse>q->pulses||rise!=(r->captures%2u==0u)){
                ++r->bad_capture;return 0;
            }
            if(rise){r->last_rise_pulse=pulse;r->last_rise_anchor=anchor;}
            else if(pulse!=r->last_rise_pulse||anchor<r->last_rise_anchor){++r->bad_capture;return 0;}
            r->cap_id=cap;r->cap_pulse=pulse;r->cap_anchor=anchor;r->cap_rising=rise;
        }
        if(off!=r->cap_offset||cap!=r->cap_id||pulse!=r->cap_pulse||anchor!=r->cap_anchor||rise!=r->cap_rising){
            ++r->bad_capture;return 0;
        }
        for(unsigned k=0;k<n;++k)for(unsigned c=0;c<3;++c)
            r->cap_data[off+k][c]=sw_get16(p+20u+6u*k+2u*c);
        r->cap_offset+=n;r->capture_samples+=n;
        if(r->cap_offset==E05_CAP_N){++r->captures;r->cap_offset=0;}
    }
    return !(r->bad_payload||r->bad_pulse||r->bad_wave||r->bad_capture);
}
static inline int link_receive_end(LinkReceive *r,const uint8_t *p,uint32_t id){
    const LinkProfile *q=&link_profiles[id];
    uint32_t generated=sw_get32(p+56),lost=sw_get32(p+60);
    if(!link_marker_valid(p,LINK_END,id)||p[6]||sw_get32(p+72)||sw_get32(p+76))++r->report_mismatch;
    for(unsigned k=0;k<4;++k)if(r->frames[k]!=sw_get32(p+32u+4u*k))++r->report_mismatch;
    if(r->bytes!=sw_get32(p+48)||r->pulses!=q->pulses||r->pulses!=sw_get32(p+52)||
        r->capture_samples!=sw_get32(p+64)||r->captures!=2u*q->pairs||r->cap_offset||
        r->capture_samples!=2u*q->pairs*E05_CAP_N||r->frames[3]!=2u*q->pairs*E05_CAP_CHUNKS||
        r->hash!=sw_get32(p+68)||generated<lost||r->wave_samples!=generated-lost||
        ((lost!=0u)!=(q->drop!=0u)))++r->report_mismatch;
    if(q->stride){
        uint32_t seen=r->next_wave/q->stride;
        if(seen>generated)++r->report_mismatch;
        else r->wave_gaps+=generated-seen;
    }else if(generated||lost||r->wave_samples)++r->report_mismatch;
    if(r->wave_gaps!=lost)++r->report_mismatch;
    return !(r->bad_payload||r->bad_pulse||r->bad_wave||r->bad_capture||r->report_mismatch);
}
#endif
