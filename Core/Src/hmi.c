/*
 * hmi.c
 *
 *  Created on: Jun 19, 2025
 *      Author: Felipe
 */

// ------------------------- 		INCLUDES 		-------------------------

#include <stdint.h>
#include <stdbool.h>
#include "fonts.h"
#include "stm32g4xx_ll_gpio.h"
#include "stm32g4xx_ll_adc.h"
#include "stm32g4xx_ll_spi.h"
#include "stm32g4xx_ll_utils.h"
#include "stm32g4xx_ll_tim.h"
#include "ILI9341_driver.h"
#include "stm32g4xx_ll_dma.h"
#include "shared.h"
#include "hmi_uart.h"
#include "hmi_encoder.h"
#include "hmi_measurements.h"
//#include "stm32g4xx_ll_rcc.h"
//#include "stm32g4xx_ll_system.h"
//#include "stm32g4xx_ll_gpio.h"
//#include "stm32g4xx_ll_exti.h"
//#include "stm32g4xx_ll_bus.h"
//#include "stm32g4xx_ll_cortex.h"
//#include "stm32g4xx_ll_pwr.h"
//#include "stm32g4xx_ll_i2c.h"


// ------------------------- 		DEFINES 		-------------------------

#define	SEL_TIME			60000			// Time to change the requested parameter, in ms
#define HOLD_TIME			500				// Time to ignore button press request after a previous press, in ms
#define INC_DEC_TIME		5				// Time to ignore increase / decrease request after a previous request, in ms
//#define PAR_REQ_RFSH_PER	50				// Time between subsequent screen updates (parameter request), in ms
#define MEAS_RFSH_PER		33				// Time between subsequent screen updates (measurement data), in ms
#define	DBG_INFO_RFSH_PER	511				// Time between subsequent screen updates (debug information), in ms
#define	UPTIME_RFSH_PER		200			// Time between subsequent screen updates (uptime information), in ms
#define LED_TOGGLE_PER		500				// Time to toggle LED status, in ms
#define UART_TX_PER			200				// Time between subsequent uart transmissions, in ms
#define PERINI				20				// Default period, in us
#define FREQINI				100				// Default frequency 1 = 0.01 Hz
#define SUPINI				600				// Default supply voltage, in V
#define PERMIN				10				// Minimum period, in us
#define FREQMIN				5				// Minimum frequency 1 = 0.01 Hz
#define SUPMIN				400				// Minimum supply voltage, in V
#define PERMAX				800000			// Maximum period, in us
#define FREQMAX				20000			// Maximum frequency 1 = 0.01 Hz
#define SUPMAX				1000			// Maximum supply voltage, in V
#define MEASCNT				6				// Amount of measured parameters
#define SEP					1


// ------------------------- 		MACROS			-------------------------

#define LEDON			LL_GPIO_ResetOutputPin(GPIOA, LL_GPIO_PIN_0)
#define LEDOFF			LL_GPIO_SetOutputPin(GPIOA, LL_GPIO_PIN_0)

// ------------------------- 		ENUMS			-------------------------

enum ParamTypes { PERIOD, FREQUENCY, SUPPLY, PARAMS };


// ------------------------- 		VARIABLES 		-------------------------


uint8_t loopcnt = 0;

volatile uint32_t miliseconds = 0;
static uint32_t highlight_start[PARAMS];
static bool highlight_selected[PARAMS];
static HmiEncoder encoders[PARAMS];
uint16_t adc_bkp[PARAMS];					// Copy of latest ADC values - requested period, frequency and supply
uint8_t dotpos[PARAMS] = {3, 2, 0};
uint8_t changepos[PARAMS];
volatile uint16_t adc_out[PARAMS];
static HmiMeasurements measurements;

int32_t param_req[PARAMS] = {PERINI, FREQINI, SUPINI};// Stores desired Period, Frequency and Supply voltage
const uint16_t param_min[PARAMS] = {PERMIN, FREQMIN, SUPMIN};
const uint32_t param_max[PARAMS] = {PERMAX, FREQMAX, SUPMAX};
uint8_t maxpos_par[PARAMS] = {6, 5, 4};	// Stores maximum number of digits for each parameter

uint8_t maxpos_meas[MEASCNT] = {4, 4, 3, 3, 4, 3};	// Stores maximum number of digits for each measurement
static uint8_t param_dirty;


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


