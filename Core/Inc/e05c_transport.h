/* E05C shared polled diagnostic transport. Run only outside measured acquisition. */
#ifndef E05C_TRANSPORT_H
#define E05C_TRANSPORT_H
static int diag_tx(const uint8_t *p,uint32_t boot){
    uint8_t b[SW_MAX_WIRE];
    uint8_t n=sw_encode(SW_LINK_DUMP,0,0,boot,p,b);
    uint32_t t=DWT->CYCCNT;
    if(!n)return 0;
    LL_USART_ClearFlag_TC(USART1);
    for(unsigned k=0;k<n;++k){
        while(!LL_USART_IsActiveFlag_TXE_TXFNF(USART1))
            if((uint32_t)(DWT->CYCCNT-t)>SYNC_CLOCK/5u)return 0;
        LL_USART_TransmitData8(USART1,b[k]);
    }
    while(!LL_USART_IsActiveFlag_TC(USART1))
        if((uint32_t)(DWT->CYCCNT-t)>SYNC_CLOCK/5u)return 0;
    return 1;
}
#endif
