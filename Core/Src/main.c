/* E08 paired receiver: deterministic settings fixture, actual dummy timer ACKs. */
#include "main.h"
#include "usb_device.h"
#include "usbd_cdc_if.h"
#include "e06_app.h"
#pragma GCC push_options
#pragma GCC optimize ("O2")
#include "e07_shadow.h"
#include "e05c_results.h"
#define LINK_RX_N 2048u
#include "e05b_dma.h"
#include "e05c_transport.h"
#include "e06_buffer.h"
#pragma GCC pop_options

void SystemClock_Config(void);
static void MX_GPIO_Init(void);static void MX_DMA_Init(void);static void MX_ADC1_Init(void);static void MX_SPI1_Init(void);static void MX_TIM2_Init(void);
extern volatile uint32_t miliseconds;
enum {H_WAIT=0,H_ACTIVE=1,H_PASS=2,H_INIT=3,H_TIMEOUT=4,H_RX=5,H_REPORT=6,H_TX=7,H_ABORT=8};
typedef struct {
    uint32_t status,baud,frames[4],bytes,pulses,wave_samples,wave_gaps,captures,capture_samples,hash;
    uint32_t parse_bad,seq_bad,bad_payload,bad_pulse,bad_wave,bad_capture,report_mismatch;
    uint32_t dma_bad,hw_bad,overruns,snap_bad,max_backlog,max_service_cycles,max_poll_gap;
    uint32_t probes_sent,probe_missed,tx_bad,pre_errors,error_bits;
} HmiLinkResult;
volatile uint32_t hmi_link_version,hmi_link_done,hmi_link_fatal,hmi_link_index,hmi_link_waiting,hmi_link_pre_errors;
volatile HmiLinkResult hmi_link_results[LINK_PROFILES];
volatile uint32_t hmi_example_anchor[2];
volatile E06MainSummary hmi_main_results;
volatile uint32_t hmi_main_windows_hash,hmi_main_example_hash[2],hmi_example_hash[2],e06_capture_match;
volatile uint32_t e06_app_ready,e06_usb_status;
typedef struct {uint32_t offered_frames,offered_bytes,dropped_frames,dropped_bytes,accepted_bytes,peak,remaining,attempts,busy,fail,success;} UsbStats;
volatile UsbStats e06_usb_stats;
static E06Fifo usbq;
typedef struct {uint32_t max_app_cycles,max_usb_cycles,usb_drops,usb_bytes;E06UiStats ui;} AppProfile;
volatile AppProfile e06_profile_results[LINK_PROFILES];
static AppProfile app_profile;
static E06UiStats ui_start;
static uint32_t usb_start_drops,usb_start_bytes;
volatile uint32_t hmi_main_dump_status,hmi_main_dump_bytes,hmi_main_dump_hash,hmi_main_dump_errors,hmi_sync_requests;

static LinkReceive recv;
static SWParser parser;
static HmiLinkResult result;
static uint32_t shadow_mask;
volatile uint32_t e07_ack_masks[LINK_PROFILES];
extern void e07_app_request(uint32_t boot,uint32_t id);
static uint32_t profile,active,expected_seq,reverse_seq,phase_start,next_probe,poll_last;
static uint32_t tx_busy;
static uint8_t txbuf[SW_MAX_WIRE];
static uint32_t phase_done;
void hmi_link_rx_irq(void){link_rx_handle_irq();}
/* Send binary COBS packets on the real USB CDC endpoint; never block UART.
 * UserTxBufferFS is copied by CDC_Transmit_FS; count acceptance, not host delivery. */
static void usb_snapshot(void){
    e06_usb_stats.offered_frames=usbq.offered_frames;e06_usb_stats.offered_bytes=usbq.offered_bytes;
    e06_usb_stats.dropped_frames=usbq.dropped_frames;e06_usb_stats.dropped_bytes=usbq.dropped_bytes;
    e06_usb_stats.accepted_bytes=usbq.accepted_bytes;e06_usb_stats.peak=usbq.peak;e06_usb_stats.remaining=e06_used(&usbq);
}
static void usb_service(uint32_t force){
    static uint32_t last_try;
    uint32_t now=miliseconds,n=e06_used(&usbq);
    if(!n||(uint32_t)(now-last_try)<1u)return;
    if(!force&&n<512u&&(uint32_t)(now-last_try)<5u)return;
    last_try=now;n=e06_contiguous(&usbq);if(n>512u)n=512u;
    ++e06_usb_stats.attempts;
    uint8_t st=CDC_Transmit_FS(usbq.buf+(usbq.tail&(E06_FIFO_N-1u)),(uint16_t)n);
    if(st==USBD_OK){e06_consume(&usbq,n);++e06_usb_stats.success;}
    else if(st==USBD_BUSY)++e06_usb_stats.busy;
    else ++e06_usb_stats.fail;
}
static void workload(void){
    uint32_t t=DWT->CYCCNT;usb_service(0);uint32_t dt=DWT->CYCCNT-t;
    if(active&&dt>app_profile.max_usb_cycles)app_profile.max_usb_cycles=dt;
    t=DWT->CYCCNT;e06_app_step(active);dt=DWT->CYCCNT-t;
    if(active&&dt>app_profile.max_app_cycles)app_profile.max_app_cycles=dt;
}


