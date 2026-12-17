#ifndef E13_CAL_H
#define E13_CAL_H
#include "e11_cal.h"
#define E13_POINTS 10u
#define E13_Q 20u
#define E13_NV_WORDS 32u
#define E13_NV_MAGIC 0x3531434eu
#define E13_NV_COMMIT 0xa15ca15cu
#define E13_NV_SPAN 2u
typedef struct {uint32_t raw,mv;} E13Point;
typedef struct {uint32_t n;E13Point p[E13_POINTS];uint32_t gain,maxerr;} E13Fit;
typedef struct {uint32_t cap,mask,generation;E13Fit fit[2];uint32_t izero,ihigh,iref;} E13Config;
typedef struct {uint32_t word[E13_NV_WORDS];} E13Record;
/* Exact rounded Q20 ratio without shifting a large numerator. */
static inline uint32_t e14_ratio(uint64_t xy,uint64_t xx){
    uint64_t q=xy/xx,r=xy%xx;
    for(unsigned b=0;b<E13_Q;++b){q<<=1;r<<=1;if(r>=xx){++q;r-=xx;}}
    if(r*2u>=xx)++q;
    return (uint32_t)q;
}
/* All raw measurements in milli-counts and reference values in mV.
 * Anchor the fit at the captured zero; least squares over remaining
 * points, used only for legacy diagnostic residuals. E14 uses bounded
 * piecewise interpolation for conversion. The Q20 ratio is computed
 * via binary long division to avoid overflow with ten points. */
static inline uint32_t e13_predict(E13Fit const *f,uint32_t raw){
    if(!f->n||raw<=f->p[0].raw)return 0;
    return (uint32_t)(((uint64_t)(raw-f->p[0].raw)*f->gain+(1u<<(E13_Q-1)))>>E13_Q);
}
static inline bool e13_fit(E13Fit *f){
    f->gain=f->maxerr=0;
    if(f->n<2u||f->n>E13_POINTS||f->p[0].mv||f->p[0].raw>20000u)return false;
    uint64_t xx=0,xy=0;
    for(unsigned i=1;i<f->n;++i){
        uint32_t x=f->p[i].raw,y=f->p[i].mv;
        if(x>4090000u||x<f->p[0].raw+50000u||x<=f->p[i-1].raw||
           y<10000u||y>1000000u||y<=f->p[i-1].mv)return false;
        x-=f->p[0].raw;xx+=(uint64_t)x*x;xy+=(uint64_t)x*y;
    }
    f->gain=e14_ratio(xy,xx);
    if(!f->gain)return false;
    if(f->n==2u)return true; /* exact legacy rational endpoints */
    for(unsigned i=0;i<f->n;++i){
        uint32_t y=e13_predict(f,f->p[i].raw),r=f->p[i].mv;
        uint32_t err=y>r?y-r:r-y;if(err>f->maxerr)f->maxerr=err;
    }
    return true;
}
static inline bool e13_scale(const E13Fit *f,uint32_t raw,uint32_t *mv){
    if(f->n<2||!f->gain||raw>=4095000u)return false;
    /* Preserve legacy exact two-point conversion, including rounding. */
    if(f->n==2)return e11_scale((E11Fit){f->p[0].raw,f->p[1].raw,f->p[1].mv},raw,mv);
    if(raw<=f->p[0].raw){*mv=0;return true;}
    unsigned i=1;
    while(i+1u<f->n&&raw>f->p[i].raw)++i;
    E13Point a=f->p[i-1u],b=f->p[i];
    if(b.raw<=a.raw||b.mv<=a.mv)return false;
    uint32_t dx=b.raw-a.raw;
    uint64_t v=a.mv+((uint64_t)(raw-a.raw)*(b.mv-a.mv)+dx/2u)/dx;
    if(v>1000000u)return false;
    *mv=(uint32_t)v;return true;
}
static inline uint32_t e15_q4(uint32_t raw){return (raw*16u+500u)/1000u;}
static inline uint32_t e15_raw(uint32_t q){return (q*1000u+8u)/16u;}
static inline bool e13_add(E13Fit *f,uint32_t raw,uint32_t mv){
    if(raw>4090000u||mv>1000000u||mv%100u)return false;
    raw=e15_raw(e15_q4(raw));
    if(!mv){
        if(raw>20000u)return false;
        *f=(E13Fit){.n=1,.p={{raw,0}}};return true;
    }
    if(!f->n||f->n>E13_POINTS||f->p[0].mv)return false;
    E13Fit t=*f;
    unsigned i=1;while(i<t.n&&t.p[i].mv<mv)++i;
    if(i==t.n||t.p[i].mv!=mv){
        if(t.n>=E13_POINTS)return false;
        for(unsigned j=t.n;j>i;--j)t.p[j]=t.p[j-1];
        ++t.n;
    }
    t.p[i]=(E13Point){raw,mv};
    if(!e13_fit(&t))return false;
    *f=t;return true;
}
/* Current zero retains measured milli-counts; optional positive reference in mA.
 * Admission limits are measurement quality gates, not current protection. */
