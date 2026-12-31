#include <assert.h>
#include <stdio.h>
#include "e22_bench.h"
#define PARSE(s) e22_parse(s,sizeof(s)-1)
int main(void){
    E22Command c=PARSE("BENCH SET 20000 2000");
    assert(c.op==E22_SET&&c.freq==20000&&c.width==2000&&e22_profile(c.freq,c.width));
    assert(PARSE("BENCH START").op==E22_START&&PARSE("BENCH KEEP").op==E22_KEEP&&PARSE("BENCH END").op==E22_END);
    assert(!PARSE("BENCH SET -5 10").op&&!PARSE("BENCH SET 5 10 ").op&&!PARSE("BENCH SET 1000000 10").op);
    assert(!PARSE("BENCH SET 5  10").op&&!PARSE("BENCH ARM").op);
    assert(PARSE("BENCH AUTO ARM").op==E24_AUTO_ARM&&!PARSE("BENCH AUTO ARM ").op);
    assert(!e22_profile(0,10)&&!e22_profile(30000,10)&&!e22_profile(29999,1651)&&!e22_profile(5,800001)&&!e22_profile(20000,2501));
    assert(e22_profile(5,800000)&&e22_profile(20000,2500)&&e22_profile(29999,10)&&e22_profile(29999,1650)&&e22_profile(100,400000));
    assert(!e22_expired(true,1999,0)&&e22_expired(true,2000,0)&&!e22_expired(false,5000,0));
    assert(e22_expired(true,1000,UINT32_MAX-999u));
    puts("E22 USB parser, profile bounds, lease wrap PASS");
}
