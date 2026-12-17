/* E09 single continuous, physically disabled bench session. */
#ifndef E09_LIVE_H
#define E09_LIVE_H
#include "e05c_results.h"
#define E09_MAIN_VERSION 8u
#define E09_HMI_VERSION 6u
#define E09_MAGIC 0x394c4956u
#define E09_MAIN_BOOT 0xe0900001u
#define E09_HMI_BOOT 0xe0900101u
#define E09_USB_BOOT 0xe0900201u
#define E09_USB_MAGIC 0x39304d48u
#define E09_BAUD 1000000u
#define E09_WAVE_HZ 10000u
#define E09_RX_HZ 20u
#define E09_CAPTURE_HZ 2u
#define E09_RUN_MS 24000u
enum { E09_WAIT=0,E09_DUMMY=1,E09_STOPPED=2,E09_FAULT=3 };
typedef struct {
    uint32_t requests,accepted,commits,changes,superseded,rejected,heartbeats;
    uint32_t width_checked,period_checked,width_bad,period_bad,arr_bad;
    uint32_t max_width_error,max_period_error,last_id,stage_bad;
} E09Apply;
typedef struct {
    uint32_t version,done,fatal,state,sync_attempts,sync_ok,physical_pin_low,session_ms;
    Result result;WorkStats work;E09Apply apply;
    uint32_t configured[4],pending_id,reserved;
} E09Report;
_Static_assert(sizeof(E09Report)==680u&&offsetof(E09Report,apply)==592u,"E09 report ABI");
static inline void e09_marker(uint8_t *p,uint8_t op){
    memset(p,0,80);sw_put32(p,E09_MAGIC);p[4]=op;
    sw_put32(p+8,E09_BAUD);sw_put32(p+12,E09_RUN_MS);
    sw_put32(p+16,SYNC_RATE/E09_WAVE_HZ);sw_put32(p+20,E09_CAPTURE_HZ);sw_put32(p+28,E09_RX_HZ);
}
static inline int e09_marker_valid(const uint8_t *p,uint8_t op){
    uint8_t q[80];e09_marker(q,op);
    return !memcmp(q,p,6)&&!p[7]&&!memcmp(q+8,p+8,24);
}
/* Variable pulse/capture counts are checked against END, not a fixture. */
static inline int e09_data(LinkReceive *r,const SWFrame *f){
    int kind=link_kind(f->type);const uint8_t *p=f->p;
    if(kind<0){++r->bad_payload;return 0;}
    if(kind==0?(f->type==SW_TELEMETRY?
        (!sw_telemetry_valid(p)||!e05_zero(p+24,84)||p[22]!=0u||
         (!e05_zero(p,24)&&(p[23]&0xc7u)!=0xc7u)):!e05_zero(p,sw_len(f->type))):!e05_payload_valid(f->type,p)){
        ++r->bad_payload;return 0;
    }
    ++r->frames[kind];r->bytes+=sw_len(f->type)+16u;r->hash=link_hash(r->hash,f->type,p);
    if(kind==1){
        for(unsigned k=0;k<p[0];++k){
            const uint8_t *v=p+4u+k*E05_PULSE_BYTES;
            if(sw_get32(v)!=r->pulses+1u)++r->bad_pulse;
            ++r->pulses;
        }
    }else if(kind==2){
        uint32_t s=sw_get32(p),step=sw_get16(p+4),n=p[6];
        if(step!=SYNC_RATE/E09_WAVE_HZ||s<r->next_wave||(s-r->next_wave)%step)++r->bad_wave;
        else r->wave_gaps+=(s-r->next_wave)/step;
        r->next_wave=s+n*step;r->wave_samples+=n;
    }else if(kind==3){
        uint32_t cap=sw_get32(p),pulse=sw_get32(p+4),anchor=sw_get32(p+8),off=sw_get16(p+12),n=p[14],rise=p[15];
        if(!r->cap_offset){
            if(off||cap!=r->captures+1u||!pulse||rise!=(r->captures%2u==0u)){
                ++r->bad_capture;return 0;
            }
            if(rise){r->last_rise_pulse=pulse;r->last_rise_anchor=anchor;}
            else if(pulse!=r->last_rise_pulse||anchor<r->last_rise_anchor){++r->bad_capture;return 0;}
            r->cap_id=cap;r->cap_pulse=pulse;r->cap_anchor=anchor;r->cap_rising=rise;
        }
        if(off!=r->cap_offset||cap!=r->cap_id||pulse!=r->cap_pulse||anchor!=r->cap_anchor||rise!=r->cap_rising){
            ++r->bad_capture;return 0;
        }
        r->cap_offset+=n;r->capture_samples+=n;
        if(r->cap_offset==E05_CAP_N){++r->captures;r->cap_offset=0;}
    }
    return !(r->bad_payload||r->bad_pulse||r->bad_wave||r->bad_capture);
}
static inline int e09_end(LinkReceive *r,const uint8_t *p){
    uint32_t generated=sw_get32(p+56),lost=sw_get32(p+60);
    if(!e09_marker_valid(p,LINK_END)||p[6]||sw_get32(p+72)||sw_get32(p+76))++r->report_mismatch;
    for(unsigned k=0;k<4;++k)if(r->frames[k]!=sw_get32(p+32+4u*k))++r->report_mismatch;
    if(r->bytes!=sw_get32(p+48)||r->pulses!=sw_get32(p+52)||r->capture_samples!=sw_get32(p+64)||
       r->captures%2u||r->cap_offset||r->capture_samples!=r->captures*E05_CAP_N||
       r->frames[3]!=r->captures*E05_CAP_CHUNKS||r->last_rise_pulse>r->pulses||
       r->hash!=sw_get32(p+68)||generated<lost||r->wave_samples!=generated-lost||lost)++r->report_mismatch;
    if(r->next_wave/(SYNC_RATE/E09_WAVE_HZ)>generated)++r->report_mismatch;
    else r->wave_gaps+=generated-r->next_wave/(SYNC_RATE/E09_WAVE_HZ);
    if(r->wave_gaps!=lost)++r->report_mismatch;
    return !(r->bad_payload||r->bad_pulse||r->bad_wave||r->bad_capture||r->report_mismatch);
}
#endif
