#ifndef HMI_DIAG_DATA_H
#define HMI_DIAG_DATA_H
#include <stdint.h>
#include <stdbool.h>
#define HMI_FW_MAJOR 2u
#define HMI_FW_MINOR 1u
#define HMI_FW_PATCH 23u
#define HMI_FW_PACKED ((HMI_FW_MAJOR<<16)|(HMI_FW_MINOR<<8)|HMI_FW_PATCH)
/* Exact matching Main release required by limit ownership and arming. */
#define HMI_REQUIRED_MAIN_FW 0x020012u
enum { HD_ORE, HD_FE, HD_NE, HD_PE, HD_RX_DMA, HD_TX_DMA, HD_RING, HD_HW_COUNT };
enum { HD_OVERVIEW, HD_UART, HD_FRAMES, HD_MAIN, HD_INFO, HD_STOP, HD_PAGE_COUNT };
typedef struct {
    uint32_t dma_empty,dma_both,dma_phase,dma_snapshot;
    uint32_t hw[HD_HW_COUNT],local[8],main[8],peer_changes,invalid_samples;
    uint32_t telemetry_rate,main_stamp,stop_ms,stop_pulses;
    uint32_t status_stamp,status_uptime,status_fault,status_pulses;
    bool status_seen;
    uint8_t stop_reason,hmi_reason;
    uint16_t local_reset,main_reset,main_caps;
    uint8_t main_version[3];
    bool main_valid,main_reset_valid,cap_editable;
} HmiLinkDiagnostics;
/* A completed engineering pulse, not a generic telemetry frame.
 * ID zero means no observation; repeat reports are not additional pulses. */
static inline bool hmi_diag_invalid_pulse(uint32_t previous,uint32_t id,uint32_t flags){
    return id&&id!=previous&&(flags&7u)!=7u;
}
#endif

