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
#include "stm32g4xx_ll_usart.h"
#include "shared.h"
#include "hmi_protocol.h"
//#include "stm32g4xx_ll_rcc.h"
//#include "stm32g4xx_ll_system.h"
//#include "stm32g4xx_ll_gpio.h"
//#include "stm32g4xx_ll_exti.h"
//#include "stm32g4xx_ll_bus.h"
//#include "stm32g4xx_ll_cortex.h"
//#include "stm32g4xx_ll_pwr.h"
//#include "stm32g4xx_ll_i2c.h"


// ------------------------- 		DEFINES 		-------------------------

#define	MAX_BIN				7
#define	SETTLE_CNT			10				// How many times a bin has to occur in sequence to be considered stable
#define	HIST				20				// Recorded bin history
#define	PAT_SIZE			5				// Number of states in a pattern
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
#define BUSINI				500
#define POWERINI			10
#define IPEAKINI			1
#define ENERGYINI			1
#define BRESINI				1
#define VCOLINI				1
#define BUSMIN				0 //400
#define POWERMIN			0
#define IPEAKMIN			0
#define ENERGYMIN			0
#define BRESMIN				0
#define VCOLMIN				0
#define BUSMAX				9999 //1000
#define POWERMAX			9999 //1000
#define IPEAKMAX			999 //900
#define ENERGYMAX			999
#define BRESMAX				9999
#define VCOLMAX				999
#define RX_RING_SIZE 128u // power of two; one producer (DMA ISR), one consumer
#define MEASCNT				6				// Amount of measured parameters
#define SEP					1


// ------------------------- 		MACROS			-------------------------

#define LEDON			LL_GPIO_ResetOutputPin(GPIOA, LL_GPIO_PIN_0)
#define LEDOFF			LL_GPIO_SetOutputPin(GPIOA, LL_GPIO_PIN_0)

// ------------------------- 		ENUMS			-------------------------

enum ParamTypes { PERIOD, FREQUENCY, SUPPLY, PARAMS };
enum MeasTypes { BUS, POWER, IPEAK, ENERGY, BRES, VCOL, MEASUREMENTS };
typedef enum { INCREASE, DECREASE, BUTTONP, ACTYPES } ReqTypes;


// ------------------------- 		VARIABLES 		-------------------------


uint8_t loopcnt = 0;

volatile uint32_t miliseconds = 0;
static uint32_t highlight_start[PARAMS];
static bool highlight_selected[PARAMS];
uint8_t bin_hist[PARAMS][HIST];			// Stores the latest bin results for each channel
uint16_t adc_bkp[PARAMS];					// Copy of latest ADC values - requested period, frequency and supply
uint8_t dotpos[PARAMS] = {3, 2, 0};
uint8_t changepos[PARAMS];
volatile uint16_t adc_out[PARAMS];
static volatile uint8_t rx_dma_byte;
static volatile uint8_t rx_head, rx_tail;
static volatile uint32_t rx_loss_count;
static volatile struct { uint32_t ms; uint8_t byte; } rx_ring[RX_RING_SIZE];
static HmiFrameParser rx_parser;
static HmiFormat rx_format;
static uint8_t meas_valid;

int32_t param_req[PARAMS] = {PERINI, FREQINI, SUPINI};// Stores desired Period, Frequency and Supply voltage
const uint16_t param_min[PARAMS] = {PERMIN, FREQMIN, SUPMIN};
const uint32_t param_max[PARAMS] = {PERMAX, FREQMAX, SUPMAX};
uint8_t maxpos_par[PARAMS] = {6, 5, 4};	// Stores maximum number of digits for each parameter

int32_t meas[MEASUREMENTS]; // zero-initialised; invalid until confirmed telemetry
const uint16_t meas_min[MEASUREMENTS] = {BUSMIN, POWERMIN, IPEAKMIN, ENERGYMIN, BRESMIN, VCOLMIN};
const uint16_t meas_max[MEASUREMENTS] = {BUSMAX, POWERMAX, IPEAKMAX, ENERGYMAX, BRESMAX, VCOLMAX};
uint8_t maxpos_meas[MEASCNT] = {4, 4, 3, 3, 4, 3};	// Stores maximum number of digits for each measurement
static uint8_t param_dirty;


const uint8_t pattern[ACTYPES][PAT_SIZE] = {// Data is stored in reverse order in the array, i.e., pattern[x][0] is the last in the sequence whereas pattern [x][PAT_SIZE-1] is the 1st
 	{7,5,4,6,7},							// Encoder rotates clockwise
	{7,6,4,5,7},							// Encoder rotates counter-clockwise
	{3,3,3,3,3},							// Button press
};

/*
 	{7,6,4,5,7},							// Encoder rotates clockwise
	{7,5,4,6,7},							// Encoder rotates counter-clockwise
	{3,3,3,3,3},							// Button press
};
 */