void u32_to_ascii(uint32_t number, char *str, uint8_t min_digs) {	// Creates an ascii string corresponding to "number"
    char temp[10]; 							// Enough for 10 digits (null written to *str
    uint8_t i = 0, j = 0;
    if (min_digs > 10) {					// Limits output to 10 digits
    	min_digs = 10;
    }
    while (i < min_digs || number > 0) {	// Carries out the conversion
    	temp[i++] = (number % 10) + '0';
        number /= 10;
    }
    while (i > 0) {							// Reverses the string into the output
        str[j++] = temp[--i];
    }
    str[j] = '\0';
}


void sc_uptime(void) {
	char temp_string[10+1];					// Stores up to 10 digits + null
	u32_to_ascii (miliseconds, temp_string, 10);
	ILI9341_DrawStringD(sizeof("Uptime:") * CHARWIDTH, DISPHEIGHT - CHARHEIGHT - 1, temp_string, WHITE, BLACK);
}


static bool highlight_active(uint8_t ch, uint32_t now) {
    return highlight_selected[ch] && !hmi_elapsed(now, highlight_start[ch], SEL_TIME);
}

void sc_param_req(uint8_t ch) {
	char temp_string[10+1];					// Stores up to 10 digits + null
	uint8_t past_dot;
	uint16_t x, y;

	u32_to_ascii (param_req[ch], temp_string, maxpos_par[ch]);
	past_dot = (dotpos[ch] == 0) ? 1 : 0;
	x = 120 + (6 - maxpos_par[ch] + past_dot) * CHARWIDTH;
	y = 106 - ch * CHARHEIGHT, temp_string;

	ILI9341_DrawStringDot(x, y, temp_string, dotpos[ch], WHITE, BLACK);

	eraseTrace(x,  y + CHARHEIGHT - 1, x + (maxpos_par[ch] + 1) * CHARWIDTH, BLACK);
	if (highlight_active(ch, miliseconds)) {
		past_dot = ((changepos[ch] >= dotpos[ch]) ? 1 : 0);
		drawTrace(x + (maxpos_par[ch] - changepos[ch] - past_dot ) * CHARWIDTH, y + CHARHEIGHT - 1, WHITE);
	}


	/*for (uint8_t ch = 0; ch < PARAMS; ch++) {
		u32_to_ascii (param_req[ch], temp_string, maxpos_par[ch]);

		past_dot = (dotpos[ch] == 0) ? 1 : 0;
		x = 120 + (6 - maxpos_par[ch] + past_dot) * CHARWIDTH;
		y = 106 - ch * CHARHEIGHT, temp_string;

		ILI9341_DrawStringDot(x, y, temp_string, dotpos[ch], WHITE, BLACK);

		eraseTrace(x,  y + CHARHEIGHT - 1, x + (maxpos_par[ch] + 1) * CHARWIDTH, BLACK);
		if (highlight_active(ch, miliseconds)) {
			past_dot = ((changepos[ch] >= dotpos[ch]) ? 1 : 0);
			drawTrace(x + (maxpos_par[ch] - changepos[ch] - past_dot ) * CHARWIDTH, y + CHARHEIGHT - 1, WHITE);
		}
	}*/
}


void sc_meas_data (uint8_t id) {				// Prints the variable contents (measurements)
	char temp_string[10+1];					// Stores up to 10 digits + null
	uint8_t past_dot;
	uint16_t x, y;
	if (id > 5) {
		return;
	}
	if (measurements.valid & (1u << id)) {
        u32_to_ascii(measurements.value[id], temp_string, maxpos_meas[id]);
    } else {
        for (uint8_t i = 0; i < maxpos_meas[id]; ++i) temp_string[i] = '-';
        temp_string[maxpos_meas[id]] = '\0';
    }
	past_dot = 1;
	x = 120 + (6 - maxpos_meas[id] + past_dot) * CHARWIDTH;
	y = 106 - ((5-id) - MEASUREMENTS) * CHARHEIGHT, temp_string;
	ILI9341_DrawStringD(x, y, temp_string, WHITE, BLACK);
}


void param_inc(uint8_t ch) {
    param_req[ch] = hmi_step(param_req[ch], changepos[ch], true, param_min[ch], param_max[ch]);
}

void param_dec(uint8_t ch) {
    param_req[ch] = hmi_step(param_req[ch], changepos[ch], false, param_min[ch], param_max[ch]);
}


