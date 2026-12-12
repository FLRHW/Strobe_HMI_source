#ifndef HMI_SCREEN_H
#define HMI_SCREEN_H

#include "hmi_parameters.h"
#include "hmi_measurements.h"

/* Dashboard rendering: values only; never changes the requested settings. */
void hmi_screen_init(void);
void hmi_screen_uptime(uint32_t now);
void hmi_screen_parameter(const HmiParameters *p, uint8_t ch, uint32_t now);
void hmi_screen_measurement(const HmiMeasurements *m, uint8_t id);

void hmi_screen_touch_message(const char *message);
void hmi_screen_touch_marker(uint8_t index, bool visible);
void hmi_screen_touch_point(uint16_t x, uint16_t y);
#endif
