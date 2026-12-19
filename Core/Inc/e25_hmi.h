#ifndef E25_HMI_H
#define E25_HMI_H
#include "e25_limits.h"
extern E25Settings e25_saved,e25_wanted;
extern uint32_t e25_ui[12];
extern bool e25_pending,e25_rejected;
bool e25_fresh(uint32_t now);
bool e25_editable(uint32_t now);
bool e25_arm_ready(uint32_t now);
bool e25_app_config(E25Settings x,uint32_t now);
void e25_app_ack(void);
#endif
