/* LL USART1 circular DMA receiver, channel 4. Single foreground consumer;
 * HT/TC epochs prevent a modulo-only pointer from silently losing a lap. */
#ifndef E05B_DMA_H
#define E05B_DMA_H
#include "e27_dma_epoch.h"
#ifndef LINK_RX_N
#define LINK_RX_N 1024u
#endif
#define LINK_RX_HALF (LINK_RX_N/2u)
_Static_assert(LINK_RX_N>=256u&&(LINK_RX_N&(LINK_RX_N-1u))==0u,"DMA ring power of 2");
static volatile uint8_t link_rx_buf[LINK_RX_N];
static volatile uint32_t link_rx_halves,link_rx_dma_bad;
/* Lifetime counters survive link resets; only fatal latch/epoch reset. */
static volatile uint32_t link_dma_te,link_dma_empty,link_dma_both,link_dma_phase;
static uint32_t link_dma_snapshot;
static uint32_t link_uart_flags[4];
static uint32_t link_rx_tail,link_rx_overruns,link_rx_hw_bad,link_rx_snap_bad,link_rx_peak;
static inline void link_rx_gpio(void){
    LL_AHB2_GRP1_EnableClock(LL_AHB2_GRP1_PERIPH_GPIOB);
    LL_GPIO_SetOutputPin(GPIOB,LL_GPIO_PIN_6);
    LL_GPIO_SetPinOutputType(GPIOB,LL_GPIO_PIN_6,LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinSpeed(GPIOB,LL_GPIO_PIN_6,LL_GPIO_SPEED_FREQ_MEDIUM);
    LL_GPIO_SetPinMode(GPIOB,LL_GPIO_PIN_6,LL_GPIO_MODE_OUTPUT);
    LL_GPIO_SetAFPin_0_7(GPIOB,LL_GPIO_PIN_6,LL_GPIO_AF_7);
    LL_GPIO_SetAFPin_0_7(GPIOB,LL_GPIO_PIN_7,LL_GPIO_AF_7);
    LL_GPIO_SetPinPull(GPIOB,LL_GPIO_PIN_7,LL_GPIO_PULL_UP);
    LL_GPIO_SetPinMode(GPIOB,LL_GPIO_PIN_7,LL_GPIO_MODE_ALTERNATE);
}
static inline void link_rx_stop(void){
    LL_GPIO_SetPinMode(GPIOB,LL_GPIO_PIN_6,LL_GPIO_MODE_OUTPUT); /* idle high */
    NVIC_DisableIRQ(DMA1_Channel4_IRQn);
    LL_USART_DisableDMAReq_RX(USART1);
    LL_DMA_DisableChannel(DMA1,LL_DMA_CHANNEL_4);
    LL_DMA_ClearFlag_GI4(DMA1);NVIC_ClearPendingIRQ(DMA1_Channel4_IRQn);
}
static inline void link_rx_start(void){
    link_rx_halves=link_rx_dma_bad=link_rx_tail=link_rx_overruns=link_rx_hw_bad=link_rx_snap_bad=link_rx_peak=0;
    LL_DMA_DisableChannel(DMA1,LL_DMA_CHANNEL_4);
    LL_DMA_SetPeriphRequest(DMA1,LL_DMA_CHANNEL_4,LL_DMAMUX_REQ_USART1_RX);
    LL_DMA_SetDataTransferDirection(DMA1,LL_DMA_CHANNEL_4,LL_DMA_DIRECTION_PERIPH_TO_MEMORY);
    LL_DMA_SetChannelPriorityLevel(DMA1,LL_DMA_CHANNEL_4,LL_DMA_PRIORITY_HIGH);
    LL_DMA_SetMode(DMA1,LL_DMA_CHANNEL_4,LL_DMA_MODE_CIRCULAR);
    LL_DMA_SetPeriphIncMode(DMA1,LL_DMA_CHANNEL_4,LL_DMA_PERIPH_NOINCREMENT);
    LL_DMA_SetMemoryIncMode(DMA1,LL_DMA_CHANNEL_4,LL_DMA_MEMORY_INCREMENT);
    LL_DMA_SetPeriphSize(DMA1,LL_DMA_CHANNEL_4,LL_DMA_PDATAALIGN_BYTE);
    LL_DMA_SetMemorySize(DMA1,LL_DMA_CHANNEL_4,LL_DMA_MDATAALIGN_BYTE);
    LL_DMA_ConfigAddresses(DMA1,LL_DMA_CHANNEL_4,(uint32_t)&USART1->RDR,(uint32_t)link_rx_buf,LL_DMA_DIRECTION_PERIPH_TO_MEMORY);
    LL_DMA_SetDataLength(DMA1,LL_DMA_CHANNEL_4,LINK_RX_N);
    LL_DMA_ClearFlag_GI4(DMA1);NVIC_ClearPendingIRQ(DMA1_Channel4_IRQn);
    LL_DMA_EnableIT_HT(DMA1,LL_DMA_CHANNEL_4);LL_DMA_EnableIT_TC(DMA1,LL_DMA_CHANNEL_4);
    LL_DMA_EnableIT_TE(DMA1,LL_DMA_CHANNEL_4);NVIC_EnableIRQ(DMA1_Channel4_IRQn);
    LL_DMA_EnableChannel(DMA1,LL_DMA_CHANNEL_4);LL_USART_EnableDMAReq_RX(USART1);
}
static inline void link_rx_handle_irq(void){
    /* Read flags once. Clearing GIF would also clear any event which
     * appeared after the snapshot. Clear only observed HT/TC/TE flags. */
    uint32_t observed=DMA1->ISR&(DMA_ISR_HTIF4|DMA_ISR_TCIF4|DMA_ISR_TEIF4);
    uint32_t f=((observed&DMA_ISR_HTIF4)?E27_HT:0u)|
               ((observed&DMA_ISR_TCIF4)?E27_TC:0u)|
               ((observed&DMA_ISR_TEIF4)?E27_TE:0u);
    if(observed)DMA1->IFCR=observed;
    __DSB(); /* ensure peripheral flag clear completes before exception exit */
    switch(e27_dma_classify(f,link_rx_halves)){
    case E27_DMA_ADVANCE:++link_rx_halves;break;
    case E27_DMA_EMPTY:++link_dma_empty;break;
    case E27_DMA_TE:++link_dma_te;++link_rx_dma_bad;break;
    case E27_DMA_BOTH:++link_dma_both;++link_rx_dma_bad;break;
    case E27_DMA_PHASE:++link_dma_phase;++link_rx_dma_bad;break;
    }
}
static inline uint32_t link_rx_available(void){
    if(LL_USART_IsActiveFlag_ORE(USART1)||LL_USART_IsActiveFlag_FE(USART1)||
       LL_USART_IsActiveFlag_NE(USART1)||LL_USART_IsActiveFlag_PE(USART1)){
        link_uart_flags[0]+=!!LL_USART_IsActiveFlag_ORE(USART1);
        link_uart_flags[1]+=!!LL_USART_IsActiveFlag_FE(USART1);
        link_uart_flags[2]+=!!LL_USART_IsActiveFlag_NE(USART1);
        link_uart_flags[3]+=!!LL_USART_IsActiveFlag_PE(USART1);
        ++link_rx_hw_bad;LL_USART_ClearFlag_ORE(USART1);LL_USART_ClearFlag_FE(USART1);
        LL_USART_ClearFlag_NE(USART1);LL_USART_ClearFlag_PE(USART1);
    }
    if(link_rx_dma_bad||link_rx_overruns)return 0;
    for(unsigned tries=0;tries<32u;++tries){
        uint32_t h=link_rx_halves,rem=LL_DMA_GetDataLength(DMA1,LL_DMA_CHANNEL_4);
        uint32_t pending=LL_DMA_IsActiveFlag_HT4(DMA1)||LL_DMA_IsActiveFlag_TC4(DMA1);
        uint32_t h2=link_rx_halves,pos=(LINK_RX_N-rem)&(LINK_RX_N-1u);
        if(h!=h2||pending||((pos>=LINK_RX_HALF)!=(h&1u)))continue;
        uint32_t head=h*LINK_RX_HALF+(pos&(LINK_RX_HALF-1u));
        uint32_t n=head-link_rx_tail;
        if(n>LINK_RX_N){++link_rx_overruns;return 0;}
        if(n>link_rx_peak)link_rx_peak=n;
        return n;
    }
    ++link_rx_snap_bad;++link_dma_snapshot;return 0;
}
static inline uint8_t link_rx_byte(void){uint8_t b=link_rx_buf[link_rx_tail&(LINK_RX_N-1u)];++link_rx_tail;return b;}
#endif

