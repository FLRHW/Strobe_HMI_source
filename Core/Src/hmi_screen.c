/* Existing dashboard, separated from input, transport and application state. */
#include "hmi_screen.h"
#include "ILI9341_driver.h"
#include "fonts.h"

static const uint8_t dotpos[PARAMS] = {3, 2, 0};
static const uint8_t maxpos_meas[MEASUREMENTS] = {4, 4, 3, 3, 4, 3};

static void u32_to_ascii(uint32_t number, char *str, uint8_t min_digs) {	// Creates an ascii string corresponding to "number"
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


void hmi_screen_uptime(uint32_t now) {
	char temp_string[10+1];					// Stores up to 10 digits + null
	u32_to_ascii (now, temp_string, 10);
	ILI9341_DrawStringD(sizeof("Uptime:") * CHARWIDTH, DISPHEIGHT - CHARHEIGHT - 1, temp_string, WHITE, BLACK);
}


void hmi_screen_parameter(const HmiParameters *p, uint8_t ch, uint32_t now) {
	if (ch >= PARAMS) return;
	char temp_string[10+1];					// Stores up to 10 digits + null
	uint8_t past_dot;
	uint16_t x, y;

	u32_to_ascii (p->requested[ch], temp_string, hmi_parameter_digits(ch));
	past_dot = (dotpos[ch] == 0) ? 1 : 0;
	x = 120 + (6 - hmi_parameter_digits(ch) + past_dot) * CHARWIDTH;
	y = 106 - ch * CHARHEIGHT;

	ILI9341_DrawStringDot(x, y, temp_string, dotpos[ch], WHITE, BLACK);

	eraseTrace(x,  y + CHARHEIGHT - 1, x + (hmi_parameter_digits(ch) + 1) * CHARWIDTH, BLACK);
	if (hmi_parameter_active(p, ch, now)) {
		past_dot = ((p->digit[ch] >= dotpos[ch]) ? 1 : 0);
		drawTrace(x + (hmi_parameter_digits(ch) - p->digit[ch] - past_dot ) * CHARWIDTH, y + CHARHEIGHT - 1, WHITE);
	}


}

void hmi_screen_measurement(const HmiMeasurements *m, uint8_t id) {				// Prints the variable contents (measurements)
	char temp_string[10+1];					// Stores up to 10 digits + null
	uint8_t past_dot;
	uint16_t x, y;
	if (id >= MEASUREMENTS) {
		return;
	}
	if (m->valid & (1u << id)) {
        u32_to_ascii(m->value[id], temp_string, maxpos_meas[id]);
    } else {
        for (uint8_t i = 0; i < maxpos_meas[id]; ++i) temp_string[i] = '-';
        temp_string[maxpos_meas[id]] = '\0';
    }
	past_dot = 1;
	x = 120 + (6 - maxpos_meas[id] + past_dot) * CHARWIDTH;
	y = 106 - ((5-id) - MEASUREMENTS) * CHARHEIGHT;
	ILI9341_DrawStringD(x, y, temp_string, WHITE, BLACK);
}


void hmi_screen_init(void) {
    ILI9341_Init();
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



/* Diagnostic band, separate from the normal requested/measured values. */
void hmi_screen_touch_message(const char *message)
{
    char line[20];
    uint8_t i = 0;
    while (i < 19 && message[i]) { line[i] = message[i]; ++i; }
    while (i < 19) line[i++] = ' ';
    line[i] = '\0';
    ILI9341_DrawStringD(0, 269, line, WHITE, BLACK);
}

void hmi_screen_touch_marker(uint8_t index, bool visible)
{
    if (index >= 3) return;
    static const uint16_t xs[] = {10,219,219};
    static const uint16_t ys[] = {20,20,269};
    ILI9341_DrawStringD(xs[index], ys[index], visible ? "+" : " ", YELLOW, BLACK);
}

void hmi_screen_touch_point(uint16_t x, uint16_t y)
{
    char line[] = "TOUCH 000,000";
    u32_to_ascii(x, &line[6], 3);
    line[9] = ',';
    u32_to_ascii(y, &line[10], 3);
    hmi_screen_touch_message(line);
}
