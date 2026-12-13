/* Draft B runtime; legacy helpers retained for native regression only. */
#include "hmi_uart.h"
#include "strobe_link_hw.h"
extern volatile uint32_t miliseconds;
static void (*notify_frame)(const HmiTelemetry *);
static void (*notify_loss)(void);
static uint32_t main_boot,telemetry_last,req_id,diag_last;
static bool recent,have_request;
static int32_t previous[3];
static uint16_t previous_cap;
uint8_t hmi_main_diag[40];
void uDMA1_Channel3_IRQHandler(void){sw_tx_irq();}
void uDMA1_Channel4_IRQHandler(void){sw_rx_irq(miliseconds);}
void hmi_uart_init(void){sw_hw_init();}
static void receive(const SWFrame *f,bool changed){
    if(changed&&main_boot!=f->boot){if(recent)notify_loss();recent=false;main_boot=f->boot;memset(hmi_main_diag,0,sizeof hmi_main_diag);}
    if(f->type==SW_DIAG){memcpy(hmi_main_diag,f->p,40);return;}
    HmiTelemetry t={0};t.size=126;t.new_wire=true;
    memcpy(t.payload,f->p,110);t.sender_boot=f->boot;t.sender_uptime=f->uptime;t.local_boot=sw_boot;
    telemetry_last=miliseconds;recent=true;notify_frame(&t);
}
static void lost(void){if(recent)notify_loss();recent=false;}
void hmi_uart_poll(void (*on_frame)(const HmiTelemetry *),void (*on_loss)(void)){
    notify_frame=on_frame;notify_loss=on_loss;
    uint32_t now=miliseconds;
    sw_poll(now,SW_TELEMETRY,128,receive,lost);
    if(recent&&(uint32_t)(miliseconds-telemetry_last)>=1000u){recent=false;sw_peer.seen=false;++sw_stats[7];}
    if(recent&&(uint32_t)(now-diag_last)>=1000u&&!LL_DMA_IsEnabledChannel(DMA1,LL_DMA_CHANNEL_3)&&LL_USART_IsActiveFlag_TC(USART1)){
        diag_last=now;sw_diag(now,0,0);
    }
}
void hmi_uart_send(const int32_t values[3],uint16_t capacitance_uF){
    if(!recent||!main_boot||!sw_boot||!sw_cap_valid(capacitance_uF))return;
    if(!have_request||previous_cap!=capacitance_uF||memcmp(previous,values,sizeof previous)){
        memcpy(previous,values,sizeof previous);previous_cap=capacitance_uF;have_request=true;if(++req_id==0)++req_id;
    }
    uint8_t p[18];sw_put32(p,req_id);sw_put32(p+4,main_boot);sw_put32(p+8,(uint32_t)values[0]);
    sw_put16(p+12,(uint16_t)values[1]);sw_put16(p+14,(uint16_t)values[2]);sw_put16(p+16,capacitance_uF);
    (void)sw_send(SW_SETTINGS,p,miliseconds);
}
