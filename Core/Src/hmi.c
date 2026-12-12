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
static HmiPage page = HMI_HOME;
static HmiNavButton buttons[PARAMS];
static bool screen_ready, home_armed;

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
    ++link_status.losses;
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

static void change_page(HmiPage next, uint32_t now)
{
    if (next == page) return;
    if (page == HMI_CAL) hmi_touch_cancel();
    page = next;
    screen_ready = false;
    home_armed = false;
    hmi_clear_selection(&parameters);
    for (uint8_t i = 0; i < PARAMS; ++i) encoders[i] = (HmiEncoder){0};
    hmi_touch_discard();
    if (page == HMI_CAL) hmi_touch_start(now);
}

void hmi_main(void) {
    LL_GPIO_SetOutputPin(GPIOA, LL_GPIO_PIN_0);
    hmi_config();
    hmi_screen_init();
    hmi_touch_init();
    uint32_t now = miliseconds;
    uint32_t uart_tr_t = now - UART_TX_PER;

    while (1) {
        now = miliseconds;
        hmi_uart_poll(accept_telemetry, invalidate_telemetry);
        // RX callbacks may have recorded a newer timestamp during the poll.
        now = miliseconds;
        service_status(now);
        HmiTouchEvent event = hmi_touch_poll(now, screen_ready);
        HmiTouchView touch = hmi_touch_view();
        if (event == HMI_TOUCH_CAL_REQUEST) change_page(HMI_CAL, now);
        else if (event == HMI_TOUCH_TAP && !touch.calibrating)
            change_page(hmi_page_tap(page, touch.x, touch.y), now);

        if (hmi_elapsed(now, uart_tr_t, UART_TX_PER)) {
            uart_tr_t = now;
            hmi_uart_send(parameters.requested);
        }
        if (LL_ADC_IsActiveFlag_EOS(ADC1)) {
            LL_ADC_ClearFlag_EOS(ADC1);
            for (uint8_t ch = 0; ch < PARAMS; ++ch) adc_bkp[ch] = adc_out[ch];
            LL_ADC_REG_StartConversion(ADC1);
            now = miliseconds;
            bool all_idle = true;
            HmiPress presses[PARAMS];
            for (uint8_t ch = 0; ch < PARAMS; ++ch) {
                uint8_t bin = hmi_encoder_bin(adc_bkp[ch]);
                presses[ch] = ch == SUPPLY
                    ? hmi_nav_button(&buttons[ch], bin <= 3u, now)
                    : hmi_digit_button(&buttons[ch], bin <= 3u, now);
                if (bin != 7u || hmi_button_busy(&buttons[ch])) all_idle = false;
            }
            if (all_idle && screen_ready && page == HMI_HOME) home_armed = true;

            if (presses[SUPPLY] == HMI_PRESS_LONG) {
                change_page(hmi_page_next(page), now);
            } else if (presses[SUPPLY] == HMI_PRESS_SHORT && screen_ready) {
                if (page == HMI_SETTINGS) change_page(HMI_CAL, now);
                else if (page == HMI_CAL) change_page(HMI_SETTINGS, now);
                else if (hmi_ui_can_edit(page, screen_ready, home_armed))
                    hmi_parameter_event(&parameters, SUPPLY, HMI_ENCODER_BUTTON, now);
            }
            for (uint8_t ch = 0; ch < PARAMS; ++ch) {
                bool edit = hmi_ui_can_edit(page, screen_ready, home_armed);
                if (ch != SUPPLY && presses[ch] == HMI_PRESS_SHORT && edit)
                    hmi_parameter_event(&parameters, ch, HMI_ENCODER_BUTTON, now);
                if (hmi_button_busy(&buttons[ch]) || presses[ch] != HMI_PRESS_NONE) {
                    encoders[ch] = (HmiEncoder){0};
                    continue;
                }
                HmiEncoderEvent e = hmi_encoder_sample(&encoders[ch], adc_bkp[ch]);
                if (edit) hmi_parameter_event(&parameters, ch, e, now);
            }
        }
        for (uint8_t ch = 0; ch < PARAMS; ++ch) hmi_parameter_expire(&parameters, ch, now);
        parameters.dirty = 0;
        screen_ready = hmi_screen_service(page, &parameters, &measurements,
            &link_status, hmi_touch_view(), miliseconds);
    }
}
