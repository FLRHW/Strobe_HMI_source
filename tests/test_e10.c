#include <assert.h>
#include <stdio.h>
#include "e10_live.h"
#include "strobe_request.h"
int main(void){
    E10Clock clock={.cycles=UINT32_MAX-149999u,.ms=123};
    assert(e10_clock(&clock,0u)==124);
    assert(e10_clock(&clock,150000u)==125);
    assert(e10_after(3,UINT32_MAX-3u)&&e10_before(UINT32_MAX-3u,3));
    E10Control c={0};assert(!e10_arm_allowed(&c,1,2,4,4,0));
    e10_hello(&c,7,1);assert(c.state==E10_INHIBITED);
    assert(e10_arm_allowed(&c,7,2,4,4,0));
    assert(!e10_arm_allowed(&c,7,2,4,3,0));
    assert(!e10_arm_allowed(&c,7,2,4,4,5));
    assert(!e10_arm_allowed(&c,8,2,4,4,0));
    c.state=E10_RUNNING;e10_hello(&c,9,1);assert(c.state==E10_INHIBITED);
    assert(!e10_arm_allowed(&c,7,2,4,4,0));
    assert(e10_ref_valid(5,60500)&&!e10_ref_valid(1,60500)&&!e10_ref_valid(5,1000001));
    uint8_t p[64],b[SW_MAX_WIRE];SWFrame f;
    e10_packet(p,E10_CAL_CAPTURE,7,8);sw_put32(p+16,5);sw_put32(p+20,60500);
    unsigned n=sw_encode(SW_CONTROL,1,99,7,p,b);assert(n==80&&sw_decode(b,n-1,&f)==SW_OK);
    assert(e10_packet_valid(&f)&&sw_get32(f.p+20)==60500);
    puts("E10 clock rollover, inhibited handshake, explicit arm gates and calibration packet PASS");
}
