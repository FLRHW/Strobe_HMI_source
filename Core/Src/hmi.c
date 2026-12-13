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
#include "stm32g4xx_ll_usart.h"
#include "shared.h"
#include "hmi_uart.h"
#include "hmi_screen.h"
#include "hmi_status.h"
#include "hmi_usb.h"
#include "hmi_telemetry_view.h"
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

#define UART_TX_PER			100				// Time between subsequent uart transmissions, in ms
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
static bool screen_ready;
static uint8_t home_armed; /* independent bit per released encoder */
static HmiEncoderDiag encoder_diag;
static HmiLinkDiagnostics link_diag;
static uint8_t diag_tab,meas_tab;
static uint32_t link_diag_ms;
static uint32_t adc_last_ms, adc_diag_ms;
static bool adc_seen;
static HmiKeypad keypad;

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
    // Channel 1 is foreground-polled; do not leave pending DMA flags.
    LL_DMA_DisableIT_TC(DMA1, LL_DMA_CHANNEL_1);
    LL_DMA_DisableIT_HT(DMA1, LL_DMA_CHANNEL_1);
    LL_DMA_DisableIT_TE(DMA1, LL_DMA_CHANNEL_1);
    LL_DMA_ClearFlag_GI1(DMA1);
	LL_DMA_EnableChannel(DMA1, LL_DMA_CHANNEL_1);

    // Cube-generated regulator delay uses an optimisable empty loop.
    // Guarantee settling independently of compiler optimisation.
    LL_mDelay(1);
	LL_ADC_StartCalibration(ADC1, LL_ADC_SINGLE_ENDED);	// Calibrates, enables and starts ADC
	while (LL_ADC_IsCalibrationOnGoing(ADC1));
	LL_mDelay(1);
	LL_ADC_Enable(ADC1);
	while (!LL_ADC_IsActiveFlag_ADRDY(ADC1));
	LL_ADC_ClearFlag_EOS(ADC1);
    LL_ADC_ClearFlag_OVR(ADC1);
    LL_ADC_REG_StartConversion(ADC1);



	LL_TIM_EnableIT_UPDATE(TIM2);    		// Enable update event interrupt for timer 2
	LL_TIM_GenerateEvent_UPDATE(TIM2); 		// Load prescaler/ARR
	LL_TIM_EnableCounter(TIM2);      		// Start counting

}


static void accept_telemetry(const HmiTelemetry *t) {
    hmi_measurements_accept(&measurements, t);
    /* On HMI-only reset, adopt main's current configuration before first TX. */
    if(t->new_wire&&!parameters.cap_selected&&(t->payload[23]&64u)){
        uint16_t c=sw_get16(t->payload+108);
        if(sw_cap_valid(c)){parameters.capacitance_uF=c;parameters.cap_selected=true;}
    }
    hmi_link_note(&link_status, t->new_wire || measurements.valid != 0u, miliseconds);
}

static void link_fault(bool peer_changed) {
    hmi_link_fault(&link_status,&measurements,peer_changed);
}

static void service_status(uint32_t now) {
    bool was_recent=link_status.recent;
    hmi_link_poll(&link_status, now);
    if(was_recent&&!link_status.recent)hmi_measurements_invalidate(&measurements);
    if (hmi_led_on(&link_status, now)) LL_GPIO_ResetOutputPin(GPIOA, LL_GPIO_PIN_0);
    else LL_GPIO_SetOutputPin(GPIOA, LL_GPIO_PIN_0);

    /* Coalesced read queries have priority; no waits, no unbounded backlog.
     * Streaming has a five-second renewable lease and resets on USB reinit. */
    static uint32_t last_epoch,lease,last_stream,last_try,seq,dropped;
    static bool streaming;
    static uint8_t pending;
    uint32_t epoch;
    uint8_t cmd=CDC_TakeUsbRequests(&epoch);
    if(epoch!=last_epoch){last_epoch=epoch;streaming=false;pending=0;}
    if(cmd&HU_STOP)streaming=false;
    if(cmd&HU_START){if(!streaming)last_stream=now-50u;streaming=true;lease=now;}
    pending|=cmd&63u;
    if(streaming&&hmi_elapsed(now,lease,5000u))streaming=false;
    if(!hmi_elapsed(now,last_try,10u))return;
    bool due=streaming&&hmi_elapsed(now,last_stream,50u);
    if(!pending&&!due)return;
    last_try=now;
    char line[HMI_USB_CAPACITY];
    uint16_t len=0;
    uint8_t selected=(uint8_t)(pending&((uint8_t)(0u-pending)));
    if(selected==HU_STATUS)len=hmi_status_line(line,now,&link_status,&parameters,&measurements);
    else if(selected==HU_INFO||selected==HU_DIAG){
        HmiLinkDiagnostics d;
        hmi_uart_diagnostics(&d,now);
        len=selected==HU_INFO?hu_info(line,&d):hu_diag(line,now,dropped,&link_status,&d,&encoder_diag);
    }else if(selected==HU_HELP){
        static const char help[]="HELP2,STATUS,INFO,MEAS,CONFIG,DIAG,STREAM START,STREAM STOP,HELP\r\n";
        memcpy(line,help,sizeof help);len=sizeof help-1u;
    }else{
        len=hu_snapshot(line,now,++seq,dropped,&link_status,&parameters,&measurements,
            hmi_uart_current_request(parameters.requested,parameters.capacitance_uF));
    }
    if(due){last_stream=now;if(selected)++dropped;}
    if(CDC_Transmit_FS((uint8_t *)line,len)==USBD_OK)pending&=(uint8_t)~selected;
    else if(!selected)++dropped;
}

