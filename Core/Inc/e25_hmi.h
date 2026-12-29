#ifndef E25_HMI_H
#define E25_HMI_H
#include "e25_limits.h"
/* Reaction edits must not modify the stored policy for an OFF threshold. */
static inline bool hmi_reaction_enabled(E25Settings x,unsigned which){
    return which==0u?x.energy_mj!=0:which==1u?x.power_dw!=0:x.col_dv!=0;
}
extern E25Settings e25_saved,e25_wanted;
extern uint32_t e25_ui[12];
extern bool e25_pending,e25_rejected;
bool e25_fresh(uint32_t now);
bool e25_editable(uint32_t now);
bool e25_arm_ready(uint32_t now);
uint32_t e37_blocker(uint32_t now);
bool e25_app_config(E25Settings x,uint32_t now);
void e25_app_ack(void);
#endif
