/* E05C standalone HMI physical link receiver. No UI, USB or normal control. */
#include "main.h"
#pragma GCC push_options
#pragma GCC optimize ("O2")
#include "e05b_link.h"
#include "e05c_results.h"
#define LINK_RX_N 2048u
#include "e05b_dma.h"
#include "e05c_transport.h"
#pragma GCC pop_options

void SystemClock_Config(void);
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
volatile MainDump hmi_main_results;
volatile uint32_t hmi_main_dump_status,hmi_main_dump_bytes,hmi_main_dump_hash,hmi_main_dump_errors,hmi_sync_requests;
volatile uint16_t hmi_example[2][E05_CAP_N][3];
static LinkReceive recv;
static SWParser parser;
static HmiLinkResult result;
static uint32_t profile,active,expected_seq,reverse_seq,phase_start,next_probe,poll_last;
static uint32_t tx_busy;
static uint8_t txbuf[SW_MAX_WIRE];
static uint32_t phase_done;
void hmi_link_rx_irq(void){link_rx_handle_irq();}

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
    uint8_t p[16];link_probe(p,profile,result.probes_sent+1u);
    uint8_t n=sw_encode(SW_LINK_PROBE,(uint16_t)reverse_seq++,(now-phase_start)/150000u,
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
    result.status=status;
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
    memset(&result,0,sizeof result);result.baud=link_profiles[profile].baud;
    link_receive_reset(&recv);memset(&parser,0,sizeof parser);
    tx_busy=active=phase_done=expected_seq=reverse_seq=0;
    phase_start=poll_last=DWT->CYCCNT;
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
        /* Last reverse probe must be completely transmitted before reporting. */
        uint32_t t=DWT->CYCCNT;
        while(tx_busy){tx_poll();if((uint32_t)(DWT->CYCCNT-t)>SYNC_CLOCK/5u){++result.tx_bad;break;}}
        uint32_t bad=errors();
        if(!ack(f->p,LINK_REPORT,bad)){++result.tx_bad;hmi_link_fatal=H_TX;}
        else if(bad)hmi_link_fatal=H_REPORT;
        phase_done=1;return;
    }
    uint32_t before=recv.captures;
    (void)link_receive_data(&recv,f,profile);
    if(profile==1u&&recv.captures!=before&&recv.captures<=2u){
        unsigned slot=recv.captures-1u;hmi_example_anchor[slot]=recv.cap_anchor;
        for(unsigned k=0;k<E05_CAP_N;++k)for(unsigned c=0;c<3u;++c)
            hmi_example[slot][k][c]=recv.cap_data[k][c];
    }
}
static __attribute__((optimize("O2"))) void service(void)
{
    uint32_t was_active=active,t=DWT->CYCCNT,gap=t-poll_last;poll_last=t;
    if(active&&gap>result.max_poll_gap)result.max_poll_gap=gap;
    uint32_t n=link_rx_available();if(n>256u)n=256u;
    for(unsigned i=0;i<n&&!phase_done;++i){
        SWFrame f;uint8_t st=sw_byte(&parser,link_rx_byte(),(uint16_t)HAL_GetTick(),&f);
        if(st==SW_OK)receive_frame(&f);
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
    DumpRx rx={0};SWParser dp={0};uint8_t p[DUMP_PAYLOAD];
    hmi_main_dump_status=1;
    if(!uart_open(115200u)){hmi_main_dump_status=3;return;}
    uint32_t last=HAL_GetTick(),done_at=0;
    for(;;){
        uint32_t n=link_rx_available();
        if(link_rx_dma_bad||link_rx_overruns||link_rx_snap_bad){hmi_main_dump_status=4;break;}
        while(n--){
            SWFrame f;
            if(sw_byte(&dp,link_rx_byte(),(uint16_t)HAL_GetTick(),&f)!=SW_OK)continue;
            uint32_t ackop=dump_accept(&rx,(volatile uint8_t *)&hmi_main_results,&f);
            hmi_main_dump_bytes=rx.offset;hmi_main_dump_hash=rx.hash;hmi_main_dump_errors=rx.errors;
            if(!ackop)continue;
            last=HAL_GetTick();
            dump_packet(p,ackop,rx.offset,0,rx.want);
            if(!diag_tx(p,DUMP_REVERSE)){hmi_main_dump_status=4;goto end;}
            if(rx.done&&!done_at){
                if(hmi_main_results.version!=E05C_MAIN_VERSION||hmi_main_results.done!=1u||
                   hmi_main_results.index>LINK_PROFILES){hmi_main_dump_status=4;goto end;}
                hmi_main_dump_status=2;done_at=HAL_GetTick();
            }
        }
        if(done_at){if((uint32_t)(HAL_GetTick()-done_at)>=2500u)break;}
        else if((uint32_t)(HAL_GetTick()-last)>=22000u){hmi_main_dump_status=3;break;}
    }
end:
    uart_close();
}

int main(void)
{
    HAL_Init();SystemClock_Config();
    link_rx_gpio();
    LL_AHB1_GRP1_EnableClock(LL_AHB1_GRP1_PERIPH_DMAMUX1|LL_AHB1_GRP1_PERIPH_DMA1);
    LL_APB2_GRP1_EnableClock(LL_APB2_GRP1_PERIPH_USART1);
    NVIC_SetPriorityGrouping(NVIC_PRIORITYGROUP_4);
    NVIC_SetPriority(DMA1_Channel4_IRQn,1);
    CoreDebug->DEMCR|=CoreDebug_DEMCR_TRCENA_Msk;DWT->CYCCNT=0;DWT->CTRL|=DWT_CTRL_CYCCNTENA_Msk;
    hmi_link_version=E05C_HMI_VERSION;
    LL_AHB2_GRP1_EnableClock(LL_AHB2_GRP1_PERIPH_GPIOA);
    LL_GPIO_ResetOutputPin(ST_LED_GPIO_Port,ST_LED_Pin);LL_GPIO_SetPinMode(ST_LED_GPIO_Port,ST_LED_Pin,LL_GPIO_MODE_OUTPUT);
    for(profile=0;profile<LINK_PROFILES;++profile){
        hmi_link_index=profile;phase_reset();
        if(!uart_open(link_profiles[profile].baud)){hmi_link_fatal=H_INIT;save_result(H_INIT);break;}
        hmi_link_waiting=1;
        while(!phase_done){
            service();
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
    if(!hmi_link_fatal&&hmi_main_dump_status==2u&&hmi_main_results.fatal==0u)LL_GPIO_SetOutputPin(ST_LED_GPIO_Port,ST_LED_Pin);
    while(1){}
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

void Error_Handler(void){__disable_irq();while(1){}}
#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file,uint32_t line){(void)file;(void)line;Error_Handler();}
#endif