static int uart_open(uint32_t baud)
{
    LL_APB2_GRP1_ForceReset(LL_APB2_GRP1_PERIPH_USART1);
    LL_APB2_GRP1_ReleaseReset(LL_APB2_GRP1_PERIPH_USART1);
    LL_RCC_SetUSARTClockSource(LL_RCC_USART1_CLKSOURCE_PCLK2);
    LL_USART_InitTypeDef u={0};
    u.PrescalerValue=LL_USART_PRESCALER_DIV1;u.BaudRate=baud;
    u.DataWidth=LL_USART_DATAWIDTH_8B;u.StopBits=LL_USART_STOPBITS_1;
    u.Parity=LL_USART_PARITY_NONE;u.TransferDirection=LL_USART_DIRECTION_TX_RX;
    u.HardwareFlowControl=LL_USART_HWCONTROL_NONE;u.OverSampling=LL_USART_OVERSAMPLING_16;
    if(LL_USART_Init(USART1,&u)!=SUCCESS)return 0;
    LL_USART_DisableFIFO(USART1);LL_USART_ConfigAsyncMode(USART1);
    LL_DMA_DisableChannel(DMA1,LL_DMA_CHANNEL_3);
    LL_DMA_SetPeriphRequest(DMA1,LL_DMA_CHANNEL_3,LL_DMAMUX_REQ_USART1_TX);
    LL_DMA_SetDataTransferDirection(DMA1,LL_DMA_CHANNEL_3,LL_DMA_DIRECTION_MEMORY_TO_PERIPH);
    LL_DMA_SetChannelPriorityLevel(DMA1,LL_DMA_CHANNEL_3,LL_DMA_PRIORITY_LOW);
    LL_DMA_SetMode(DMA1,LL_DMA_CHANNEL_3,LL_DMA_MODE_NORMAL);
    LL_DMA_SetPeriphIncMode(DMA1,LL_DMA_CHANNEL_3,LL_DMA_PERIPH_NOINCREMENT);
    LL_DMA_SetMemoryIncMode(DMA1,LL_DMA_CHANNEL_3,LL_DMA_MEMORY_INCREMENT);
    LL_DMA_SetPeriphSize(DMA1,LL_DMA_CHANNEL_3,LL_DMA_PDATAALIGN_BYTE);
    LL_DMA_SetMemorySize(DMA1,LL_DMA_CHANNEL_3,LL_DMA_MDATAALIGN_BYTE);
    LL_DMA_ClearFlag_GI3(DMA1);LL_USART_EnableDMAReq_TX(USART1);LL_USART_Enable(USART1);
    uint32_t t=DWT->CYCCNT;
    while(!LL_USART_IsActiveFlag_TEACK(USART1)||!LL_USART_IsActiveFlag_REACK(USART1))
        if((uint32_t)(DWT->CYCCNT-t)>SYNC_CLOCK/5u)return 0;
    link_rx_start();LL_GPIO_SetPinMode(GPIOB,LL_GPIO_PIN_6,LL_GPIO_MODE_ALTERNATE);
    return 1;
}
static void uart_close(void)
{
    link_rx_stop();LL_DMA_DisableChannel(DMA1,LL_DMA_CHANNEL_3);LL_DMA_ClearFlag_GI3(DMA1);
    LL_USART_DisableDMAReq_TX(USART1);LL_USART_Disable(USART1);
}
static __attribute__((optimize("O2"))) void tx_poll(void)
{
    if(!tx_busy)return;
    if(LL_DMA_IsActiveFlag_TE3(DMA1)){++result.tx_bad;tx_busy=0;LL_DMA_DisableChannel(DMA1,LL_DMA_CHANNEL_3);return;}
    if(!LL_DMA_IsActiveFlag_TC3(DMA1)||!LL_USART_IsActiveFlag_TC(USART1))return;
    LL_DMA_DisableChannel(DMA1,LL_DMA_CHANNEL_3);LL_DMA_ClearFlag_GI3(DMA1);tx_busy=0;++result.probes_sent;
}
static __attribute__((optimize("O2"))) void probe_service(void)
{
    tx_poll();
    uint32_t now=DWT->CYCCNT;
    if(!active||(int32_t)(now-next_probe)<0)return;
    uint32_t period=SYNC_CLOCK/link_profiles[profile].probe_hz;
    next_probe+=period;
    if((int32_t)(now-next_probe)>=0){++result.probe_missed;next_probe=now+period;}
    if(tx_busy){++result.probe_missed;return;}
    uint8_t p[18],type=SW_LINK_PROBE;
    uint32_t serial=result.probes_sent+1u;
    if(profile){
        E07Tuple tuple;
        uint32_t id=e08_case(profile,serial,&tuple);
        e07_app_request(link_boot(profile,1),id);
        e07_settings(p,id,link_boot(profile,0),tuple);type=SW_SETTINGS;
    }else link_probe(p,profile,serial);
    uint8_t n=sw_encode(type,(uint16_t)reverse_seq++,(now-phase_start)/150000u,
                        link_boot(profile,1),p,txbuf);
    if(!n){++result.tx_bad;return;}
    LL_DMA_ClearFlag_GI3(DMA1);LL_USART_ClearFlag_TC(USART1);
    LL_DMA_ConfigAddresses(DMA1,LL_DMA_CHANNEL_3,(uint32_t)txbuf,
        (uint32_t)&USART1->TDR,LL_DMA_DIRECTION_MEMORY_TO_PERIPH);
    LL_DMA_SetDataLength(DMA1,LL_DMA_CHANNEL_3,n);
    tx_busy=1;LL_DMA_EnableChannel(DMA1,LL_DMA_CHANNEL_3);
}
/* Markers only outside the active streaming phase, with bounded waits. */
static int ack(uint8_t *p,uint8_t op,uint32_t errors)
{
    uint32_t t=DWT->CYCCNT;
    while(tx_busy){
        tx_poll();if((uint32_t)(DWT->CYCCNT-t)>SYNC_CLOCK/5u)return 0;
    }
    p[4]=op;p[6]=(uint8_t)(errors!=0u);sw_put32(p+72,result.probes_sent);sw_put32(p+76,errors);
    uint8_t b[SW_MAX_WIRE],n=sw_encode(SW_LINK_MARK,(uint16_t)reverse_seq++,
        op==LINK_READY?0u:(t-phase_start)/150000u,link_boot(profile,1),p,b);
    if(!n)return 0;
    LL_USART_ClearFlag_TC(USART1);
    for(unsigned k=0;k<n;++k){
        while(!LL_USART_IsActiveFlag_TXE_TXFNF(USART1))
            if((uint32_t)(DWT->CYCCNT-t)>SYNC_CLOCK/5u)return 0;
        LL_USART_TransmitData8(USART1,b[k]);
    }
    while(!LL_USART_IsActiveFlag_TC(USART1))
        if((uint32_t)(DWT->CYCCNT-t)>SYNC_CLOCK/5u)return 0;
    return 1;
}
static uint32_t errors(void)
{
    return (result.parse_bad?1u:0u)|(result.seq_bad?2u:0u)|
        ((recv.bad_payload||recv.bad_pulse||recv.bad_wave||recv.bad_capture||recv.report_mismatch)?4u:0u)|
        (link_rx_dma_bad?8u:0u)|(link_rx_overruns?16u:0u)|(link_rx_hw_bad?32u:0u)|
        (link_rx_snap_bad?64u:0u)|((result.probe_missed||result.tx_bad)?128u:0u);
}
static void save_result(uint32_t status)
{
    result.status=status;e07_ack_masks[profile]=shadow_mask;
    app_profile.usb_drops=usbq.dropped_frames-usb_start_drops;app_profile.usb_bytes=usbq.offered_bytes-usb_start_bytes;
    E06UiStats u=e06_ui;
    app_profile.ui=(E06UiStats){u.calls-ui_start.calls,u.adc_scans-ui_start.adc_scans,u.touch_taps-ui_start.touch_taps,u.page_changes-ui_start.page_changes,u.auto_pages-ui_start.auto_pages,u.screen_calls-ui_start.screen_calls,u.screen_ready-ui_start.screen_ready};
    e06_profile_results[profile]=app_profile;usb_snapshot();
    for(unsigned k=0;k<4;++k)result.frames[k]=recv.frames[k];
    result.bytes=recv.bytes;result.pulses=recv.pulses;result.wave_samples=recv.wave_samples;
    result.wave_gaps=recv.wave_gaps;result.captures=recv.captures;result.capture_samples=recv.capture_samples;
    result.hash=recv.hash;result.bad_payload=recv.bad_payload;result.bad_pulse=recv.bad_pulse;
    result.bad_wave=recv.bad_wave;result.bad_capture=recv.bad_capture;result.report_mismatch=recv.report_mismatch;
    result.dma_bad=link_rx_dma_bad;result.hw_bad=link_rx_hw_bad;result.overruns=link_rx_overruns;
    result.snap_bad=link_rx_snap_bad;result.max_backlog=link_rx_peak;result.error_bits=errors();
    hmi_link_results[profile]=result;
}
static void phase_reset(void)
{
    shadow_mask=0u;e07_app_request(0,0);
    memset(&result,0,sizeof result);result.baud=link_profiles[profile].baud;
    link_receive_reset(&recv);memset(&parser,0,sizeof parser);
    tx_busy=active=phase_done=expected_seq=reverse_seq=0;
    phase_start=poll_last=DWT->CYCCNT;
    app_profile=(AppProfile){0};ui_start=e06_ui;usb_start_drops=usbq.dropped_frames;usb_start_bytes=usbq.offered_bytes;
}
static __attribute__((optimize("O2"))) void receive_frame(SWFrame *f)
{
    /* Presence exchange does not activate a profile. Retried SYNC is idempotent. */
    if(!profile&&!active&&dump_simple(f,DUMP_FORWARD,D_SYNC,0,0,0)){
        uint8_t p[DUMP_PAYLOAD];dump_packet(p,D_SYNC_ACK,0,0,0);
        ++hmi_sync_requests;
        if(!diag_tx(p,DUMP_REVERSE)){hmi_link_fatal=H_TX;phase_done=1;}
        return;
    }
    /* Main may fail before BEGIN or during profile zero. Move directly to
       post-test receiver; the Main retries START after the UART reopens. */
    if(!profile&&dump_simple(f,DUMP_FORWARD,D_START,0,sizeof(MainDump),sw_get32(f->p+16))){
        active=0;hmi_link_fatal=H_ABORT;phase_done=1;return;
    }
    if(!active){
        if(f->type!=SW_LINK_MARK||f->seq!=0||f->boot!=link_boot(profile,0)||
           !link_marker_valid(f->p,LINK_BEGIN,profile)||f->p[6]||!e05_zero(f->p+32,48)){
            ++result.pre_errors;++hmi_link_pre_errors;return;
        }
        /* Startup noise before a valid BEGIN is reported separately. */
        result.pre_errors+=link_rx_hw_bad;hmi_link_pre_errors+=link_rx_hw_bad;link_rx_hw_bad=0;
        expected_seq=1;reverse_seq=0;phase_start=DWT->CYCCNT;
        if(!ack(f->p,LINK_READY,0u)){hmi_link_fatal=H_TX;phase_done=1;return;}
        poll_last=DWT->CYCCNT;next_probe=poll_last+SYNC_CLOCK/link_profiles[profile].probe_hz;
        ui_start=e06_ui;usb_start_drops=usbq.dropped_frames;usb_start_bytes=usbq.offered_bytes;
        active=1;hmi_link_waiting=0;return;
    }
    if(f->boot!=link_boot(profile,0)||f->seq!=(uint16_t)expected_seq){
        ++result.seq_bad;
    }
    expected_seq=(uint16_t)(f->seq+1u);
    if(f->type==SW_LINK_MARK){
        if(!link_marker_valid(f->p,LINK_END,profile)){++result.parse_bad;return;}
        active=0;
        (void)link_receive_end(&recv,f->p,profile);
        if(profile&&shadow_mask!=127u)++recv.bad_payload;
        /* Last reverse probe must be completely transmitted before reporting. */
        uint32_t t=DWT->CYCCNT;
        while(tx_busy){tx_poll();if((uint32_t)(DWT->CYCCNT-t)>SYNC_CLOCK/5u){++result.tx_bad;break;}}
        uint32_t bad=errors();
        if(!ack(f->p,LINK_REPORT,bad)){++result.tx_bad;hmi_link_fatal=H_TX;}
        else if(bad)hmi_link_fatal=H_REPORT;
        phase_done=1;return;
    }
    uint32_t before=recv.captures;
    int accepted=link_receive_data(&recv,f,profile);
    if(accepted&&f->type==SW_TELEMETRY){
        if(profile)shadow_mask|=e08_ack_mask(f->p,link_boot(profile,1),profile);
        e06_app_telemetry(f->p,f->boot,f->uptime);
    }
    if(profile==1u&&recv.captures!=before&&recv.captures<=2u){
        unsigned slot=recv.captures-1u;hmi_example_anchor[slot]=recv.cap_anchor;
        uint32_t hash=LINK_HASH_INIT;const uint8_t *raw=(const uint8_t *)recv.cap_data;
        for(unsigned k=0;k<sizeof recv.cap_data;++k)hash=dump_hash_step(hash,raw[k]);
        hmi_example_hash[slot]=hash;
    }
}
static __attribute__((optimize("O2"))) void service(void)
{
    uint32_t was_active=active,t=DWT->CYCCNT,gap=t-poll_last;poll_last=t;
    if(active&&gap>result.max_poll_gap)result.max_poll_gap=gap;
    uint32_t n=link_rx_available();if(n>256u)n=256u;
    for(unsigned i=0;i<n&&!phase_done;++i){
        SWFrame f;uint8_t wire_n=parser.n;
        uint8_t st=sw_byte(&parser,link_rx_byte(),(uint16_t)miliseconds,&f);
        if(st==SW_OK){
            if(f.boot==link_boot(profile,0)&&
                ((f.type==SW_LINK_MARK&&(link_marker_valid(f.p,LINK_BEGIN,profile)||link_marker_valid(f.p,LINK_END,profile)))||
                 (active&&link_kind(f.type)>=0))) (void)e06_offer(&usbq,parser.data,wire_n);
            receive_frame(&f);
        }
        else if(st!=SW_NONE){if(active)++result.parse_bad;else {++result.pre_errors;++hmi_link_pre_errors;}}
    }
    if(!phase_done){(void)link_rx_available();probe_service();}
    if(link_rx_dma_bad||link_rx_overruns||link_rx_snap_bad){hmi_link_fatal=H_RX;phase_done=1;}
    uint32_t dt=DWT->CYCCNT-t;
    if(was_active&&active&&dt>result.max_service_cycles)result.max_service_cycles=dt;
}
/* Reopen at a known baud after all acquisition/validation, even on failure.
 * HMI owns the durable snapshot; Main retries START if we timed out at 1 Mbaud. */
