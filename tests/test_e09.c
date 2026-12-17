#include <assert.h>
#include <stdio.h>
#include "e09_live.h"
#include "strobe_request.h"
int main(void){
    SWRequest req=SW_REQUEST_INITIAL;
    SWFrame f={.type=SW_SETTINGS,.boot=E09_HMI_BOOT};LinkReceive r;
    link_receive_reset(&r);
    e07_settings(f.p,1,E09_MAIN_BOOT,(E07Tuple){20,100,600,400});
    assert(sw_request(&req,E09_MAIN_BOOT,&f)==SR_STAGE);
    e07_settings(f.p,2,E09_MAIN_BOOT,(E07Tuple){100,100,600,400});
    assert(sw_request(&req,E09_MAIN_BOOT,&f)==SR_STAGE);
    assert(req.pending==2);
    assert(sw_request(&req,E09_MAIN_BOOT,&f)==SR_HEARTBEAT);
    uint32_t t[]={100,100,600,400};sw_request_configured(&req,t);
    SWFrame tele={.type=SW_TELEMETRY};
    sw_request_report(&req,tele.p);
    assert(e09_data(&r,&tele));
    uint8_t end[80];e09_marker(end,LINK_END);sw_put32(end+32,1);
    sw_put32(end+48,r.bytes);sw_put32(end+68,r.hash);
    assert(e09_end(&r,end));
    end[60]=1;assert(!e09_end(&r,end));
    puts("E09 live settings supersession, configuration ACK and marker accounting PASS");
}