static void reset_ui_input(void)
{
    screen_ready = false;
    home_armed = 0;
    hmi_clear_selection(&parameters);
    for (uint8_t i = 0; i < PARAMS; ++i) encoders[i] = (HmiEncoder){0};
    hmi_touch_discard();
}

static void change_page(HmiPage next, uint32_t now)
{
    if (next == page) return;
    if (page == HMI_CAL) hmi_touch_cancel();
    if (page == HMI_KEYPAD) keypad = (HmiKeypad){0};
    page = next;
    reset_ui_input();
    if (page == HMI_CAL) hmi_touch_start(now);
}

static void request_lock(uint32_t now)
{
    if (parameters.locked) change_page(HMI_UNLOCK, now);
    else {
        hmi_parameter_lock(&parameters, true);
        reset_ui_input();
    }
}

static void confirm_unlock(uint32_t now)
{
    if (page != HMI_UNLOCK) return;
    hmi_parameter_lock(&parameters, false);
    change_page(HMI_SETTINGS, now);
}

static void handle_touch(HmiTouchView touch, uint32_t now)
{
    if (!screen_ready || touch.calibrating) return;
    if (page == HMI_KEYPAD) {
        uint8_t key = hmi_keypad_hit(touch.x, touch.y);
        HmiPage back=keypad.channel==HMI_CAP_CHANNEL?HMI_SETTINGS:HMI_HOME;
        if (key == HMI_KEY_CANCEL) change_page(back, now);
        else if (key == HMI_KEY_APPLY) {
            if (hmi_keypad_apply(&keypad, &parameters)) change_page(back, now);
            else screen_ready = false;
        } else if (key != HMI_KEY_NONE) {
            hmi_keypad_input(&keypad, key);
            screen_ready = false;
        }
        return;
    }
    if (page == HMI_UNLOCK) {
        uint8_t key = hmi_modal_footer_key(touch.x,touch.y);
        if (key == HMI_KEY_CANCEL) change_page(HMI_SETTINGS, now);
        else if (key == HMI_KEY_APPLY) confirm_unlock(now);
        return;
    }
    if(page==HMI_SETTINGS&&hmi_set_button_hit(touch.x,touch.y,HMI_CAP_Y)){
        if(hmi_keypad_open(&keypad,&parameters,HMI_CAP_CHANNEL,now))change_page(HMI_KEYPAD,now);
        return;
    }
    if(page==HMI_MEAS&&hmi_diag_tab_hit(touch.x,touch.y)){
        meas_tab=hmi_view_next(meas_tab);reset_ui_input();return;
    }
    if(page==HMI_DIAG&&hmi_diag_tab_hit(touch.x,touch.y)){
        diag_tab=hmi_diag_next(diag_tab);reset_ui_input();return;
    }
    if (page == HMI_SETTINGS && hmi_lock_hit(touch.x,touch.y)) {
        request_lock(now);
        return;
    }
    if (page == HMI_HOME && hmi_keypad_open(&keypad, &parameters,
                    hmi_home_touch_channel(touch.x,touch.y), now)) {
        change_page(HMI_KEYPAD, now);
        return;
    }
    change_page(hmi_page_tap(page, touch.x,touch.y), now);
}

