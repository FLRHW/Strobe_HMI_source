/* E16: explicit output interlock and calibration and saved capacitance. */
#include "main.h"
#include "usb_device.h"
#include "usbd_cdc_if.h"
#include "e06_app.h"
#pragma GCC push_options
#pragma GCC optimize ("O2")
#include "e13_live.h"
#include "e19_diag.h"
#include "e20_recovery.h"
#include "hmi_diag_data.h"
#include "e25_hmi.h"
#include "e42_control.h"
extern HmiLinkDiagnostics link_diag;
#define LINK_RX_N 4096u
#include "e05b_dma.h"

#define E06_FIFO_N 4096u
#include "e06_buffer.h"
#pragma GCC pop_options

void SystemClock_Config(void);
static void MX_GPIO_Init(void);static void MX_DMA_Init(void);static void MX_ADC1_Init(void);static void MX_SPI1_Init(void);static void MX_TIM2_Init(void);
extern volatile uint32_t miliseconds;
extern void e07_app_request(uint32_t boot,uint32_t id);
extern void e07_app_settings(uint32_t out[4]);
extern void e10_app_invalidate(void);
extern void e37_encoder_diag(uint32_t out[4]);
extern uint8_t CDC_TakeE10Requests(void);
extern uint8_t CDC_TakeE20Requests(void);
extern E42Command CDC_TakeE42Command(void);
extern bool e42_app_reduce(uint32_t f,uint32_t w);
static E42Command e42_last;
static uint32_t e42_result;
extern void e11_app_adopt_cap(uint32_t cap);
#ifdef DEBUG
#include "e22_bench.h"
extern E22Command CDC_TakeE22Command(bool *keep);
extern bool e22_app_ready(void);
extern uint32_t e28_ui_blockers(void);
extern bool e22_app_set(uint32_t f,uint32_t w);
static bool e22_active,e22_report_pending;
static uint8_t e24_arm_stage;
static uint32_t e22_stamp,e22_serial,e22_result,e22_op,e22_freq,e22_width;
#endif
static uint32_t nv_seen,cal_busy;
uint32_t e11_ui_cap=400,e11_ui_generation,e11_ui_saved_mask,e11_ui_zero_mask,e11_ui_preview_mask,e11_ui_preview_id;
uint32_t e11_ui_scale_mask,e11_ui_scaled[2],e11_ui_ref,e11_ui_cal_raw[2],e11_ui_cal_result,e11_ui_slots,e11_ui_save_result;
uint32_t e11_ui_mask=5;
uint32_t e15_ui_arm_token,e15_ui_cal_open,e15_ui_current_ma,e15_ui_izero,e15_ui_ihigh,e15_ui_iref;
uint32_t e13_ui_count[2],e13_ui_err[2],e13_ui_confirm,e14_ui_extrap;
uint32_t e16_ui[12],e16_ui_id,e16_ui_ms;
uint32_t e17_ui[12],e17_ui_id,e17_ui_ms;
uint32_t e18_ui_fault,e18_ui_pulses,e18_ui_age,e18_ui_saved_count[2],e18_ui_saved_max[2],e18_ui_draft_max[2];
uint32_t e18_ui_saved_gen[2],e18_ui_draft_id[2],e18_ui_current_draft;
uint32_t e18_ui_extra[12],e18_ui_extra_id,e18_ui_extra_ms;
uint8_t e18_ui_reports;
static uint32_t local_op,local_arg,local_ref;
void e11_app_cal_request(uint32_t op,uint32_t arg,uint32_t ref){
    e13_ui_confirm=0;local_op=op;local_arg=arg;local_ref=ref;
}

static E06Fifo usbq;
static SWParser parser;
static SWPeer main_peer;
static E20Recovery rx_recovery;
static uint8_t bench_inject;
static uint32_t bench_inject_until;
static uint32_t session,request_id,command_id,command_op,command_arg,command_ref,connected,paused,hello_sent;
static uint32_t reverse_seq,tx_busy,txlen,next_probe,last_main_ms,configured_id,requested_pending;
static uint32_t stream,usb_epoch,usb_seq,usb_fail,usb_busy,usb_due,usb_hello,rx_bad,tx_bad,seq_bad,max_gap,max_app,probe_missed;
static E07Tuple requested;
static uint8_t txbuf[SW_MAX_WIRE];
uint32_t e10_ui_state=E10_WAIT,e10_ui_raw[3],e10_ui_raw_valid,e10_ui_raw_ms,e10_ui_last_status;
static uint32_t ctl_op,poll_last;
static uint32_t usb_stall_max,usb_backlog_since,usb_stall_active;
E25Settings e25_saved,e25_wanted;
uint32_t e25_ui[12];
bool e25_pending,e25_rejected;
static bool e25_seen,e25_synced;
static uint32_t e25_stamp,e25_sent,e25_sent_session;
static uint32_t main_arm_blockers,main_arm_stamp,last_recovery,last_recovery_ms;
static uint32_t last_denied_op,last_denied_result;
bool e25_fresh(uint32_t now){return connected&&!paused&&e25_seen&&(uint32_t)(now-e25_stamp)<2500u;}
static uint32_t contract_peer;
static bool e30_pair(uint32_t now){
    return connected&&!paused&&contract_peer==session&&link_diag.main_valid&&
        (uint32_t)(now-link_diag.main_stamp)<2500u&&
        e39_compatible(link_diag.main_contract,link_diag.main_caps);
}
bool e25_editable(uint32_t now){return e30_pair(now)&&e25_fresh(now)&&!e25_pending&&!(e25_ui[3]&E25_FULL)&&
    e10_ui_state==E10_INHIBITED&&!command_op&&!local_op&&!cal_busy&&!e15_ui_cal_open;}
