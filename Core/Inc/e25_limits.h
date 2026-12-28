#ifndef E25_LIMITS_H
#define E25_LIMITS_H
#include "e23_limits.h"

/* Settings wire and journal: energy mJ (0 = OFF), power 0.1 W (0 = OFF).
 * Response policy bits: set = DISARM, clear = WARN. Collector threshold dV, blanking us.
 * Main is authoritative; only inhibited output can accept a new configuration. */
enum {E25_CONFIG=35,E25_ACK=36,E25_STATUS=37,E25_SYNC=38};
enum {E25_SAVE=1,E25_FULL=2};
#define E25_ENERGY_MASK (E23_ENERGY|E23_PRED_ENERGY)
#define E29_COL 16u
#define E25_ALL (E25_ENERGY_MASK|E23_POWER|E29_COL)
#define E25_POLICY_MASK 15u
#define E30_COL_WARN 8u
#define E30_COL_MAX_DV 200u
#define E30_BLANK_MAX_US 200u
#define E25_POW_MASK 0x1ffffu
typedef struct {uint32_t energy_mj,power_dw,policy,col_dv,blank_us;} E25Settings;
/* Legacy WARN=0 maps to LIMIT. New advisory WARN uses bit 3;
 * DISARM retains bit 2. Never allow both bits. */
static inline bool e25_settings_valid(E25Settings x){
    return x.energy_mj<=9999000u&&x.energy_mj%100u==0&&x.power_dw<=99990u&&!(x.policy&~E25_POLICY_MASK)&&
        (x.policy&12u)!=12u&&x.col_dv<=E30_COL_MAX_DV&&x.blank_us<=E30_BLANK_MAX_US;
}
static inline uint32_t e30_col_pack(E25Settings x){
    return (x.policy&7u)|(x.col_dv<<3)|((x.policy&E30_COL_WARN)<<28);
}
static inline E25Settings e30_col_unpack(uint32_t e,uint32_t p,uint32_t c,uint32_t b){
    return (E25Settings){e,p,(c&7u)|((c>>28)&E30_COL_WARN),(c&0x7fffffffu)>>3,b};
}
static inline uint32_t e30_col_next(uint32_t policy){
    return (policy&3u)|(policy&4u?E30_COL_WARN:policy&E30_COL_WARN?0u:4u);
}
static inline bool e25_equal(E25Settings x,E25Settings y){
    return x.energy_mj==y.energy_mj&&x.power_dw==y.power_dw&&x.policy==y.policy&&x.col_dv==y.col_dv&&x.blank_us==y.blank_us;
}
static inline E25Settings e25_unpack(uint32_t energy,uint32_t packed){
    return (E25Settings){energy,packed&E25_POW_MASK,packed>>17,0,0};
}
static inline uint32_t e25_pack(E25Settings x){return x.power_dw|(x.policy<<17);}
static inline uint8_t e25_enabled(E25Settings x){
    return (x.energy_mj?E25_ENERGY_MASK:0u)|(x.power_dw?E23_POWER:0u)|(x.col_dv?E29_COL:0u);
}
static inline uint8_t e25_disarm_mask(E25Settings x){
    return (x.policy&1u?E25_ENERGY_MASK:0u)|(x.policy&2u?E23_POWER:0u)|(x.policy&4u?E29_COL:0u);
}
typedef struct {
    E23State limit;
    uint8_t invalid_active,invalid_latched;
    bool new_pulse;
} E25Runtime;
static inline E23Config e25_policy(E25Settings x){
    return (E23Config){x.energy_mj,x.power_dw,
        x.energy_mj?(x.policy&1u?E23_DISARM:E23_WARN):E23_OFF,
        x.power_dw?(x.policy&2u?E23_DISARM:E23_WARN):E23_OFF,E23_BOTH,true,false};
}
/* New arm/configuration epochs invalidate active observations; history stays
 * latched, and absence of the first observation is not a measurement failure. */