static inline bool e15_current_gain_valid(uint32_t zero,uint32_t high,uint32_t ref){
    if(zero>20000u||high>4090000u||high<zero+20000u||ref<1000u||ref>660000u)return false;
    uint64_t nominal=(uint64_t)(high-zero)*44u;
    uint64_t measured=(uint64_t)ref*273u;
    return measured*5u>=nominal*4u&&measured*5u<=nominal*6u;
}
static inline uint32_t e15_current_ma(uint32_t raw,uint32_t zero,uint32_t high,uint32_t ref){
    if(raw<=zero)return 0;
    uint32_t x=raw-zero;
    if(!ref)return (x*44u+136u)/273u;
    uint32_t dx=high-zero;
    return (uint32_t)(((uint64_t)x*ref+dx/2u)/dx);
}
static inline bool e13_config_valid(const E13Config *c){
    if(!c->generation||c->cap<1||c->cap>60000||(c->mask&~7u))return false;
    for(unsigned i=0;i<2;++i){
        E13Fit f=c->fit[i];
        if(c->mask&(1u<<(2*i))){
            if(!e13_fit(&f)||f.gain!=c->fit[i].gain||f.maxerr!=c->fit[i].maxerr)return false;
        }else if(f.n||f.gain||f.maxerr)return false;
        for(unsigned j=f.n;j<E13_POINTS;++j)if(f.p[j].raw||f.p[j].mv)return false;
    }
    if(c->mask&2u){
        if(c->izero>20000u||(c->iref?!e15_current_gain_valid(c->izero,c->ihigh,c->iref):c->ihigh!=0u))return false;
    }else if(c->izero||c->ihigh||c->iref)return false;
    return true;
}
static inline bool e13_encode(E13Record *r,const E13Config *c){
    if(!e13_config_valid(c))return false;
    memset(r,0,sizeof *r);
    r->word[0]=E13_NV_MAGIC;r->word[1]=c->generation;r->word[2]=c->cap;r->word[3]=c->mask;
    for(unsigned i=0;i<2;++i){
        r->word[4+i]=c->fit[i].n;
        for(unsigned j=0;j<E13_POINTS;++j){
            unsigned k=6+10*i+j;E13Point v=c->fit[i].p[j];uint32_t q=e15_q4(v.raw);
            if(e15_raw(q)!=v.raw||v.mv%100u)return false;
            r->word[k]=q|((v.mv/100u)<<16);
        }
    }
    r->word[26]=c->izero;r->word[27]=c->ihigh;r->word[28]=c->iref;
    r->word[30]=e11_crc(r->word,30);r->word[31]=E13_NV_COMMIT;return true;
}
static inline bool e13_decode(const E13Record *r,E13Config *out){
    if(r->word[0]!=E13_NV_MAGIC||r->word[31]!=E13_NV_COMMIT||r->word[30]!=e11_crc(r->word,30))return false;
    if(r->word[29])return false;
    E13Config c={.generation=r->word[1],.cap=r->word[2],.mask=r->word[3],.izero=r->word[26],.ihigh=r->word[27],.iref=r->word[28]};
    for(unsigned i=0;i<2;++i){
        E13Fit *f=&c.fit[i];f->n=r->word[4+i];
        for(unsigned j=0;j<E13_POINTS;++j){uint32_t w=r->word[6+10*i+j];f->p[j]=(E13Point){e15_raw(w&65535u),(w>>16)*100u};}
        if((c.mask&(1u<<(2*i)))&&!e13_fit(f))return false;
    }
    if(!e13_config_valid(&c))return false;
    *out=c;return true;
}
#endif
