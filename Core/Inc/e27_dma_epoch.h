#ifndef E27_DMA_EPOCH_H
#define E27_DMA_EPOCH_H
#include <stdint.h>
#include <stdbool.h>
/* One coherent DMA ISR flag snapshot, local normalized bits. Empty IRQs
 * (e.g. stale pending after peripheral clear) do not imply data loss.
 * Real TE, both boundaries pending, and out-of-phase events are fail-closed:
 * the latter two cannot prove that a circular DMA epoch was not missed. */
enum {E27_HT=1u,E27_TC=2u,E27_TE=4u};
typedef enum {E27_DMA_ADVANCE,E27_DMA_EMPTY,E27_DMA_TE,E27_DMA_BOTH,E27_DMA_PHASE} E27DmaEvent;
static inline E27DmaEvent e27_dma_classify(uint32_t flags,uint32_t halves){
    if(flags&E27_TE)return E27_DMA_TE;
    if(!(flags&(E27_HT|E27_TC)))return E27_DMA_EMPTY;
    if((flags&(E27_HT|E27_TC))==(E27_HT|E27_TC))return E27_DMA_BOTH;
    return flags==((halves&1u)?E27_TC:E27_HT)?E27_DMA_ADVANCE:E27_DMA_PHASE;
}
#endif