static void get_main_results(void){
    E06Dump rx={0};SWParser dp={0};uint8_t p[DUMP_PAYLOAD];
    hmi_main_dump_status=1;
    if(!uart_open(115200u)){hmi_main_dump_status=3;return;}
    uint32_t last=miliseconds,done_at=0;
    for(;;){
        uint32_t n=link_rx_available();
        if(link_rx_dma_bad||link_rx_overruns||link_rx_snap_bad){hmi_main_dump_status=4;break;}
        while(n--){
            SWFrame f;uint8_t wire_n=dp.n;
            if(sw_byte(&dp,link_rx_byte(),(uint16_t)miliseconds,&f)!=SW_OK)continue;
            if(dump_frame(&f,DUMP_FORWARD))(void)e06_offer(&usbq,dp.data,wire_n);
            uint32_t ackop=e06_dump_accept(&rx,&hmi_main_results,&f);
            hmi_main_dump_bytes=rx.r.offset;hmi_main_dump_hash=rx.r.hash;hmi_main_dump_errors=rx.r.errors;
            if(!ackop)continue;
            last=miliseconds;
            dump_packet(p,ackop,rx.r.offset,0,rx.r.want);
            if(!diag_tx(p,DUMP_REVERSE)){hmi_main_dump_status=4;goto end;}
            if(rx.r.done&&!done_at){
                if(hmi_main_results.version!=E08_MAIN_VERSION||hmi_main_results.done!=1u||
                   hmi_main_results.index>LINK_PROFILES){hmi_main_dump_status=4;goto end;}
                if(!hmi_main_results.fatal&&hmi_main_results.index==LINK_PROFILES){
                    for(unsigned k=0;k<LINK_PROFILES;++k){
                        E08Timing a=hmi_main_results.apply[k];
                        if(!e08_timing_ok(&a,k,link_profiles[k].pulses)){hmi_main_dump_status=4;goto end;}
                    }
                }
                hmi_main_dump_status=2;done_at=miliseconds;
                hmi_main_windows_hash=rx.windows_hash;
                for(unsigned k=0;k<2u;++k)hmi_main_example_hash[k]=rx.example_hash[k];
                if(hmi_link_results[1].status==H_PASS)e06_capture_match=(hmi_main_results.anchor[0]==hmi_example_anchor[0]&&hmi_main_results.anchor[1]==hmi_example_anchor[1]&&hmi_main_example_hash[0]==hmi_example_hash[0]&&hmi_main_example_hash[1]==hmi_example_hash[1])?1u:2u;
            }
        }
        usb_service(0);e06_app_step(0);
        if(done_at){if((uint32_t)(miliseconds-done_at)>=2500u)break;}
        else if((uint32_t)(miliseconds-last)>=22000u){hmi_main_dump_status=3;break;}
    }
end:
    uart_close();usb_snapshot();
}

