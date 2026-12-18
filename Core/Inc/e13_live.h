#ifndef E13_LIVE_H
#define E13_LIVE_H
/* E13 multipoint measurement-only calibration protocol; no supply actuation. */
#define SW_E10 1
#include "e07_shadow.h"
#include "e05c_results.h"
#include "e13_cal.h"
#define E10_MAGIC 0x38314c45u
#define E10_MAIN_BOOT 0xe1710001u
#define E10_USB_BOOT 0xe1710002u
#define E10_BAUD 1000000u
#define E10_WAVE_HZ 10000u
#define E10_RX_HZ 20u
#define E10_TIMEOUT_MS 500u
#define E10_RAW_BLOCKS 196u /* 50,176 complete scans, ~100 ms */
enum {E10_WAIT=0,E10_INHIBITED=1,E10_ARMED=2,E10_RUNNING=3,E10_STOPPING=4,E10_FAULT=5};
enum {E10_HELLO=1,E10_ARM=2,E10_DISARM=3,E10_CAL_CAPTURE=4,E11_CAL_SAVE=5,E11_CAP_SAVE=6,E15_CAL_ENTER=7,E15_CAL_EXIT=8,E15_ARM_PREP=9,
      E10_STATUS=16,E10_RAW=17,E10_CAL_RESULT=18,E10_METRICS=19,E11_NV_STATUS=20,E11_CAL_INFO=21,E13_CAL_POINTS=22,E14_SCALE=23,E15_INTERLOCK=24,E16_MEASURE=25,E17_MEASURE=26,E17_FAULT=27,E10_USB_STATUS=32};
enum {E10_OK=0,E10_DENIED=1,E10_BUSY=2,E10_INVALID=3};
enum {E10_USB_ARM=1,E10_USB_DISARM=2,E10_USB_CAL=4,E10_USB_PAUSE=8,E10_USB_RESUME=16};
#define E10_WORDS 16u
static inline void e10_packet(uint8_t *p,uint32_t op,uint32_t session,uint32_t id){
    memset(p,0,E10_WORDS*4u);sw_put32(p,E10_MAGIC);sw_put32(p+4,op);
    sw_put32(p+8,session);sw_put32(p+12,id);
}
static inline int e10_packet_valid(const SWFrame *f){return f->type==SW_CONTROL&&sw_get32(f->p)==E10_MAGIC;}
static inline int e10_after(uint32_t a,uint32_t b){return (int32_t)(a-b)>0;}
static inline int e10_before(uint32_t a,uint32_t b){return (int32_t)(a-b)<0;}
typedef struct {uint32_t cycles,ms;} E10Clock;
static inline uint32_t e10_clock(E10Clock *c,uint32_t now){
    uint32_t n=(now-c->cycles)/150000u;
    c->cycles+=n*150000u;c->ms+=n;return c->ms;
}
/* Irrespective of the previous link or user state, a new HELLO can only
 * establish inhibited ownership. Explicit ARM needs a current configured ID. */
typedef struct {uint32_t peer,state,last_cmd,cmd_result,cmd_op;} E10Control;
static inline void e10_hello(E10Control *c,uint32_t peer,uint32_t id){
    c->peer=peer;c->state=E10_INHIBITED;c->last_cmd=id;c->cmd_result=E10_OK;c->cmd_op=E10_HELLO;
}
static inline int e10_arm_allowed(const E10Control *c,uint32_t peer,uint32_t id,uint32_t wanted,uint32_t configured,uint32_t pending){
    return c->state==E10_INHIBITED&&peer==c->peer&&id&&e10_after(id,c->last_cmd)&&wanted&&wanted==configured&&!pending;
}
static inline int e10_ref_valid(uint32_t mask,uint32_t mv){return mask==2u?mv<=660000u:(mask==1u||mask==4u||mask==5u)&&mv<=1000000u&&mv%100u==0;} /* BUS + COL reference metadata */
#endif
