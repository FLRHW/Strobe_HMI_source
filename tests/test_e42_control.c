#include <assert.h>
#include <stdio.h>
#include "e42_control.h"
#define P(s) e42_parse(s,sizeof(s)-1)
int main(void){
    E42Command c=P("R42 65535 20000 2000");
    assert(c.op==E42_REDUCE&&c.tag==65535&&c.f==20000&&c.w==2000);
    c=P("D42 1");assert(c.op==E42_DISABLE&&c.tag==1);
    assert(!P("R42 0 100 20").op&&!P("R42 65536 100 20").op);
    assert(!P("R42 2 -1 20").op&&!P("R42 2 100 20 ").op);
    assert(!P("R42 2 100  20").op&&!P("R42 2 100").op&&!P("R42 2 1000000 20").op);
    assert(!P("BENCH AUTO ARM").op&&!P("ARM").op&&!P("D42 1 x").op);
    assert(e42_nonincrease(100,20,200,100));
    assert(!e42_nonincrease(201,20,200,100));
    assert(!e42_nonincrease(100,101,200,100));
    assert(!e42_nonincrease(4,10,200,100));
    assert(!e42_nonincrease(100,9,200,100));
    assert(!e42_nonincrease(20000,2501,20000,3000));
    puts("E42 bounded parser and monotonic profile guard PASS");
}