static void process_adc(uint8_t ch) {
    HmiEncoderEvent event = hmi_encoder_sample(&encoders[ch], adc_bkp[ch]);
    if (event == HMI_ENCODER_NONE) return;
    param_dirty |= (uint8_t)(1u << ch);
    uint32_t now = miliseconds;
    bool active = highlight_active(ch, now);
    switch (event) {
        case HMI_ENCODER_INCREASE:
        case HMI_ENCODER_DECREASE:
            if (active && hmi_elapsed(now, highlight_start[ch], INC_DEC_TIME)) {
                if (event == HMI_ENCODER_INCREASE) param_inc(ch);
                else param_dec(ch);
                highlight_start[ch] = now;
            }
            break;
        case HMI_ENCODER_BUTTON:
            if (active && !hmi_elapsed(now, highlight_start[ch], HOLD_TIME)) break;
            if (active && ++changepos[ch] >= maxpos_par[ch]) changepos[ch] = 0;
            highlight_selected[ch] = true;
            highlight_start[ch] = now;
            break;
        default:
            break;
    }
}

void load_def_screen(void) {
	ILI9341_FillScreen(BLACK); 				// Black background
	ILI9341_DrawStringD(50, 20, "1 kV STROBE", WHITE, BLACK);
	ILI9341_DrawStringD(10, 60,  "SUPPLY:           V ", TURQUOISE, BLACK);
	ILI9341_DrawStringD(10, 60 + 1 * CHARHEIGHT,  "FREQUENCY:        Hz", TURQUOISE, BLACK);
	ILI9341_DrawStringD(10, 60 + 2 * CHARHEIGHT, "WIDTH:            ms", TURQUOISE, BLACK);
	ILI9341_DrawStringD(10, 60 + 3 * CHARHEIGHT, "BUS:              V", GREEN, BLACK);
	ILI9341_DrawStringD(10, 60 + 4 * CHARHEIGHT, "Power:            W", GREEN, BLACK);
	ILI9341_DrawStringD(10, 60 + 5 * CHARHEIGHT, "Ipeak:            A", GREEN, BLACK);
	ILI9341_DrawStringD(10, 60 + 6 * CHARHEIGHT, "Energy:           J", GREEN, BLACK);
	ILI9341_DrawStringD(10, 60 + 7 * CHARHEIGHT, "BRES:             V", GREEN, BLACK);
	ILI9341_DrawStringD(10, 60 + 8 * CHARHEIGHT, "VCOL:             V", GREEN, BLACK);
	ILI9341_DrawStringD(0, DISPHEIGHT - CHARHEIGHT - 1, "Uptime:            ms", BLUE, BLACK);
}


static void accept_telemetry(const HmiTelemetry *t) {
    hmi_measurements_accept(&measurements, t);
}

static void invalidate_telemetry(void) {
    hmi_measurements_invalidate(&measurements);
}

void hmi_main(void) {
    LL_GPIO_SetOutputPin(GPIOA, LL_GPIO_PIN_0);
    uint8_t meas_sc = 0;
    hmi_config();

    ILI9341_Init();
    load_def_screen();
    for (uint8_t ch = 0; ch < PARAMS; ++ch) sc_param_req(ch);
    uint32_t now = miliseconds;
    uint32_t meas_upd_t = now - MEAS_RFSH_PER;
    uint32_t upt_t = now - UPTIME_RFSH_PER;
    uint32_t uart_tr_t = now - UART_TX_PER;

    while (1) {
        now = miliseconds;
        hmi_uart_poll(accept_telemetry, invalidate_telemetry);
        if (hmi_elapsed(now, meas_upd_t, MEAS_RFSH_PER)) {
            sc_meas_data(meas_sc);
            meas_sc = (uint8_t)((meas_sc + 1u) % MEASCNT);
            meas_upd_t = now;
        }
        if (hmi_elapsed(now, upt_t, UPTIME_RFSH_PER)) {
            sc_uptime();
            upt_t = now;
        }
        for (uint8_t ch = 0; ch < PARAMS; ++ch) {
            if (highlight_selected[ch] && !highlight_active(ch, now)) {
                highlight_selected[ch] = false;
                param_dirty |= (uint8_t)(1u << ch);
            }
            if (param_dirty & (1u << ch)) {
                param_dirty &= (uint8_t)~(1u << ch);
                sc_param_req(ch);
            }
        }
        if (hmi_elapsed(now, uart_tr_t, UART_TX_PER)) {
            uart_tr_t = now;
            hmi_uart_send(param_req);
        }
        if (LL_ADC_IsActiveFlag_EOS(ADC1)) {
            LL_ADC_ClearFlag_EOS(ADC1);
            for (uint8_t ch = 0; ch < PARAMS; ++ch) adc_bkp[ch] = adc_out[ch];
            LL_ADC_REG_StartConversion(ADC1);
            for (uint8_t ch = 0; ch < PARAMS; ++ch) process_adc(ch);
        }
    }
}
