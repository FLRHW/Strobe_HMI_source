#ifndef HMI_MEASUREMENTS_H
#define HMI_MEASUREMENTS_H

#include "hmi_protocol.h"
#include "strobe_wire.h"

enum MeasTypes { BUS, POWER, IPEAK, ENERGY, BRES, VCOL, MEASUREMENTS };

typedef struct {
    HmiFormat format;
    uint32_t value[MEASUREMENTS];
    uint8_t valid;
    uint8_t wire_payload[110];
    uint32_t sender_boot,sender_uptime,local_boot;
} HmiMeasurements;

static inline void hmi_measurements_invalidate(HmiMeasurements *m)
{
    m->valid = 0;
    m->format = (HmiFormat){0};
    memset(m->wire_payload,0,sizeof m->wire_payload);
    m->sender_boot=m->sender_uptime=m->local_boot=0;
}

static inline void hmi_measurements_store(HmiMeasurements *m, uint8_t id, uint32_t value)
{
    static const uint16_t limits[MEASUREMENTS] = {9999, 9999, 999, 999, 9999, 999};
    m->value[id] = value > limits[id] ? limits[id] : value;
    m->valid |= (uint8_t)(1u << id);
}

static inline void hmi_measurements_accept(HmiMeasurements *m, const HmiTelemetry *t)
{
    m->valid = 0;
    if(t->new_wire){
        memcpy(m->wire_payload,t->payload,110);m->sender_boot=t->sender_boot;m->sender_uptime=t->sender_uptime;m->local_boot=t->local_boot;
        m->format.confirmed=126;
        uint16_t valid=sw_get16(t->payload+26),sim=sw_get16(t->payload+28);
        for(uint8_t i=0;i<MEASUREMENTS;++i)if((valid&~sim)&(1u<<i))
            hmi_measurements_store(m,i,sw_get32(t->payload+52+4u*i)/1000u);
        return;
    }
    if (t->size != HMI_RX_LEGACY_SIZE && t->size != HMI_RX_EXTENDED_SIZE) return;
    if (!hmi_format_accept(&m->format, t->size)) return;
    if (t->size == HMI_RX_EXTENDED_SIZE) {
        for (uint8_t i = 0; i < MEASUREMENTS; ++i) hmi_measurements_store(m, i, t->value[i]);
    } else {
        /* Legacy POWER is residual voltage, not watts. */
        hmi_measurements_store(m, BUS, t->value[0]);
        hmi_measurements_store(m, BRES, t->value[1]);
        hmi_measurements_store(m, IPEAK, t->value[2]);
    }
}
#endif