bool e25_arm_ready(uint32_t now){return e30_pair(now)&&e25_fresh(now)&&e25_synced&&!e25_pending&&!e25_rejected&&(e25_ui[3]&E25_SAVE);}

/* Priority-coded current reason. Actual Main guard stays authoritative. */
uint32_t e37_blocker(uint32_t now){
    if(!paused&&link_diag.main_valid&&(uint32_t)(now-link_diag.main_stamp)<2500u&&
       !e39_compatible(link_diag.main_contract,link_diag.main_caps))return 2u;
    if(!connected||paused)return 1u;
    if(!e30_pair(now))return 3u;
    if(!e25_fresh(now))return 4u;
    if(e25_rejected)return 5u;
    if(e25_pending)return 6u;
    if(!(e25_ui[3]&E25_SAVE))return 7u;
    if(e25_ui[3]&E25_FULL)return 8u;
    if(!e25_synced)return 9u;
    if(cal_busy||e15_ui_cal_open)return 10u;
    if(e10_ui_state!=E10_INHIBITED)return 0u;
    if(command_op||local_op)return 11u;
    if(!configured_id||requested_pending||configured_id!=request_id)return 12u;
    if(now-main_arm_stamp<2500u&&main_arm_blockers){
        for(unsigned i=0;i<7u;++i)if(main_arm_blockers&(1u<<i))return 13u+i;
    }
    if(last_denied_result)return 20u;
    return 0u;
}
void e15_app_prepare(void){
    e15_ui_arm_token=0;local_op=E15_ARM_PREP;local_arg=configured_id;local_ref=0;
}
bool e15_app_confirm(void){
    if(!e25_arm_ready(miliseconds)||!e15_ui_arm_token||!connected||paused||e15_ui_cal_open||!configured_id||requested_pending||configured_id!=request_id||command_op||e10_ui_state!=E10_INHIBITED)return false;
    local_op=E10_ARM;local_arg=configured_id;local_ref=e15_ui_arm_token;e15_ui_arm_token=0;return true;
}
void e10_app_toggle(void){e15_ui_arm_token=0;local_op=E10_DISARM;local_arg=local_ref=0;}
void hmi_link_rx_irq(void){link_rx_handle_irq();}
/* Send binary COBS packets on the real USB CDC endpoint; never block UART.
 * UserTxBufferFS is copied by CDC_Transmit_FS; count acceptance, not host delivery. */
