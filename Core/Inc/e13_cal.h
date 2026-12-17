#ifndef E13_CAL_H
#define E13_CAL_H
#include "e11_cal.h"
#define E13_POINTS 10u
#define E13_Q 20u
#define E13_NV_WORDS 64u
#define E13_NV_MAGIC 0x3431434eu
#define E13_OLD_MAGIC 0x3331434eu
#define E13_NV_COMMIT 0xa14ca14cu
#define E13_NV_SPAN 4u
typedef struct {uint32_t raw,mv;} E13Point;
typedef struct {uint32_t n;E13Point p[E13_POINTS];uint32_t gain,maxerr;} E13Fit;
typedef struct {uint32_t cap,mask,generation;E13Fit fit[2];} E13Config;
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
static inline bool e13_add(E13Fit *f,uint32_t raw,uint32_t mv){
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
static inline bool e13_config_valid(const E13Config *c){
    if(!c->generation||c->cap<1||c->cap>60000||(c->mask&~E11_CAL_MASK))return false;
    for(unsigned i=0;i<2;++i){
        E13Fit f=c->fit[i];
        if(c->mask&(1u<<(2*i))){
            if(!e13_fit(&f)||f.gain!=c->fit[i].gain||f.maxerr!=c->fit[i].maxerr)return false;
        }else if(f.n||f.gain||f.maxerr)return false;
        for(unsigned j=f.n;j<E13_POINTS;++j)if(f.p[j].raw||f.p[j].mv)return false;
    }
    return true;
}
static inline bool e13_import(const E11Record *r,E13Config *out){
    E11Config old;if(!e11_decode(r,&old))return false;
    E13Config c={.cap=old.cap,.mask=old.mask,.generation=old.generation};
    for(unsigned i=0;i<2;++i)if(c.mask&(1u<<(2*i))){
        c.fit[i]=(E13Fit){.n=2,.p={{old.fit[i].zero,0},{old.fit[i].high,old.fit[i].ref}}};
        if(!e13_fit(&c.fit[i]))return false;
    }
    *out=c;return true;
}
static inline bool e13_encode(E13Record *r,const E13Config *c){
    if(!e13_config_valid(c))return false;
    memset(r,0,sizeof *r);
    r->word[0]=E13_NV_MAGIC;r->word[1]=c->generation;r->word[2]=c->cap;r->word[3]=c->mask;
    for(unsigned i=0;i<2;++i){
        r->word[4+i]=c->fit[i].n;
        for(unsigned j=0;j<E13_POINTS;++j){
            unsigned k=6+20*i+2*j;r->word[k]=c->fit[i].p[j].raw;r->word[k+1]=c->fit[i].p[j].mv;
        }
    }
    r->word[62]=e11_crc(r->word,62);r->word[63]=E13_NV_COMMIT;return true;
}
static inline bool e13_decode(const E13Record *r,E13Config *out){
    if(r->word[0]!=E13_NV_MAGIC||r->word[63]!=E13_NV_COMMIT||r->word[62]!=e11_crc(r->word,62))return false;
    for(unsigned i=46;i<62;++i)if(r->word[i])return false;
    E13Config c={.generation=r->word[1],.cap=r->word[2],.mask=r->word[3]};
    for(unsigned i=0;i<2;++i){
        E13Fit *f=&c.fit[i];f->n=r->word[4+i];
        for(unsigned j=0;j<E13_POINTS;++j){unsigned k=6+20*i+2*j;f->p[j]=(E13Point){r->word[k],r->word[k+1]};}
        if((c.mask&(1u<<(2*i)))&&!e13_fit(f))return false;
    }
    if(!e13_config_valid(&c))return false;
    *out=c;return true;
}
/* Old E13 128-byte record; preserve exactly, no automatic rewrite. */
static inline bool e14_import13(const uint32_t *w,E13Config *out){
    if(w[0]!=E13_OLD_MAGIC||w[31]!=0xa13ca13cu||w[30]!=e11_crc(w,30))return false;
    for(unsigned i=22;i<30;++i)if(w[i])return false;
    E13Config c={.generation=w[1],.cap=w[2],.mask=w[3]};
    for(unsigned i=0;i<2;++i){
        E13Fit *f=&c.fit[i];f->n=w[4+i];if(f->n>4)return false;
        for(unsigned j=0;j<4;++j)f->p[j]=(E13Point){w[6+8*i+2*j],w[7+8*i+2*j]};
        if((c.mask&(1u<<(2*i)))&&!e13_fit(f))return false;
    }
    if(!e13_config_valid(&c))return false;
    *out=c;return true;
}
#endif
