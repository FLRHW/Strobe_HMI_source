#ifndef E23_LIMITS_H
#define E23_LIMITS_H
#include <stdint.h>
#include <stdbool.h>

/* Integer policy engine, independent of acquisition, IO and persistent storage.
 * Energy input mJ, power input deciwatts, exact strict > threshold comparison.
 * Missing measurements are UNKNOWN, never silently treated as zero or clear.
 * This module alone does not command output or guarantee first-pulse protection. */
enum {E23_OFF,E23_WARN,E23_DISARM};
enum {E23_CAP=1,E23_LAMP=2,E23_BOTH=3};
enum {E23_ENERGY=1,E23_POWER=2,E23_PRED_ENERGY=4,E23_PRED_POWER=8};
enum {E23_CLEAR,E23_EXCEEDED,E23_UNKNOWN};
typedef struct {uint32_t value;bool valid;} E23Value;
typedef struct {
    uint32_t max_energy_mj,max_power_dw;
    uint8_t energy_action,power_action,measured_source;
    bool predictive_energy,predictive_power;
} E23Config;
typedef struct {
    uint8_t active,latched,unknown,disarm;
} E23State;
static inline bool e23_config_valid(const E23Config *c){
    return c->energy_action<=E23_DISARM&&c->power_action<=E23_DISARM&&
        c->measured_source>=E23_CAP&&c->measured_source<=E23_BOTH&&
        c->max_energy_mj<=9999000u&&c->max_power_dw<=99990u&&
        (c->energy_action==E23_OFF||c->max_energy_mj>0u)&&
        (c->power_action==E23_OFF||c->max_power_dw>0u);
}
static inline uint8_t e23_compare(E23Value cap,E23Value lamp,
                                 uint8_t source,uint32_t max){
    if(((source&E23_CAP)&&cap.valid&&cap.value>max)||
       ((source&E23_LAMP)&&lamp.valid&&lamp.value>max))return E23_EXCEEDED;
    if(((source&E23_CAP)&&!cap.valid)||((source&E23_LAMP)&&!lamp.valid))return E23_UNKNOWN;
    return E23_CLEAR;
}
static inline void e23_update(E23State *s,uint8_t bit,uint8_t action,uint8_t outcome){
    if(action==E23_OFF){
        s->active&=(uint8_t)~bit;s->unknown&=(uint8_t)~bit;s->disarm&=(uint8_t)~bit;
        return; /* historical latch still requires explicit acknowledgement */
    }
    if(outcome==E23_UNKNOWN){
        s->unknown|=bit;
        /* Do not erase a known violation on invalid/stale data. */
    }else{
        s->unknown&=(uint8_t)~bit;
        if(outcome==E23_EXCEEDED){s->active|=bit;s->latched|=bit;}
        else s->active&=(uint8_t)~bit;
    }
    if(action==E23_DISARM&&(s->active&bit))s->disarm|=bit;
    else s->disarm&=(uint8_t)~bit;
}
static inline void e23_energy(E23State *s,const E23Config *c,E23Value cap,E23Value lamp){
    e23_update(s,E23_ENERGY,c->energy_action,e23_compare(cap,lamp,c->measured_source,c->max_energy_mj));
}
static inline void e23_power(E23State *s,const E23Config *c,E23Value cap,E23Value lamp){
    e23_update(s,E23_POWER,c->power_action,e23_compare(cap,lamp,c->measured_source,c->max_power_dw));
}
static inline void e23_prediction(E23State *s,const E23Config *c,E23Value energy,E23Value power){
    const E23Value unused={0};
    e23_update(s,E23_PRED_ENERGY,c->predictive_energy?c->energy_action:E23_OFF,
        e23_compare(energy,unused,E23_CAP,c->max_energy_mj));
    e23_update(s,E23_PRED_POWER,c->predictive_power?c->power_action:E23_OFF,
        e23_compare(power,unused,E23_CAP,c->max_power_dw));
}
static inline void e23_ack(E23State *s,uint8_t mask){
    s->latched&=(uint8_t)~(mask&~(s->active|s->unknown));
}
/* Conservative stored-energy upper bound, rounded UP, from capacitance uF
 * and bus voltage dV. This is stored capacitor energy, not lamp energy.
 * Does not account for additional energy delivered by an external supply.
 * Caller must establish trustworthy upper bounds for both inputs. */
static inline E23Value e23_cap_bound(uint32_t cap_uf,uint32_t bus_dv){
    if(!cap_uf||cap_uf>60000u||bus_dv>10000u)return (E23Value){0};
    uint64_t n=(uint64_t)cap_uf*bus_dv*bus_dv;
    return (E23Value){(uint32_t)((n+199999u)/200000u),true};
}
/* Estimated power from energy and repetition rate, rounded UP. This is
 * predicted E*f, never the measured rolling average. */
static inline E23Value e23_pred_power(E23Value energy,uint32_t freq_chz){
    if(!energy.valid||freq_chz<5u||freq_chz>20000u)return (E23Value){0};
    uint64_t n=(uint64_t)energy.value*freq_chz;
    uint64_t dw=(n+9999u)/10000u;
    if(dw>UINT32_MAX)return (E23Value){0};
    return (E23Value){(uint32_t)dw,true};
}
#endif