static void usb_service(uint32_t force){
    static uint32_t last_try;uint32_t now=miliseconds,n=e06_used(&usbq);
    if(!n){usb_stall_active=0;return;}
    if(!usb_stall_active){usb_stall_active=1;usb_backlog_since=now;}
    uint32_t stall=now-usb_backlog_since;if(stall>usb_stall_max)usb_stall_max=stall;
    if(now-last_try<1u)return;
    if(!force&&n<512u&&now-last_try<5u)return;
    last_try=now;n=e06_contiguous(&usbq);if(n>512u)n=512u;
    uint8_t st=CDC_Transmit_FS(usbq.buf+(usbq.tail&(E06_FIFO_N-1u)),(uint16_t)n);
    if(st==USBD_OK){e06_consume(&usbq,n);usb_backlog_since=now;usb_stall_active=e06_used(&usbq)!=0;}
    else if(st==USBD_BUSY)++usb_busy;
    else ++usb_fail;
}
static void usb_forward(const uint8_t *p,uint32_t n){if(stream){if(e06_used(&usbq)>=512u)usb_service(1);(void)e06_offer(&usbq,p,n);if(e06_used(&usbq)>=512u)usb_service(1);}}
static void note_recovery(uint8_t reason){
    if(connected){++link_diag.local[D_LOSS];++link_diag.peer_changes;last_recovery=reason;last_recovery_ms=miliseconds;}
    if(e10_ui_state>=E10_ARMED&&e10_ui_state<=E10_STOPPING)link_diag.hmi_reason=reason;
}
static void new_session(void){
#ifdef DEBUG
    e24_arm_stage=0;
    if(e22_active){e22_active=false;e22_report_pending=true;}
#endif
    contract_peer=0;link_diag.cap_editable=false;e25_seen=e25_synced=false;main_arm_stamp=main_arm_blockers=last_denied_op=last_denied_result=0;
    rx_recovery=(E20Recovery){0};bench_inject=0;
    session+=1u;if(!session)session=0xe1711000u;
    local_op=local_arg=local_ref=0;e15_ui_arm_token=e15_ui_cal_open=0;
    connected=hello_sent=0;request_id=0;command_id=1;command_op=E10_HELLO;command_arg=0;
    configured_id=requested_pending=0;next_probe=miliseconds;
    e07_app_request(0,0);e10_app_invalidate();e10_ui_raw_valid=0;
    e10_ui_state=E10_WAIT;nv_seen=cal_busy=0;e11_ui_scale_mask=e11_ui_zero_mask=e11_ui_preview_mask=e11_ui_preview_id=e11_ui_cal_result=0;
    e18_ui_extra_id=e18_ui_extra_ms=e18_ui_fault=e18_ui_pulses=e18_ui_current_draft=0;memset(e18_ui_extra,0,sizeof e18_ui_extra);e18_ui_saved_gen[0]=e18_ui_saved_gen[1]=e18_ui_draft_id[0]=e18_ui_draft_id[1]=0;e11_ui_saved_mask=0;e16_ui_id=e17_ui_id=0;e18_ui_reports=0;memset(e17_ui,0,sizeof e17_ui);memset(e16_ui,0,sizeof e16_ui);e14_ui_extrap=0;e13_ui_count[0]=e13_ui_count[1]=e13_ui_err[0]=e13_ui_err[1]=e13_ui_confirm=0;
}
static bool issue_command(uint32_t op,uint32_t arg,uint32_t ref){
    if(!connected||paused||!nv_seen)return false;
    if(op!=E10_DISARM&&!e30_pair(miliseconds))return false;
    if((op==E10_CAL_CAPTURE||op==E11_CAL_SAVE||op==E11_CAP_SAVE)&&(e10_ui_state!=E10_INHIBITED||cal_busy))return false;
    if((op==E10_ARM||op==E15_ARM_PREP)&&(!e25_arm_ready(miliseconds)||cal_busy||!configured_id||requested_pending||configured_id!=request_id||e10_ui_state!=E10_INHIBITED))return false;
    if(command_op&&op!=E10_DISARM)return false;
    ++command_id;command_op=op;command_arg=arg;command_ref=ref;next_probe=miliseconds;
    if(op==E10_CAL_CAPTURE){cal_busy=1;e11_ui_cal_result=3;e11_ui_ref=ref;}
    else if(op==E11_CAL_SAVE||op==E11_CAP_SAVE)e11_ui_save_result=3;
    else if(op==E15_CAL_ENTER||op==E15_CAL_EXIT){e15_ui_arm_token=0;cal_busy=0;}
    return true;
}
bool e25_app_config(E25Settings x,uint32_t now){
    if(!e25_editable(now)||!e25_settings_valid(x))return false;
    if((e25_ui[3]&E25_SAVE)&&e25_equal(x,e25_saved)){e25_rejected=false;return true;}
    if(!issue_command(E25_CONFIG,x.energy_mj,e25_pack(x)))return false;
    e25_wanted=x;e25_pending=true;e25_rejected=false;e25_synced=false;
    e25_sent=now;e25_sent_session=session;return true;
}
void e25_app_ack(void){
    if(e25_fresh(miliseconds)&&!e25_pending&&!command_op)issue_command(E25_ACK,E25_ALL,0);
}
#ifdef DEBUG
static uint32_t e28_start_blockers(void){
    return e28_ui_blockers()|(e22_active?4u:0u)|(!stream?8u:0u)|
        (!connected?16u:0u)|(paused?32u:0u)|(!nv_seen?64u:0u)|
        (cal_busy||e15_ui_cal_open?128u:0u)|(e10_ui_state!=E10_INHIBITED?256u:0u)|
        (command_op?512u:0u)|((uint32_t)(miliseconds-e10_ui_last_status)>=500u?1024u:0u)|(!e30_pair(miliseconds)?2048u:0u);
}
static uint32_t e28_start_denied;
#endif
static void usb_commands(void){
    uint32_t epoch;uint8_t standard=CDC_TakeUsbRequests(&epoch);
    if(epoch!=usb_epoch){
#ifdef DEBUG
        if(e22_active)new_session();
#endif
        stream=0;usb_epoch=epoch;e42_last=(E42Command){0};e06_reset(&usbq);}
    if(standard&128u){
#ifdef DEBUG
        if(e22_active)new_session();
#endif
        stream=0;
    }
    if((standard&64u)&&!stream){e06_reset(&usbq);usb_seq=usb_fail=usb_busy=usb_stall_max=usb_stall_active=0;stream=1;usb_hello=1;usb_due=miliseconds;}
#ifdef DEBUG
    bool keep;E22Command bc=CDC_TakeE22Command(&keep);
    /* Expiry is evaluated before accepting a newly arrived heartbeat. */
    if(e22_expired(e22_active,miliseconds,e22_stamp))new_session();
    if(keep&&e22_active)e22_stamp=miliseconds;
    if(bc.op){
        e22_report_pending=true;++e22_serial;e22_op=bc.op;e22_result=E10_DENIED;
        if(bc.op==E22_END){
            if(e22_active)new_session();
            e22_result=E10_OK;
        }else if(bc.op==E22_START){
            e28_start_denied=e28_start_blockers();
            if(!e28_start_denied){
            e24_arm_stage=0;e22_active=true;e22_stamp=miliseconds;e22_result=E10_OK;
            uint32_t ui[4];e07_app_settings(ui);e22_freq=ui[1];e22_width=ui[0];
            }
         }else if(bc.op==E37_WATCHDOG&&!e22_active&&!e28_start_blockers()&&
                 !local_op&&!e15_ui_arm_token&&e25_arm_ready(miliseconds)&&
                 issue_command(44u,0x57444737u,0)){
            e22_result=E10_OK;
        }else if(bc.op==E24_AUTO_ARM&&e22_active&&!e24_arm_stage&&e22_app_ready()&&
                 !local_op&&!e15_ui_cal_open&&
                 (uint32_t)(miliseconds-e10_ui_last_status)<500u&&
                 issue_command(E15_ARM_PREP,configured_id,0)){
            /* Logic-only debug session: same Main challenge/token as physical UI. */
            e15_ui_arm_token=0;e24_arm_stage=1;e22_result=E10_OK;
        }else if(bc.op==E22_SET&&e22_active&&connected&&!paused&&!cal_busy&&!e15_ui_cal_open&&
                 !command_op&&(e10_ui_state==E10_INHIBITED||e10_ui_state==E10_RUNNING)&&
                 (uint32_t)(miliseconds-e10_ui_last_status)<500u&&e22_app_set(bc.freq,bc.width)){
            e22_freq=bc.freq;e22_width=bc.width;e22_result=E10_OK;
        }
    }
#endif
    if(e25_pending&&(uint32_t)(miliseconds-e25_sent)>=8000u){
        e25_pending=false;e25_rejected=true;e25_synced=false;
    }
    if(e30_pair(miliseconds)&&e25_fresh(miliseconds)&&!e25_pending&&!e25_synced&&(e25_ui[3]&E25_SAVE)&&
       !command_op&&!local_op&&e10_ui_state==E10_INHIBITED)
        issue_command(E25_SYNC,e25_saved.energy_mj,e25_pack(e25_saved));
    uint8_t actions=CDC_TakeE10Requests();
    uint8_t inject=CDC_TakeE20Requests();if(inject&&connected&&!paused){bench_inject=inject;bench_inject_until=miliseconds+2000u;}
    if(actions&E10_USB_PAUSE){paused=1;new_session();}
    if(actions&E10_USB_RESUME){paused=0;new_session();}
    if(actions&E10_USB_DISARM){
#ifdef DEBUG
        if(e22_active)new_session();
#endif
        issue_command(E10_DISARM,0,0);
    }
    else if(actions&E10_USB_ARM){} /* legacy tokenless ARM is not supported */
    else if(actions&(E10_USB_CAL|32u|128u)){} /* calibration requires HMI mode */
    else if(actions&64u){uint32_t ui[4];e07_app_settings(ui);issue_command(E11_CAP_SAVE,ui[3],0);}
#ifdef DEBUG
    /* A physical action during auto-arming cancels the entire lease. */
    if(e22_active&&e24_arm_stage==1){
        if(local_op||!e22_app_ready()||e15_ui_cal_open)new_session();
        else if(e15_ui_arm_token&&!command_op){
            uint32_t token=e15_ui_arm_token;e15_ui_arm_token=0;
            if(issue_command(E10_ARM,configured_id,token))e24_arm_stage=2;
            else new_session();
        }
    }
#endif
    E42Command reduction=CDC_TakeE42Command();
    if(reduction.op){
        e42_last=reduction;e42_result=E42_NOT_READY;
        if(reduction.op==E42_DISABLE){
            /* Cancel an uncommitted manual ARM and use the ordinary DISARM path. */
            e15_ui_arm_token=0;local_op=0;
#ifdef DEBUG
            e24_arm_stage=0;
            if(e22_active)new_session();
#endif
            if(issue_command(E10_DISARM,0,0))e42_result=E42_ACCEPTED;
        }else if(stream&&connected&&!paused&&e25_arm_ready(miliseconds)&&
            e10_ui_state==E10_RUNNING&&!e18_ui_fault&&!cal_busy&&!e15_ui_cal_open&&
            !command_op&&!local_op&&configured_id&&configured_id==request_id&&!requested_pending&&
            (uint32_t)(miliseconds-e10_ui_last_status)<500u
#ifdef DEBUG
            &&!e22_active
#endif
            ){
            uint32_t ui[4];e07_app_settings(ui);
            E07Tuple current={ui[0],ui[1],ui[2],ui[3]};
            if(!memcmp(&requested,&current,sizeof current)){
                if(!e42_nonincrease(reduction.f,reduction.w,ui[1],ui[0]))e42_result=E42_BAD_PROFILE;
                else e42_result=e42_app_reduce(reduction.f,reduction.w)?E42_ACCEPTED:E42_LOCAL_DENIED;
            }
        }
    }
    if(local_op){
#ifdef DEBUG
        if(e22_active&&e24_arm_stage&&local_op==E10_DISARM){new_session();return;}
#endif
        bool sent=issue_command(local_op,local_arg,local_ref);
        if(sent||local_op==E10_ARM||local_op==E15_ARM_PREP||!connected)local_op=0;
    }
}
/* Shared report encoding saves duplicated flash; the report packet and
 * FIFO admission rules are unchanged. id==0 means use sequence as before. */
