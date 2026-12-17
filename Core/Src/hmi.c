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
#include "hmi_protocol.h"
#include "e06_app.h"
extern void e10_app_toggle(void);
extern void e15_app_prepare(void);
extern bool e15_app_confirm(void);
extern uint32_t e15_ui_cal_open,e15_ui_arm_token;
static bool arm_committed;
extern uint32_t e13_ui_confirm;
extern uint32_t e10_ui_state,e11_ui_mask,e11_ui_preview_mask,e11_ui_preview_id;
extern void e11_app_cal_request(uint32_t op,uint32_t arg,uint32_t ref);

#include "hmi_screen.h"
#include "hmi_status.h"

#include "hmi_telemetry_view.h"
#include "hmi_touch.h"

//#include "stm32g4xx_ll_rcc.h"
//#include "stm32g4xx_ll_system.h"
//#include "stm32g4xx_ll_gpio.h"
//#include "stm32g4xx_ll_exti.h"
//#include "stm32g4xx_ll_bus.h"
//#include "stm32g4xx_ll_cortex.h"
//#include "stm32g4xx_ll_pwr.h"
//#include "stm32g4xx_ll_i2c.h"


// ------------------------- 		DEFINES 		-------------------------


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
static uint32_t adc_last_ms, adc_diag_ms;
static bool adc_seen;
static HmiKeypad keypad;
volatile E06UiStats e06_ui;
static uint32_t last_activity;
static uint32_t diag_count,diag_last_count,diag_rate_ms;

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
    /* Shadow test reports must not overwrite the operator's requested tuple. */
    hmi_link_note(&link_status, t->new_wire || measurements.valid != 0u, miliseconds);
}

