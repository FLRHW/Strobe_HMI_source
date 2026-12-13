#ifndef HMI_UART_H
#define HMI_UART_H

#include "hmi_protocol.h"
#include "hmi_link_diag.h"

/* UART1 / DMA transport. All callbacks execute in the foreground. */
void hmi_uart_init(void);
void hmi_uart_diagnostics(HmiLinkDiagnostics *out,uint32_t now);
void hmi_uart_poll(void (*on_frame)(const HmiTelemetry *), void (*on_loss)(bool peer_changed));
void hmi_uart_send(const int32_t values[3],uint16_t capacitance_uF);
uint32_t hmi_uart_current_request(const int32_t values[3],uint16_t capacitance_uF);
void uDMA1_Channel3_IRQHandler(void);
void uDMA1_Channel4_IRQHandler(void);

#endif