static __attribute__((noinline)) bool usb_control_report(uint32_t op,uint32_t id,const uint32_t words[12]){
    uint8_t p[64],b[SW_MAX_WIRE];
    ++usb_seq;e10_packet(p,op,session,id?id:usb_seq);
    for(unsigned i=0;i<12u;++i)sw_put32(p+16+4*i,words[i]);
    uint8_t n=sw_encode(SW_CONTROL,(uint16_t)usb_seq,miliseconds,E10_USB_BOOT,p,b);
    if(n)(void)e06_offer(&usbq,b,n-1u);
    return n!=0;
}
static void usb_report(void){
    if(!stream||(!usb_hello&&(int32_t)(miliseconds-usb_due)<0))return;
    if(e06_used(&usbq)>E06_FIFO_N-128u)return;
    
    uint32_t words[]={connected,paused,rx_bad,seq_bad,tx_bad,link_rx_peak,max_gap,max_app,
        usbq.dropped_frames,usbq.peak,usb_fail,probe_missed};
    (void)usb_control_report(E10_USB_STATUS,0,words);
#ifdef DEBUG
    if((e22_active||e22_report_pending)&&e06_used(&usbq)<=E06_FIFO_N-128u){
        uint32_t bench[]={e22_active,e22_serial,e22_op,e22_result,e22_freq,e22_width,
            e22_active?(uint32_t)(miliseconds-e22_stamp):0u,HMI_FW_PACKED,e24_arm_stage,e28_start_denied,0,0};
        if(usb_control_report(E22_USB_STATUS,0,bench))e22_report_pending=false;
    }
#endif
    /* USB-only detailed RX DMA diagnostics. Do not add traffic to UART. */
    if(e06_used(&usbq)<=E06_FIFO_N-128u){
        uint32_t rx[]={link_dma_te,link_dma_empty,link_dma_both,link_dma_phase,link_dma_snapshot,
            link_diag.hw[HD_RING],link_diag.local[D_CRC],link_diag.local[D_FRAME],link_diag.local[D_TYPE],
            link_diag.local[D_LOSS],link_diag.local[D_GAP],link_diag.local[D_TIMEOUT]};
        (void)usb_control_report(39u,HMI_FW_PACKED,rx);
    }
    if(e06_used(&usbq)<=E06_FIFO_N-128u){
        uint32_t flow[]={E06_FIFO_N,e06_used(&usbq),usbq.peak,usbq.offered_frames,
            usbq.dropped_frames,usbq.dropped_bytes,usbq.accepted_bytes,usb_busy,usb_fail,usb_stall_max,
#ifdef DEBUG
            e28_start_blockers(),e28_start_denied
#else
            UINT32_MAX,UINT32_MAX
#endif
        };
        (void)usb_control_report(40u,HMI_FW_PACKED,flow);
    }
    if(e06_used(&usbq)<=E06_FIFO_N-128u){
        const uint32_t more[]={link_diag.local[D_RX],link_diag.local[D_DUP],link_diag.hw[HD_ORE],
            link_diag.hw[HD_FE],link_diag.hw[HD_NE],link_diag.hw[HD_PE],link_diag.hw[HD_TX_DMA],
            link_diag.local_reset,last_recovery,last_recovery_ms,e37_blocker(miliseconds),
            (last_denied_op<<16)|last_denied_result};
        (void)usb_control_report(42u,HMI_FW_PACKED,more);
    }
    if(e06_used(&usbq)<=E06_FIFO_N-128u){
        uint32_t adc[4];e37_encoder_diag(adc);
        const uint32_t more[]={link_diag.peer_changes,link_diag.invalid_samples,link_diag.telemetry_rate,
            miliseconds-last_main_ms,link_diag.hmi_reason,adc[0],adc[1],adc[2],adc[3],
            e11_ui_cap,e11_ui_generation,e11_ui_saved_mask};
        (void)usb_control_report(43u,HMI_FW_PACKED,more);
    }
    if(e42_last.op&&e06_used(&usbq)<=E06_FIFO_N-128u){
        const uint32_t result[12]={e42_last.tag,e42_last.op,e42_result,e42_last.f,e42_last.w};
        (void)usb_control_report(45u,0,result);
    }
    usb_hello=0;usb_due=miliseconds+500u;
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
    if(LL_DMA_IsActiveFlag_TE3(DMA1)){++tx_bad;tx_busy=0;LL_DMA_DisableChannel(DMA1,LL_DMA_CHANNEL_3);return;}
    if(!LL_DMA_IsActiveFlag_TC3(DMA1)||!LL_USART_IsActiveFlag_TC(USART1))return;
    LL_DMA_DisableChannel(DMA1,LL_DMA_CHANNEL_3);LL_DMA_ClearFlag_GI3(DMA1);tx_busy=0;
    usb_forward(txbuf,txlen-1u);
}
static __attribute__((optimize("O2"))) void probe_service(void)
{
    tx_poll();uint32_t now=miliseconds;
    if(paused||(connected&&!nv_seen)||(int32_t)(now-next_probe)<0)return;
    next_probe=now+(connected?50u:250u);
    if(tx_busy){++probe_missed;return;}
    uint8_t p[64];uint8_t type;
    if(!connected||command_op){
        uint32_t op=connected?command_op:E10_HELLO;
        e10_packet(p,op,session,command_id);
        if(connected){
            sw_put32(p+16,command_arg);sw_put32(p+20,command_ref);
            if(op==E25_CONFIG||op==E25_SYNC){
                E25Settings x=op==E25_CONFIG?e25_wanted:e25_saved;
                sw_put32(p+24,x.col_dv);sw_put32(p+28,x.blank_us);
            }
        }
        else {sw_put32(p+16,E39_CONTRACT);hello_sent=1;}
        type=SW_CONTROL;
    }else{
        uint32_t ui[4];e07_app_settings(ui);E07Tuple t={ui[0],ui[1],ui[2],ui[3]};
        if(!request_id||memcmp(&requested,&t,sizeof t)){requested=t;++request_id;}
        e07_app_request(session,request_id);e07_settings(p,request_id,E10_MAIN_BOOT,requested);type=SW_SETTINGS;
    }
    uint8_t n=sw_encode(type,(uint16_t)reverse_seq++,now,session,p,txbuf);txlen=n;
    if(!n){++tx_bad;return;}
    /* Bench-only one-shot injection: settings heartbeat only, never a command. */
    if(bench_inject&&(int32_t)(now-bench_inject_until)>=0)bench_inject=0;
    if(bench_inject&&type==SW_SETTINGS&&configured_id&&configured_id==request_id&&!requested_pending){uint8_t inject=bench_inject;bench_inject=inject==3u?1u:0u;if(inject!=2u)return;txbuf[n-2u]^=txbuf[n-2u]==1u?2u:1u;}
    LL_DMA_ClearFlag_GI3(DMA1);LL_USART_ClearFlag_TC(USART1);
    LL_DMA_ConfigAddresses(DMA1,LL_DMA_CHANNEL_3,(uint32_t)txbuf,(uint32_t)&USART1->TDR,LL_DMA_DIRECTION_MEMORY_TO_PERIPH);
    LL_DMA_SetDataLength(DMA1,LL_DMA_CHANNEL_3,n);tx_busy=1;LL_DMA_EnableChannel(DMA1,LL_DMA_CHANNEL_3);
}
static void receive_frame(SWFrame *f)
{
    if(f->boot!=E10_MAIN_BOOT)return;
    uint32_t gaps=0;bool changed;
    if(!sw_peer_accept(&main_peer,f,&gaps,&changed)){
        /* A Main reboot uses the same bench tag. Sequence and uptime rollback
         * invalidate ownership; a fresh HELLO is required. */
        ++link_diag.local[D_DUP];note_recovery(D_SEQUENCE);main_peer=(SWPeer){0};link_diag.status_seen=link_diag.main_valid=link_diag.main_reset_valid=false;if(!paused)new_session();return;
    }
    ++link_diag.local[D_RX];
    if(gaps){link_diag.local[D_GAP]+=gaps;seq_bad+=gaps;if(connected&&!paused&&!e20_recover(&rx_recovery,miliseconds,E20_GAP,gaps)){note_recovery(D_SEQUENCE);new_session();return;}}
    last_main_ms=miliseconds;
    if(f->type==SW_TELEMETRY&&connected&&sw_telemetry_valid(f->p)){
        e06_app_telemetry(f->p,f->boot,f->uptime);
    }else if(e10_packet_valid(f)){
        const uint8_t *p=f->p;uint32_t op=sw_get32(p+4),peer=sw_get32(p+8),id=sw_get32(p+12);
        if(op==E19_DIAG){
            if(connected&&peer!=session)return; /* never refresh contract with another peer */
            for(unsigned i=0;i<8;++i)link_diag.main[i]=sw_get32(p+16+4*i);
            uint32_t v=sw_get32(p+48);link_diag.main_version[0]=(uint8_t)(v>>16);link_diag.main_version[1]=(uint8_t)(v>>8);link_diag.main_version[2]=(uint8_t)v;
            link_diag.main_caps=(uint16_t)(v>>24);link_diag.main_reset=(uint16_t)sw_get32(p+52);
            link_diag.main_contract=(uint16_t)(sw_get32(p+52)>>16);
            contract_peer=peer;
            link_diag.stop_reason=(uint8_t)id;link_diag.stop_ms=sw_get32(p+56);link_diag.stop_pulses=sw_get32(p+60);
            link_diag.main_stamp=miliseconds;link_diag.main_valid=link_diag.main_reset_valid=true;
            if(connected&&!e39_compatible(link_diag.main_contract,link_diag.main_caps)){
                note_recovery(D_HELLO);new_session();return;
            }
        }else if(op==E25_STATUS&&peer==session&&connected){
            uint32_t pol=sw_get32(p+24),stored=sw_get32(p+28);
            E25Settings x=e30_col_unpack(sw_get32(p+16),sw_get32(p+20),pol,stored>>2);
            uint32_t storage=stored&3u;
            if(!e25_settings_valid(x)||(storage&~(E25_SAVE|E25_FULL)))return;
            if(!e25_equal(x,e25_saved))e25_synced=false;
            e25_saved=x;
            for(unsigned j=0;j<12u;++j)e25_ui[j]=sw_get32(p+16+4*j);
            e25_ui[2]=x.policy;e25_ui[3]=storage;
            e25_seen=true;e25_stamp=miliseconds;
            if(e25_pending&&(((storage&E25_SAVE)&&e25_equal(x,e25_wanted))||session!=e25_sent_session)){
                e25_rejected=!(storage&E25_SAVE)||!e25_equal(x,e25_wanted);
                e25_pending=false;e25_synced=false;
            }
        }else if(op==41u&&peer==session&&connected){
            main_arm_blockers=sw_get32(p+60)&0xffffu;main_arm_stamp=miliseconds;
        }else if(op==E21_TIMING){
            /* Read-only timing report is forwarded to USB; no control effect. */
        }else if(op==E10_STATUS){
            uint32_t state=sw_get32(p+16);
            link_diag.status_seen=true;link_diag.status_stamp=miliseconds;link_diag.status_uptime=f->uptime;
            link_diag.status_fault=sw_get32(p+36);link_diag.status_pulses=sw_get32(p+44);
            e10_ui_state=state;e10_ui_last_status=miliseconds;e18_ui_fault=sw_get32(p+36);e18_ui_pulses=sw_get32(p+44);
            if(peer==session){
                uint32_t flags=sw_get32(p+60);
                e15_ui_cal_open=(flags>>30)&1u;
                if(!(flags&0x80000000u))e15_ui_arm_token=0;
            }
            if(connected&&peer!=session){note_recovery(D_HELLO);if(!paused)new_session();return;}
            if(peer==session&&hello_sent&&!paused){
                if(!connected&&sw_get32(p+24)==E10_HELLO&&id==command_id){
                    connected=1;command_op=0;next_probe=miliseconds;
                }
                if(connected){
                    configured_id=sw_get32(p+28);requested_pending=sw_get32(p+32);
                    ctl_op=sw_get32(p+24);
                    if(command_op&&id==command_id&&ctl_op==command_op){
                        uint32_t result=sw_get32(p+20);
                        if(result!=E10_OK){last_denied_op=command_op;last_denied_result=result;}
                        else if(command_op==last_denied_op)last_denied_op=last_denied_result=0;
                        if(command_op==E15_ARM_PREP)e15_ui_arm_token=result==E10_OK?id:0;
                        if(command_op==E25_SYNC)e25_synced=result==E10_OK;
                        if(command_op==E25_CONFIG&&result!=E10_OK){e25_pending=false;e25_rejected=true;e25_synced=false;}
                        if(command_op==E10_CAL_CAPTURE&&result!=E10_OK){cal_busy=0;e11_ui_cal_result=2;}
                        if((command_op==E11_CAL_SAVE||command_op==E11_CAP_SAVE)&&result!=E10_OK)e11_ui_save_result=2;
                        command_op=0;next_probe=miliseconds;
                    }
                }
            }
        }else if(op==E11_NV_STATUS&&peer==session&&connected){
            uint32_t cap=sw_get32(p+16);
            if(!sw_cap_valid(cap))return;
            e11_ui_cap=cap;e11_ui_saved_mask=sw_get32(p+20);
            uint32_t gen=sw_get32(p+24);
            if(e11_ui_save_result==3&&gen>e11_ui_generation)e11_ui_save_result=1;
            e11_ui_generation=gen;
            e11_ui_zero_mask=sw_get32(p+28);e11_ui_preview_mask=sw_get32(p+32);e11_ui_preview_id=sw_get32(p+36);
            e11_ui_scale_mask=sw_get32(p+40);e11_ui_scaled[0]=sw_get32(p+44);e11_ui_scaled[1]=sw_get32(p+48);
            e11_ui_slots=sw_get32(p+52);uint32_t r=sw_get32(p+56);if(r)e11_ui_save_result=r;
            if(!nv_seen){nv_seen=1;e11_app_adopt_cap(cap);next_probe=miliseconds;}
            link_diag.cap_editable=e30_pair(miliseconds);
        }else if(op==E10_CAL_RESULT&&peer==session&&cal_busy&&id==command_id){
            cal_busy=0;e11_ui_cal_result=sw_get32(p+16)==E10_OK?1u:2u;
            e11_ui_ref=sw_get32(p+24);if(sw_get32(p+20)==2u&&sw_get32(p+16)==E10_OK&&(sw_get32(p+56)&2u))e18_ui_current_draft=e11_ui_ref;e11_ui_cal_raw[0]=sw_get32(p+36);e11_ui_cal_raw[1]=sw_get32(p+40);
            e11_ui_zero_mask=sw_get32(p+52);e11_ui_preview_mask=sw_get32(p+56);e11_ui_preview_id=sw_get32(p+60);
        }else if(op==E13_CAL_POINTS&&peer==session&&connected){
            uint32_t flags=sw_get32(p+16),n=sw_get32(p+20),bit=flags&5u;
            if((flags&8u)&&id==e11_ui_preview_id&&(bit==1u||bit==4u)&&n<=10u){
                unsigned i=bit==4u;e13_ui_count[i]=n;e13_ui_err[i]=sw_get32(p+28);
                unsigned start=(flags>>5)*4u;if(n&&start<n&&n-start<=4u){e18_ui_draft_max[i]=sw_get32(p+36+8u*(n-start-1u));e18_ui_draft_id[i]=id;}
            }else if(!(flags&8u)&&id==e11_ui_generation&&(bit==1u||bit==4u)&&n<=10u){
                unsigned i=bit==4u,start=(flags>>5)*4u;
                if(n&&start<n&&n-start<=4u){e18_ui_saved_count[i]=n;e18_ui_saved_max[i]=sw_get32(p+36+8u*(n-start-1u));e18_ui_saved_gen[i]=id;}
            }
        }else if(op==28u&&peer==session&&connected){
            for(unsigned j=0;j<12;++j)e18_ui_extra[j]=sw_get32(p+16+4*j);
            e18_ui_extra_id=id;e18_ui_extra_ms=miliseconds;e18_ui_reports|=4u;
        }else if(op==E16_MEASURE&&peer==session&&connected){
            if(hmi_diag_invalid_pulse(e16_ui_id,id,sw_get32(p+20)))++link_diag.invalid_samples;
            for(unsigned j=0;j<12;++j)e16_ui[j]=sw_get32(p+16+4*j);
            e16_ui_id=id;e16_ui_ms=miliseconds;e18_ui_reports|=1u;e18_ui_age=f->uptime-e16_ui[6];
        }else if(op==E17_MEASURE&&peer==session&&connected){
            for(unsigned j=0;j<12;++j)e17_ui[j]=sw_get32(p+16+4*j);
            e17_ui_id=id;e17_ui_ms=miliseconds;e18_ui_reports|=2u;
        }else if(op==E14_SCALE&&peer==session&&connected){
            e14_ui_extrap=sw_get32(p+40);e15_ui_current_ma=sw_get32(p+48);e15_ui_izero=sw_get32(p+52);e15_ui_ihigh=sw_get32(p+56);e15_ui_iref=sw_get32(p+60);
        }else if(op==E10_RAW&&sw_get32(p+16)&&peer==session&&connected){
            for(unsigned i=0;i<3;++i)e10_ui_raw[i]=sw_get32(p+20+4*i);
            e10_ui_raw_ms=miliseconds;e10_ui_raw_valid=1;
        }
    }
}
static __attribute__((optimize("O2"))) void service(void)
{
    uint32_t now=DWT->CYCCNT,gap=now-poll_last;poll_last=now;if(gap>max_gap)max_gap=gap;
    uint32_t n=link_rx_available();if(n>512u)n=512u;
    for(unsigned i=0;i<n;++i){
        SWFrame f;uint8_t wire_n=parser.n;
        uint8_t st=sw_byte(&parser,link_rx_byte(),(uint16_t)miliseconds,&f);
        if(st==SW_OK){if(f.boot==E10_MAIN_BOOT)usb_forward(parser.data,wire_n);receive_frame(&f);}
        else if(st!=SW_NONE){++rx_bad;++link_diag.local[st==SW_CRC_ERROR?D_CRC:st==SW_FRAME_ERROR?D_FRAME:D_TYPE];if(connected&&!paused&&!e20_recover(&rx_recovery,miliseconds,E20_WIRE,1u)){note_recovery(D_WIRE);new_session();}}
    }
    (void)link_rx_available();
    if(link_rx_hw_bad){++rx_bad;if(connected&&!paused&&!e20_recover(&rx_recovery,miliseconds,E20_UART,link_rx_hw_bad)){note_recovery(D_UART);new_session();}link_rx_hw_bad=0;}
    if(link_rx_dma_bad||link_rx_overruns||link_rx_snap_bad){
        ++rx_bad;note_recovery(D_UART);link_diag.hw[HD_RING]+=link_rx_overruns;link_rx_stop();link_rx_start();LL_GPIO_SetPinMode(GPIOB,LL_GPIO_PIN_6,LL_GPIO_MODE_ALTERNATE);
        parser=(SWParser){0};main_peer=(SWPeer){0};if(!paused)new_session();
    }
    for(unsigned i=0;i<4;++i)link_diag.hw[i]=link_uart_flags[i];
    link_diag.hw[HD_TX_DMA]=tx_bad;
    link_diag.hw[HD_RX_DMA]=link_dma_te;
    link_diag.dma_empty=link_dma_empty;link_diag.dma_both=link_dma_both;
    link_diag.dma_phase=link_dma_phase;link_diag.dma_snapshot=link_dma_snapshot;
    if(connected&&!paused&&contract_peer==session&&miliseconds-link_diag.main_stamp>=2500u){note_recovery(D_HEARTBEAT);new_session();}
    if(connected&&!paused&&(miliseconds-last_main_ms>1000u||miliseconds-e10_ui_last_status>1000u)){++link_diag.local[D_TIMEOUT];note_recovery(D_HEARTBEAT);new_session();}
    if(miliseconds-e10_ui_raw_ms>1000u){e10_ui_raw_valid=0;e11_ui_scale_mask=0;}
    if(miliseconds-e10_ui_last_status>1000u)e10_ui_state=E10_WAIT;
    probe_service();
}
int main(void)
{
    link_diag.local_reset=(uint16_t)(RCC->CSR>>24);RCC->CSR|=RCC_CSR_RMVF;
    HAL_Init();SystemClock_Config();
    MX_GPIO_Init();MX_DMA_Init();MX_ADC1_Init();MX_SPI1_Init();MX_TIM2_Init();MX_USB_Device_Init();
    NVIC_DisableIRQ(DMA1_Channel3_IRQn);
    link_rx_gpio();
    LL_AHB1_GRP1_EnableClock(LL_AHB1_GRP1_PERIPH_DMAMUX1|LL_AHB1_GRP1_PERIPH_DMA1);
    LL_APB2_GRP1_EnableClock(LL_APB2_GRP1_PERIPH_USART1);
    NVIC_SetPriorityGrouping(NVIC_PRIORITYGROUP_4);
    NVIC_SetPriority(DMA1_Channel4_IRQn,1);
    CoreDebug->DEMCR|=CoreDebug_DEMCR_TRCENA_Msk;DWT->CYCCNT=0;DWT->CTRL|=DWT_CTRL_CYCCNTENA_Msk;
    e06_app_init();session=0xe1711000u|(DWT->CYCCNT&0xfffu);new_session();
    while(!uart_open(E10_BAUD)){uart_close();e06_app_step(0);LL_mDelay(50);}
    poll_last=DWT->CYCCNT;
    for(;;){
        service();usb_commands();usb_report();usb_service(0);
        /* Service UART before and again after an expensive LCD/touch step. */
        uint32_t t=DWT->CYCCNT;e06_app_diag(rx_bad+seq_bad);e06_app_step(0);
        uint32_t dt=DWT->CYCCNT-t;if(dt>max_app)max_app=dt;
        service();usb_service(0);
    }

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


