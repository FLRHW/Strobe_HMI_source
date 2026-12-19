#ifndef HMI_LINK_DIAG_H
#define HMI_LINK_DIAG_H
#include "strobe_wire.h"
#define HMI_FW_MAJOR 2u
#define HMI_FW_MINOR 1u
#define HMI_FW_PATCH 4u
enum { HD_ORE, HD_FE, HD_NE, HD_PE, HD_RX_DMA, HD_TX_DMA, HD_RING, HD_HW_COUNT };
enum { HD_OVERVIEW, HD_UART, HD_FRAMES, HD_MAIN, HD_INFO, HD_STOP, HD_PAGE_COUNT };
typedef struct {
    uint32_t hw[HD_HW_COUNT],local[8],main[8],peer_changes,invalid_samples;
    uint32_t telemetry_rate,main_stamp,stop_ms,stop_pulses;
    uint8_t stop_reason,hmi_reason;
    uint16_t local_reset,main_reset,main_caps;
    uint8_t main_version[3];
    bool main_valid,main_reset_valid,cap_editable;
} HmiLinkDiagnostics;
typedef struct { uint32_t token,changes; bool seen; } HmiDiagPeer;
static inline bool hmi_diag_peer_note(HmiDiagPeer *p,uint32_t token){
    bool changed=p->seen&&p->token!=token;
    if(changed)++p->changes;
    p->seen=true;p->token=token;
    return changed;
}
static inline bool hmi_diag_invalid_sample(const uint8_t *payload){
    return ((sw_get16(payload+26)&~sw_get16(payload+28))&5u)!=5u;
}
static inline uint8_t hmi_diag_next(uint8_t page){return (uint8_t)((page+1u)%HD_PAGE_COUNT);}
static inline bool hmi_diag_tab_hit(uint16_t x,uint16_t y){return x<240u&&y<276u;}
static inline bool hmi_diag_fresh(bool seen,uint32_t now,uint32_t stamp){
    return seen&&(uint32_t)(now-stamp)<3000u;
}
#endif
