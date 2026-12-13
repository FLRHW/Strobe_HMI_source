#ifndef STROBE_REQUEST_H
#define STROBE_REQUEST_H
#include "strobe_wire.h"
enum { SR_DROP, SR_REJECT, SR_HEARTBEAT, SR_STAGE };
typedef struct {
    uint32_t peer, last, pending, configured_id, result_boot, result_id;
    uint32_t original[4], configured[4];
    bool cap_accepted;
    uint8_t result, limited;
} SWRequest;
#define SW_REQUEST_INITIAL { .configured={20u,100u,600u,SW_CAP_DEFAULT}}
/* Pure transaction logic. Only SR_STAGE permits the caller to stage hardware.
 * configured[] is software configuration, not measured physical output. */
static inline uint8_t sw_request(SWRequest *r,uint32_t local_boot,const SWFrame *f){
    const uint8_t *p=f->p;
    if(f->type!=SW_SETTINGS||!local_boot||!f->boot||sw_get32(p+4)!=local_boot)return SR_DROP;
    uint32_t id=sw_get32(p),tuple[4]={sw_get32(p+8),sw_get16(p+12),sw_get16(p+14),sw_get16(p+16)};
    r->result_boot=f->boot;r->result_id=id;
    if(!sw_settings_valid(p)){r->result=4;return SR_REJECT;}
    if(r->peer==f->boot&&r->last){
        if(id==r->last){
            if(memcmp(r->original,tuple,sizeof tuple)){r->result=6;return SR_REJECT;}
            r->result=r->pending==id?1u:r->configured_id==id?(r->limited?3u:2u):7u;
            return SR_HEARTBEAT;
        }
        if((uint32_t)(id-r->last)>=0x80000000u){r->result=6;return SR_REJECT;}
    }
    if(r->peer!=f->boot){r->peer=f->boot;r->configured_id=0;}
    r->last=id;r->pending=id;r->result=1;
    memcpy(r->original,tuple,sizeof tuple);return SR_STAGE;
}
static inline void sw_request_configured(SWRequest *r,const uint32_t tuple[4]){
    if(!r->pending)return;
    memcpy(r->configured,tuple,sizeof r->configured);
    r->cap_accepted=true;
    r->configured_id=r->pending;r->pending=0;
    r->limited=tuple[0]!=r->original[0]?1u:0u;
    if(r->result_boot==r->peer&&r->result_id==r->configured_id&&r->result==1)
        r->result=r->limited?3u:2u;
}
static inline void sw_request_report(const SWRequest *r,uint8_t *p){
    sw_put32(p,r->result_boot);sw_put32(p+4,r->result_id);
    sw_put32(p+8,r->result_boot==r->peer?r->configured_id:0u);
    sw_put32(p+12,r->configured[0]);sw_put16(p+16,(uint16_t)r->configured[1]);
    sw_put16(p+18,(uint16_t)r->configured[2]);p[20]=r->result;p[21]=r->limited;
    sw_put16(p+108,(uint16_t)r->configured[3]);
    p[22]=0;p[23]=(uint8_t)(7u|64u|(r->cap_accepted?128u:0u)); // no validated actual output/fault/count reporting yet
}
#endif
