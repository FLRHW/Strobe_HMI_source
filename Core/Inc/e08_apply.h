/* E08 disabled-output fixture: actual TIM2 plan application and response cases.
 * Production request/limit arithmetic retained; no lamp or supply control. */
#ifndef E08_APPLY_H
#define E08_APPLY_H
#include "e07_shadow.h"
#define E08_MAIN_VERSION 7u
#define E08_HMI_VERSION 5u
#define E08_USB_BOOT 0xe0800000u
#define E08_USB_MAGIC 0x38304d48u
typedef struct {
    uint32_t applied_mask,commits,timing_changes,width_checked,period_checked;
    uint32_t width_bad,period_bad,arr_bad,max_width_error,max_period_error;
    uint32_t base_pulses,alternate_pulses,last_high,last_low,last_id,stage_bad;
} E08Timing;
static inline E07Tuple e08_base(unsigned profile){
    return (E07Tuple){profile==4u?800000u:profile>=2u?2475u:10u,
                     profile==4u?50u:20000u,600u,400u};
}
static inline E07Tuple e08_second(unsigned profile){
    E07Tuple t=e08_base(profile);
    if(profile!=4u){t.w=800000u;if(profile==1u)t.f=19900u;}
    else {t.v=650u;t.c=800u;}
    return t;
}
static inline E07Tuple e08_third(unsigned profile){
    E07Tuple t=e08_base(profile);t.v=650u;t.c=800u;return t;
}
static inline E07Tuple e08_fourth(unsigned profile){
    E07Tuple t=e08_base(profile);t.v=700u;t.c=1000u;return t;
}
static inline uint32_t e08_case(unsigned profile,uint32_t serial,E07Tuple *t){
    switch((serial-1u)/20u){
    case 0:*t=e08_base(profile);return 1;
    case 1:*t=e08_base(profile);t->w=t->w==800000u?799999u:t->w+1u;return 1;
    case 2:*t=e08_second(profile);return 2;
    case 3:*t=e08_third(profile);t->w=9u;return 3;
    case 4:*t=e08_third(profile);return 3;
    case 5:*t=e08_second(profile);return 2;
    default:*t=e08_fourth(profile);return 4;
    }
}
static inline uint32_t e08_ack_mask(const uint8_t *p,uint32_t peer,unsigned profile){
    E07Tuple a=e08_base(profile),b=e08_second(profile),c=e08_third(profile),d=e08_fourth(profile);
    uint32_t lim=e07_limited(b);uint8_t limited=(uint8_t)(lim!=b.w);b.w=lim;
    uint32_t m=0;
    if(e07_ack(p,peer,1,1,2,a,0))m|=1u;
    if(e07_ack(p,peer,1,1,6,a,0))m|=2u;
    if(e07_ack(p,peer,2,2,(uint8_t)(2u+limited),b,limited))m|=4u;
    if(e07_ack(p,peer,3,2,4,b,limited))m|=8u;
    if(e07_ack(p,peer,3,3,2,c,0))m|=16u;
    if(e07_ack(p,peer,2,3,6,c,0))m|=32u;
    if(e07_ack(p,peer,4,4,2,d,0))m|=64u;
    return m;
}
static inline uint32_t e08_distance(uint32_t a,uint32_t b){return a>b?a-b:b-a;}
static inline int e08_timing_ok(const E08Timing *t,unsigned profile,uint32_t pulses){
    if(!pulses||t->width_checked!=pulses||t->period_checked!=pulses-1u||
       t->width_bad||t->period_bad||t->arr_bad||t->stage_bad||
       t->max_width_error>300u||t->max_period_error>300u||
       t->base_pulses+t->alternate_pulses!=pulses)return 0;
    if(!profile)return !t->applied_mask&&!t->commits&&!t->timing_changes&&!t->alternate_pulses;
    if(t->applied_mask!=15u||t->commits!=4u||t->last_id!=4u)return 0;
    return profile==4u?(t->timing_changes==1u&&!t->alternate_pulses):
        (t->timing_changes==3u&&t->base_pulses&&t->alternate_pulses);
}
#endif
