/* UART1/DMA transport; timing source provided by HMI timer. */
#include "hmi_uart.h"
#include "stm32g4xx_ll_dma.h"
#include "stm32g4xx_ll_usart.h"

#define RX_RING_SIZE 128u
extern volatile uint32_t miliseconds;

static volatile uint8_t rx_dma_byte;
static volatile uint8_t rx_head, rx_tail;
static volatile uint32_t rx_loss_count;
static volatile struct { uint32_t ms; uint8_t byte; } rx_ring[RX_RING_SIZE];
static HmiFrameParser rx_parser;

void uDMA1_Channel3_IRQHandler(void) {		// USART TX
	if (LL_DMA_IsActiveFlag_TC3(DMA1)) {
	    LL_DMA_ClearFlag_TC3(DMA1);
	    LL_DMA_DisableChannel(DMA1, LL_DMA_CHANNEL_3);
	}
//	LL_GPIO_ResetOutputPin(GPIOA, LL_GPIO_PIN_0);
//	LL_GPIO_SetOutputPin(GPIOA, LL_GPIO_PIN_0);
//	LL_GPIO_TogglePin(GPIOA, LL_GPIO_PIN_0);
}

void uDMA1_Channel4_IRQHandler(void) {
    LL_DMA_DisableChannel(DMA1, LL_DMA_CHANNEL_4);
    bool complete = LL_DMA_IsActiveFlag_TC4(DMA1);
    bool error = LL_DMA_IsActiveFlag_TE4(DMA1);
    LL_DMA_ClearFlag_TC4(DMA1);
    LL_DMA_ClearFlag_TE4(DMA1);
    uint32_t flags = USART1->ISR & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE);
    if (flags) {
        LL_USART_ClearFlag_ORE(USART1);
        LL_USART_ClearFlag_FE(USART1);
        LL_USART_ClearFlag_NE(USART1);
        LL_USART_ClearFlag_PE(USART1);
    }
    if (error || flags) {
        ++rx_loss_count;
    } else if (complete) {
        uint8_t next = (uint8_t)((rx_head + 1u) & (RX_RING_SIZE - 1u));
        if (next == rx_tail) {
            ++rx_loss_count;
        } else {
            rx_ring[rx_head].byte = rx_dma_byte;
            rx_ring[rx_head].ms = miliseconds;
            __DMB();
            rx_head = next;
        }
    }
    // At 9600 baud the next byte is ~1 ms away; rearm the existing normal DMA.
    LL_DMA_SetDataLength(DMA1, LL_DMA_CHANNEL_4, 1);
    LL_DMA_EnableChannel(DMA1, LL_DMA_CHANNEL_4);
}

static void UART1_Transmit_DMA(uint8_t* buff, uint8_t len) {
    LL_DMA_DisableChannel(DMA1, LL_DMA_CHANNEL_3);
    LL_DMA_SetMemoryAddress(DMA1, LL_DMA_CHANNEL_3, (uint32_t)buff);
    LL_DMA_SetDataLength(DMA1, LL_DMA_CHANNEL_3, len);
    LL_DMA_EnableChannel(DMA1, LL_DMA_CHANNEL_3);
}


void hmi_uart_init(void) {
	LL_DMA_SetPeriphAddress(DMA1, LL_DMA_CHANNEL_3, (uint32_t)&USART1->TDR);
	LL_USART_EnableDMAReq_TX(USART1);
	LL_DMA_DisableChannel(DMA1, LL_DMA_CHANNEL_3);
	LL_DMA_EnableIT_TC(DMA1, LL_DMA_CHANNEL_3);
//	UART1_Transmit_DMA(uart_tx_buf,9);

//	uDMA1_Channel3_IRQHandler();



// Disable DMA channel before configuring
    LL_DMA_DisableChannel(DMA1, LL_DMA_CHANNEL_4);

    // Clear DMA transfer and error flags for channel 4
    LL_DMA_ClearFlag_TC4(DMA1);
    LL_DMA_ClearFlag_TE4(DMA1);

    // Set peripheral and memory addresses and data length
    LL_DMA_ConfigAddresses(DMA1, LL_DMA_CHANNEL_4,
        LL_USART_DMA_GetRegAddr(USART1, LL_USART_DMA_REG_DATA_RECEIVE),
        (uint32_t)&rx_dma_byte,
        LL_DMA_DIRECTION_PERIPH_TO_MEMORY);

    LL_DMA_SetDataLength(DMA1, LL_DMA_CHANNEL_4, 1);

    // Enable DMA channel to start reception
    LL_DMA_EnableChannel(DMA1, LL_DMA_CHANNEL_4);
    LL_USART_EnableDMAReq_RX(USART1);
    LL_DMA_EnableIT_TC(DMA1, LL_DMA_CHANNEL_4);  // Transfer complete interrupt
    LL_DMA_EnableIT_TE(DMA1, LL_DMA_CHANNEL_4);  // Transfer error interrupt (optional)

    LL_USART_Disable(USART1);				// RESET UART (otherwise power cycle is required for proper execution)
    LL_USART_Enable(USART1);
}

void hmi_uart_poll(void (*on_frame)(const HmiTelemetry *), void (*on_loss)(void)) {
    static uint32_t seen_loss;
    HmiTelemetry t;
    // Clear UART errors even if no DMA completion arrives after an overrun.
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    if (USART1->ISR & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) {
        LL_USART_ClearFlag_ORE(USART1);
        LL_USART_ClearFlag_FE(USART1);
        LL_USART_ClearFlag_NE(USART1);
        LL_USART_ClearFlag_PE(USART1);
        ++rx_loss_count;
    }
    bool lost = false;
    uint32_t loss = rx_loss_count;
    if (loss != seen_loss) {
        rx_tail = rx_head;
        seen_loss = loss;
        hmi_frame_loss(&rx_parser, miliseconds);
        lost = true;
    }
    __set_PRIMASK(primask);
    if (lost) on_loss();

    // Work is bounded even if new bytes arrive while we are draining the ring.
    for (uint16_t i = 0; i < RX_RING_SIZE && rx_tail != rx_head; ++i) {
        __DMB();
        uint8_t byte = rx_ring[rx_tail].byte;
        uint32_t ms = rx_ring[rx_tail].ms;
        __DMB();
        rx_tail = (uint8_t)((rx_tail + 1u) & (RX_RING_SIZE - 1u));
        if (hmi_frame_byte(&rx_parser, byte, ms, &t)) on_frame(&t);
    }
    // Snapshot queue/clock together, including a pending DMA byte. Do not
    // close a frame while a completed byte is waiting for its interrupt.
    primask = __get_PRIMASK();
    __disable_irq();
    bool idle_frame = rx_tail == rx_head &&
        rx_loss_count == seen_loss &&
        !LL_DMA_IsActiveFlag_TC4(DMA1) &&
        !LL_DMA_IsActiveFlag_TE4(DMA1) &&
        hmi_frame_idle(&rx_parser, miliseconds, &t);
    __set_PRIMASK(primask);
    if (idle_frame) on_frame(&t);
}

void hmi_uart_send(const int32_t values[3]) {
    static uint8_t uart_tx_buf[HMI_TX_SIZE];
    // Never write the buffer while DMA or the UART is using it.
    if (LL_DMA_IsEnabledChannel(DMA1, LL_DMA_CHANNEL_3) ||
        !LL_USART_IsActiveFlag_TC(USART1)) return;
    hmi_encode_request(values, uart_tx_buf);
    UART1_Transmit_DMA(uart_tx_buf, HMI_TX_SIZE);
}