// ------------------------- 	INTERRUPT HANDLERS 	-------------------------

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

void UART1_Transmit_DMA(uint8_t* buff, uint8_t len) {
    LL_DMA_DisableChannel(DMA1, LL_DMA_CHANNEL_3);
    LL_DMA_SetMemoryAddress(DMA1, LL_DMA_CHANNEL_3, (uint32_t)buff);
    LL_DMA_SetDataLength(DMA1, LL_DMA_CHANNEL_3, len);
    LL_DMA_EnableChannel(DMA1, LL_DMA_CHANNEL_3);
}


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


uint8_t calc_bin (uint16_t adc) {			// Classifies the value given (adc) into one of the bins defined by thresholds from bin_th[]
	int8_t left = 0, mid = 0, right = MAX_BIN - 1;	// Must be signed as some values can be negative
	static const uint16_t bin_th[MAX_BIN] = {393, 944, 1501, 2046, 2603, 3195, 3979};	// Thresholds defining each bin
	while (left <= right) {
		mid = left + (right - left) / 2 ;
		if (adc < bin_th[mid]) {
			right = mid - 1;
		} else {
			left = mid + 1;
		}
	}
	return left;
}
//	Details about "const uint16_t bin_th[MAX_BIN]"
//	Range low		0		2373	2530	2707	2947	3223	3520	3873
// 	Range high		2373	2530	2707	2947	3223	3520	3873	4095
//	Bin				0		1		2		3		4		5		6		7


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


void sc_ain_dbg(void){
	char ptmp[3][HIST+1];
	uint8_t i;
	uint8_t j;
	for (i = 0; i < 3; i++) {
		for (j = 0; j < HIST; j++) {
			if (bin_hist[i][j] < 10) {
				ptmp[i][j] = '0' + bin_hist[i][j];
			}
		}
		ptmp[i][j] = '\0';
		ILI9341_DrawStringD(0, 265 - 24 * i, ptmp[i], WHITE, BLACK);
	}
}


void sc_meas_data (uint8_t id) {				// Prints the variable contents (measurements)
	char temp_string[10+1];					// Stores up to 10 digits + null
	uint8_t past_dot;
	uint16_t x, y;
	if (id > 5) {
		return;
	}
	if (meas_valid & (1u << id)) {
        u32_to_ascii(meas[id], temp_string, maxpos_meas[id]);
    } else {
        for (uint8_t i = 0; i < maxpos_meas[id]; ++i) temp_string[i] = '-';
        temp_string[maxpos_meas[id]] = '\0';
    }
	past_dot = 1;
	x = 120 + (6 - maxpos_meas[id] + past_dot) * CHARWIDTH;
	y = 106 - ((5-id) - MEASUREMENTS) * CHARHEIGHT, temp_string;
	ILI9341_DrawStringD(x, y, temp_string, WHITE, BLACK);
}


bool add_hist_data (uint8_t ch, uint8_t bin){// Adds the requested bin to the history
	if (bin_hist[ch][0] != bin || bin == 3) {
		for (uint8_t i = HIST - 1; i > 0; i--) {	// Moves all history one step back
			bin_hist[ch][i] = bin_hist[ch][i-1];
		}
		bin_hist[ch][0] = bin;				// Adds the requested bin to the latest position in the history
		return (true);						// Indicates successful inclusion
	}
	return (false);							// Indicates the bin was not included (same bin as the latest already in the history)
}


void param_inc(uint8_t ch) {
    param_req[ch] = hmi_step(param_req[ch], changepos[ch], true, param_min[ch], param_max[ch]);
}

void param_dec(uint8_t ch) {
    param_req[ch] = hmi_step(param_req[ch], changepos[ch], false, param_min[ch], param_max[ch]);
}


void pdbg_adc(uint8_t * data) {
	char tmp[4];
	uint8_t i;

	for (i = 0; i < 4; i++) {
		if (data[i] < 10) {
			tmp[i] = '0' + data[i];
		}
	}
	tmp[3] = '\0';
	ILI9341_DrawStringD(0, 260, tmp, WHITE, BLACK);
}


