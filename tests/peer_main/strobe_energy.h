#ifndef STROBE_ENERGY_H
#define STROBE_ENERGY_H
#include "strobe_wire.h"
typedef struct { uint32_t energy_mJ,power_mW; bool energy_valid,power_valid; } SWEstimate;
/* ADC-derived voltages in integer V; configured frequency in cHz.
 * Retain mJ resolution; 64-bit intermediates, invalid on wire overflow.
 * This is an estimate only; never a protection or actuation input. */
static inline SWEstimate sw_estimate(uint16_t cap,uint32_t bus,uint32_t residual,uint32_t freq){
    SWEstimate e={0};
    if(!sw_cap_valid(cap)||bus<residual||bus>65535u||freq<5u||freq>20000u)return e;
    uint64_t delta=(uint64_t)bus*bus-(uint64_t)residual*residual;
    uint64_t energy=(uint64_t)cap*delta/2000u;
    if(energy>UINT32_MAX)return e;
    e.energy_mJ=(uint32_t)energy;e.energy_valid=true;
    uint64_t power=energy*freq/100u;
    if(power<=UINT32_MAX){e.power_mW=(uint32_t)power;e.power_valid=true;}
    return e;
}
#endif
