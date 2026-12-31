/* Host-only deterministic endpoint simulator. No serial/GPIO access.
 * Reuses deployed codec, main transaction/estimate headers and HMI snapshot/
 * recovery helpers. Scheduling, UART hardware and timer apply are models. */
#include <assert.h>
#include <stdio.h>
#include "strobe_request.h"
#include "strobe_energy.h"
#include "hmi_status.h"
#include "hmi_link_diag.h"
#include "hmi_telemetry_view.h"

typedef struct {
    SWParser parser; SWPeer peer;
    uint32_t gaps, accepted, rejected;
} Rx;
typedef struct {
    Rx rx;
    SWRequest request;
    uint32_t boot, staged;
    uint16_t seq;
} Main;
typedef struct {
    Rx rx;
    HmiMeasurements m;
    HmiLinkStatus link;
    HmiDiagPeer sessions;
    HmiParameters param;
    uint32_t boot, main_boot, req_id;
    uint16_t seq;
    bool tx_ready;
} Hmi;
typedef struct { Main main; Hmi hmi; uint32_t now; } Sim;

static Sim init(void){
    Sim s={.main={.request=SW_REQUEST_INITIAL,.boot=0x12345678},
           .hmi={.param=HMI_PARAMETERS_INITIAL,.boot=0x87654321}};
    return s;
}
static bool receive(Rx *r,const uint8_t *w,uint8_t n,uint32_t now,
                    uint8_t wanted,SWFrame *f){
    bool accepted=false;
    for(uint8_t i=0;i<n;++i){
        uint8_t res=sw_byte(&r->parser,w[i],(uint16_t)now,f);
        if(res==SW_NONE)continue;
        if(res!=SW_OK || (f->type!=wanted&&f->type!=SW_DIAG) ||
           (f->type==SW_TELEMETRY&&!sw_telemetry_valid(f->p))){
            ++r->rejected;continue;
        }
        bool changed;
        if(!sw_peer_accept(&r->peer,f,&r->gaps,&changed)){
            ++r->rejected;continue;
        }
        assert(!accepted);accepted=true;++r->accepted;
    }
    return accepted;
}
static uint8_t main_receive(Sim *s,const uint8_t *w,uint8_t n){
    SWFrame f;
    if(!receive(&s->main.rx,w,n,s->now,SW_SETTINGS,&f)||f.type!=SW_SETTINGS)
        return SR_DROP;
    uint8_t a=sw_request(&s->main.request,s->main.boot,&f);
    if(a==SR_STAGE)++s->main.staged;
    return a;
}
static bool hmi_receive(Sim *s,const uint8_t *w,uint8_t n){
    SWFrame f;
    Hmi *h=&s->hmi;
    if(!receive(&h->rx,w,n,s->now,SW_TELEMETRY,&f))return false;
    if(hmi_diag_peer_note(&h->sessions,f.boot)){
        hmi_link_fault(&h->link,&h->m,true);h->tx_ready=false;
    }
    h->main_boot=f.boot;
    if(f.type==SW_DIAG)return true; /* not a freshness event */
    HmiTelemetry t={.new_wire=true,.size=126,.sender_boot=f.boot,
                    .sender_uptime=f.uptime,.local_boot=h->boot};
    memcpy(t.payload,f.p,sizeof t.payload);
    hmi_measurements_accept(&h->m,&t);
    if(!h->param.cap_selected&&(f.p[23]&64u)){
        uint16_t c=sw_get16(f.p+108);
        if(sw_cap_valid(c)){h->param.capacitance_uF=c;h->param.cap_selected=true;}
    }
    hmi_link_note(&h->link,true,s->now);h->tx_ready=true;
    return true;
}
static void poll(Sim *s,uint32_t now){
    Hmi *h=&s->hmi;
    s->now=now;
    bool recent=h->link.recent;
    hmi_link_poll(&h->link,now);
    if(recent&&!h->link.recent){
        hmi_measurements_invalidate(&h->m);h->tx_ready=false;h->rx.peer.seen=false;
    }
}
static void loss(Sim *s){
    sw_loss(&s->hmi.rx.parser);
    if(s->hmi.link.recent)hmi_link_fault(&s->hmi.link,&s->hmi.m,false);
    s->hmi.tx_ready=false;
}
static void payload(Sim *s,uint8_t p[110],uint32_t gen,bool sample){
    memset(p,0,110);sw_request_report(&s->main.request,p);
    /* Fixture data only. Never represents actual hardware or output state. */
    uint16_t v=0x1fc0u,sim=v,est=0;
    for(unsigned i=6;i<13;++i)sw_put32(p+52+4*i,1000u+i);
    if(sample){
        v|=0x35u; /* BUS, IPEAK, BRES, VCOL */
        sw_put32(p+52,600000);sw_put32(p+60,45000);
        sw_put32(p+68,500000);sw_put32(p+72,300000);
        SWEstimate e=sw_estimate((uint16_t)s->main.request.configured[3],
                                 600,500,s->main.request.configured[1]);
        if(e.energy_valid){v|=8;est|=8;sw_put32(p+64,e.energy_mJ);}
        if(e.power_valid){v|=2;est|=2;sw_put32(p+56,e.power_mW);}
        sw_put32(p+32,gen);sw_put32(p+36,s->now);
    }
    sw_put16(p+26,v);sw_put16(p+28,sim);sw_put16(p+30,est);
    sw_put32(p+104,gen);
}
static uint8_t make_telemetry(Sim *s,uint8_t w[SW_MAX_WIRE],uint32_t gen,bool sample){
    uint8_t p[110];payload(s,p,gen,sample);
    return sw_encode(SW_TELEMETRY,s->main.seq++,s->now,s->main.boot,p,w);
}
static void telemetry(Sim *s,uint32_t gen,bool sample){
    uint8_t w[SW_MAX_WIRE];uint8_t n=make_telemetry(s,w,gen,sample);
    assert(n==126&&hmi_receive(s,w,n));
}
static uint8_t settings(Sim *s,uint32_t id,uint32_t target,uint32_t width,
                        uint16_t freq,uint16_t supply,uint16_t cap){
    uint8_t p[18],w[SW_MAX_WIRE];
    sw_put32(p,id);sw_put32(p+4,target);sw_put32(p+8,width);
    sw_put16(p+12,freq);sw_put16(p+14,supply);sw_put16(p+16,cap);
    uint8_t n=sw_encode(SW_SETTINGS,s->hmi.seq++,s->now,s->hmi.boot,p,w);
    assert(n==34);return main_receive(s,w,n);
}
static uint8_t request(Sim *s){
    Hmi *h=&s->hmi;
    if(!h->tx_ready||!h->link.recent||!h->boot||!h->main_boot)return SR_DROP;
    return settings(s,h->req_id,h->main_boot,(uint32_t)h->param.requested[0],
                    (uint16_t)h->param.requested[1],(uint16_t)h->param.requested[2],
                    h->param.capacitance_uF);
}
static void apply(Sim *s,uint32_t width){
    uint32_t tuple[4];memcpy(tuple,s->main.request.original,sizeof tuple);
    tuple[0]=width;sw_request_configured(&s->main.request,tuple);
}
static bool ack(Sim *s,uint32_t id,uint32_t width,uint16_t freq,uint16_t supply,uint16_t cap,bool limited){
    /* Reference consumer rule for Stage 4A, not currently a deployed HMI ACK function. */
    const Hmi *h=&s->hmi;const uint8_t *p=h->m.wire_payload;
    return h->link.recent&&!h->link.recovering&&h->m.sender_boot==h->main_boot&&
        h->main_boot&&h->boot&&sw_get32(p)==h->boot&&sw_get32(p+4)==id&&
        sw_get32(p+8)==id&&(p[23]&199u)==199u&&p[20]==(limited?3u:2u)&&
        (p[21]&1u)==(limited?1u:0u)&&sw_get32(p+12)==width&&
        sw_get16(p+16)==freq&&sw_get16(p+18)==supply&&sw_get16(p+108)==cap;
}
static void transactions(void){
    Sim s=init();s.hmi.req_id=1;
    assert(request(&s)==SR_DROP);
    telemetry(&s,1,true);
    assert(s.hmi.m.value[BUS]==600&&s.hmi.m.value[IPEAK]==45);
    assert(request(&s)==SR_STAGE&&s.main.staged==1);
    s.now=50;telemetry(&s,1,true);
    assert(!ack(&s,1,20,100,600,400,false)&&s.hmi.m.wire_payload[20]==1);
    apply(&s,20);s.now=100;telemetry(&s,2,true);
    assert(ack(&s,1,20,100,600,400,false));
    assert(hmi_view_ack(&s.hmi.m,&s.hmi.link,&s.hmi.param,1)==HA_CONFIGURED);
    assert(request(&s)==SR_HEARTBEAT&&s.main.staged==1);
    assert(settings(&s,1,s.main.boot,20,100,600,401)==SR_REJECT);
    assert(s.main.request.configured[3]==400);
    assert(settings(&s,2,s.main.boot,20,100,600,0)==SR_REJECT);
    assert(settings(&s,2,s.main.boot,20,100,600,60001)==SR_REJECT);
    assert(settings(&s,2,s.main.boot+1,20,100,600,1)==SR_DROP);
    assert(settings(&s,2,s.main.boot,9,100,600,1)==SR_REJECT);
    assert(settings(&s,2,s.main.boot,20,30000,600,1)==SR_REJECT);
    assert(settings(&s,2,s.main.boot,20,100,1001,1)==SR_REJECT);
    assert(s.main.staged==1);
    assert(hmi_cap_set(&s.hmi.param,1));s.hmi.req_id=2;
    assert(request(&s)==SR_STAGE);apply(&s,20);s.now=150;telemetry(&s,3,true);
    assert(ack(&s,2,20,100,600,1,false));
    assert(hmi_cap_set(&s.hmi.param,60000));
    assert(hmi_parameter_set(&s.hmi.param,PERIOD,8000));
    assert(hmi_parameter_set(&s.hmi.param,FREQUENCY,10000));
    assert(s.hmi.param.requested[PERIOD]==5000);
    /* Inject pre-refinement/foreign over-duty request to retain receiver limit coverage. */
    s.hmi.param.requested[PERIOD]=8000;
    assert(hmi_parameter_set(&s.hmi.param,SUPPLY,1000));s.hmi.req_id=3;
    assert(request(&s)==SR_STAGE);apply(&s,5000);s.now=200;telemetry(&s,4,true);
    assert(ack(&s,3,5000,10000,1000,60000,true));
    assert(hmi_view_ack(&s.hmi.m,&s.hmi.link,&s.hmi.param,3)==HA_LIMITED);
    assert(settings(&s,2,s.main.boot,20,100,600,1)==SR_REJECT);
    assert(s.main.request.configured[0]==5000);
    assert(!ack(&s,2,5000,10000,1000,60000,true));
    assert(hmi_parameter_set(&s.hmi.param,FREQUENCY,29999));s.hmi.req_id=4;
    assert(s.hmi.param.requested[PERIOD]==1650);
    assert(request(&s)==SR_STAGE);apply(&s,1650);s.now=250;telemetry(&s,5,true);
    assert(ack(&s,4,1650,29999,1000,60000,false));
    assert(hmi_view_ack(&s.hmi.m,&s.hmi.link,&s.hmi.param,4)==HA_CONFIGURED);
    assert(s.main.request.configured[0]==1650&&s.main.request.configured[1]==29999);
    assert(!hmi_parameter_set(&s.hmi.param,FREQUENCY,30000));
    puts("PASS transactions: startup, all four fields, pending/configured/limited, duplicate, invalid, stale, target");
}
static void fault_recovery(void){
    Sim s=init();s.now=100;telemetry(&s,1,true);
    uint8_t w[SW_MAX_WIRE],p[40]={0};
    s.now=150;uint8_t n=make_telemetry(&s,w,2,true);
    w[n-2]^=1;assert(!hmi_receive(&s,w,n));
    assert(s.hmi.link.last_ms==100&&s.hmi.m.valid==63);
    loss(&s);assert(s.hmi.link.recovering&&s.hmi.m.valid==63);
    s.hmi.req_id=1;assert(request(&s)==SR_DROP);
    s.now=200;n=make_telemetry(&s,w,3,true);
    assert(!hmi_receive(&s,w,n)); /* resync at delimiter */
    s.now=250;telemetry(&s,4,true);
    assert(s.hmi.rx.gaps==2&&!s.hmi.link.recovering&&s.hmi.tx_ready);
    assert(request(&s)==SR_STAGE);
    s.now=300;loss(&s);
    poll(&s,1249);assert(s.hmi.link.recent&&s.hmi.m.valid==63);
    poll(&s,1250);assert(!s.hmi.link.recent&&!s.hmi.m.valid&&s.hmi.link.timeouts==1);
    s.now=1300;n=sw_encode(SW_DIAG,s.main.seq++,s.now,s.main.boot,p,w);
    assert(!hmi_receive(&s,w,n)); /* resync */
    s.now=1350;n=sw_encode(SW_DIAG,s.main.seq++,s.now,s.main.boot,p,w);
    assert(hmi_receive(&s,w,n)&&!s.hmi.link.recent);
    s.now=1400;telemetry(&s,5,false);
    assert(s.hmi.link.recent&&s.hmi.m.valid==0);
    s.now=1450;telemetry(&s,6,true);assert(s.hmi.m.valid==63);
    /* Explicitly inconsistent provenance must not refresh the snapshot. */
    uint8_t bad[110];payload(&s,bad,7,true);sw_put16(bad+28,0x8000);
    s.now=1500;n=sw_encode(SW_TELEMETRY,s.main.seq++,s.now,s.main.boot,bad,w);
    assert(!hmi_receive(&s,w,n)&&s.hmi.link.last_ms==1450);
    puts("PASS recovery: corruption, dropped frames, resync, TX pause, original timeout, DIAG not fresh, invalid masks");
}
static void sessions(void){
    Sim s=init();telemetry(&s,1,true);
    s.hmi.req_id=1;assert(hmi_cap_set(&s.hmi.param,1234));
    assert(request(&s)==SR_STAGE);apply(&s,20);s.now=100;telemetry(&s,2,true);
    Hmi h={.param=HMI_PARAMETERS_INITIAL,.boot=17};s.hmi=h;
    s.now=150;telemetry(&s,2,true);
    assert(s.hmi.param.capacitance_uF==1234&&s.hmi.param.cap_selected);
    s.hmi.req_id=1;assert(request(&s)==SR_STAGE);apply(&s,20);
    Main m={.request=SW_REQUEST_INITIAL,.boot=19};s.main=m;s.now=200;
    uint8_t w[SW_MAX_WIRE],p[40]={0};
    uint8_t n=sw_encode(SW_DIAG,s.main.seq++,0,s.main.boot,p,w);
    assert(hmi_receive(&s,w,n)&&!s.hmi.link.recent&&!s.hmi.m.valid);
    assert(s.hmi.sessions.changes==1&&request(&s)==SR_DROP);
    s.now=250;telemetry(&s,1,true);
    assert(s.hmi.param.capacitance_uF==1234&&request(&s)==SR_STAGE);
    apply(&s,20);s.now=300;telemetry(&s,2,true);
    assert(ack(&s,1,20,100,600,1234,false));
    s.main.boot=0;s.now=350;telemetry(&s,3,true);
    assert(request(&s)==SR_DROP);
    assert(settings(&s,2,0,20,100,600,1234)==SR_DROP);
    Sim both=init();assert(both.hmi.param.capacitance_uF==400);
    telemetry(&both,0,true);assert(both.hmi.param.capacitance_uF==400);
    puts("PASS sessions: HMI reset adoption, main reset, DIAG session change, unknown token, both reset");
}
static void provenance(void){
    Sim s=init();s.now=100;telemetry(&s,10,true);
    uint8_t *p=s.hmi.m.wire_payload;
    assert(sw_get16(p+26)==0x1fff&&sw_get16(p+28)==0x1fc0&&sw_get16(p+30)==10);
    assert(sw_get32(p+64)==22000&&sw_get32(p+56)==22000);
    assert(s.hmi.m.valid==63&&s.hmi.m.value[ENERGY]==22);
    assert(!(p[23]&56u)); /* output/fault/counter unavailable */
    /* Reference history counts one acquisition per (boot,generation), not packets. */
    uint32_t last=sw_get32(p+32),count=1;
    s.now=150;telemetry(&s,10,true);
    if(sw_get32(p+32)!=last){++count;last=sw_get32(p+32);}
    s.now=200;telemetry(&s,11,true);
    if(sw_get32(p+32)!=last)++count;
    assert(count==2);
    SWEstimate e=sw_estimate(60000,1000,0,20000);
    assert(e.energy_valid&&e.energy_mJ==30000000&&!e.power_valid);
    assert(!sw_estimate(400,500,600,100).energy_valid);
    uint8_t w[SW_MAX_WIRE],q[110]={0};
    assert(!sw_encode(SW_CONTROL,1,0,1,q,w));
    s.now=250;payload(&s,q,12,true);
    sw_put16(q+28,(uint16_t)(sw_get16(q+28)|1u));
    uint8_t n=sw_encode(SW_TELEMETRY,s.main.seq++,s.now,s.main.boot,q,w);
    assert(hmi_receive(&s,w,n)&&!(s.hmi.m.valid&1u));
    puts("PASS provenance: raw units, estimates, simulated mask, sample dedup, overflow, reserved control");
}
static void wraps(void){
    Sim s=init();s.now=UINT32_MAX-50u;s.main.seq=UINT16_MAX;
    telemetry(&s,1,true);s.now=10;telemetry(&s,2,true);
    assert(s.hmi.rx.gaps==0&&s.hmi.link.last_ms==10);
    loss(&s);poll(&s,1009);assert(s.hmi.link.recent);
    poll(&s,1010);assert(!s.hmi.link.recent);
    Sim x=init();telemetry(&x,1,true);
    assert(settings(&x,UINT32_MAX,x.main.boot,20,100,600,400)==SR_STAGE);
    apply(&x,20);
    assert(settings(&x,1,x.main.boot,20,100,600,401)==SR_STAGE);
    assert(settings(&x,UINT32_MAX,x.main.boot,20,100,600,400)==SR_REJECT);
    puts("PASS wrap: packet sequence, uptime, freshness deadline, request ID");
}
typedef void (*Scenario)(void);
int main(int argc,char **argv){
    static const struct {const char *name;Scenario run;} cases[]={
        {"transactions",transactions},{"recovery",fault_recovery},{"sessions",sessions},
        {"provenance",provenance},{"wrap",wraps}};
    if(argc>2){fputs("usage: test_link_integration [scenario|--list]\n",stderr);return 2;}
    unsigned ran=0;
    for(unsigned i=0;i<sizeof cases/sizeof cases[0];++i){
        if(argc==2&&!strcmp(argv[1],"--list")){puts(cases[i].name);++ran;}
        else if(argc==1||!strcmp(argv[1],cases[i].name)){cases[i].run();++ran;}
    }
    if(!ran){fputs("unknown scenario\n",stderr);return 2;}
    if(argc==1)puts("All host-only endpoint integration scenarios passed");
    return 0;
}
