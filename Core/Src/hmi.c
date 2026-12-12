/*
 * hmi.c
 *
 *  Created on: Jun 19, 2025
 *      Author: Felipe
 */

// ------------------------- 		INCLUDES 		-------------------------

#include <stdint.h>
#include <stdbool.h>
#include "stm32g4xx_ll_gpio.h"
#include "stm32g4xx_ll_adc.h"
#include "stm32g4xx_ll_utils.h"
#include "stm32g4xx_ll_tim.h"
#include "stm32g4xx_ll_dma.h"
#include "shared.h"
#include "hmi_uart.h"
#include "hmi_screen.h"
#include "hmi_status.h"
#include "hmi_touch.h"
#include "usbd_cdc_if.h"
//#include "stm32g4xx_ll_rcc.h"
//#include "stm32g4xx_ll_system.h"
//#include "stm32g4xx_ll_gpio.h"
//#include "stm32g4xx_ll_exti.h"
//#include "stm32g4xx_ll_bus.h"
//#include "stm32g4xx_ll_cortex.h"
//#include "stm32g4xx_ll_pwr.h"
//#include "stm32g4xx_ll_i2c.h"


// ------------------------- 		DEFINES 		-------------------------

#define MEAS_RFSH_PER		33				// Time between subsequent screen updates (measurement data), in ms
#define	UPTIME_RFSH_PER		200			// Time between subsequent screen updates (uptime information), in ms
#define UART_TX_PER			200				// Time between subsequent uart transmissions, in ms
// ------------------------- 		VARIABLES 		-------------------------


uint8_t loopcnt = 0;

volatile uint32_t miliseconds = 0;
static HmiParameters parameters = HMI_PARAMETERS_INITIAL;
static HmiEncoder encoders[PARAMS];
uint16_t adc_bkp[PARAMS];					// Copy of latest ADC values - requested period, frequency and supply
volatile uint16_t adc_out[PARAMS];
static HmiMeasurements measurements;
static HmiLinkStatus link_status;

// ------------------------- 	INTERRUPT HANDLERS 	-------------------------

void uTIM2_IRQHandler(void) {				// Currently running @ 5 kHz. Creates system time
	static uint16_t irq_cnt = 0;			// Counts from 0-4999 each time TIM2 IRQ is run (@ 5 kHz | 200 uS intervals)
	static uint8_t msec_cnt = 0;
	if (LL_TIM_IsActiveFlag_UPDATE(TIM2)) {
        LL_TIM_ClearFlag_UPDATE(TIM2);
		if (msec_cnt++ == 4) {
        	miliseconds++;
        	msec_cnt = 0;
		}
        if (irq_cnt++ == 4999) {
        	irq_cnt = 0;
        }
	}
}


// ------------------------- 	OTHER FUNCTIONS		-------------------------

void hmi_config(void) {						// Carries out general configuration for the board
	LL_Init1msTick(SystemCoreClock);		// Required as auto generated code only initialises HAL system tick (due to USB relying on it)

	LL_DMA_ConfigAddresses(					// DMA configuration to automatically read ADC conversion results
	    DMA1,
	    LL_DMA_CHANNEL_1,
	    LL_ADC_DMA_GetRegAddr(ADC1, LL_ADC_DMA_REG_REGULAR_DATA),
	    (uint32_t)adc_out,
	    LL_DMA_DIRECTION_PERIPH_TO_MEMORY
	);
	LL_DMA_SetDataLength(DMA1, LL_DMA_CHANNEL_1, PARAMS);
	LL_DMA_EnableChannel(DMA1, LL_DMA_CHANNEL_1);

	LL_ADC_StartCalibration(ADC1, LL_ADC_SINGLE_ENDED);	// Calibrates, enables and starts ADC
	while (LL_ADC_IsCalibrationOnGoing(ADC1));
	LL_mDelay(1);
	LL_ADC_Enable(ADC1);
	while (!LL_ADC_IsActiveFlag_ADRDY(ADC1));
	LL_ADC_REG_StartConversion(ADC1);



	LL_TIM_EnableIT_UPDATE(TIM2);    		// Enable update event interrupt for timer 2
	LL_TIM_GenerateEvent_UPDATE(TIM2); 		// Load prescaler/ARR
	LL_TIM_EnableCounter(TIM2);      		// Start counting

	hmi_uart_init();
}


