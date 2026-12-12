#ifndef HMI_SCREEN_H
#define HMI_SCREEN_H

#include "hmi_ui.h"
#include "hmi_status.h"
#include "hmi_touch.h"

/* Render one changed row per call, no repeated full-screen fills.
 * Returns true once every row of the selected page has been rendered. */
void hmi_screen_init(void);
bool hmi_screen_service(HmiPage page, const HmiParameters *p,
    const HmiMeasurements *m, const HmiLinkStatus *link, HmiTouchView touch, const HmiKeypad *keypad, const HmiEncoderDiag *enc, uint32_t now);

#endif
