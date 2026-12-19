#ifndef HMI_TELEMETRY_VIEW_H
#define HMI_TELEMETRY_VIEW_H

#include "hmi_status.h"
#include "hmi_ui.h"

enum { HV_OFF=6,HV_VIN,HV_IIN,HV_VOUT,HV_IOUT,HV_WIDTH,HV_FREQ,HV_COUNT };
enum { HV_PULSE,HV_ENERGY,HV_SUPPLY,HV_PAGE_COUNT };
enum { HA_UNKNOWN,HA_WAIT,HA_PENDING,HA_CONFIGURED,HA_LIMITED,HA_REJECTED,HA_MISMATCH };
typedef struct {uint32_t id,boot,since;uint8_t state;} HmiAckNotice;
static inline bool hmi_ack_home_visible(HmiAckNotice *n,uint8_t state,uint32_t id,uint32_t boot,uint32_t now){
    if(n->state!=state||n->id!=id||n->boot!=boot){
        n->state=state;n->id=id;n->boot=boot;n->since=now;
    }
    return state!=HA_CONFIGURED||!hmi_elapsed(now,n->since,5000u);
}
#define HV_PULSE_MASK 0x187fu
#define HV_SUPPLY_MASK 0x0780u

typedef struct {
    uint32_t value;
    HmiDisplayUnit unit;
    bool valid,sim,estimated,overrange;
} HmiReading;

static inline bool hmi_view_fresh(const HmiMeasurements *m,const HmiLinkStatus *l){
    return l->recent&&m->format.confirmed==126u;
}
/* Receipt freshness is independent of the age/ID of the most recent pulse. */
static inline bool hmi_report_available(bool fresh,bool seen,uint32_t now,uint32_t receipt,bool retain_idle){
    return fresh&&seen&&(retain_idle||!hmi_elapsed(now,receipt,1500u));
}
static inline uint8_t hmi_view_next(uint8_t page){return (uint8_t)((page+1u)%HV_PAGE_COUNT);}
static inline HmiReading hmi_view_reading(const HmiMeasurements *m,const HmiLinkStatus *l,uint8_t id){
    HmiReading r={0};
    if(id>=HV_COUNT)return r;
    static const char *const units[]={"V","W","A","J","V","V","V","V","A","V","A",HMI_US_UNIT,"Hz"};
    r.unit=(HmiDisplayUnit){7,3,units[id]};
    if(id==HV_WIDTH)r.unit=(HmiDisplayUnit){6,0,units[id]};
    if(id==HV_FREQ)r.unit=(HmiDisplayUnit){5,2,units[id]};
    uint16_t mask=(uint16_t)(1u<<id);
    if(!hmi_view_fresh(m,l)||!(sw_get16(m->wire_payload+26)&mask))return r;
    r.valid=true;r.sim=(sw_get16(m->wire_payload+28)&mask)!=0;
    r.estimated=(sw_get16(m->wire_payload+30)&mask)!=0;
    r.value=sw_get32(m->wire_payload+52+4u*id);
    if((id==POWER||id==ENERGY)&&r.value>=1000000u){
        r.value/=1000u;r.unit.unit=id==POWER?"kW":"kJ"; /* truncate sub-W/J when scaled */
    }
    if(id==HV_WIDTH&&r.value>=1000u)r.unit=hmi_width_unit(true);
    uint32_t limit=id==HV_FREQ?99999u:id==HV_WIDTH?999999u:9999999u;
    r.overrange=r.value>limit;
    return r;
}
/* Source sample age, not link age. Only genuine group bits establish a sample.
 * Source timestamp and local receipt elapsed time are separate wrap-safe deltas.
 * Half-range ambiguity or overflow means age unavailable, not a fabricated zero. */
static inline bool hmi_view_age(const HmiMeasurements *m,const HmiLinkStatus *l,
                                uint32_t now,bool supply,uint32_t *age){
    if(!hmi_view_fresh(m,l))return false;
    uint16_t genuine=(uint16_t)(sw_get16(m->wire_payload+26)&~sw_get16(m->wire_payload+28));
    if(!(genuine&(supply?HV_SUPPLY_MASK:HV_PULSE_MASK)))return false;
    uint32_t a=m->sender_uptime-sw_get32(m->wire_payload+(supply?44u:36u));
    uint32_t b=now-l->last_ms;
    if(a>=0x80000000u||b>=HMI_LINK_TIMEOUT_MS||UINT32_MAX-a<b)return false;
    *age=a+b;return true;
}
/* id is nonzero only if current requested tuple was successfully queued to
 * the current peer. Last reported configuration is NOT physical output. */
static inline uint8_t hmi_view_ack(const HmiMeasurements *m,const HmiLinkStatus *l,
                                  const HmiParameters *p,uint32_t id){
    if(!hmi_view_fresh(m,l)||l->recovering||!m->sender_boot||!m->local_boot)return HA_UNKNOWN;
    if(!id)return HA_WAIT;
    const uint8_t *q=m->wire_payload;
    if(sw_get32(q)!=m->local_boot||sw_get32(q+4)!=id)return HA_WAIT;
    if(q[20]==1)return HA_PENDING;
    if(q[20]>=4&&q[20]<=8)return HA_REJECTED;
    if(q[20]!=2&&q[20]!=3)return HA_WAIT;
    if(sw_get32(q+8)!=id||(q[23]&0xc7u)!=0xc7u||
        sw_get16(q+16)!=(uint32_t)p->requested[FREQUENCY]||
        sw_get16(q+18)!=(uint32_t)p->requested[SUPPLY]||
        sw_get16(q+108)!=p->capacitance_uF)return HA_MISMATCH;
    uint32_t width=sw_get32(q+12),req=(uint32_t)p->requested[PERIOD];
    if(q[20]==2)return q[21]==0&&width==req?HA_CONFIGURED:HA_MISMATCH;
    return q[21]==1u&&width>=10u&&width<req?HA_LIMITED:HA_MISMATCH;
}
/* Color describes the current requested tuple's acknowledgement, not physical
 * capacitance verification. Pending/wait only when link is fresh. */
enum { HCAP_WAIT, HCAP_ACCEPTED, HCAP_UNCONFIRMED };
static inline uint8_t hmi_cap_state(const HmiMeasurements *m,const HmiLinkStatus *l,
                                    const HmiParameters *p,uint32_t id){
    uint8_t a=hmi_view_ack(m,l,p,id);
    return a==HA_CONFIGURED||a==HA_LIMITED?HCAP_ACCEPTED:
           a==HA_WAIT||a==HA_PENDING?HCAP_WAIT:HCAP_UNCONFIRMED;
}
static inline bool hmi_view_config(const HmiMeasurements *m,const HmiLinkStatus *l,
                                  uint8_t index,uint32_t *value){
    if(index>3||!hmi_view_fresh(m,l))return false;
    static const uint8_t flags[]={1,2,4,64},offsets[]={12,16,18,108};
    if(!(m->wire_payload[23]&flags[index]))return false;
    *value=index?sw_get16(m->wire_payload+offsets[index]):sw_get32(m->wire_payload+12);
    return true;
}
#endif