static void accept_telemetry(const HmiTelemetry *t) {
    hmi_measurements_accept(&measurements, t);
    hmi_link_note(&link_status, measurements.valid != 0u, miliseconds);
}

static void invalidate_telemetry(void) {
    hmi_measurements_invalidate(&measurements);
    hmi_link_note(&link_status, false, miliseconds);
}

static void service_status(uint32_t now) {
    hmi_link_poll(&link_status, now);
    if (hmi_led_on(&link_status, now)) LL_GPIO_ResetOutputPin(GPIOA, LL_GPIO_PIN_0);
    else LL_GPIO_SetOutputPin(GPIOA, LL_GPIO_PIN_0);

    // Read-only request. Coalesced requests or USB busy are handled by host retry.
    if (CDC_TakeStatusRequest()) {
        char line[HMI_STATUS_CAPACITY];
        uint16_t len = hmi_status_line(line, now, &link_status, &parameters, &measurements);
        (void)CDC_Transmit_FS((uint8_t *)line, len);
    }
}

void hmi_main(void) {
    LL_GPIO_SetOutputPin(GPIOA, LL_GPIO_PIN_0);
    uint8_t meas_sc = 0;
    hmi_config();

    hmi_screen_init();
    hmi_touch_init();
    for (uint8_t ch = 0; ch < PARAMS; ++ch) hmi_screen_parameter(&parameters, ch, miliseconds);
    uint32_t now = miliseconds;
    uint32_t meas_upd_t = now - MEAS_RFSH_PER;
    uint32_t upt_t = now - UPTIME_RFSH_PER;
    uint32_t uart_tr_t = now - UART_TX_PER;

    while (1) {
        now = miliseconds;
        hmi_uart_poll(accept_telemetry, invalidate_telemetry);
        service_status(miliseconds);
        hmi_touch_poll(miliseconds);
        if (hmi_elapsed(now, meas_upd_t, MEAS_RFSH_PER)) {
            hmi_screen_measurement(&measurements, meas_sc);
            meas_sc = (uint8_t)((meas_sc + 1u) % MEASUREMENTS);
            meas_upd_t = now;
        }
        if (hmi_elapsed(now, upt_t, UPTIME_RFSH_PER)) {
            hmi_screen_uptime(now);
            upt_t = now;
        }
        for (uint8_t ch = 0; ch < PARAMS; ++ch) {
            hmi_parameter_expire(&parameters, ch, now);
            if (parameters.dirty & (1u << ch)) {
                parameters.dirty &= (uint8_t)~(1u << ch);
                hmi_screen_parameter(&parameters, ch, miliseconds);
            }
        }
        if (hmi_elapsed(now, uart_tr_t, UART_TX_PER)) {
            uart_tr_t = now;
            hmi_uart_send(parameters.requested);
        }
        if (LL_ADC_IsActiveFlag_EOS(ADC1)) {
            LL_ADC_ClearFlag_EOS(ADC1);
            for (uint8_t ch = 0; ch < PARAMS; ++ch) adc_bkp[ch] = adc_out[ch];
            LL_ADC_REG_StartConversion(ADC1);
            for (uint8_t ch = 0; ch < PARAMS; ++ch) {
                HmiEncoderEvent event = hmi_encoder_sample(&encoders[ch], adc_bkp[ch]);
                hmi_parameter_event(&parameters, ch, event, miliseconds);
            }
        }
    }
}
