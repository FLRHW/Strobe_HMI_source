#ifndef HMI_TOUCH_H
#define HMI_TOUCH_H
#include "hmi_touch_cal.h"

typedef enum { HMI_TOUCH_NONE, HMI_TOUCH_TAP, HMI_TOUCH_CAL_REQUEST, HMI_TOUCH_CAL_CANCEL } HmiTouchEvent;
typedef struct {
    bool calibrated, calibrating, saved;
    uint8_t target;
    int8_t result; /* 0 none, 1 pass, -1 fail */
    bool point_valid;
    uint16_t x, y;
} HmiTouchView;

void hmi_touch_init(void);
void hmi_touch_start(uint32_t now);
void hmi_touch_cancel(void);
void hmi_touch_discard(void);
HmiTouchView hmi_touch_view(void);
HmiTouchEvent hmi_touch_poll(uint32_t now, bool ready);
/* When due, reserve the next idle SPI slot rather than starting LCD DMA. */
bool hmi_touch_due(uint32_t now);

#endif
