#ifndef HMI_TOUCH_CAL_H
#define HMI_TOUCH_CAL_H
#include <stdbool.h>
#include <stdint.h>
typedef struct { int32_t c[6]; } HmiTouchCalibration;
bool hmi_touch_cal_build(HmiTouchCalibration *cal, const uint16_t raw[3][2], const uint16_t screen[3][2]);
bool hmi_touch_cal_apply(const HmiTouchCalibration *cal, uint16_t rx, uint16_t ry, uint16_t *x, uint16_t *y);
#endif
