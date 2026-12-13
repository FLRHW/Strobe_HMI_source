/* Draft B runtime; legacy helpers retained for native regression only. */
#include "hmi_uart.h"
#include "strobe_link_hw.h"
#include "hmi_status.h"
extern volatile uint32_t miliseconds;
static void (*notify_frame)(const HmiTelemetry *);
static void (*notify_loss)(bool peer_changed);
static uint32_t main_boot,telemetry_last,req_id,diag_last;
static bool recent,tx_ready,have_request,main_diag_seen;
static uint32_t main_diag_stamp,invalid_samples;
static HmiDiagPeer diag_peer;
static int32_t previous[3];
static uint16_t previous_cap,local_reset;
static uint32_t sent_id,sent_target,telemetry_count,rate_last,rate_count,telemetry_rate;
uint8_t hmi_main_diag[40];
void uDMA1_Channel3_IRQHandler(void){sw_tx_irq();}
void uDMA1_Channel4_IRQHandler(void){sw_rx_irq(miliseconds);}
void hmi_uart_init(void){
    /* Capture accumulated RCC reset flags once, then clear for the next boot. */
    local_reset=(uint16_t)((LL_RCC_IsActiveFlag_BORRST()?1u:0u)|
        (LL_RCC_IsActiveFlag_PINRST()?2u:0u)|(LL_RCC_IsActiveFlag_SFTRST()?4u:0u)|
        (LL_RCC_IsActiveFlag_IWDGRST()?8u:0u)|(LL_RCC_IsActiveFlag_WWDGRST()?16u:0u)|
        (LL_RCC_IsActiveFlag_LPWRRST()?32u:0u));
    LL_RCC_ClearResetFlags();sw_hw_init();rate_last=miliseconds;
}
static void receive(const SWFrame *f,bool changed){
    bool peer_changed=hmi_diag_peer_note(&diag_peer,f->boot);
    if(peer_changed){main_diag_seen=false;notify_loss(true);}
    if(changed&&main_boot!=f->boot){recent=false;tx_ready=false;main_boot=f->boot;memset(hmi_main_diag,0,sizeof hmi_main_diag);}
    if(f->type==SW_DIAG){memcpy(hmi_main_diag,f->p,40);main_diag_stamp=miliseconds;main_diag_seen=true;return;}
    if(hmi_diag_invalid_sample(f->p))++invalid_samples;
    HmiTelemetry t={0};t.size=126;t.new_wire=true;
    memcpy(t.payload,f->p,110);t.sender_boot=f->boot;t.sender_uptime=f->uptime;t.local_boot=sw_boot;
    ++telemetry_count;telemetry_last=miliseconds;recent=true;tx_ready=true;notify_frame(&t);
}
/* Transport loss stops outgoing settings/diagnostics until fresh telemetry.
 * Retain only the display snapshot, with its original freshness deadline. */
static void lost(void){if(recent)notify_loss(false);tx_ready=false;}
void hmi_uart_poll(void (*on_frame)(const HmiTelemetry *),void (*on_loss)(bool peer_changed)){
    notify_frame=on_frame;notify_loss=on_loss;
    uint32_t now=miliseconds;
    sw_poll(now,SW_TELEMETRY,128,receive,lost);
    if(recent&&(uint32_t)(miliseconds-telemetry_last)>=HMI_LINK_TIMEOUT_MS){recent=false;tx_ready=false;sw_peer.seen=false;++sw_stats[7];}
    uint32_t elapsed=now-rate_last;
    if(elapsed>=1000u){telemetry_rate=(uint32_t)((uint64_t)(telemetry_count-rate_count)*1000u/elapsed);rate_count=telemetry_count;rate_last=now;}
    if(tx_ready&&(uint32_t)(now-diag_last)>=1000u&&!LL_DMA_IsEnabledChannel(DMA1,LL_DMA_CHANNEL_3)&&LL_USART_IsActiveFlag_TC(USART1)){
        diag_last=now;sw_diag(now,4u,0,local_reset);
    }
}
void hmi_uart_diagnostics(HmiLinkDiagnostics *out,uint32_t now){
    /* Foreground snapshot; bounded critical section for IRQ-written counters only. */
    uint32_t primask=__get_PRIMASK();__disable_irq();
    for(uint8_t i=0;i<HD_HW_COUNT;++i)out->hw[i]=sw_hw_errors[i];
    __set_PRIMASK(primask);
    for(uint8_t i=0;i<8;++i){out->local[i]=sw_stats[i];out->main[i]=sw_get32(hmi_main_diag+8u+4u*i);}
    out->peer_changes=diag_peer.changes;out->invalid_samples=invalid_samples;
    out->main_valid=recent&&hmi_diag_fresh(main_diag_seen,now,main_diag_stamp);
    out->telemetry_rate=telemetry_rate;out->local_reset=local_reset;
    memcpy(out->main_version,hmi_main_diag,3);out->main_caps=sw_get16(hmi_main_diag+4);
    out->main_reset=sw_get16(hmi_main_diag+6);out->main_reset_valid=out->main_valid&&(hmi_main_diag[3]&4u);
}
void hmi_uart_send(const int32_t values[3],uint16_t capacitance_uF){
    if(!tx_ready||!recent||!main_boot||!sw_boot||!sw_cap_valid(capacitance_uF))return;
    if(!have_request||previous_cap!=capacitance_uF||memcmp(previous,values,sizeof previous)){
        memcpy(previous,values,sizeof previous);previous_cap=capacitance_uF;have_request=true;if(++req_id==0)++req_id;
    }
    uint8_t p[18];sw_put32(p,req_id);sw_put32(p+4,main_boot);sw_put32(p+8,(uint32_t)values[0]);
    sw_put16(p+12,(uint16_t)values[1]);sw_put16(p+14,(uint16_t)values[2]);sw_put16(p+16,capacitance_uF);
    if(sw_send(SW_SETTINGS,p,miliseconds)){sent_id=req_id;sent_target=main_boot;}
}

uint32_t hmi_uart_current_request(const int32_t values[3],uint16_t cap){
    return tx_ready&&recent&&sw_boot&&main_boot&&have_request&&sent_id==req_id&&sent_target==main_boot&&
        cap==previous_cap&&!memcmp(previous,values,sizeof previous)?req_id:0u;
}
