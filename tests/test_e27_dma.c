#include <assert.h>
#include <stdio.h>
#include "e27_dma_epoch.h"
int main(void){
    uint32_t h=0;
    for(unsigned i=0;i<100000;++i){
        assert(e27_dma_classify(0,h)==E27_DMA_EMPTY);
        assert(e27_dma_classify((h&1u)?E27_TC:E27_HT,h)==E27_DMA_ADVANCE);
        ++h;
    }
    assert(e27_dma_classify(E27_TC,0)==E27_DMA_PHASE);
    assert(e27_dma_classify(E27_HT,1)==E27_DMA_PHASE);
    for(unsigned i=0;i<2;++i){
        assert(e27_dma_classify(E27_HT|E27_TC,i)==E27_DMA_BOTH);
        assert(e27_dma_classify(E27_TE,i)==E27_DMA_TE);
        assert(e27_dma_classify(E27_TE|E27_HT|E27_TC,i)==E27_DMA_TE);
    }
    h=UINT32_MAX;
    assert(e27_dma_classify(E27_TC,h)==E27_DMA_ADVANCE);++h;
    assert(h==0&&e27_dma_classify(E27_HT,h)==E27_DMA_ADVANCE);
    puts("E27 DMA interrupt classification, phase, error and wrap PASS");
}
