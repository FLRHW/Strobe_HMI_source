#ifndef HMI_LINK_DIAG_H
#define HMI_LINK_DIAG_H
#include "strobe_wire.h"
#include "hmi_diag_data.h"
typedef struct { uint32_t token,changes; bool seen; } HmiDiagPeer;
static inline bool hmi_diag_peer_note(HmiDiagPeer *p,uint32_t token){
    bool changed=p->seen&&p->token!=token;
    if(changed)++p->changes;
    p->seen=true;p->token=token;
    return changed;
}
/* Legacy Draft B UART module still compiles, but is not the E31 runtime path. */
static inline bool hmi_diag_invalid_sample(const uint8_t *payload){
    return ((sw_get16(payload+26)&~sw_get16(payload+28))&5u)!=5u;
}
/* A completed engineering pulse, not a generic telemetry frame.
 * ID zero means no observation; repeat reports are not additional pulses. */
static inline bool hmi_diag_invalid_pulse(uint32_t previous,uint32_t id,uint32_t flags){
    return id&&id!=previous&&(flags&7u)!=7u;
}
static inline uint8_t hmi_diag_next(uint8_t page){return (uint8_t)((page+1u)%HD_PAGE_COUNT);}
static inline bool hmi_diag_tab_hit(uint16_t x,uint16_t y){return x<240u&&y<276u;}
static inline bool hmi_diag_fresh(bool seen,uint32_t now,uint32_t stamp){
    return seen&&(uint32_t)(now-stamp)<3000u;
}
#endif

