/* E07 shadow config scenarios and USB-only summary envelope. */
#ifndef E07_SHADOW_H
#define E07_SHADOW_H
#define SW_E07_SHADOW 1
#include "e05b_link.h"
#define E07_HMI_BOOT 0xe0700000u
#define E07_HMI_MAGIC 0x37304d48u
#define E07_HMI_WORDS 26u
enum {E07_READY=1,E07_PROFILE=2,E07_FINAL=3};
typedef struct {uint32_t w,f,v,c;} E07Tuple;
static inline uint32_t e07_limited(E07Tuple t){
    if(!t.f)return 0;
    uint32_t lim=50u*(1000000u/t.f);
    return t.w<lim?t.w:lim;
}
static inline uint32_t e07_case(uint32_t serial,E07Tuple *t){
    unsigned k=(serial-1u)/20u;
    switch(k){
    case 0:*t=(E07Tuple){20,100,600,400};return 1;
    case 1:*t=(E07Tuple){21,100,600,400};return 1;
    case 2:*t=(E07Tuple){800000,20000,600,400};return 2;
    case 3:*t=(E07Tuple){9,10000,650,800};return 3;
    case 4:*t=(E07Tuple){333,10000,650,800};return 3;
    case 5:*t=(E07Tuple){800000,20000,600,400};return 2;
    default:return 0;
    }
}
static inline void e07_settings(uint8_t *p,uint32_t id,uint32_t target,E07Tuple t){
    sw_put32(p,id);sw_put32(p+4,target);sw_put32(p+8,t.w);sw_put16(p+12,(uint16_t)t.f);
    sw_put16(p+14,(uint16_t)t.v);sw_put16(p+16,(uint16_t)t.c);
}
static inline int e07_ack(const uint8_t *p,uint32_t peer,uint32_t id,uint32_t configured,uint8_t status,E07Tuple t,uint8_t limited){
    return sw_get32(p)==peer&&sw_get32(p+4)==id&&sw_get32(p+8)==configured&&
        p[20]==status&&p[21]==limited&&p[22]==0&&p[23]==0xc7u&&
        sw_get32(p+12)==t.w&&sw_get16(p+16)==t.f&&sw_get16(p+18)==t.v&&sw_get16(p+108)==t.c;
}
/* Check the receiver's view independently of the production request state machine. */
static inline uint32_t e07_ack_mask(const uint8_t *p,uint32_t peer,uint32_t actual_id,E07Tuple actual){
    uint32_t mask=0;
    E07Tuple a={20,100,600,400},b={2500,20000,600,400},c={333,10000,650,800};
    if(e07_ack(p,peer,1,1,2,a,0))mask|=1u;
    if(e07_ack(p,peer,1,1,6,a,0))mask|=2u;
    if(e07_ack(p,peer,2,2,3,b,1))mask|=4u;
    if(e07_ack(p,peer,3,2,4,b,1))mask|=8u;
    if(e07_ack(p,peer,3,3,2,c,0))mask|=16u;
    if(e07_ack(p,peer,2,3,6,c,0))mask|=32u;
    if(actual_id>=4u){
        uint32_t w=e07_limited(actual);uint8_t limited=(uint8_t)(w!=actual.w);actual.w=w;
        if(e07_ack(p,peer,actual_id,actual_id,(uint8_t)(2u+limited),actual,limited))mask|=64u;
    }
    return mask;
}
#endif
