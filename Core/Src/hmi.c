/*
 * hmi.c
 *
 *  Created on: Jun 19, 2025
 *      Author: Felipe
 */

// ------------------------- 		INCLUDES 		-------------------------

#pragma GCC optimize ("Os")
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
uint8_t e18_focus=255; /* no encoder selection */
uint32_t e18_review_token;
extern uint32_t e11_ui_saved_mask,e11_ui_cap,e11_ui_generation,e11_ui_save_result,e11_ui_zero_mask,e11_ui_cal_result;
extern uint32_t e10_ui_last_status,e18_ui_draft_id[2];

extern uint32_t e13_ui_confirm;
extern uint32_t e10_ui_state,e11_ui_mask,e11_ui_preview_mask,e11_ui_preview_id;
extern void e11_app_cal_request(uint32_t op,uint32_t arg,uint32_t ref);

#include "hmi_screen.h"
#include "e25_hmi.h"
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
static HmiPage page = HMI_HOME, last_set_page = HMI_SETTINGS;
static HmiNavButton buttons[PARAMS];
static HmiPage button_origin[PARAMS];
static bool button_eligible[PARAMS];
static bool screen_ready;
static uint8_t home_armed; /* independent bit per released encoder */
static HmiEncoderDiag encoder_diag;
void e37_encoder_diag(uint32_t out[4]){out[0]=encoder_diag.fresh;for(unsigned i=0;i<PARAMS;++i)out[i+1u]=encoder_diag.raw[i];}
HmiLinkDiagnostics link_diag;
static uint8_t diag_tab,meas_tab;
static uint32_t adc_last_ms, adc_diag_ms;
static bool adc_seen;
static HmiKeypad keypad;
static HmiPage cal_return=HMI_VCAL;
static bool cal_page(HmiPage p){
    return p==HMI_CAL||p==HMI_VCAL||p==HMI_ICAL||p==HMI_REVIEW||
        (p==HMI_KEYPAD&&(keypad.channel==HMI_VCAL_CHANNEL||keypad.channel==HMI_ICAL_CHANNEL));
}
volatile E06UiStats e06_ui;
static uint32_t last_activity;
static uint32_t diag_count,diag_last_count,diag_rate_ms;

// ------------------------- 	INTERRUPT HANDLERS 	-------------------------

__attribute__((optimize("Og"))) void uTIM2_IRQHandler(void) {				// Currently running @ 5 kHz. Creates system time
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
#ifdef DEBUG
#include "e22_bench.h"
uint32_t e28_ui_blockers(void){return (page!=HMI_HOME?1u:0u)|(parameters.locked?2u:0u);}
bool e22_app_ready(void){return !e28_ui_blockers();}
bool e22_app_set(uint32_t f,uint32_t w){
    if(!e22_app_ready()||!e22_profile(f,w))return false;
    /* Atomic from the foreground UART service's perspective. No clipping. */
    HmiParameters next=parameters;
    if(!hmi_parameter_set(&next,FREQUENCY,(int32_t)f)||!hmi_parameter_set(&next,PERIOD,(int32_t)w))return false;
    parameters=next;
    return true;
}
#endif
/* Production reduction only. No arm, supply/capacitance change or lock bypass. */
#include "e42_control.h"
bool e42_app_reduce(uint32_t f,uint32_t w){
    if(page!=HMI_HOME||parameters.locked||
       !e42_nonincrease(f,w,(uint32_t)parameters.requested[FREQUENCY],(uint32_t)parameters.requested[PERIOD]))return false;
    HmiParameters next=parameters;
    if(!hmi_parameter_set(&next,FREQUENCY,(int32_t)f)||!hmi_parameter_set(&next,PERIOD,(int32_t)w))return false;
    parameters=next;
    return true;
}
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
    link_diag.main_valid=hmi_diag_fresh(link_diag.main_reset_valid,now,link_diag.main_stamp);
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
    home_armed = 0;e18_focus=255;
    hmi_clear_selection(&parameters);
    for (uint8_t i = 0; i < PARAMS; ++i) encoders[i] = (HmiEncoder){0};
    hmi_touch_discard();
}

