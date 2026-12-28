/* E06 bounded USB forwarding and compact Main diagnostic receiver. */
#ifndef E06_BUFFER_H
#define E06_BUFFER_H
#include "e05c_results.h"
#ifndef E06_FIFO_N
#define E06_FIFO_N 2048u
#endif
_Static_assert(E06_FIFO_N>=256u&&(E06_FIFO_N&(E06_FIFO_N-1u))==0u,"USB FIFO power of two");
typedef struct {
    uint32_t head,tail,offered_frames,offered_bytes,dropped_frames,dropped_bytes,accepted_bytes,peak;
    uint8_t buf[E06_FIFO_N];
} E06Fifo;
static inline void e06_reset(E06Fifo *q){memset(q,0,offsetof(E06Fifo,buf));}
static inline uint32_t e06_used(const E06Fifo *q){return q->head-q->tail;}
static inline int e06_offer(E06Fifo *q,const uint8_t *p,uint32_t n){
    uint32_t used=e06_used(q);++q->offered_frames;q->offered_bytes+=n+1u;
    if(n>=SW_MAX_WIRE||n+1u>E06_FIFO_N-used){++q->dropped_frames;q->dropped_bytes+=n+1u;return 0;}
    for(uint32_t k=0;k<n;++k)q->buf[(q->head+k)&(E06_FIFO_N-1u)]=p[k];
    q->buf[(q->head+n)&(E06_FIFO_N-1u)]=0;q->head+=n+1u;
    used+=n+1u;if(used>q->peak)q->peak=used;return 1;
}
static inline uint32_t e06_contiguous(const E06Fifo *q){
    uint32_t n=e06_used(q),room=E06_FIFO_N-(q->tail&(E06_FIFO_N-1u));
    return n<room?n:room;
}
static inline void e06_consume(E06Fifo *q,uint32_t n){q->tail+=n;q->accepted_bytes+=n;}
typedef struct {
    uint32_t version,done,fatal,index,sync_attempts,sync_ok;
    Result results[LINK_PROFILES];WorkStats work[LINK_PROFILES];uint32_t anchor[2];E08Timing apply[LINK_PROFILES];
} E06MainSummary;
_Static_assert(offsetof(E06MainSummary,anchor)==offsetof(MainDump,windows),"summary prefix");
typedef struct {
    DumpRx r;uint32_t last_n,windows_hash,example_hash[2];uint8_t last[DUMP_CHUNK];
} E06Dump;
static inline uint32_t e06_dump_accept(E06Dump *d,volatile E06MainSummary *dst,const SWFrame *f){
    DumpRx *r=&d->r;if(!dump_frame(f,DUMP_FORWARD))return 0;
    const uint8_t *p=f->p;uint32_t op=sw_get32(p+4),off=sw_get32(p+8),n=sw_get32(p+12),want=sw_get32(p+16);
    if(op==D_START&&dump_simple(f,DUMP_FORWARD,D_START,0,sizeof(MainDump),want)){
        if(!r->active){r->offset=0;r->hash=LINK_HASH_INIT;r->want=want;r->active=1;r->done=0;
            d->windows_hash=d->example_hash[0]=d->example_hash[1]=LINK_HASH_INIT;d->last_n=0;}
        if(r->want==want&&r->offset==0)return D_ACK;
    }else if(r->active&&want==r->want){
        if(op==D_DATA&&n&&n<=DUMP_CHUNK&&off<=sizeof(MainDump)&&n<=sizeof(MainDump)-off&&
           n==((sizeof(MainDump)-off<DUMP_CHUNK)?sizeof(MainDump)-off:DUMP_CHUNK)&&
           off%DUMP_CHUNK==0&&e05_zero(p+20+n,DUMP_CHUNK-n)){
            if(off==r->offset&&!r->done){
                volatile uint8_t *out=(volatile uint8_t *)dst;
                for(uint32_t k=0;k<n;++k){
                    uint32_t i=off+k;uint8_t b=p[20+k];r->hash=dump_hash_step(r->hash,b);
                    if(i<offsetof(MainDump,windows))out[i]=b;
                    else if(i<offsetof(MainDump,anchor))d->windows_hash=dump_hash_step(d->windows_hash,b);
                    else if(i<offsetof(MainDump,example))out[offsetof(E06MainSummary,anchor)+i-offsetof(MainDump,anchor)]=b;
                    else if(i<offsetof(MainDump,apply)){unsigned j=(i-offsetof(MainDump,example))/sizeof(((MainDump *)0)->example[0]);d->example_hash[j]=dump_hash_step(d->example_hash[j],b);}
                    else out[offsetof(E06MainSummary,apply)+i- offsetof(MainDump,apply)]=b;
                    d->last[k]=b;
                }
                d->last_n=n;r->offset+=n;return D_ACK;
            }
            if(off+n==r->offset&&n==d->last_n){
                if(!memcmp(d->last,p+20,n))return D_ACK;
            }
        }else if(op==D_END&&dump_simple(f,DUMP_FORWARD,D_END,sizeof(MainDump),0,want)&&
                 r->offset==sizeof(MainDump)&&r->hash==want){r->done=1;return D_DONE;}
    }
    ++r->errors;return 0;
}
#endif

