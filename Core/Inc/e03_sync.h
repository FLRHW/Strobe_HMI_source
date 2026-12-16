/* E03 experiment arithmetic, not independent lamp protection. */
#ifndef E03_SYNC_H
#define E03_SYNC_H
#include <stdint.h>
#define SYNC_CLOCK 150000000u
#define SYNC_RATE 500000u
#define SYNC_PERIOD 300u
#define SYNC_HALF 256u
#define SYNC_RING 512u
#define SYNC_WORDS (SYNC_RING*3u)
#define SYNC_MIRROR 1024u
#define SYNC_WINDOW 5u
typedef struct {uint32_t high,low,period,width;} SyncPlan;
static inline int sync_plan(uint32_t chz,uint32_t us,SyncPlan *p)
{
    /* Existing dev2 static limits and integer cap, including TICK_ADJ=15.
       Reject rather than change the supplied experiment profile. */
    if(chz<5u || chz>20000u || us<10u || us>800000u ||
       us>50u*(1000000u/chz)) return 0;
    uint32_t h=375u*us/10u+15u;
    uint32_t l=3750000000u/chz-h;
    *p=(SyncPlan){h,l,(h+l+2u)*4u,(h+1u)*4u};
    return 1;
}
/* Extend timer-trigger count around a published completed scan frontier.
   Caller must independently bound trigger lead; a stale count fails. */
static inline uint32_t sync_extend(uint32_t frontier,uint16_t count)
{
    return frontier+(uint16_t)(count-(uint16_t)frontier);
}
/* Complete three-rank scans modulo the 512-scan DMA ring. */
static inline uint32_t sync_dma_lag(uint16_t count,uint32_t remaining)
{
    uint32_t completed=((SYNC_WORDS-remaining)%SYNC_WORDS)/3u;
    return ((uint32_t)count-completed)&(SYNC_RING-1u);
}
static inline int sync_phase_clear(uint32_t lo,uint32_t hi,uint32_t confirm)
{
    return lo>=12u && lo<=hi && hi<=confirm && confirm<=287u;
}
#endif