/* USB-only reports: reuse existing COBS/CRC envelope, distinct boot and magic.
 * Preflight must reach the PC before the operator powers the Main. Reports
 * are not forwarded over UART and are outside measured workload counters. */
static uint8_t e07_usb_packet(const uint32_t words[E07_HMI_WORDS]){
    uint8_t b[SW_MAX_WIRE];
    uint8_t n=sw_encode(SW_LINK_DUMP,0,0,E08_USB_BOOT,(const uint8_t *)words,b);
    return n?CDC_Transmit_FS(b,n):USBD_FAIL;
}
static void e07_ready_service(void){
    static uint8_t pending;
    uint32_t epoch;
    if(CDC_TakeUsbRequests(&epoch)&64u)pending=1;
    (void)epoch;
    if(pending){
        uint32_t p[E07_HMI_WORDS]={E08_USB_MAGIC,E07_READY,E08_HMI_VERSION};
        if(e07_usb_packet(p)==USBD_OK)pending=0;
    }
}
static int e07_report_packet(const uint32_t *p){
    uint32_t start=miliseconds;
    do{
        if(e07_usb_packet(p)==USBD_OK)return 1;
        e06_app_step(0);
    }while((uint32_t)(miliseconds-start)<2500u);
    return 0;
}
static void e07_report(void){
    for(unsigned i=0;i<LINK_PROFILES;++i){
        const volatile HmiLinkResult *r=&hmi_link_results[i];
        const volatile AppProfile *a=&e06_profile_results[i];
        uint32_t p[E07_HMI_WORDS]={E08_USB_MAGIC,E07_PROFILE,i,r->status,r->baud,
            r->frames[0],r->frames[1],r->frames[2],r->frames[3],r->bytes,r->pulses,r->wave_samples,r->wave_gaps,
            r->captures,r->capture_samples,r->hash,r->error_bits,r->max_backlog,r->max_poll_gap,r->max_service_cycles,
            a->max_app_cycles,a->max_usb_cycles,a->usb_drops,e07_ack_masks[i],r->probes_sent,a->ui.auto_pages};
        if(!e07_report_packet(p))return;
    }
    uint32_t p[E07_HMI_WORDS]={E08_USB_MAGIC,E07_FINAL,hmi_link_version,e06_app_ready,hmi_link_done,hmi_link_fatal,
        hmi_link_index,hmi_main_dump_status,hmi_main_dump_bytes,hmi_main_dump_errors,hmi_main_dump_hash,e06_capture_match,
        e06_usb_status,e06_usb_stats.offered_frames,e06_usb_stats.offered_bytes,e06_usb_stats.dropped_frames,
        e06_usb_stats.dropped_bytes,e06_usb_stats.accepted_bytes,e06_usb_stats.peak,e06_usb_stats.remaining,
        e06_usb_stats.attempts,e06_usb_stats.busy,e06_usb_stats.fail,e06_usb_stats.success,
        hmi_main_results.version,hmi_main_results.fatal};
    (void)e07_report_packet(p);
}
int main(void)
{
    HAL_Init();SystemClock_Config();
    MX_GPIO_Init();MX_DMA_Init();MX_ADC1_Init();MX_SPI1_Init();MX_TIM2_Init();MX_USB_Device_Init();
    NVIC_DisableIRQ(DMA1_Channel3_IRQn);
    link_rx_gpio();
    LL_AHB1_GRP1_EnableClock(LL_AHB1_GRP1_PERIPH_DMAMUX1|LL_AHB1_GRP1_PERIPH_DMA1);
    LL_APB2_GRP1_EnableClock(LL_APB2_GRP1_PERIPH_USART1);
    NVIC_SetPriorityGrouping(NVIC_PRIORITYGROUP_4);
    NVIC_SetPriority(DMA1_Channel4_IRQn,1);
    CoreDebug->DEMCR|=CoreDebug_DEMCR_TRCENA_Msk;DWT->CYCCNT=0;DWT->CTRL|=DWT_CTRL_CYCCNTENA_Msk;
    hmi_link_version=E08_HMI_VERSION;e06_usb_status=1u;
    e06_app_init();e06_app_ready=1u;
    for(profile=0;profile<LINK_PROFILES;++profile){
        hmi_link_index=profile;phase_reset();
        if(!uart_open(link_profiles[profile].baud)){hmi_link_fatal=H_INIT;save_result(H_INIT);break;}
        hmi_link_waiting=1;
        while(!phase_done){
            service();
            if(!profile&&!active&&!phase_done)e07_ready_service();
            if(!phase_done){e06_app_diag(result.parse_bad+result.seq_bad+link_rx_dma_bad+link_rx_overruns+link_rx_hw_bad);workload();}
            if((active||profile)&&(uint32_t)(DWT->CYCCNT-phase_start)>10u*SYNC_CLOCK){
                hmi_link_fatal=H_TIMEOUT;break;
            }
        }
        save_result(hmi_link_fatal?hmi_link_fatal:H_PASS);
        uart_close();hmi_link_waiting=0;
        if(hmi_link_fatal)break;
        hmi_link_index=profile+1u;
    }
    hmi_link_done=1;
    get_main_results();
    uint32_t t=miliseconds;
    while(e06_used(&usbq)&&(uint32_t)(miliseconds-t)<2500u){usb_service(1);e06_app_step(0);}
    usb_snapshot();e06_usb_status=(!e06_used(&usbq)&&!usbq.dropped_frames&&usbq.accepted_bytes==usbq.offered_bytes)?2u:3u;
    e07_report();
    while(1){e06_app_step(0);}
}
void SystemClock_Config(void)
{
  LL_FLASH_SetLatency(LL_FLASH_LATENCY_4);
  while(LL_FLASH_GetLatency() != LL_FLASH_LATENCY_4)
  {
  }
  LL_PWR_SetRegulVoltageScaling(LL_PWR_REGU_VOLTAGE_SCALE1);
  LL_RCC_HSE_Enable();
   /* Wait till HSE is ready */
  while(LL_RCC_HSE_IsReady() != 1)
  {
  }

  LL_RCC_HSI48_Enable();
   /* Wait till HSI48 is ready */
  while(LL_RCC_HSI48_IsReady() != 1)
  {
  }

  LL_RCC_PLL_ConfigDomain_SYS(LL_RCC_PLLSOURCE_HSE, LL_RCC_PLLM_DIV_5, 75, LL_RCC_PLLR_DIV_2);
  LL_RCC_PLL_ConfigDomain_ADC(LL_RCC_PLLSOURCE_HSE, LL_RCC_PLLM_DIV_5, 75, LL_RCC_PLLP_DIV_20);
  LL_RCC_PLL_EnableDomain_SYS();
  LL_RCC_PLL_EnableDomain_ADC();
  LL_RCC_PLL_Enable();
   /* Wait till PLL is ready */
  while(LL_RCC_PLL_IsReady() != 1)
  {
  }

  LL_RCC_SetSysClkSource(LL_RCC_SYS_CLKSOURCE_PLL);
  LL_RCC_SetAHBPrescaler(LL_RCC_SYSCLK_DIV_2);
   /* Wait till System clock is ready */
  while(LL_RCC_GetSysClkSource() != LL_RCC_SYS_CLKSOURCE_STATUS_PLL)
  {
  }

  /* Insure 1us transition state at intermediate medium speed clock*/
  for (__IO uint32_t i = (170 >> 1); i !=0; i--);

  /* Set AHB prescaler*/
  LL_RCC_SetAHBPrescaler(LL_RCC_SYSCLK_DIV_1);
  LL_RCC_SetAPB1Prescaler(LL_RCC_APB1_DIV_1);
  LL_RCC_SetAPB2Prescaler(LL_RCC_APB2_DIV_1);
  LL_SetSystemCoreClock(150000000);

   /* Update the time base */
  if (HAL_InitTick (TICK_INT_PRIORITY) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief ADC1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_ADC1_Init(void)
{

  /* USER CODE BEGIN ADC1_Init 0 */

  /* USER CODE END ADC1_Init 0 */

  LL_ADC_InitTypeDef ADC_InitStruct = {0};
  LL_ADC_REG_InitTypeDef ADC_REG_InitStruct = {0};
  LL_ADC_CommonInitTypeDef ADC_CommonInitStruct = {0};

  LL_GPIO_InitTypeDef GPIO_InitStruct = {0};

  LL_RCC_SetADCClockSource(LL_RCC_ADC12_CLKSOURCE_PLL);

  /* Peripheral clock enable */
  LL_AHB2_GRP1_EnableClock(LL_AHB2_GRP1_PERIPH_ADC12);

  LL_AHB2_GRP1_EnableClock(LL_AHB2_GRP1_PERIPH_GPIOA);
  /**ADC1 GPIO Configuration
  PA1   ------> ADC1_IN2
  PA2   ------> ADC1_IN3
  PA3   ------> ADC1_IN4
  */
  GPIO_InitStruct.Pin = ADC_PER_Pin;
  GPIO_InitStruct.Mode = LL_GPIO_MODE_ANALOG;
  GPIO_InitStruct.Pull = LL_GPIO_PULL_NO;
  LL_GPIO_Init(ADC_PER_GPIO_Port, &GPIO_InitStruct);

  GPIO_InitStruct.Pin = ADC_FREQ_Pin;
  GPIO_InitStruct.Mode = LL_GPIO_MODE_ANALOG;
  GPIO_InitStruct.Pull = LL_GPIO_PULL_NO;
  LL_GPIO_Init(ADC_FREQ_GPIO_Port, &GPIO_InitStruct);

  GPIO_InitStruct.Pin = ADC_SUP_Pin;
  GPIO_InitStruct.Mode = LL_GPIO_MODE_ANALOG;
  GPIO_InitStruct.Pull = LL_GPIO_PULL_NO;
  LL_GPIO_Init(ADC_SUP_GPIO_Port, &GPIO_InitStruct);

  /* ADC1 DMA Init */

  /* ADC1 Init */
  LL_DMA_SetPeriphRequest(DMA1, LL_DMA_CHANNEL_1, LL_DMAMUX_REQ_ADC1);

  LL_DMA_SetDataTransferDirection(DMA1, LL_DMA_CHANNEL_1, LL_DMA_DIRECTION_PERIPH_TO_MEMORY);

  LL_DMA_SetChannelPriorityLevel(DMA1, LL_DMA_CHANNEL_1, LL_DMA_PRIORITY_LOW);

  LL_DMA_SetMode(DMA1, LL_DMA_CHANNEL_1, LL_DMA_MODE_CIRCULAR);

  LL_DMA_SetPeriphIncMode(DMA1, LL_DMA_CHANNEL_1, LL_DMA_PERIPH_NOINCREMENT);

  LL_DMA_SetMemoryIncMode(DMA1, LL_DMA_CHANNEL_1, LL_DMA_MEMORY_INCREMENT);

  LL_DMA_SetPeriphSize(DMA1, LL_DMA_CHANNEL_1, LL_DMA_PDATAALIGN_HALFWORD);

  LL_DMA_SetMemorySize(DMA1, LL_DMA_CHANNEL_1, LL_DMA_MDATAALIGN_HALFWORD);

  /* USER CODE BEGIN ADC1_Init 1 */

  /* USER CODE END ADC1_Init 1 */

  /** Common config
  */
  ADC_InitStruct.Resolution = LL_ADC_RESOLUTION_12B;
  ADC_InitStruct.DataAlignment = LL_ADC_DATA_ALIGN_RIGHT;
  ADC_InitStruct.LowPowerMode = LL_ADC_LP_MODE_NONE;
  LL_ADC_Init(ADC1, &ADC_InitStruct);
  ADC_REG_InitStruct.TriggerSource = LL_ADC_REG_TRIG_SOFTWARE;
  ADC_REG_InitStruct.SequencerLength = LL_ADC_REG_SEQ_SCAN_ENABLE_3RANKS;
  ADC_REG_InitStruct.SequencerDiscont = LL_ADC_REG_SEQ_DISCONT_DISABLE;
  ADC_REG_InitStruct.ContinuousMode = LL_ADC_REG_CONV_SINGLE;
  ADC_REG_InitStruct.DMATransfer = LL_ADC_REG_DMA_TRANSFER_UNLIMITED;
  ADC_REG_InitStruct.Overrun = LL_ADC_REG_OVR_DATA_OVERWRITTEN;
  LL_ADC_REG_Init(ADC1, &ADC_REG_InitStruct);
  LL_ADC_SetGainCompensation(ADC1, 0);
  LL_ADC_SetOverSamplingScope(ADC1, LL_ADC_OVS_DISABLE);
  ADC_CommonInitStruct.CommonClock = LL_ADC_CLOCK_ASYNC_DIV12;
  ADC_CommonInitStruct.Multimode = LL_ADC_MULTI_INDEPENDENT;
  LL_ADC_CommonInit(__LL_ADC_COMMON_INSTANCE(ADC1), &ADC_CommonInitStruct);

  /* Disable ADC deep power down (enabled by default after reset state) */
  LL_ADC_DisableDeepPowerDown(ADC1);
  /* Enable ADC internal voltage regulator */
  LL_ADC_EnableInternalRegulator(ADC1);
  /* Delay for ADC internal voltage regulator stabilization. */
  /* Compute number of CPU cycles to wait for, from delay in us. */
  /* Note: Variable divided by 2 to compensate partially */
  /* CPU processing cycles (depends on compilation optimization). */
  /* Note: If system core clock frequency is below 200kHz, wait time */
  /* is only a few CPU processing cycles. */
  uint32_t wait_loop_index;
  wait_loop_index = ((LL_ADC_DELAY_INTERNAL_REGUL_STAB_US * (SystemCoreClock / (100000 * 2))) / 10);
  while(wait_loop_index != 0)
  {
    wait_loop_index--;
  }

  /** Configure Regular Channel
  */
  LL_ADC_REG_SetSequencerRanks(ADC1, LL_ADC_REG_RANK_1, LL_ADC_CHANNEL_2);
  LL_ADC_SetChannelSamplingTime(ADC1, LL_ADC_CHANNEL_2, LL_ADC_SAMPLINGTIME_47CYCLES_5);
  LL_ADC_SetChannelSingleDiff(ADC1, LL_ADC_CHANNEL_2, LL_ADC_SINGLE_ENDED);

  /** Configure Regular Channel
  */
  LL_ADC_REG_SetSequencerRanks(ADC1, LL_ADC_REG_RANK_2, LL_ADC_CHANNEL_3);
  LL_ADC_SetChannelSamplingTime(ADC1, LL_ADC_CHANNEL_3, LL_ADC_SAMPLINGTIME_47CYCLES_5);
  LL_ADC_SetChannelSingleDiff(ADC1, LL_ADC_CHANNEL_3, LL_ADC_SINGLE_ENDED);

  /** Configure Regular Channel
  */
  LL_ADC_REG_SetSequencerRanks(ADC1, LL_ADC_REG_RANK_3, LL_ADC_CHANNEL_4);
  LL_ADC_SetChannelSamplingTime(ADC1, LL_ADC_CHANNEL_4, LL_ADC_SAMPLINGTIME_47CYCLES_5);
  LL_ADC_SetChannelSingleDiff(ADC1, LL_ADC_CHANNEL_4, LL_ADC_SINGLE_ENDED);
  /* USER CODE BEGIN ADC1_Init 2 */


  /* USER CODE END ADC1_Init 2 */

}

/**
  * @brief SPI1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI1_Init(void)
{

  /* USER CODE BEGIN SPI1_Init 0 */

  /* USER CODE END SPI1_Init 0 */

  LL_SPI_InitTypeDef SPI_InitStruct = {0};

  LL_GPIO_InitTypeDef GPIO_InitStruct = {0};

  /* Peripheral clock enable */
  LL_APB2_GRP1_EnableClock(LL_APB2_GRP1_PERIPH_SPI1);

  LL_AHB2_GRP1_EnableClock(LL_AHB2_GRP1_PERIPH_GPIOA);
  /**SPI1 GPIO Configuration
  PA5   ------> SPI1_SCK
  PA6   ------> SPI1_MISO
  PA7   ------> SPI1_MOSI
  */
  GPIO_InitStruct.Pin = DISP_SCK_Pin;
  GPIO_InitStruct.Mode = LL_GPIO_MODE_ALTERNATE;
  GPIO_InitStruct.Speed = LL_GPIO_SPEED_FREQ_MEDIUM;
  GPIO_InitStruct.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
  GPIO_InitStruct.Pull = LL_GPIO_PULL_NO;
  GPIO_InitStruct.Alternate = LL_GPIO_AF_5;
  LL_GPIO_Init(DISP_SCK_GPIO_Port, &GPIO_InitStruct);

  GPIO_InitStruct.Pin = DISP_MISO_Pin;
  GPIO_InitStruct.Mode = LL_GPIO_MODE_ALTERNATE;
  GPIO_InitStruct.Speed = LL_GPIO_SPEED_FREQ_LOW;
  GPIO_InitStruct.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
  GPIO_InitStruct.Pull = LL_GPIO_PULL_NO;
  GPIO_InitStruct.Alternate = LL_GPIO_AF_5;
  LL_GPIO_Init(DISP_MISO_GPIO_Port, &GPIO_InitStruct);

  GPIO_InitStruct.Pin = DISP_MOSI_Pin;
  GPIO_InitStruct.Mode = LL_GPIO_MODE_ALTERNATE;
  GPIO_InitStruct.Speed = LL_GPIO_SPEED_FREQ_MEDIUM;
  GPIO_InitStruct.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
  GPIO_InitStruct.Pull = LL_GPIO_PULL_NO;
  GPIO_InitStruct.Alternate = LL_GPIO_AF_5;
  LL_GPIO_Init(DISP_MOSI_GPIO_Port, &GPIO_InitStruct);

  /* SPI1 DMA Init */

  /* SPI1_TX Init */
  LL_DMA_SetPeriphRequest(DMA1, LL_DMA_CHANNEL_2, LL_DMAMUX_REQ_SPI1_TX);

  LL_DMA_SetDataTransferDirection(DMA1, LL_DMA_CHANNEL_2, LL_DMA_DIRECTION_MEMORY_TO_PERIPH);

  LL_DMA_SetChannelPriorityLevel(DMA1, LL_DMA_CHANNEL_2, LL_DMA_PRIORITY_LOW);

  LL_DMA_SetMode(DMA1, LL_DMA_CHANNEL_2, LL_DMA_MODE_NORMAL);

  LL_DMA_SetPeriphIncMode(DMA1, LL_DMA_CHANNEL_2, LL_DMA_PERIPH_NOINCREMENT);

  LL_DMA_SetMemoryIncMode(DMA1, LL_DMA_CHANNEL_2, LL_DMA_MEMORY_INCREMENT);

  LL_DMA_SetPeriphSize(DMA1, LL_DMA_CHANNEL_2, LL_DMA_PDATAALIGN_BYTE);

  LL_DMA_SetMemorySize(DMA1, LL_DMA_CHANNEL_2, LL_DMA_MDATAALIGN_BYTE);

  /* USER CODE BEGIN SPI1_Init 1 */

  /* USER CODE END SPI1_Init 1 */
  /* SPI1 parameter configuration*/
  SPI_InitStruct.TransferDirection = LL_SPI_FULL_DUPLEX;
  SPI_InitStruct.Mode = LL_SPI_MODE_MASTER;
  SPI_InitStruct.DataWidth = LL_SPI_DATAWIDTH_8BIT;
  SPI_InitStruct.ClockPolarity = LL_SPI_POLARITY_LOW;
  SPI_InitStruct.ClockPhase = LL_SPI_PHASE_1EDGE;
  SPI_InitStruct.NSS = LL_SPI_NSS_SOFT;
  SPI_InitStruct.BaudRate = LL_SPI_BAUDRATEPRESCALER_DIV16;
  SPI_InitStruct.BitOrder = LL_SPI_MSB_FIRST;
  SPI_InitStruct.CRCCalculation = LL_SPI_CRCCALCULATION_DISABLE;
  SPI_InitStruct.CRCPoly = 7;
  LL_SPI_Init(SPI1, &SPI_InitStruct);
  LL_SPI_SetStandard(SPI1, LL_SPI_PROTOCOL_MOTOROLA);
  LL_SPI_EnableNSSPulseMgt(SPI1);
  /* USER CODE BEGIN SPI1_Init 2 */
  LL_SPI_SetRxFIFOThreshold(SPI1, LL_SPI_RX_FIFO_TH_QUARTER);

  /* USER CODE END SPI1_Init 2 */

}

/**
  * @brief TIM2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM2_Init(void)
{

  /* USER CODE BEGIN TIM2_Init 0 */

  /* USER CODE END TIM2_Init 0 */

  LL_TIM_InitTypeDef TIM_InitStruct = {0};

  /* Peripheral clock enable */
  LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_TIM2);

  /* TIM2 interrupt Init */
  NVIC_SetPriority(TIM2_IRQn, NVIC_EncodePriority(NVIC_GetPriorityGrouping(),0, 0));
  NVIC_EnableIRQ(TIM2_IRQn);

  /* USER CODE BEGIN TIM2_Init 1 */

  /* USER CODE END TIM2_Init 1 */
  TIM_InitStruct.Prescaler = 149;
  TIM_InitStruct.CounterMode = LL_TIM_COUNTERMODE_UP;
  TIM_InitStruct.Autoreload = 199;
  TIM_InitStruct.ClockDivision = LL_TIM_CLOCKDIVISION_DIV1;
  LL_TIM_Init(TIM2, &TIM_InitStruct);
  LL_TIM_DisableARRPreload(TIM2);
  LL_TIM_SetClockSource(TIM2, LL_TIM_CLOCKSOURCE_INTERNAL);
  LL_TIM_SetTriggerOutput(TIM2, LL_TIM_TRGO_RESET);
  LL_TIM_DisableMasterSlaveMode(TIM2);
  /* USER CODE BEGIN TIM2_Init 2 */

  /* USER CODE END TIM2_Init 2 */

}