void hmi_main(void) {
    LL_GPIO_SetOutputPin(GPIOA, LL_GPIO_PIN_0);
    /* Generated USART init enables UE. Keep RX quiet throughout the
     * blocking LCD/touch initialization; start receiving just before poll. */
    LL_USART_Disable(USART1);
    LL_USART_DisableDMAReq_RX(USART1);
    hmi_config();
    hmi_screen_init();
    hmi_touch_init();
    hmi_uart_init();
    uint32_t now = miliseconds;
    uint32_t uart_tr_t = now - UART_TX_PER;

    while (1) {
        now = miliseconds;
        hmi_uart_poll(accept_telemetry, link_fault);
        // RX callbacks may have recorded a newer timestamp during the poll.
        now = miliseconds;
        service_status(now);
        HmiTouchEvent event = hmi_touch_poll(now, screen_ready);
        HmiTouchView touch = hmi_touch_view();
        if (event == HMI_TOUCH_CAL_REQUEST) change_page(HMI_CAL, now);
        else if (event == HMI_TOUCH_TAP)
            handle_touch(touch, now);

        if (hmi_elapsed(now, uart_tr_t, UART_TX_PER)) {
            uart_tr_t = now;
            hmi_uart_send(parameters.requested,parameters.capacitance_uF);
        }
        // ADC EOS alone does not guarantee that the final DMA write arrived.
        // Start the next software-triggered scan only after both are complete.
        if (LL_ADC_IsActiveFlag_EOS(ADC1) && LL_DMA_IsActiveFlag_TC1(DMA1) &&
            !LL_DMA_IsActiveFlag_TE1(DMA1)) {
            __DMB();
            for (uint8_t ch = 0; ch < PARAMS; ++ch) adc_bkp[ch] = adc_out[ch];
            LL_DMA_ClearFlag_GI1(DMA1);
            LL_ADC_ClearFlag_EOS(ADC1);
            LL_ADC_REG_StartConversion(ADC1);
            now = miliseconds;
            adc_last_ms = now;
            adc_seen = true;
            HmiPress presses[PARAMS];
            uint8_t bins[PARAMS];
            for (uint8_t ch = 0; ch < PARAMS; ++ch) {
                uint8_t bin = bins[ch] = hmi_encoder_bin(adc_bkp[ch]);
                presses[ch] = ch == SUPPLY
                    ? hmi_nav_button(&buttons[ch], bin <= 3u, now)
                    : hmi_digit_button(&buttons[ch], bin <= 3u, now);
            }

            if (presses[SUPPLY] == HMI_PRESS_LONG) {
                change_page(hmi_page_next(page), now);
            } else if (presses[SUPPLY] == HMI_PRESS_SHORT && screen_ready) {
                if(page==HMI_DIAG){diag_tab=hmi_diag_next(diag_tab);reset_ui_input();}
                else if(page==HMI_MEAS){meas_tab=hmi_view_next(meas_tab);reset_ui_input();}
                else if (page == HMI_SETTINGS) change_page(HMI_CAL, now);
                else if (page == HMI_CAL || page == HMI_UNLOCK) change_page(HMI_SETTINGS, now);
                else if (page == HMI_KEYPAD) change_page(keypad.channel==HMI_CAP_CHANNEL?HMI_SETTINGS:HMI_HOME, now);
                else if (hmi_home_edit_allowed(page, screen_ready, parameters.locked, home_armed, SUPPLY))
                    hmi_parameter_event(&parameters, SUPPLY, HMI_ENCODER_BUTTON, now);
            }
            if (screen_ready && presses[PERIOD] == HMI_PRESS_SHORT &&
                presses[SUPPLY] == HMI_PRESS_NONE) {
                if (page == HMI_SETTINGS) request_lock(now);
                else if (page == HMI_UNLOCK) confirm_unlock(now);
            }
            for (uint8_t ch = 0; ch < PARAMS; ++ch) {
                bool edit = hmi_home_edit_allowed(page, screen_ready, parameters.locked, home_armed, ch);
                if (ch != SUPPLY && presses[ch] == HMI_PRESS_SHORT && edit)
                    hmi_parameter_event(&parameters, ch, HMI_ENCODER_BUTTON, now);
                if (!edit || hmi_button_busy(&buttons[ch]) || presses[ch] != HMI_PRESS_NONE) {
                    encoders[ch] = (HmiEncoder){0};
                    continue;
                }
                HmiEncoderEvent e = hmi_encoder_sample(&encoders[ch], adc_bkp[ch]);
                if (edit) hmi_parameter_event(&parameters, ch, e, now);
            }
            if (page == HMI_HOME && screen_ready && !parameters.locked)
                for (uint8_t ch = 0; ch < PARAMS; ++ch)
                    home_armed = hmi_home_rearm(home_armed, ch, bins[ch], &buttons[ch], now);
        }
        // Rate-limit diagnostic rendering; keep last complete scan on fault.
        now = miliseconds;
        encoder_diag.fresh = adc_seen && !hmi_elapsed(now, adc_last_ms, 100u);
        if (hmi_elapsed(now, adc_diag_ms, 200u)) {
            adc_diag_ms = now;
            for (uint8_t ch = 0; ch < PARAMS; ++ch) encoder_diag.raw[ch] = adc_bkp[ch];
        }
        for (uint8_t ch = 0; ch < PARAMS; ++ch) hmi_parameter_expire(&parameters, ch, now);
        parameters.dirty = 0;
        if(page==HMI_DIAG&&hmi_elapsed(now,link_diag_ms,200u)){
            link_diag_ms=now;hmi_uart_diagnostics(&link_diag,now);
        }
        /* Touch and LCD share SPI. A due touch poll wins the next idle slot;
         * do not start another row DMA while it is waiting. UART/ADC continue. */
        if(!hmi_touch_due(miliseconds))screen_ready = hmi_screen_service(page, &parameters, &measurements,
            &link_status, hmi_touch_view(), &keypad, &encoder_diag,&link_diag,diag_tab,meas_tab,
            hmi_uart_current_request(parameters.requested,parameters.capacitance_uF),miliseconds);
    }
}
