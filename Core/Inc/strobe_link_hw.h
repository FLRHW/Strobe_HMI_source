/* Include in exactly one translation unit per board. */
#ifndef STROBE_LINK_HW_H
#define STROBE_LINK_HW_H
#include "strobe_wire.h"
#include "hmi_link_diag.h" /* HMI-only transport instrumentation; no wire changes */
#include "stm32g4xx_ll_dma.h"
#include "stm32g4xx_ll_usart.h"
#include "stm32g4xx_ll_rcc.h"
#define SW_RING 512u
static volatile uint8_t sw_dma_byte,sw_ring[SW_RING];
static volatile uint16_t sw_times[SW_RING],sw_head,sw_tail;
static volatile uint32_t sw_loss_count;
static volatile uint32_t sw_hw_errors[HD_HW_COUNT];
/* Each asserted status flag counted once when consumed; categories can overlap. */
static inline void sw_count_uart_flags(uint32_t flags){
    if(flags&USART_ISR_ORE)++sw_hw_errors[HD_ORE];
    if(flags&USART_ISR_FE)++sw_hw_errors[HD_FE];
    if(flags&USART_ISR_NE)++sw_hw_errors[HD_NE];
    if(flags&USART_ISR_PE)++sw_hw_errors[HD_PE];
}
static uint32_t sw_seen_loss,sw_stats[8],sw_boot;
static uint16_t sw_tx_seq;
static uint8_t sw_tx[SW_MAX_WIRE];
static SWParser sw_parser;
static SWPeer sw_peer;
static uint32_t sw_make_boot(void){
    LL_RCC_HSI48_Enable();
    for(uint32_t n=0;n<1000000u;++n)if(LL_RCC_HSI48_IsReady()){
        if(LL_RCC_GetRNGClockSource(LL_RCC_RNG_CLKSOURCE)!=LL_RCC_RNG_CLKSOURCE_HSI48)return 0;
        RCC->AHB2ENR|=RCC_AHB2ENR_RNGEN;(void)RCC->AHB2ENR;
        RNG->CR=RNG_CR_RNGEN;
        uint32_t token=0;
        for(uint32_t k=0;k<1000000u;++k){
            uint32_t sr=RNG->SR;
            if(sr&(RNG_SR_CECS|RNG_SR_SECS|RNG_SR_CEIS|RNG_SR_SEIS))break;
            if(sr&RNG_SR_DRDY){token=RNG->DR;if(token)break;}
        }
        RNG->CR=0;RCC->AHB2ENR&=~RCC_AHB2ENR_RNGEN;return token;
    }
    return 0;
}
static void sw_tx_irq(void){
    if(LL_DMA_IsActiveFlag_TC3(DMA1)||LL_DMA_IsActiveFlag_TE3(DMA1)){
        if(LL_DMA_IsActiveFlag_TE3(DMA1)){++sw_hw_errors[HD_TX_DMA];++sw_loss_count;}
        LL_DMA_DisableChannel(DMA1,LL_DMA_CHANNEL_3);LL_DMA_ClearFlag_GI3(DMA1);
    }
}
static void sw_rx_irq(uint32_t now){
    LL_DMA_DisableChannel(DMA1,LL_DMA_CHANNEL_4);
    bool tc=LL_DMA_IsActiveFlag_TC4(DMA1),te=LL_DMA_IsActiveFlag_TE4(DMA1);
    uint32_t flags=USART1->ISR&(USART_ISR_ORE|USART_ISR_FE|USART_ISR_NE|USART_ISR_PE);
    LL_DMA_ClearFlag_GI4(DMA1);
    if(flags)USART1->ICR=USART_ICR_ORECF|USART_ICR_FECF|USART_ICR_NECF|USART_ICR_PECF;
    if(te)++sw_hw_errors[HD_RX_DMA];
    if(flags)sw_count_uart_flags(flags);
    if(te||flags)++sw_loss_count;
    else if(tc){
        uint16_t next=(uint16_t)((sw_head+1u)&(SW_RING-1u));
        if(next==sw_tail){++sw_hw_errors[HD_RING];++sw_loss_count;}
        else{sw_ring[sw_head]=sw_dma_byte;sw_times[sw_head]=(uint16_t)now;__DMB();sw_head=next;}
    }
    LL_DMA_SetDataLength(DMA1,LL_DMA_CHANNEL_4,1);LL_DMA_EnableChannel(DMA1,LL_DMA_CHANNEL_4);
}
static void sw_hw_init(void){
    sw_boot=sw_make_boot();
    LL_DMA_DisableChannel(DMA1,LL_DMA_CHANNEL_3);LL_DMA_ClearFlag_GI3(DMA1);
    LL_DMA_SetPeriphAddress(DMA1,LL_DMA_CHANNEL_3,(uint32_t)&USART1->TDR);
    LL_USART_EnableDMAReq_TX(USART1);
    LL_DMA_EnableIT_TC(DMA1,LL_DMA_CHANNEL_3);LL_DMA_EnableIT_TE(DMA1,LL_DMA_CHANNEL_3);
    LL_DMA_DisableChannel(DMA1,LL_DMA_CHANNEL_4);LL_DMA_ClearFlag_GI4(DMA1);
    LL_USART_Disable(USART1);
    /* Startup: ignore bytes sent before HMI was ready, then synchronize
     * at a COBS delimiter before accepting any complete new frame. */
    LL_USART_RequestRxDataFlush(USART1);
    USART1->ICR=USART_ICR_ORECF|USART_ICR_FECF|USART_ICR_NECF|USART_ICR_PECF;
    sw_loss(&sw_parser);
    LL_DMA_ConfigAddresses(DMA1,LL_DMA_CHANNEL_4,LL_USART_DMA_GetRegAddr(USART1,LL_USART_DMA_REG_DATA_RECEIVE),(uint32_t)&sw_dma_byte,LL_DMA_DIRECTION_PERIPH_TO_MEMORY);
    LL_DMA_SetDataLength(DMA1,LL_DMA_CHANNEL_4,1);
    LL_DMA_EnableIT_TC(DMA1,LL_DMA_CHANNEL_4);LL_DMA_EnableIT_TE(DMA1,LL_DMA_CHANNEL_4);
    LL_DMA_EnableChannel(DMA1,LL_DMA_CHANNEL_4);LL_USART_EnableDMAReq_RX(USART1);LL_USART_Enable(USART1);
}
static bool sw_send(uint8_t type,const uint8_t *p,uint32_t now){
    if(LL_DMA_IsEnabledChannel(DMA1,LL_DMA_CHANNEL_3)||!LL_USART_IsActiveFlag_TC(USART1))return false;
    uint8_t n=sw_encode(type,sw_tx_seq,now,sw_boot,p,sw_tx);if(!n)return false;
    LL_DMA_ClearFlag_GI3(DMA1);LL_DMA_SetMemoryAddress(DMA1,LL_DMA_CHANNEL_3,(uint32_t)sw_tx);
    LL_DMA_SetDataLength(DMA1,LL_DMA_CHANNEL_3,n);__DMB();LL_DMA_EnableChannel(DMA1,LL_DMA_CHANNEL_3);++sw_tx_seq;return true;
}
static void sw_poll(uint32_t now,uint8_t wanted,uint16_t budget,void (*frame)(const SWFrame *,bool),void (*loss)(void)){
    for(uint16_t i=0;i<budget;++i){
        uint32_t primask=__get_PRIMASK();__disable_irq();
        uint32_t flags=USART1->ISR&(USART_ISR_ORE|USART_ISR_FE|USART_ISR_NE|USART_ISR_PE);
        if(flags){
            sw_count_uart_flags(flags);
            USART1->ICR=USART_ICR_ORECF|USART_ICR_FECF|USART_ICR_NECF|USART_ICR_PECF;++sw_loss_count;
        }
        if(sw_seen_loss!=sw_loss_count){
            sw_stats[4]+=sw_loss_count-sw_seen_loss;sw_seen_loss=sw_loss_count;sw_tail=sw_head;
            /* Keep last accepted session/sequence until telemetry timeout. */
            sw_loss(&sw_parser);
            __set_PRIMASK(primask);loss();break;
        }
        if(sw_tail==sw_head){
            uint16_t age=(uint16_t)((uint16_t)now-sw_parser.last);
            if(sw_parser.n&&age>25u&&age<0x8000u){sw_loss(&sw_parser);++sw_stats[2];}
            __set_PRIMASK(primask);break;
        }
        uint8_t b=sw_ring[sw_tail];uint16_t stamp=sw_times[sw_tail];sw_tail=(uint16_t)((sw_tail+1u)&(SW_RING-1u));
        __set_PRIMASK(primask);
        SWFrame f;uint8_t res=sw_byte(&sw_parser,b,stamp,&f);
        if(res==SW_NONE)continue;
        if(res!=SW_OK){++sw_stats[res==SW_CRC_ERROR?1:res==SW_TYPE_ERROR?3:2];continue;}
        if(f.type!=wanted&&f.type!=SW_DIAG){++sw_stats[3];continue;}
        if(f.type==SW_TELEMETRY&&!sw_telemetry_valid(f.p)){++sw_stats[3];continue;}
        bool changed;if(!sw_peer_accept(&sw_peer,&f,&sw_stats[5],&changed)){++sw_stats[6];continue;}
        ++sw_stats[0];frame(&f,changed);
    }
}
static void sw_diag(uint32_t now,uint8_t flags,uint16_t caps,uint16_t reset){
    uint8_t p[40]={HMI_FW_MAJOR,HMI_FW_MINOR,HMI_FW_PATCH,flags};sw_put16(p+4,caps);sw_put16(p+6,reset);
    for(uint8_t i=0;i<8;++i)sw_put32(p+8+4u*i,sw_stats[i]);
    (void)sw_send(SW_DIAG,p,now);
}
#endif