static void change_page(HmiPage next, uint32_t now)
{
    /* Calibration saves flash and is outside the timed workload. */
    if (next == page) return;
    bool was_cal=cal_page(page),to_cal=cal_page(next);
    if(was_cal&&!to_cal)e11_app_cal_request(8,0,0);
    if(!was_cal&&to_cal)e11_app_cal_request(7,0,0);
    if(page==HMI_ARM_CONFIRM&&!arm_committed)e10_app_toggle();
    arm_committed=false;
    if(next==HMI_ARM_CONFIRM)e15_app_prepare();
    if(page==HMI_TOUCH_CAL)hmi_touch_cancel();
    ++e06_ui.page_changes;last_activity=now;
    if (page == HMI_KEYPAD) keypad = (HmiKeypad){0};
    page = next;
    if(hmi_set_page(next))last_set_page=next;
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

static bool status_fresh(uint32_t now){
    return link_status.recent&&!hmi_elapsed(now,e10_ui_last_status,500u);
}
static void output_action(uint32_t now){
    if(status_fresh(now)&&e10_ui_state==1){if(e25_arm_ready(now))change_page(HMI_ARM_CONFIRM,now);}
    else e10_app_toggle();
}
static HmiPage key_back(void){
    return keypad.channel==HMI_VCAL_CHANNEL||keypad.channel==HMI_ICAL_CHANNEL?cal_return:
        keypad.channel==HMI_CAP_CHANNEL?HMI_SETTINGS:
        keypad.channel>=HMI_COL_LIMIT_CHANNEL?HMI_LIMIT_REACTIONS:hmi_limit_channel(keypad.channel)?HMI_LIMIT_SET:HMI_HOME;
}
static void key_action(uint8_t key,uint32_t now){
    HmiPage back=key_back();
    if(key==HMI_KEY_CANCEL)change_page(back,now);
    else if(key==HMI_KEY_APPLY){
        if(cal_page(page)){
            int32_t dv;
            if(status_fresh(now)&&e15_ui_cal_open&&e10_ui_state==1&&hmi_keypad_value(&keypad,&dv)&&
               (dv==0||dv>=(e11_ui_mask==2u?10:100))){
                e11_app_cal_request(4,e11_ui_mask,(uint32_t)dv*100u);change_page(back,now);
            }else {keypad.error=true;screen_ready=false;}
        }else if(hmi_limit_channel(keypad.channel)){
            int32_t v;E25Settings x=e25_saved;
            if(parameters.locked||!status_fresh(now)||!e25_editable(now)){change_page(back,now);return;}
            if(hmi_keypad_value(&keypad,&v)){
                if(keypad.channel==HMI_ENERGY_LIMIT_CHANNEL)x.energy_mj=(uint32_t)v*100u;
                else if(keypad.channel==HMI_POWER_LIMIT_CHANNEL)x.power_dw=(uint32_t)v;
                else if(keypad.channel==HMI_COL_LIMIT_CHANNEL)x.col_dv=(uint32_t)v;
                else x.blank_us=(uint32_t)v;
                if(e25_app_config(x,now)){change_page(back,now);return;}
            }
            keypad.error=true;screen_ready=false;
        }else if(keypad.channel==HMI_CAP_CHANNEL&&(!link_diag.cap_editable||!status_fresh(now)||e10_ui_state!=1))change_page(back,now);
        else if(hmi_keypad_apply(&keypad,&parameters))change_page(back,now);
        else screen_ready=false;
    }else if(key!=HMI_KEY_NONE){hmi_keypad_input(&keypad,key);screen_ready=false;}
}
static void cal_action(uint8_t button,uint32_t now){
    if(page==HMI_CAL){
        if(button==0){e11_ui_mask=5;change_page(HMI_VCAL,now);}
        else if(button==1){e11_ui_mask=2;change_page(HMI_ICAL,now);}
        return;
    }
    if(page==HMI_VCAL&&button==0){e11_ui_mask=e11_ui_mask==5?1:e11_ui_mask==1?4:5;return;}
    if(page==HMI_VCAL)--button;
    if(!status_fresh(now)||!e15_ui_cal_open||e10_ui_state!=1||parameters.locked)return;
    if(button==0&&e11_ui_cal_result!=3&&e11_ui_save_result!=3){
        cal_return=page;
        keypad=(HmiKeypad){.channel=e11_ui_mask==2u?HMI_ICAL_CHANNEL:HMI_VCAL_CHANNEL,.maximum=e11_ui_mask==2u?6600u:10000u,.focus=12};
        change_page(HMI_KEYPAD,now);
    }else if(button==1){
        bool ready=e11_ui_preview_id&&(e11_ui_preview_mask&e11_ui_mask)==e11_ui_mask;
        if(ready||(e11_ui_saved_mask&e11_ui_mask)){
            e18_review_token=ready?e11_ui_preview_id:0;cal_return=page;change_page(HMI_REVIEW,now);
        }
    }
}
bool e18_review_data_ready(void){
    if(!e18_review_token||e18_review_token!=e11_ui_preview_id||(e11_ui_preview_mask&e11_ui_mask)!=e11_ui_mask)return false;
    if(e11_ui_mask&1u)if(e18_ui_draft_id[0]!=e18_review_token)return false;
    if(e11_ui_mask&4u)if(e18_ui_draft_id[1]!=e18_review_token)return false;
    return true;
}
static void review_action(uint32_t now){
    if(!e18_review_token){change_page(cal_return,now);return;}
    if(status_fresh(now)&&e15_ui_cal_open&&e10_ui_state==1&&
       e18_review_data_ready()&&e11_ui_save_result!=3){
        e11_app_cal_request(5,e11_ui_mask,e18_review_token);e18_review_token=0;change_page(cal_return,now);
    }
}
static void set_action(uint8_t b,uint32_t now){
    if(b==0)request_lock(now);
    else if(b==1&&link_diag.cap_editable&&status_fresh(now)&&e10_ui_state==1){if(hmi_keypad_open(&keypad,&parameters,HMI_CAP_CHANNEL,now))change_page(HMI_KEYPAD,now);}
    else if(b==2&&!parameters.locked&&link_diag.cap_editable&&status_fresh(now)&&e10_ui_state==1)change_page(HMI_CAL,now);
    else if(b==3&&(!link_status.recent||e10_ui_state==1)){change_page(HMI_TOUCH_CAL,now);hmi_touch_start(now);}
}
static bool set_page(HmiPage p){return hmi_set_page(p);}
static void set_next(uint32_t now){
    change_page(hmi_set_next_page(page),now);
}
static void limit_action(uint8_t b,uint32_t now){
    if(parameters.locked||!status_fresh(now)||!e25_editable(now)||b>=hmi_set_count(page))return;
    E25Settings x=e25_saved;
    if(page==HMI_LIMIT_REACTIONS){
        if(!(link_diag.main_caps&128u))return;
        if(b<2u){
            if(hmi_limit_keypad_open(&keypad,b?HMI_COL_BLANK_CHANNEL:HMI_COL_LIMIT_CHANNEL,b?x.blank_us:x.col_dv))change_page(HMI_KEYPAD,now);
        }else if(hmi_reaction_enabled(x,2u)){x.policy=e30_col_next(x.policy);(void)e25_app_config(x,now);}
        return;
    }
    if(page!=HMI_LIMIT_SET)return;
    if(!(b&1u)){
        if(hmi_limit_keypad_open(&keypad,b?HMI_POWER_LIMIT_CHANNEL:HMI_ENERGY_LIMIT_CHANNEL,b?x.power_dw:x.energy_mj/100u))
            change_page(HMI_KEYPAD,now);
    }else if(hmi_reaction_enabled(x,b/2u)){
        x.policy^=1u<<(b/2u);(void)e25_app_config(x,now);
    }
}
static void handle_touch(HmiTouchView touch,uint32_t now){
    if(!screen_ready||touch.calibrating)return;
    uint16_t x=touch.x,y=touch.y;
    if(page==HMI_KEYPAD){key_action(hmi_keypad_hit(x,y),now);return;}
    if(page==HMI_UNLOCK||page==HMI_ARM_CONFIRM||page==HMI_REVIEW){
        uint8_t k=hmi_modal_footer_key(x,y);
        if(page==HMI_ARM_CONFIRM){
            if(k==HMI_KEY_CANCEL)change_page(HMI_HOME,now);
            else if(k==HMI_KEY_APPLY&&e15_app_confirm()){arm_committed=true;change_page(HMI_HOME,now);}
        }else if(page==HMI_UNLOCK){
            if(k==HMI_KEY_CANCEL)change_page(HMI_SETTINGS,now);else if(k==HMI_KEY_APPLY)confirm_unlock(now);
        }else if(k==HMI_KEY_CANCEL||(!e18_review_token&&y>=HMI_NAV_Y))change_page(cal_return,now);
        else if(k==HMI_KEY_APPLY)review_action(now);
        return;
    }
    if(page==HMI_LIMITS){
        uint8_t k=hmi_modal_footer_key(x,y);
        if(k==HMI_KEY_CANCEL)change_page(HMI_HOME,now);
        else if(k==HMI_KEY_APPLY)e25_app_ack();
        return;
    }
    if(page==HMI_CAL||page==HMI_VCAL||page==HMI_ICAL||page==HMI_TOUCH_CAL){
        if(y>=HMI_NAV_Y){change_page(page==HMI_LIMITS?HMI_HOME:page==HMI_VCAL||page==HMI_ICAL?HMI_CAL:HMI_SETTINGS,now);return;}
        for(uint8_t b=0;b<(page==HMI_VCAL?3u:page==HMI_CAL||page==HMI_ICAL?2u:0u);++b)
            if(hmi_set_button_hit(x,y,54u+b*HMI_SET_PITCH))cal_action(b,now);
        return;
    }
    if(set_page(page)){
        if(hmi_set_next_hit(page,x,y)){set_next(now);return;}
        unsigned n=hmi_set_count(page);
        for(uint8_t b=0;b<n;++b)if(hmi_set_button_hit(x,y,HMI_CAL_BUTTON_Y+b*HMI_SET_PITCH)){
            if(page==HMI_SETTINGS)set_action(b,now);else limit_action(b,now);
            return;
        }
    }
    if(page==HMI_HOME){
        if(hmi_home_action_hit(x,y,HMI_HOME_LIMIT_Y)){change_page(HMI_LIMITS,now);return;}
        if(hmi_home_action_hit(x,y,HMI_HOME_OUTPUT_Y)){output_action(now);return;}
        if(hmi_keypad_open(&keypad,&parameters,hmi_home_touch_channel(x,y),now)){change_page(HMI_KEYPAD,now);return;}
    }
    if(page==HMI_MEAS&&(hmi_diag_tab_hit(x,y)||(y>=HMI_NAV_Y&&x>=60&&x<120))){meas_tab=hmi_view_next(meas_tab);reset_ui_input();return;}
    if(page==HMI_DIAG&&(hmi_diag_tab_hit(x,y)||(y>=HMI_NAV_Y&&x>=180))){diag_tab=hmi_diag_next(diag_tab);reset_ui_input();return;}
    if(y>=HMI_NAV_Y&&x<240)change_page(hmi_top_page((HmiPage)(x/60u),last_set_page),now);
}
static uint8_t menu_count(void){
    return set_page(page)?hmi_set_count(page):page==HMI_VCAL?3:page==HMI_CAL||page==HMI_ICAL?2:0;
}
static void modal_back(uint32_t now){
    if(page==HMI_KEYPAD)change_page(key_back(),now);
    else if(page==HMI_REVIEW)change_page(cal_return,now);
    else if(page==HMI_ARM_CONFIRM||page==HMI_LIMITS)change_page(HMI_HOME,now);
    else if(page==HMI_VCAL||page==HMI_ICAL)change_page(HMI_CAL,now);
    else if(page==HMI_LIMIT_REACTIONS)change_page(HMI_LIMIT_SET,now);
    else change_page(HMI_SETTINGS,now);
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
        if(event==HMI_TOUCH_CAL_REQUEST&&(!link_status.recent||e10_ui_state==1)){change_page(HMI_TOUCH_CAL,now);hmi_touch_start(now);}
        if(event==HMI_TOUCH_CAL_CANCEL&&page==HMI_TOUCH_CAL)change_page(HMI_SETTINGS,now);
        if(event==HMI_TOUCH_TAP){++e06_ui.touch_taps;last_activity=now;handle_touch(touch,now);}
        /* Exercise real redraw paths even without operator input. Manual actions
           postpone automatic changes; modal edit pages are never auto-switched. */
        if(active&&screen_ready&&(page<=HMI_DIAG||set_page(page))&&hmi_elapsed(now,last_activity,750u)){
            ++e06_ui.auto_pages;change_page(hmi_top_page(hmi_page_next(page),last_set_page),now);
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
                if(bin<=3u&&!buttons[ch].raw){button_origin[ch]=page;button_eligible[ch]=screen_ready||(page==HMI_HOME&&ch==PERIOD&&e10_ui_state>=2&&e10_ui_state<=4);}
                presses[ch]=hmi_nav_button(&buttons[ch],bin<=3u,now);
                if(button_origin[ch]!=page||!button_eligible[ch])presses[ch]=HMI_PRESS_NONE;
            }
            HmiPage before=page;
            for(uint8_t ch=0;ch<PARAMS;++ch)if(presses[ch]!=HMI_PRESS_NONE)last_activity=now;
            if(page==HMI_HOME&&presses[PERIOD]==HMI_PRESS_LONG&&(home_armed&1u))output_action(now);
            else if(screen_ready){
                if(presses[SUPPLY]==HMI_PRESS_LONG){
                    if(set_page(page))change_page(HMI_DIAG,now);
                    else if(page<=HMI_DIAG)change_page(hmi_top_page(hmi_page_next(page),last_set_page),now);
                }else if(presses[SUPPLY]==HMI_PRESS_SHORT){
                    if(page==HMI_DIAG){diag_tab=hmi_diag_next(diag_tab);reset_ui_input();}
                    else if(page==HMI_MEAS){meas_tab=hmi_view_next(meas_tab);reset_ui_input();}
                    else if(set_page(page))set_next(now);
                    else if(page>HMI_DIAG)modal_back(now);
                    else if(page==HMI_HOME&&hmi_home_edit_allowed(page,true,parameters.locked,home_armed,SUPPLY))
                        hmi_parameter_event(&parameters,SUPPLY,HMI_ENCODER_BUTTON,now);
                }else if(presses[PERIOD]==HMI_PRESS_LONG&&page==HMI_KEYPAD)key_action(HMI_KEY_APPLY,now);
                else if(presses[FREQUENCY]==HMI_PRESS_LONG&&page==HMI_HOME&&(home_armed&2u))change_page(HMI_LIMITS,now);
                else if(presses[PERIOD]==HMI_PRESS_SHORT){
                    if(page==HMI_ARM_CONFIRM&&e15_app_confirm()){arm_committed=true;change_page(HMI_HOME,now);}
                    else if(page==HMI_UNLOCK)confirm_unlock(now);
                    else if(page==HMI_REVIEW)review_action(now);
                    else if(page==HMI_LIMITS)e25_app_ack();
                    else if(page==HMI_KEYPAD){static const uint8_t keys[]={'7','8','9','4','5','6','1','2','3','.','0',HMI_KEY_DEL};if(keypad.focus<12)key_action(keys[keypad.focus],now);else keypad.focus=0;}
                    else if(menu_count()){if(e18_focus==255)e18_focus=0;else if(page==HMI_SETTINGS)set_action(e18_focus,now);else if(set_page(page))limit_action(e18_focus,now);else cal_action(e18_focus,now);}
                }
            }
            for(uint8_t ch=0;ch<PARAMS;++ch){
                bool edit=before==page&&hmi_home_edit_allowed(page,screen_ready,parameters.locked,home_armed,ch);
                bool modal=before==page&&screen_ready&&(page==HMI_KEYPAD||menu_count())&&ch!=SUPPLY;
                if(ch!=SUPPLY&&presses[ch]==HMI_PRESS_SHORT&&edit)hmi_parameter_event(&parameters,ch,HMI_ENCODER_BUTTON,now);
                if((!edit&&!modal)||hmi_button_busy(&buttons[ch])||presses[ch]!=HMI_PRESS_NONE){encoders[ch]=(HmiEncoder){0};continue;}
                HmiEncoderEvent e=hmi_encoder_sample(&encoders[ch],adc_bkp[ch]);
                if(edit)hmi_parameter_event(&parameters,ch,e,now);
                else if(e==HMI_ENCODER_INCREASE||e==HMI_ENCODER_DECREASE){
                    int dir=e==HMI_ENCODER_INCREASE?1:-1;
                    if(page==HMI_KEYPAD){
                        if(keypad.focus>=12)keypad.focus=0;
                        else if(ch==PERIOD)keypad.focus=(keypad.focus/3u)*3u+(keypad.focus%3u+dir+3)%3;
                        else keypad.focus=(uint8_t)((keypad.focus+3*dir+12)%12);
                    }else if(ch==PERIOD){
                        uint8_t n=menu_count();
                        e18_focus=e18_focus==255?(dir>0?0:n-1):(e18_focus+dir+n)%n;
                    }
                }
            }
            if (page == HMI_HOME && screen_ready)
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