static inline void e25_epoch(E25Runtime *r,E25Settings x){
    r->limit.active=r->limit.disarm=r->invalid_active=0;
    r->limit.unknown=e25_enabled(x);r->new_pulse=false;
}
static inline void e25_measure_update(E25Runtime *r,E25Settings x,uint8_t bit,E23Value cap,E23Value lamp){
    E23Config c=e25_policy(x);
    uint8_t a=bit==E23_ENERGY?c.energy_action:c.power_action;
    uint32_t v=bit==E23_ENERGY?c.max_energy_mj:c.max_power_dw;
    uint8_t result=e23_compare(cap,lamp,E23_BOTH,v);
    e23_update(&r->limit,bit,a,result);
    /* Any valid estimate exceeding is a known violation, even when another
       estimate is unavailable. Otherwise a missing estimate is UNKNOWN. */
    if(a!=E23_OFF&&result==E23_UNKNOWN){
        r->invalid_active|=bit;r->invalid_latched|=bit;
    }else r->invalid_active&=(uint8_t)~bit;
}
static inline void e25_pulse(E25Runtime *r,E25Settings x,E23Value cap,E23Value lamp){
    r->new_pulse=true;
    e25_measure_update(r,x,E23_ENERGY,cap,lamp);
}
static inline void e25_power(E25Runtime *r,E25Settings x,bool ready,E23Value cap,E23Value lamp){
    /* No early fault for an incomplete averaging window or before a new
       completed pulse on an explicit rearm. A full, invalid window is a fault. */
    if(!ready||!r->new_pulse)return;
    e25_measure_update(r,x,E23_POWER,cap,lamp);
}
static inline void e25_prediction(E25Runtime *r,E25Settings x,E23Value energy){
    E23Value unused={0};
    E23Config c=e25_policy(x);
    e23_prediction(&r->limit,&c,energy,unused);
    /* Prediction is based on previous residual history, not a measured
       limit; unavailable prediction must allow the first pulse. */
}
static inline uint8_t e25_trip(const E25Runtime *r,E25Settings x){
    return (uint8_t)((r->limit.disarm|r->invalid_active)&e25_disarm_mask(x)&e25_enabled(x));
}
static inline void e25_ack(E25Runtime *r,uint8_t mask){
    e23_ack(&r->limit,mask);
    r->invalid_latched&=(uint8_t)~(mask&~(r->invalid_active|r->limit.unknown));
}
/* Arm may be deliberate after a previous violation. A corrupted configuration
 * or absent calibration for a DISARM setting is not an allowed first pulse. */
static inline bool e25_can_arm(E25Settings x,bool stored_valid,bool scales_valid){
    return stored_valid&&(!(e25_enabled(x)&e25_disarm_mask(x))||scales_valid);
}

/* 32-byte append-only record, final doubleword commits the whole record.
 * Reserved collector fields must be zero in E25. No in-field erase. */
#define E25_NV_MAGIC 0x4532354cu
#define E25_NV_WORDS 8u
typedef struct {uint32_t w[E25_NV_WORDS];} E25Record;
static inline uint32_t e25_crc(const uint32_t *w){
    uint32_t c=UINT32_MAX;
    for(unsigned i=0;i<7u;++i)for(unsigned j=0;j<32u;++j){
        uint32_t low=(c^(w[i]>>j))&1u;
        c=(c>>1)^(low?0xedb88320u:0u);
    }
    return ~c;
}
static inline bool e25_record_encode(E25Record *r,E25Settings x){
    if(!e25_settings_valid(x)||x.col_dv||x.blank_us||(x.policy&12u))return false;
    *r=(E25Record){{E25_NV_MAGIC,x.energy_mj,x.power_dw,0,0,x.policy,~E25_NV_MAGIC,0}};
    r->w[7]=e25_crc(r->w);return true;
}
static inline bool e25_record_decode(const E25Record *r,E25Settings *x){
    E25Settings t={r->w[1],r->w[2],r->w[5],0,0};
    if(r->w[0]!=E25_NV_MAGIC||r->w[3]||r->w[4]||(t.policy&12u)||r->w[6]!=~E25_NV_MAGIC||
       r->w[7]!=e25_crc(r->w)||!e25_settings_valid(t))return false;
    *x=t;return true;
}
static inline bool e25_blank(const E25Record *r){
    for(unsigned j=0;j<E25_NV_WORDS;++j)if(r->w[j]!=UINT32_MAX)return false;
    return true;
}
typedef struct {E25Settings settings;uint32_t next;bool valid;} E25Journal;
/* A newer torn or unreadable record invalidates arm eligibility; an older
 * complete record is kept for review, never silently accepted for operation.
 * A later valid record repairs the condition. Blank gaps never erase history. */
static inline void e25_scan(E25Journal *j,unsigned slot,bool readable,const E25Record *r){
    if(readable&&e25_blank(r))return;
    j->next=slot+1u;j->valid=readable&&e25_record_decode(r,&j->settings);
}
#endif