/* Actual UI settings carry the final shadow request. No physical output command. */
static uint32_t e07_local_boot,e07_visible_id;
void e07_app_settings(uint32_t out[4]){
    for(unsigned i=0;i<3;++i)out[i]=(uint32_t)parameters.requested[i];
    out[3]=parameters.capacitance_uF;
}
void e11_app_adopt_cap(uint32_t cap){if(sw_cap_valid(cap)){parameters.capacitance_uF=(uint16_t)cap;parameters.cap_selected=true;}}
void e07_app_request(uint32_t boot,uint32_t id){e07_local_boot=boot;e07_visible_id=id;}
void e06_app_telemetry(const uint8_t *payload,uint32_t boot,uint32_t uptime){
    HmiTelemetry t={0};t.size=126;t.new_wire=true;
    memcpy(t.payload,payload,110);t.sender_boot=boot;t.sender_uptime=uptime;t.local_boot=e07_local_boot;
    accept_telemetry(&t);++diag_count;
}
void e10_app_invalidate(void){hmi_measurements_invalidate(&measurements);hmi_link_note(&link_status,false,0);}
void e06_app_diag(uint32_t loss){link_status.losses=loss;}
static void service_status(uint32_t now){
    bool recent=link_status.recent;
    hmi_link_poll(&link_status,now);
    if(recent&&!link_status.recent)hmi_measurements_invalidate(&measurements);
    if(hmi_led_on(&link_status,now))LL_GPIO_ResetOutputPin(GPIOA,LL_GPIO_PIN_0);
    else LL_GPIO_SetOutputPin(GPIOA,LL_GPIO_PIN_0);
    if(hmi_elapsed(now,diag_rate_ms,1000u)){
        link_diag.telemetry_rate=(diag_count-diag_last_count)*1000u/(now-diag_rate_ms);
        diag_last_count=diag_count;diag_rate_ms=now;
    }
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
    /* Calibration saves flash and is outside the timed workload. */
    if (next == page) return;
    bool was_cal=page==HMI_CAL||(page==HMI_KEYPAD&&(keypad.channel==HMI_VCAL_CHANNEL||keypad.channel==HMI_ICAL_CHANNEL));
    bool to_cal=next==HMI_CAL||(next==HMI_KEYPAD&&(keypad.channel==HMI_VCAL_CHANNEL||keypad.channel==HMI_ICAL_CHANNEL));
    if(was_cal&&!to_cal)e11_app_cal_request(8,0,0);
    if(!was_cal&&to_cal)e11_app_cal_request(7,0,0);
    if(page==HMI_ARM_CONFIRM&&!arm_committed)e10_app_toggle();
    arm_committed=false;
    if(next==HMI_ARM_CONFIRM)e15_app_prepare();
    ++e06_ui.page_changes;last_activity=now;
    if (page == HMI_KEYPAD) keypad = (HmiKeypad){0};
    page = next;
    reset_ui_input();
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
        HmiPage back=(keypad.channel==HMI_VCAL_CHANNEL||keypad.channel==HMI_ICAL_CHANNEL)?HMI_CAL:keypad.channel==HMI_CAP_CHANNEL?HMI_SETTINGS:HMI_HOME;
        if (key == HMI_KEY_CANCEL) change_page(back, now);
        else if (key == HMI_KEY_APPLY) {
            if(keypad.channel==HMI_VCAL_CHANNEL||keypad.channel==HMI_ICAL_CHANNEL){
                int32_t dv;
                if(hmi_keypad_value(&keypad,&dv)&&dv>=(e11_ui_mask==2u?10:100)){e11_app_cal_request(4,e11_ui_mask,(uint32_t)dv*100u);change_page(back,now);}
                else {keypad.error=true;screen_ready=false;}
            }else if (hmi_keypad_apply(&keypad, &parameters)) change_page(back, now);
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
    if(page==HMI_ARM_CONFIRM){
        uint8_t key=hmi_modal_footer_key(touch.x,touch.y);
        if(key==HMI_KEY_CANCEL)change_page(HMI_SETTINGS,now);
        else if(key==HMI_KEY_APPLY&&e15_app_confirm()){arm_committed=true;change_page(HMI_SETTINGS,now);}
        return;
    }
    if(page==HMI_CAL){
        if(touch.y>=HMI_NAV_Y){e13_ui_confirm=0;change_page(HMI_SETTINGS,now);return;}
        if(parameters.locked||e10_ui_state!=1||!e15_ui_cal_open)return;
        uint32_t row=touch.y>=6u?(touch.y-6u)/24u:0u;
        if(row!=7)e13_ui_confirm=0;
        if(row==2)e11_ui_mask=e11_ui_mask==5?1:e11_ui_mask==1?4:e11_ui_mask==4?2:5;
        else if(row==3)e11_app_cal_request(4,e11_ui_mask,0);
        else if(row==4){keypad=(HmiKeypad){.channel=e11_ui_mask==2u?HMI_ICAL_CHANNEL:HMI_VCAL_CHANNEL,.maximum=e11_ui_mask==2u?6600u:10000u};change_page(HMI_KEYPAD,now);}
        else if(row==7&&(e11_ui_preview_mask&e11_ui_mask)==e11_ui_mask){
            if(e13_ui_confirm==e11_ui_preview_id)e11_app_cal_request(5,e11_ui_mask,e11_ui_preview_id);
            else e13_ui_confirm=e11_ui_preview_id;
        }
        return;
    }
    if(page==HMI_SETTINGS&&hmi_set_button_hit(touch.x,touch.y,HMI_CAP_Y+HMI_SET_PITCH)){change_page(HMI_CAL,now);return;}
    if(page==HMI_SETTINGS&&hmi_set_button_hit(touch.x,touch.y,HMI_CAP_Y+2u*HMI_SET_PITCH)){
        if(!parameters.locked&&e10_ui_state==1)e11_app_cal_request(6,parameters.capacitance_uF,0);
        return;
    }
    if(page==HMI_SETTINGS&&hmi_set_button_hit(touch.x,touch.y,HMI_CAL_BUTTON_Y)){if(e10_ui_state==1)change_page(HMI_ARM_CONFIRM,now);else e10_app_toggle();return;}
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

void e06_app_init(void){
    LL_GPIO_SetOutputPin(GPIOA,LL_GPIO_PIN_0);
    hmi_config();hmi_screen_init();hmi_touch_init();
    last_activity=diag_rate_ms=miliseconds;
}
void e06_app_step(uint32_t active){
        ++e06_ui.calls;
        uint32_t now=miliseconds;
        service_status(now);
        HmiTouchEvent event=hmi_touch_poll(now,screen_ready);
        HmiTouchView touch=hmi_touch_view();
        if(event==HMI_TOUCH_TAP){++e06_ui.touch_taps;last_activity=now;handle_touch(touch,now);}
        /* Exercise real redraw paths even without operator input. Manual actions
           postpone automatic changes; modal edit pages are never auto-switched. */
        if(active&&screen_ready&&page<=HMI_DIAG&&hmi_elapsed(now,last_activity,750u)){
            ++e06_ui.auto_pages;change_page(hmi_page_next(page),now);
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
            adc_seen = true;++e06_ui.adc_scans;
            HmiPress presses[PARAMS];
            uint8_t bins[PARAMS];
            for (uint8_t ch = 0; ch < PARAMS; ++ch) {
                uint8_t bin = bins[ch] = hmi_encoder_bin(adc_bkp[ch]);
                presses[ch] = ch == SUPPLY
                    ? hmi_nav_button(&buttons[ch], bin <= 3u, now)
                    : hmi_digit_button(&buttons[ch], bin <= 3u, now);
            }

            for(uint8_t ch=0;ch<PARAMS;++ch)if(presses[ch]!=HMI_PRESS_NONE)last_activity=now;
            if (presses[SUPPLY] == HMI_PRESS_LONG) {
                change_page(hmi_page_next(page), now);
            } else if (presses[SUPPLY] == HMI_PRESS_SHORT && screen_ready) {
                if(page==HMI_DIAG){diag_tab=hmi_diag_next(diag_tab);reset_ui_input();}
                else if(page==HMI_MEAS){meas_tab=hmi_view_next(meas_tab);reset_ui_input();}
                else if (page == HMI_SETTINGS) {if(e10_ui_state==1)change_page(HMI_ARM_CONFIRM,now);else e10_app_toggle();}
                else if (page == HMI_CAL || page == HMI_UNLOCK || page==HMI_ARM_CONFIRM) change_page(HMI_SETTINGS, now);
                else if (page == HMI_KEYPAD) change_page((keypad.channel==HMI_VCAL_CHANNEL||keypad.channel==HMI_ICAL_CHANNEL)?HMI_CAL:keypad.channel==HMI_CAP_CHANNEL?HMI_SETTINGS:HMI_HOME, now);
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

        /* Touch and LCD share SPI. A due touch poll wins the next idle slot;
         * do not start another row DMA while it is waiting. UART/ADC continue. */
        if(!hmi_touch_due(miliseconds)){
            ++e06_ui.screen_calls;
            screen_ready=hmi_screen_service(page,&parameters,&measurements,&link_status,hmi_touch_view(),&keypad,&encoder_diag,&link_diag,diag_tab,meas_tab,e07_visible_id,miliseconds);
            if(screen_ready)++e06_ui.screen_ready;
        }
}
