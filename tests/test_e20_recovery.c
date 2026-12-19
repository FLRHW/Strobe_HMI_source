#include <assert.h>
#include "e20_recovery.h"
int main(void){
    E20Recovery r={0};
    assert(e20_recover(&r,100,E20_WIRE,1));
    assert(e20_recover(&r,100,E20_UART,1));
    assert(e20_recover(&r,150,E20_GAP,1));
    assert(!e20_recover(&r,151,E20_GAP,1));
    assert(!e20_recover(&r,200,E20_WIRE,1));
    assert(e20_recover(&r,400,E20_WIRE,1));
    assert(!e20_recover(&r,401,E20_GAP,2));
    assert(!e20_recover(&r,401,E20_UART,2));
    assert(e20_recover(&r,401,E20_GAP,1));
    r=(E20Recovery){.last=UINT32_MAX-100u,.seen=E20_WIRE};
    assert(!e20_recover(&r,100,E20_WIRE,1));
    assert(e20_recover(&r,150,E20_WIRE,1));
    return 0;
}
