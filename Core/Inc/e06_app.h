/* E06 HMI application workload interface, deliberately independent of UART wire headers. */
#ifndef E06_APP_H
#define E06_APP_H
#include <stdint.h>
typedef struct {
    uint32_t calls,adc_scans,touch_taps,page_changes,auto_pages,screen_calls,screen_ready;
} E06UiStats;
extern volatile E06UiStats e06_ui;
void e06_app_init(void);
void e06_app_step(uint32_t active);
void e06_app_telemetry(const uint8_t *payload,uint32_t boot,uint32_t uptime);
void e06_app_diag(uint32_t loss);
#endif