/**
  * Enable DMA controller clock
  */
static void MX_DMA_Init(void)
{

  /* Init with LL driver */
  /* DMA controller clock enable */
  LL_AHB1_GRP1_EnableClock(LL_AHB1_GRP1_PERIPH_DMAMUX1);
  LL_AHB1_GRP1_EnableClock(LL_AHB1_GRP1_PERIPH_DMA1);

  /* DMA interrupt init */
  /* DMA1_Channel1_IRQn interrupt configuration */
  NVIC_SetPriority(DMA1_Channel1_IRQn, NVIC_EncodePriority(NVIC_GetPriorityGrouping(),0, 0));
  NVIC_EnableIRQ(DMA1_Channel1_IRQn);
  /* DMA1_Channel2_IRQn interrupt configuration */
  NVIC_SetPriority(DMA1_Channel2_IRQn, NVIC_EncodePriority(NVIC_GetPriorityGrouping(),0, 0));
  NVIC_EnableIRQ(DMA1_Channel2_IRQn);
  /* DMA1_Channel3_IRQn interrupt configuration */
  NVIC_SetPriority(DMA1_Channel3_IRQn, NVIC_EncodePriority(NVIC_GetPriorityGrouping(),0, 0));
  NVIC_EnableIRQ(DMA1_Channel3_IRQn);
  /* DMA1_Channel4_IRQn interrupt configuration */
  NVIC_SetPriority(DMA1_Channel4_IRQn, NVIC_EncodePriority(NVIC_GetPriorityGrouping(),0, 0));
  NVIC_EnableIRQ(DMA1_Channel4_IRQn);

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  LL_GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  LL_AHB2_GRP1_EnableClock(LL_AHB2_GRP1_PERIPH_GPIOF);
  LL_AHB2_GRP1_EnableClock(LL_AHB2_GRP1_PERIPH_GPIOA);
  LL_AHB2_GRP1_EnableClock(LL_AHB2_GRP1_PERIPH_GPIOB);

  /**/
  LL_GPIO_ResetOutputPin(ST_LED_GPIO_Port, ST_LED_Pin);

  /**/
  LL_GPIO_ResetOutputPin(DISP_CS_GPIO_Port, DISP_CS_Pin);

  /**/
  LL_GPIO_ResetOutputPin(DISP_DC_GPIO_Port, DISP_DC_Pin);

  /**/
  LL_GPIO_ResetOutputPin(DISP_RST_GPIO_Port, DISP_RST_Pin);

  /**/
  LL_GPIO_SetOutputPin(TCH_CS_GPIO_Port, TCH_CS_Pin);

  /**/
  GPIO_InitStruct.Pin = ST_LED_Pin;
  GPIO_InitStruct.Mode = LL_GPIO_MODE_OUTPUT;
  GPIO_InitStruct.Speed = LL_GPIO_SPEED_FREQ_LOW;
  GPIO_InitStruct.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
  GPIO_InitStruct.Pull = LL_GPIO_PULL_NO;
  LL_GPIO_Init(ST_LED_GPIO_Port, &GPIO_InitStruct);

  /**/
  GPIO_InitStruct.Pin = DISP_CS_Pin;
  GPIO_InitStruct.Mode = LL_GPIO_MODE_OUTPUT;
  GPIO_InitStruct.Speed = LL_GPIO_SPEED_FREQ_LOW;
  GPIO_InitStruct.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
  GPIO_InitStruct.Pull = LL_GPIO_PULL_NO;
  LL_GPIO_Init(DISP_CS_GPIO_Port, &GPIO_InitStruct);

  /**/
  GPIO_InitStruct.Pin = DISP_DC_Pin;
  GPIO_InitStruct.Mode = LL_GPIO_MODE_OUTPUT;
  GPIO_InitStruct.Speed = LL_GPIO_SPEED_FREQ_LOW;
  GPIO_InitStruct.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
  GPIO_InitStruct.Pull = LL_GPIO_PULL_NO;
  LL_GPIO_Init(DISP_DC_GPIO_Port, &GPIO_InitStruct);

  /**/
  GPIO_InitStruct.Pin = LL_GPIO_PIN_8;
  GPIO_InitStruct.Mode = LL_GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = LL_GPIO_PULL_NO;
  LL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /**/
  GPIO_InitStruct.Pin = LL_GPIO_PIN_9;
  GPIO_InitStruct.Mode = LL_GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = LL_GPIO_PULL_NO;
  LL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /**/
  GPIO_InitStruct.Pin = DISP_RST_Pin;
  GPIO_InitStruct.Mode = LL_GPIO_MODE_OUTPUT;
  GPIO_InitStruct.Speed = LL_GPIO_SPEED_FREQ_LOW;
  GPIO_InitStruct.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
  GPIO_InitStruct.Pull = LL_GPIO_PULL_NO;
  LL_GPIO_Init(DISP_RST_GPIO_Port, &GPIO_InitStruct);

  /**/
  GPIO_InitStruct.Pin = TCH_CS_Pin;
  GPIO_InitStruct.Mode = LL_GPIO_MODE_OUTPUT;
  GPIO_InitStruct.Speed = LL_GPIO_SPEED_FREQ_LOW;
  GPIO_InitStruct.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
  GPIO_InitStruct.Pull = LL_GPIO_PULL_NO;
  LL_GPIO_Init(TCH_CS_GPIO_Port, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}

#ifdef  USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