void process_adc (uint8_t ch) {
	bool inserted = false;
	static bool action[PARAMS][ACTYPES];
	static uint8_t bin[PARAMS], prev_bin[PARAMS], bin_cnt[PARAMS];

	bin[ch] = calc_bin(adc_bkp[ch]);

	// PA8/PA9 are reserved for OLED and PA15 for touch CS; no GPIO debug toggling.
	if (bin[ch] <= 3) {
		bin[ch] = 3;
	}

//	pdbg_adc(bin);


	if (bin[ch] != prev_bin[ch]) {			// De-bouncing - adds new value if it repeats SETTLE_CNT times
		prev_bin[ch] = bin[ch];
		bin_cnt[ch] = 1;
	} else if (bin_cnt[ch]++ >= SETTLE_CNT) {
		inserted = add_hist_data (ch, bin[ch]);		// Flag confirming insertion of new data point
		bin_cnt[ch] = SETTLE_CNT;
	}

	if (inserted) {							// Checks if latest data matches any of the expected patterns
	//	inserted = false;
		for (ReqTypes usr_req = 0; usr_req < ACTYPES; usr_req++){
			action[ch][usr_req] = true;
			for (uint8_t i = 0; i < PAT_SIZE; i++) {
				if (bin_hist[ch][i] != pattern[usr_req][i]) {
					action[ch][usr_req] = false;
					break;
				}
			}
			if (action[ch][usr_req]) {

				inserted = add_hist_data (ch, 0); // Adds a single 0 to break the sequence so that the action does not repeat
				param_dirty |= (uint8_t)(1u << ch);
				// **********************************************************************************
				uint32_t now = miliseconds;
                bool active = highlight_active(ch, now);
                switch (usr_req) {
                    case INCREASE:
                    case DECREASE:
                        if (active && hmi_elapsed(now, highlight_start[ch], INC_DEC_TIME)) {
                            if (usr_req == INCREASE) param_inc(ch);
                            else param_dec(ch);
                            highlight_start[ch] = now;
                        }
                        break;
                    case BUTTONP:
                        if (active && !hmi_elapsed(now, highlight_start[ch], HOLD_TIME)) break;
                        if (active && ++changepos[ch] >= maxpos_par[ch]) changepos[ch] = 0;
                        highlight_selected[ch] = true;
                        highlight_start[ch] = now;
                        break;
                    default:
                        break;
                }
			}
		}
	}/* else {	// inserted = false;
		for (usr_req = 0; usr_req < ACTYPES; usr_req++){
			action[ch][usr_req] = false;
		}
	}*/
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


static void store_measurement(uint8_t id, uint32_t value) {
    // Preserve the existing display limits until H21 adds overrange indication.
    if (value > meas_max[id]) value = meas_max[id];
    if (value < meas_min[id]) value = meas_min[id];
    meas[id] = (int32_t)value;
    meas_valid |= (uint8_t)(1u << id);
}

static void accept_telemetry(const HmiTelemetry *t) {
    if (!hmi_format_accept(&rx_format, t->size)) {
        meas_valid = 0;
        return;
    }
    meas_valid = 0;
    if (t->size == HMI_RX_EXTENDED_SIZE) {
        for (uint8_t i = 0; i < MEASUREMENTS; ++i) store_measurement(i, t->value[i]);
    } else {
        // Legacy main firmware's POWER field is residual bus voltage, not watts.
        store_measurement(BUS, t->value[0]);
        store_measurement(BRES, t->value[1]);
        store_measurement(IPEAK, t->value[2]);
    }
}

static void uart_rx_poll(void) {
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
    uint32_t loss = rx_loss_count;
    if (loss != seen_loss) {
        rx_tail = rx_head;
        seen_loss = loss;
        hmi_frame_loss(&rx_parser, miliseconds);
        meas_valid = 0;
    }
    __set_PRIMASK(primask);

    // Work is bounded even if new bytes arrive while we are draining the ring.
    for (uint16_t i = 0; i < RX_RING_SIZE && rx_tail != rx_head; ++i) {
        __DMB();
        uint8_t byte = rx_ring[rx_tail].byte;
        uint32_t ms = rx_ring[rx_tail].ms;
        __DMB();
        rx_tail = (uint8_t)((rx_tail + 1u) & (RX_RING_SIZE - 1u));
        if (hmi_frame_byte(&rx_parser, byte, ms, &t)) accept_telemetry(&t);
    }
    if (rx_tail == rx_head && hmi_frame_idle(&rx_parser, miliseconds, &t))
        accept_telemetry(&t);
}

void uart_tx(void) {
    static uint8_t uart_tx_buf[HMI_TX_SIZE];
    // Never write the buffer while DMA or the UART is using it.
    if (LL_DMA_IsEnabledChannel(DMA1, LL_DMA_CHANNEL_3) ||
        !LL_USART_IsActiveFlag_TC(USART1)) return;
    hmi_encode_request(param_req, uart_tx_buf);
    UART1_Transmit_DMA(uart_tx_buf, HMI_TX_SIZE);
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
        uart_rx_poll();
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
            uart_tx();
        }
        if (LL_ADC_IsActiveFlag_EOS(ADC1)) {
            LL_ADC_ClearFlag_EOS(ADC1);
            for (uint8_t ch = 0; ch < PARAMS; ++ch) adc_bkp[ch] = adc_out[ch];
            LL_ADC_REG_StartConversion(ADC1);
            for (uint8_t ch = 0; ch < PARAMS; ++ch) process_adc(ch);
        }
    }
}
