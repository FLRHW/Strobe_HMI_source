/* E05C test-only post-run diagnostic transfer; both targets use the same ABI. */
#ifndef E05C_RESULTS_H
#define E05C_RESULTS_H
#include <stddef.h>
#include "e08_apply.h"
#define E05C_MAIN_VERSION 5u
#define E05C_HMI_VERSION 2u
#define E05C_WINDOWS 8u
typedef struct {
    uint32_t rises,falls,period_min,period_max,width_min,width_max;
    uint32_t max_isr_cycles,max_entry_cnt,max_write_bracket;
    uint32_t overrun,phase_clear,phase_ambiguous,scan_count_bad;
    uint32_t phase_bracket_max,phase_bins[10];
} EdgeStats;
typedef struct {
    uint32_t rising,ordinal,t_lo,t_hi,phase_lo,phase_hi,phase_check;
    uint32_t trigger_count,base_scan,phase_clear,complete;
    uint16_t sample[SYNC_WINDOW][3];
} Window;
typedef struct {
    uint32_t status,adc_on,chz,us,pulses,high_arr,low_arr,period_ticks,width_ticks;
    uint32_t scans,measured_hz,max_block_cycles,max_process_cycles,max_trigger_lead;
    uint32_t max_dma_lag,window_count,windows_complete,windows_lost;
    uint32_t min[3],max[3];
    uint64_t sum[3],sumsq[3];
    EdgeStats edges;
} Result;
typedef struct {
    uint32_t baud,wave_hz,rx_hz,pulse_stream,expect_drop,elapsed_ticks;
    uint32_t pulses_measured,pulses_empty,pulse_samples_min,pulse_samples_max,pulse_samples_total;
    uint32_t edge_queue_peak,edge_queue_overflow,edge_order_bad;
    uint32_t wave_samples,pulse_records,wave_samples_drop;
    uint32_t offered[4],queued[4],dropped[4],sent[4],tx_bytes,tx_bytes_active;
    uint32_t high_peak,wave_peak,tx_irq_count,tx_errors,drain_ticks;
    uint32_t rx_frames,rx_errors,rx_gaps,schedule_missed,max_comm_cycles;
    uint32_t max_load_cycles,phase_ambiguous;
    uint64_t sum_current,sum_raw_product;
    uint32_t last_pulse_samples,last_ipeak,last_bus_first,last_bus_last,last_bus_min,last_col_peak;
    uint32_t capture_hz,capture_requested,capture_pairs,capture_skipped,capture_edges;
    uint32_t capture_samples,capture_chunks,capture_bad,cap_peak,packet_bad;
    uint32_t link_hash,link_ready,link_report,link_remote_status,link_remote_errors,link_probes;
    uint32_t link_rx_peak,link_dma_bad,link_hw_bad,link_overruns,link_snap_bad,link_ack_timeout;
} WorkStats;

typedef struct {
    uint32_t version,done,fatal,index,sync_attempts,sync_ok;
    Result results[LINK_PROFILES];
    WorkStats work[LINK_PROFILES];
    Window windows[LINK_PROFILES][E05C_WINDOWS];
    uint32_t anchor[2];
    uint16_t example[2][E05_CAP_N][3];
    E08Timing apply[LINK_PROFILES];
} MainDump;
/* These layouts are explicitly shared between the two Cortex-M4 builds.
 * Use only matching experiment builds; no production struct is transmitted. */
_Static_assert(sizeof(EdgeStats)==96u,"edge ABI");
_Static_assert(sizeof(Window)==76u,"window ABI");
_Static_assert(offsetof(MainDump,results)==24u,"dump ABI");
_Static_assert(sizeof(Result)==240u&&sizeof(WorkStats)==320u&&sizeof(MainDump)==7728u,"dump ABI");
_Static_assert(sizeof(E08Timing)==64u&&offsetof(MainDump,apply)==7408u,"E08 timing ABI");
#define DUMP_MAGIC 0x35434c4bu
#define DUMP_FORWARD 0xe05c0000u
#define DUMP_REVERSE 0xe05c0100u
#define DUMP_PAYLOAD 104u
#define DUMP_CHUNK 84u
enum {D_SYNC=1,D_SYNC_ACK,D_START,D_ACK,D_DATA,D_END,D_DONE};
typedef struct {uint32_t offset,hash,want,active,done,errors;} DumpRx;
static inline uint32_t dump_hash_step(uint32_t h,uint8_t b){return (h^b)*16777619u;}
static inline void dump_packet(uint8_t *p,uint32_t op,uint32_t off,uint32_t n,uint32_t hash){
    memset(p,0,DUMP_PAYLOAD);sw_put32(p,DUMP_MAGIC);sw_put32(p+4,op);
    sw_put32(p+8,off);sw_put32(p+12,n);sw_put32(p+16,hash);
}
static inline int dump_frame(const SWFrame *f,uint32_t boot){
    return f->type==SW_LINK_DUMP&&f->boot==boot&&sw_get32(f->p)==DUMP_MAGIC;
}
static inline int dump_simple(const SWFrame *f,uint32_t boot,uint32_t op,uint32_t off,uint32_t n,uint32_t hash){
    return dump_frame(f,boot)&&sw_get32(f->p+4)==op&&sw_get32(f->p+8)==off&&
        sw_get32(f->p+12)==n&&sw_get32(f->p+16)==hash&&e05_zero(f->p+20,DUMP_CHUNK);
}
/* Return reply opcode, zero means no ACK. Never commit an incomplete or bad hash. */
static inline uint32_t dump_accept(DumpRx *r,volatile uint8_t *dst,const SWFrame *f){
    if(!dump_frame(f,DUMP_FORWARD))return 0;
    const uint8_t *p=f->p;
    uint32_t op=sw_get32(p+4),off=sw_get32(p+8),n=sw_get32(p+12),want=sw_get32(p+16);
    if(op==D_START&&dump_simple(f,DUMP_FORWARD,D_START,0,sizeof(MainDump),want)){
        if(!r->active){r->offset=0;r->hash=LINK_HASH_INIT;r->want=want;r->active=1;r->done=0;}
        if(r->want==want&&r->offset==0)return D_ACK;
    }else if(r->active&&want==r->want){
        if(op==D_DATA&&n&&n<=DUMP_CHUNK&&off<=sizeof(MainDump)&&n<=sizeof(MainDump)-off&&
           n==((sizeof(MainDump)-off<DUMP_CHUNK)?sizeof(MainDump)-off:DUMP_CHUNK)&&
           off%DUMP_CHUNK==0&&e05_zero(p+20+n,DUMP_CHUNK-n)){
            if(off==r->offset&&!r->done){
                for(uint32_t k=0;k<n;++k){dst[off+k]=p[20+k];r->hash=dump_hash_step(r->hash,p[20+k]);}
                r->offset+=n;return D_ACK;
            }
            if(off+n==r->offset){
                for(uint32_t k=0;k<n;++k)if(dst[off+k]!=p[20+k]){++r->errors;return 0;}
                return D_ACK;
            }
        }else if(op==D_END&&dump_simple(f,DUMP_FORWARD,D_END,sizeof(MainDump),0,want)&&
                 r->offset==sizeof(MainDump)&&r->hash==want){
            r->done=1;return D_DONE;
        }
    }
    ++r->errors;return 0;
}
#endif
