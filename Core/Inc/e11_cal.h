#ifndef E11_CAL_H
#define E11_CAL_H
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#define E11_CAL_MASK 5u
#define E11_NV_WORDS 16u
#define E11_NV_MAGIC 0x3131434eu
#define E11_NV_COMMIT 0xa11ca11cu
#define E11_NV_SLOTS 32u
typedef struct {uint32_t zero,high,ref;} E11Fit;
typedef struct {uint32_t cap,mask,generation;E11Fit fit[2];} E11Config;
typedef struct {uint32_t word[E11_NV_WORDS];} E11Record;
/* Raw units are milli-counts; independently fit each divider. Require
 * a meaningful span, near-zero offset and no saturated reference sample.
 * These conservative bench admission bounds are not voltage protection. */
static inline bool e11_fit_valid(E11Fit f){
    return f.zero<=20000u&&f.high<=4090000u&&f.high>=f.zero+50000u&&f.ref>=10000u&&f.ref<=1000000u;
}
static inline bool e11_capture_valid(uint32_t mean,uint32_t range,uint32_t ref){
    uint32_t lo=range&65535u,hi=range>>16;
    return lo<=hi&&hi<4095u&&mean>=1000u*lo&&mean<=1000u*hi&&
        hi-lo<=16u&&(ref?mean>=50000u:mean<=20000u);
}
static inline bool e11_scale(E11Fit f,uint32_t raw,uint32_t *mv){
    if(!e11_fit_valid(f)||raw>=4095000u)return false;
    if(raw<=f.zero){*mv=0;return true;}
    uint64_t n=(uint64_t)(raw-f.zero)*f.ref;
    uint64_t v=(n+(f.high-f.zero)/2u)/(f.high-f.zero);
    if(v>1000000u)return false;
    *mv=(uint32_t)v;return true;
}
static inline bool e11_config_valid(const E11Config *c){
    if(c->cap<1u||c->cap>60000u||(c->mask&~E11_CAL_MASK)||!c->generation)return false;
    for(unsigned i=0;i<2;++i)if((c->mask&(1u<<(2*i)))&&!e11_fit_valid(c->fit[i]))return false;
    return true;
}
static inline uint32_t e11_crc(const uint32_t *p,unsigned n){
    uint32_t c=~0u;
    for(unsigned i=0;i<n;++i){uint32_t v=p[i];for(unsigned b=0;b<32;++b){
        uint32_t t=(c^v)&1u;c=(c>>1)^(t?0xedb88320u:0u);v>>=1;}}
    return ~c;
}
static inline bool e11_encode(E11Record *r,const E11Config *c){
    if(!e11_config_valid(c))return false;
    memset(r,0,sizeof *r);r->word[0]=E11_NV_MAGIC;r->word[1]=c->generation;
    r->word[2]=c->cap;r->word[3]=c->mask;
    for(unsigned i=0;i<2;++i){r->word[4+i*3]=c->fit[i].zero;r->word[5+i*3]=c->fit[i].high;r->word[6+i*3]=c->fit[i].ref;}
    r->word[14]=e11_crc(r->word,14);r->word[15]=E11_NV_COMMIT;
    return true;
}
static inline bool e11_decode(const E11Record *r,E11Config *c){
    if(r->word[0]!=E11_NV_MAGIC||r->word[15]!=E11_NV_COMMIT||r->word[14]!=e11_crc(r->word,14))return false;
    for(unsigned i=10;i<14;++i)if(r->word[i])return false;
    E11Config v={.cap=r->word[2],.mask=r->word[3],.generation=r->word[1]};
    for(unsigned i=0;i<2;++i)v.fit[i]=(E11Fit){r->word[4+i*3],r->word[5+i*3],r->word[6+i*3]};
    if(!e11_config_valid(&v))return false;
    *c=v;return true;
}
#endif
