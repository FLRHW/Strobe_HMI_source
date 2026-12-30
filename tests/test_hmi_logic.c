#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "hmi_protocol.h"
#include "hmi_encoder.h"
#include "hmi_measurements.h"
#include "hmi_parameters.h"
#include "hmi_status.h"
#include "hmi_telemetry_view.h"
#include "hmi_link_diag.h"
#include "hmi_touch_cal.h"
#include "hmi_cal_store.h"
#include "hmi_ui.h"

static void make_frame(uint8_t *b, uint8_t size)
{
    for (uint8_t i = 0; i < size - 1; ++i) b[i] = i + 1;
    b[size - 1] = hmi_crc8(b, size - 1);
}

static HmiEncoderEvent stable(HmiEncoder *e, uint16_t adc)
{
    HmiEncoderEvent found = HMI_ENCODER_NONE;
    for (unsigned i = 0; i < 11; ++i) {
        HmiEncoderEvent event = hmi_encoder_sample(e, adc);
        if (event != HMI_ENCODER_NONE) found = event;
    }
    return found;
}

static void test_encoders(void)
{
    const uint16_t thresholds[] = {393,944,1501,2046,2603,3195,3979};
    for (uint8_t i = 0; i < 7; ++i) {
        assert(hmi_encoder_bin(thresholds[i]-1) == i);
        assert(hmi_encoder_bin(thresholds[i]) == i+1);
    }
    HmiEncoder a = {0}, b = {0};
    assert(stable(&a, 4095) == HMI_ENCODER_NONE);
    assert(stable(&a, 3500) == HMI_ENCODER_NONE);
    assert(stable(&a, 2500) == HMI_ENCODER_NONE);
    assert(stable(&a, 2900) == HMI_ENCODER_NONE);
    assert(stable(&a, 4095) == HMI_ENCODER_INCREASE);
    assert(stable(&a, 4095) == HMI_ENCODER_NONE);
    assert(stable(&b, 4095) == HMI_ENCODER_NONE);
    assert(stable(&b, 2900) == HMI_ENCODER_NONE);
    assert(stable(&b, 2500) == HMI_ENCODER_NONE);
    assert(stable(&b, 3500) == HMI_ENCODER_NONE);
    assert(stable(&b, 4095) == HMI_ENCODER_DECREASE);
    // A held push button cannot produce rotary or repeated button events.
    HmiEncoder button = {0};
    for (unsigned i = 0; i < 1000; ++i)
        assert(hmi_encoder_sample(&button, 1000) == HMI_ENCODER_NONE);
    // Discard partial rotation when pressing the button.
    assert(stable(&button,4095) == HMI_ENCODER_NONE);
    assert(stable(&button,3500) == HMI_ENCODER_NONE);
    assert(stable(&button,1000) == HMI_ENCODER_NONE);
    assert(stable(&button,2500) == HMI_ENCODER_NONE);
    assert(stable(&button,2900) == HMI_ENCODER_NONE);
    assert(stable(&button,4095) == HMI_ENCODER_NONE);
    assert(stable(&button,3500) == HMI_ENCODER_NONE);
    assert(stable(&button,2500) == HMI_ENCODER_NONE);
    assert(stable(&button,2900) == HMI_ENCODER_NONE);
    assert(stable(&button,4095) == HMI_ENCODER_INCREASE);
    HmiEncoder noisy = {0};
    for (unsigned i = 0; i < 100; ++i)
        assert(hmi_encoder_sample(&noisy, (i & 1) ? 4095 : 2900) == HMI_ENCODER_NONE);
}

static void test_measurements(void)
{
    HmiMeasurements m = {0};
    HmiTelemetry legacy = {.size=10, .value={600, 550, 45, 0, 0, 0}};
    HmiTelemetry extended = {.size=19, .value={650, 12000, 80, 5, 620, 10}};
    assert(m.valid == 0);
    hmi_measurements_accept(&m, &legacy);
    assert(m.valid == 0);
    hmi_measurements_accept(&m, &legacy);
    assert(m.valid == ((1u << BUS) | (1u << BRES) | (1u << IPEAK)));
    assert(m.value[BUS] == 600 && m.value[BRES] == 550 && m.value[IPEAK] == 45);
    hmi_measurements_accept(&m, &extended);
    assert(m.valid == 0);
    hmi_measurements_accept(&m, &extended);
    assert(m.valid == 0x3f && m.value[POWER] == 9999 && m.value[ENERGY] == 5);
    hmi_measurements_invalidate(&m);
    assert(m.valid == 0 && m.format.confirmed == 0);
    hmi_measurements_accept(&m, &extended);
    assert(m.valid == 0);
    hmi_measurements_accept(&m, &extended);
    assert(m.valid == 0x3f);
}

static void test_parameter_selection(void)
{
    HmiParameters p = HMI_PARAMETERS_INITIAL;
    assert(p.requested[PERIOD] == 20 && p.requested[FREQUENCY] == 100 && p.requested[SUPPLY] == 600);
    hmi_parameter_event(&p, PERIOD, HMI_ENCODER_INCREASE, 1);
    assert(p.requested[PERIOD] == 20 && !p.selected[PERIOD]);
    uint32_t start = UINT32_MAX - 100;
    hmi_parameter_event(&p, PERIOD, HMI_ENCODER_BUTTON, start);
    assert(p.selected[PERIOD] && p.digit[PERIOD] == 0);
    hmi_parameter_event(&p, PERIOD, HMI_ENCODER_INCREASE, start + 4);
    assert(p.requested[PERIOD] == 20);
    hmi_parameter_event(&p, PERIOD, HMI_ENCODER_INCREASE, start + 5);
    assert(p.requested[PERIOD] == 21);
    // A qualified button immediately after a rotation is not ignored.
    hmi_parameter_event(&p, PERIOD, HMI_ENCODER_BUTTON, start + 6);
    assert(p.digit[PERIOD] == 1 && p.requested[PERIOD] == 21);
    hmi_parameter_event(&p, PERIOD, HMI_ENCODER_DECREASE, start + 510);
    assert(p.requested[PERIOD] == 11);
    hmi_parameter_event(&p, PERIOD, HMI_ENCODER_DECREASE, start + 515);
    assert(p.requested[PERIOD] == 11);
    hmi_parameter_event(&p, FREQUENCY, HMI_ENCODER_BUTTON, start + 516);
    p.dirty = 0;
    hmi_parameter_expire(&p, PERIOD, start + 515 + HMI_SELECT_MS);
    assert(!p.selected[PERIOD] && p.selected[FREQUENCY] && p.dirty == (1u << PERIOD));
    hmi_parameter_event(&p, PERIOD, HMI_ENCODER_INCREASE, start + 516 + HMI_SELECT_MS);
    assert(p.requested[PERIOD] == 11);
    hmi_parameter_event(&p, PERIOD, HMI_ENCODER_BUTTON, start + 517 + HMI_SELECT_MS);
    assert(p.selected[PERIOD] && p.digit[PERIOD] == 1);
    p.digit[SUPPLY] = 3;
    hmi_parameter_event(&p, SUPPLY, HMI_ENCODER_BUTTON, 0);
    hmi_parameter_event(&p, SUPPLY, HMI_ENCODER_INCREASE, 5);
    assert(p.requested[SUPPLY] == 600);
    hmi_parameter_event(&p, SUPPLY, HMI_ENCODER_BUTTON, 505);
    assert(p.digit[SUPPLY] == 0);
}

static void test_status_interface(void)
{
    HmiUsbParser parser = {0};
    const char *input = "SET 100\nSTATUSx\nSTAT\rUS\nSTATUS\r\nSTATUS\n";
    unsigned requests = 0;
    while (*input) if (hmi_usb_feed(&parser, (uint8_t)*input++)) ++requests;
    assert(requests == 2);
    for (unsigned i = 0; i < 2000; ++i)
        assert(!hmi_usb_feed(&parser, 'S'));
    assert(!hmi_usb_feed(&parser, '\n'));
    const char *status = "STATUS\n";
    for (unsigned i = 0; i < 6; ++i) assert(!hmi_usb_feed(&parser, (uint8_t)status[i]));
    assert(hmi_usb_feed(&parser, '\n'));

    HmiParameters p = HMI_PARAMETERS_INITIAL;
    HmiMeasurements m = {0};
    HmiLinkStatus link = {0};
    char line[HMI_STATUS_CAPACITY];
    uint16_t len = hmi_status_line(line, 0, &link, &p, &m);
    assert(strcmp(line, "HMI1,0,0,0,20,100,600,NA,NA,NA,NA,NA,NA\r\n") == 0);
    assert(len == strlen(line));
    assert(hmi_led_on(&link, 0) && !hmi_led_on(&link, 250));
    HmiTelemetry legacy = {.size=10, .value={600, 550, 45, 0, 0, 0}};
    hmi_measurements_accept(&m, &legacy);
    hmi_measurements_accept(&m, &legacy);
    uint32_t start = UINT32_MAX - 50u;
    hmi_link_note(&link, m.valid != 0u, start);
    hmi_link_poll(&link, start - 1u); // older caller snapshot
    assert(link.recent && link.timeouts == 0);
    hmi_link_poll(&link, start + 999u);
    assert(link.recent);
    assert(hmi_led_on(&link, 0) && !hmi_led_on(&link, 100));
    hmi_status_line(line, 9, &link, &p, &m);
    assert(strcmp(line, "HMI1,9,1,10,20,100,600,600,NA,45,NA,550,NA\r\n") == 0);
    hmi_link_poll(&link, start + 1000u);
    assert(!link.recent && link.timeouts == 1);
    hmi_link_poll(&link, start + 1001u);
    assert(link.timeouts == 1);
    hmi_status_line(line, 1000, &link, &p, &m);
    assert(strcmp(line, "HMI1,1000,0,0,20,100,600,NA,NA,NA,NA,NA,NA\r\n") == 0);
    hmi_link_poll(&link, start);
    assert(!link.recent); // cannot become fresh again at rollover without telemetry
    hmi_link_note(&link, true, 1001);
    hmi_link_note(&link, false, 1002);
    assert(!link.recent);

    m.valid = 0x3f;
    m.format.confirmed = 19;
    for (uint8_t i = 0; i < MEASUREMENTS; ++i) m.value[i] = UINT32_MAX;
    for (uint8_t i = 0; i < PARAMS; ++i) p.requested[i] = INT32_MAX;
    hmi_link_note(&link, true, UINT32_MAX);
    len = hmi_status_line(line, UINT32_MAX, &link, &p, &m);
    assert(len < HMI_STATUS_CAPACITY && len == strlen(line));
}

static void test_link_recovery(void)
{
    HmiLinkStatus l={0};HmiMeasurements m={0};
    HmiTelemetry t={.new_wire=true,.size=126,.sender_boot=1,.sender_uptime=10};
    sw_put16(t.payload+26,5u);sw_put32(t.payload+52,600000);sw_put32(t.payload+60,45000);
    hmi_measurements_accept(&m,&t);hmi_link_note(&l,true,100u);
    assert(m.valid==5u&&m.value[BUS]==600&&m.value[IPEAK]==45);
    hmi_link_fault(&l,&m,false);
    assert(l.recent&&l.recovering&&l.losses==1&&l.last_ms==100u&&m.valid==5u);
    hmi_link_fault(&l,&m,false);
    hmi_link_poll(&l,1099u);assert(l.recent&&l.losses==2&&l.last_ms==100u);
    HmiParameters p=HMI_PARAMETERS_INITIAL;char line[HMI_STATUS_CAPACITY];
    hmi_status_line(line,1099u,&l,&p,&m);
    assert(strcmp(line,"HMI1,1099,1,126,20,100,600,600,NA,45,NA,NA,NA\r\n")==0);
    hmi_link_poll(&l,1100u);assert(!l.recent&&!l.recovering&&l.timeouts==1);
    hmi_status_line(line,1100u,&l,&p,&m);
    assert(strcmp(line,"HMI1,1100,0,0,20,100,600,NA,NA,NA,NA,NA,NA\r\n")==0);
    hmi_link_poll(&l,1200u);assert(l.timeouts==1);
    hmi_measurements_accept(&m,&t);hmi_link_note(&l,true,1200u);
    hmi_link_fault(&l,&m,false);hmi_measurements_accept(&m,&t);hmi_link_note(&l,true,1250u);
    assert(l.recent&&!l.recovering&&l.last_ms==1250u&&m.valid==5u);
    sw_put16(t.payload+26,0);hmi_measurements_accept(&m,&t);hmi_link_note(&l,true,1300u);
    assert(l.recent&&m.valid==0); /* valid transport, explicitly invalid sample */
    sw_put16(t.payload+26,5);hmi_measurements_accept(&m,&t);hmi_link_note(&l,true,1350u);
    hmi_link_fault(&l,&m,true);assert(!l.recent&&!l.recovering&&!m.valid&&!m.format.confirmed);
    hmi_measurements_accept(&m,&t);hmi_link_note(&l,true,UINT32_MAX-50u);
    hmi_link_fault(&l,&m,false);hmi_link_poll(&l,948u);assert(l.recent);
    hmi_link_poll(&l,949u);assert(!l.recent&&l.timeouts==2);
    /* Startup begins unaligned; ignore suffix/first frame, then accept full frame.
     * Damaged frame is discarded without providing new measurements. */
    SWParser parser={0};SWFrame frame;uint8_t w[SW_MAX_WIRE];
    uint8_t n=sw_encode(SW_TELEMETRY,1,100,1,t.payload,w);
    sw_loss(&parser);
    for(uint8_t i=10;i<n;++i)assert(sw_byte(&parser,w[i],0,&frame)==SW_NONE);
    for(uint8_t i=0;i<n-1;++i)assert(sw_byte(&parser,w[i],1,&frame)==SW_NONE);
    assert(sw_byte(&parser,0,1,&frame)==SW_OK&&frame.seq==1);
    w[n-2]^=1;
    for(uint8_t i=0;i<n-1;++i)assert(sw_byte(&parser,w[i],2,&frame)==SW_NONE);
    assert(sw_byte(&parser,0,2,&frame)!=SW_OK);
    n=sw_encode(SW_TELEMETRY,2,150,1,t.payload,w);
    for(uint8_t i=0;i<n-1;++i)assert(sw_byte(&parser,w[i],3,&frame)==SW_NONE);
    assert(sw_byte(&parser,0,3,&frame)==SW_OK&&frame.seq==2);
}

static void test_stage4a_view(void){
    HmiMeasurements m={0};HmiLinkStatus l={0};HmiParameters p=HMI_PARAMETERS_INITIAL;
    HmiTelemetry t={.new_wire=true,.size=126,.sender_boot=9,.local_boot=8,.sender_uptime=1000};
    sw_put32(t.payload,8);sw_put32(t.payload+4,1);sw_put32(t.payload+8,1);
    sw_put32(t.payload+12,20);sw_put16(t.payload+16,100);sw_put16(t.payload+18,600);
    t.payload[20]=2;t.payload[23]=0xc7;sw_put16(t.payload+108,400);
    sw_put16(t.payload+26,0x1fff);sw_put16(t.payload+28,0x1fc0);sw_put16(t.payload+30,10);
    sw_put32(t.payload+32,1);sw_put32(t.payload+36,900);
    sw_put32(t.payload+52,600123);sw_put32(t.payload+56,1234567);sw_put32(t.payload+64,12345);
    sw_put32(t.payload+76,300001);sw_put32(t.payload+96,1234);sw_put32(t.payload+100,20000);
    hmi_measurements_accept(&m,&t);hmi_link_note(&l,true,100);
    HmiReading r=hmi_view_reading(&m,&l,BUS);
    assert(r.valid&&!r.sim&&!r.estimated&&r.value==600123&&r.unit.fraction==3);
    r=hmi_view_reading(&m,&l,POWER);assert(r.valid&&r.estimated&&r.value==1234&&!strcmp(r.unit.unit,"kW"));
    r=hmi_view_reading(&m,&l,ENERGY);assert(r.estimated&&r.value==12345&&!strcmp(r.unit.unit,"J"));
    r=hmi_view_reading(&m,&l,HV_OFF);assert(r.sim&&r.value==300001);
    r=hmi_view_reading(&m,&l,HV_WIDTH);assert(r.sim&&r.value==1234&&r.unit.fraction==3);
    r=hmi_view_reading(&m,&l,HV_FREQ);assert(r.sim&&r.value==20000&&r.unit.fraction==2);
    assert(!hmi_view_reading(&m,&l,HV_COUNT).valid);
    uint32_t age=0;assert(hmi_view_age(&m,&l,150,false,&age)&&age==150);
    assert(!hmi_view_age(&m,&l,150,true,&age)); /* synthetic supply not genuine */
    assert(hmi_view_ack(&m,&l,&p,1)==HA_CONFIGURED);
    assert(hmi_cap_state(&m,&l,&p,1)==HCAP_ACCEPTED);
    assert(hmi_cap_state(&m,&l,&p,0)==HCAP_WAIT);
    assert(hmi_view_ack(&m,&l,&p,0)==HA_WAIT);
    assert(hmi_view_ack(&m,&l,&p,2)==HA_WAIT);
    uint32_t cfg=0;assert(hmi_view_config(&m,&l,3,&cfg)&&cfg==400);
    p.capacitance_uF=500;assert(hmi_view_ack(&m,&l,&p,1)==HA_MISMATCH);p.capacitance_uF=400;
    m.wire_payload[20]=1;assert(hmi_view_ack(&m,&l,&p,1)==HA_PENDING);
    assert(hmi_cap_state(&m,&l,&p,1)==HCAP_WAIT);
    m.wire_payload[20]=4;assert(hmi_view_ack(&m,&l,&p,1)==HA_REJECTED);
    assert(hmi_cap_state(&m,&l,&p,1)==HCAP_UNCONFIRMED);
    m.wire_payload[20]=3;m.wire_payload[21]=1;p.requested[PERIOD]=40;
    assert(hmi_view_ack(&m,&l,&p,1)==HA_LIMITED);
    m.wire_payload[21]=0;assert(hmi_view_ack(&m,&l,&p,1)==HA_MISMATCH);
    hmi_link_fault(&l,&m,false);assert(hmi_view_ack(&m,&l,&p,1)==HA_UNKNOWN);
    assert(hmi_cap_state(&m,&l,&p,1)==HCAP_UNCONFIRMED);
    assert(hmi_view_reading(&m,&l,BUS).valid);
    sw_put32(m.wire_payload+52,UINT32_MAX);assert(hmi_view_reading(&m,&l,BUS).overrange);
    sw_put16(m.wire_payload+26,0);assert(!hmi_view_reading(&m,&l,BUS).valid);
    assert(!hmi_view_age(&m,&l,150,false,&age));
    hmi_link_poll(&l,1100);assert(!hmi_view_config(&m,&l,3,&cfg)&&!hmi_view_reading(&m,&l,HV_OFF).valid);
    hmi_measurements_accept(&m,&t);hmi_link_note(&l,true,UINT32_MAX-50u);
    m.sender_uptime=10;sw_put32(m.wire_payload+36,UINT32_MAX-89u);
    assert(hmi_view_age(&m,&l,49,false,&age)&&age==200);
    assert(hmi_view_next(HV_SUPPLY)==HV_PULSE);
}

static void test_stage4a_refinements(void){
    HmiParameters p=HMI_PARAMETERS_INITIAL;HmiKeypad k;
    assert(hmi_parameter_set(&p,FREQUENCY,5));
    assert(hmi_parameter_set(&p,PERIOD,800000));
    assert(hmi_parameter_set(&p,FREQUENCY,10000)&&p.requested[PERIOD]==5000);
    assert(!hmi_parameter_set(&p,PERIOD,5001));
    assert(!hmi_parameter_set(&p,FREQUENCY,30000));
    assert(hmi_parameter_set(&p,FREQUENCY,29999)&&p.requested[PERIOD]==1650);
    uint8_t wire[18]={0};
    sw_put32(wire,1);sw_put32(wire+8,(uint32_t)p.requested[PERIOD]);
    sw_put16(wire+12,(uint16_t)p.requested[FREQUENCY]);sw_put16(wire+14,600);sw_put16(wire+16,400);
    assert(sw_settings_valid(wire));sw_put16(wire+12,30000);assert(!sw_settings_valid(wire));
    assert(hmi_parameter_set(&p,FREQUENCY,5)&&p.requested[PERIOD]==1650);
    assert(hmi_parameter_set(&p,PERIOD,800000));
    assert(hmi_parameter_set(&p,FREQUENCY,100));
    assert(p.requested[PERIOD]==500000);
    assert(hmi_keypad_open(&k,&p,PERIOD,0)&&k.maximum==500000);
    for(const char *s="500.001";*s;++s)hmi_keypad_input(&k,(uint8_t)*s);
    assert(!hmi_keypad_apply(&k,&p)&&p.requested[PERIOD]==500000);
    hmi_parameter_event(&p,PERIOD,HMI_ENCODER_BUTTON,100);
    hmi_parameter_event(&p,PERIOD,HMI_ENCODER_INCREASE,105);
    assert(p.requested[PERIOD]==500000);
    p.digit[FREQUENCY]=2;
    hmi_parameter_event(&p,FREQUENCY,HMI_ENCODER_BUTTON,200);
    hmi_parameter_event(&p,FREQUENCY,HMI_ENCODER_INCREASE,205);
    assert(p.requested[FREQUENCY]==200&&p.requested[PERIOD]==250000);
    assert(hmi_width_limit(29999)==1650&&hmi_width_limit(5)==800000);
    /* Exact requested examples, ordinary carry/borrow and full-step refusal. */
    assert(hmi_step(9900,4,false,5,29999)==9900);
    assert(hmi_step(10551,3,false,5,29999)==9551);
    assert(hmi_step(19551,3,true,5,29999)==20551);
    assert(hmi_step(29551,3,true,5,29999)==29551);
    assert(hmi_step(29998,0,true,5,29999)==29999);
    assert(hmi_step(29999,0,true,5,29999)==29999);
    assert(hmi_step(8,1,false,5,29999)==8);
    assert(hmi_step(8,0,false,5,29999)==7);
    assert(hmi_step(450,2,false,400,1000)==450);
    assert(hmi_step(950,2,true,400,1000)==950);
    assert(hmi_step(950,1,true,400,1000)==960);
    assert(hmi_step(999998,0,true,10,999999)==999999);
    assert(hmi_step(4500,3,true,10,5000)==4500);
    assert(hmi_step(4500,3,false,10,5000)==3500);
    /* Actual encoder path: rejected frequency step must not clamp width. */
    assert(hmi_parameter_set(&p,FREQUENCY,9900));
    assert(hmi_parameter_set(&p,PERIOD,5000));
    p.digit[FREQUENCY]=4;
    hmi_parameter_event(&p,FREQUENCY,HMI_ENCODER_BUTTON,300);
    hmi_parameter_event(&p,FREQUENCY,HMI_ENCODER_DECREASE,305);
    assert(p.requested[FREQUENCY]==9900&&p.requested[PERIOD]==5000);
    assert(hmi_parameter_set(&p,FREQUENCY,19551));
    p.digit[FREQUENCY]=3;
    hmi_parameter_event(&p,FREQUENCY,HMI_ENCODER_BUTTON,400);
    hmi_parameter_event(&p,FREQUENCY,HMI_ENCODER_INCREASE,405);
    assert(p.requested[FREQUENCY]==20551&&p.requested[PERIOD]==2400);
    HmiAckNotice n={0};uint32_t t=UINT32_MAX-100u;
    assert(hmi_ack_home_visible(&n,HA_CONFIGURED,1,8,t));
    assert(hmi_ack_home_visible(&n,HA_CONFIGURED,1,8,t+4999u));
    assert(!hmi_ack_home_visible(&n,HA_CONFIGURED,1,8,t+5000u));
    assert(hmi_ack_home_visible(&n,HA_CONFIGURED,2,8,t+5001u));
    assert(hmi_ack_home_visible(&n,HA_REJECTED,2,8,t+10000u));
    assert(hmi_ack_home_visible(&n,HA_LIMITED,2,8,t+20000u));
}
static void test_touch_cal(void)
{
    HmiTouchCalibration c;
    const uint16_t raw[3][2] = {{200,300},{3800,300},{3800,3800}};
    const uint16_t screen[3][2] = {{15,31},{224,31},{224,280}};
    uint16_t x, y;
    assert(hmi_touch_cal_build(&c, raw, screen));
    assert(hmi_touch_cal_apply(&c, 200,300,&x,&y) && x >= 14 && x <= 15 && y >= 30 && y <= 31);
    assert(hmi_touch_cal_apply(&c, 3800,3800,&x,&y) && x >= 223 && x <= 224 && y >= 279 && y <= 280);
    const uint16_t swapped[3][2] = {{3800,3800},{3800,200},{300,200}};
    assert(hmi_touch_cal_build(&c, swapped, screen));
    assert(hmi_touch_cal_apply(&c, 300,200,&x,&y) && x >= 223 && x <= 225 && y >= 279 && y <= 281);
    const uint16_t bad[3][2] = {{1,1},{2,2},{3,3}};
    assert(!hmi_touch_cal_build(&c, bad, screen));
    assert(!hmi_touch_cal_apply(&c, 4096,0,&x,&y));
}

typedef struct {
    HmiCalRecord slots[HMI_CAL_SLOTS];
    uint32_t unreadable;
} MockCalPage;

static bool mock_cal_read(void *context, uint32_t slot, HmiCalRecord *r)
{
    MockCalPage *page = context;
    if (page->unreadable & (1u << slot)) return false;
    *r = page->slots[slot];
    return true;
}

static void test_cal_storage(void)
{
    MockCalPage page;
    memset(page.slots, 0xff, sizeof page.slots);
    page.unreadable = 0;
    HmiCalScan scan = hmi_cal_scan(mock_cal_read, &page);
    assert(!scan.found && scan.next_slot == 0);
    const uint16_t raw[3][2] = {{200,300},{3800,300},{3800,3800}};
    const uint16_t screen[3][2] = {{20,41},{218,41},{218,233}};
    HmiTouchCalibration old, next, decoded;
    assert(hmi_touch_cal_build(&old,raw,screen));
    next = old; ++next.c[2];
    HmiCalRecord first, second;
    assert(hmi_cal_record_make(&first,&old));
    assert(hmi_cal_record_make(&second,&next));
    assert(hmi_cal_record_decode(&first,&decoded));
    assert(!memcmp(&old,&decoded,sizeof old));
    page.slots[0] = first;
    // Model interruption after every possible programmed doubleword.
    for (uint32_t n = 0; n < HMI_CAL_WORDS; n += 2u) {
        memset(&page.slots[1],0xff,sizeof first);
        memcpy(&page.slots[1],&second,n*4u);
        scan = hmi_cal_scan(mock_cal_read,&page);
        assert(scan.found && !memcmp(&scan.cal,&old,sizeof old));
        assert(scan.next_slot == (n ? 2u : 1u));
    }
    page.slots[1] = second;
    scan = hmi_cal_scan(mock_cal_read,&page);
    assert(scan.found && scan.next_slot == 2 && !memcmp(&scan.cal,&next,sizeof next));
    // Corruption in any word invalidates the record and retains older data.
    for (uint32_t i = 0; i < HMI_CAL_WORDS; ++i) {
        page.slots[1] = second;
        page.slots[1].word[i] ^= 1u;
        scan = hmi_cal_scan(mock_cal_read,&page);
        assert(scan.found && scan.next_slot == 2 && !memcmp(&scan.cal,&old,sizeof old));
    }
    page.slots[1] = second;
    page.unreadable = 1u << 1;
    scan = hmi_cal_scan(mock_cal_read,&page);
    assert(scan.found && scan.next_slot == 2 && !memcmp(&scan.cal,&old,sizeof old));
    page.slots[3] = second; // never reuse slot 2 ahead of valid slot 3
    scan = hmi_cal_scan(mock_cal_read,&page);
    assert(scan.found && scan.next_slot == 4 && !memcmp(&scan.cal,&next,sizeof next));
    page.slots[31] = second;
    scan = hmi_cal_scan(mock_cal_read,&page);
    assert(scan.found && scan.next_slot == HMI_CAL_SLOTS);
    memset(page.slots,0xff,sizeof page.slots);
    page.unreadable = 0;
    scan = hmi_cal_scan(mock_cal_read,&page);
    assert(!scan.found && scan.next_slot == 0);
    HmiTouchCalibration invalid = {0};
    assert(!hmi_cal_record_make(&first,&invalid));
}

static void test_digit_buttons(void)
{
    HmiNavButton b = {0};
    HmiParameters p = HMI_PARAMETERS_INITIAL;
    uint32_t t = UINT32_MAX - 20u;
    assert(hmi_digit_button(&b,true,t) == HMI_PRESS_NONE);
    assert(hmi_digit_button(&b,false,t+5u) == HMI_PRESS_NONE);
    assert(hmi_digit_button(&b,true,t+10u) == HMI_PRESS_NONE);
    assert(hmi_digit_button(&b,true,t+39u) == HMI_PRESS_NONE);
    assert(hmi_digit_button(&b,true,t+40u) == HMI_PRESS_SHORT);
    hmi_parameter_event(&p, PERIOD, HMI_ENCODER_BUTTON,t+40u);
    assert(p.selected[PERIOD] && p.digit[PERIOD] == 0 && p.requested[PERIOD] == 20);
    assert(hmi_digit_button(&b,true,t+70u) == HMI_PRESS_NONE);
    assert(hmi_digit_button(&b,false,t+80u) == HMI_PRESS_NONE);
    assert(hmi_button_busy(&b));
    assert(hmi_digit_button(&b,true,t+85u) == HMI_PRESS_NONE);
    assert(hmi_digit_button(&b,false,t+90u) == HMI_PRESS_NONE);
    assert(hmi_digit_button(&b,false,t+120u) == HMI_PRESS_NONE);
    assert(!hmi_button_busy(&b));
    assert(hmi_digit_button(&b,true,t+140u) == HMI_PRESS_NONE);
    assert(hmi_digit_button(&b,true,t+170u) == HMI_PRESS_SHORT);
    hmi_parameter_event(&p, PERIOD,HMI_ENCODER_BUTTON,t+170u);
    assert(p.digit[PERIOD] == 1 && p.requested[PERIOD] == 20);
    assert(hmi_digit_button(&b,true,t+3000u) == HMI_PRESS_NONE);
    assert(hmi_digit_button(&b,false,t+3010u) == HMI_PRESS_NONE);
    assert(hmi_digit_button(&b,false,t+3040u) == HMI_PRESS_NONE);
    // Separate buttons cannot block each other.
    HmiNavButton f = {0}, supply = {0};
    assert(hmi_digit_button(&f,true,10u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&supply,true,20u) == HMI_PRESS_NONE);
    assert(hmi_digit_button(&f,true,40u) == HMI_PRESS_SHORT);
    assert(hmi_nav_button(&supply,true,50u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&supply,false,80u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&supply,false,110u) == HMI_PRESS_SHORT);
}

static void test_keypad_and_lock(void)
{
    HmiParameters p = HMI_PARAMETERS_INITIAL;
    HmiKeypad k;
    int32_t value = 0;
    assert(hmi_keypad_open(&k,&p,PERIOD,0u) && !strcmp(k.draft,"20"));
    assert(!k.width_ms && hmi_keypad_value(&k,&value) && value == 20);
    assert(hmi_parameter_set(&p,PERIOD,2000));
    assert(hmi_keypad_open(&k,&p,PERIOD,0u) && k.width_ms && !strcmp(k.draft,"2.000"));
    hmi_keypad_input(&k,'1'); hmi_keypad_input(&k,'.');
    hmi_keypad_input(&k,'2'); hmi_keypad_input(&k,'3');
    assert(!strcmp(k.draft,"1.23") && p.requested[PERIOD] == 2000);
    assert(hmi_keypad_apply(&k,&p) && p.requested[PERIOD] == 1230);
    hmi_keypad_input(&k,'4'); hmi_keypad_input(&k,'5');
    assert(!hmi_keypad_apply(&k,&p) && k.error && p.requested[PERIOD] == 1230);
    hmi_keypad_input(&k,HMI_KEY_DEL);
    assert(!k.error && hmi_keypad_apply(&k,&p) && p.requested[PERIOD] == 1234);
    assert(hmi_keypad_open(&k,&p,FREQUENCY,0u));
    hmi_keypad_input(&k,'.'); hmi_keypad_input(&k,'0'); hmi_keypad_input(&k,'5');
    assert(hmi_keypad_apply(&k,&p) && p.requested[FREQUENCY] == 5);
    assert(hmi_keypad_open(&k,&p,SUPPLY,0u));
    hmi_keypad_input(&k,HMI_KEY_DEL);
    assert(!hmi_keypad_value(&k,&value));
    hmi_keypad_input(&k,'9'); hmi_keypad_input(&k,'.');
    assert(!strcmp(k.draft,"9") && !hmi_keypad_apply(&k,&p));
    for (uint8_t i=0;i<12;++i) hmi_keypad_input(&k,'9');
    assert(k.length == HMI_KEYPAD_MAX && !hmi_keypad_apply(&k,&p));
    assert(p.requested[SUPPLY] == 600);
    assert(hmi_keypad_open(&k,&p,SUPPLY,0u));
    for (const char *s="1000";*s;++s) hmi_keypad_input(&k,(uint8_t)*s);
    assert(hmi_keypad_apply(&k,&p) && p.requested[SUPPLY] == 1000);
    assert(!hmi_parameter_set(&p,PARAMS,0));
    assert(!hmi_parameter_set(&p,PERIOD,9));
    assert(!hmi_parameter_set(&p,PERIOD,1000000));
    assert(!hmi_parameter_set(&p,FREQUENCY,30000));
    assert(!hmi_parameter_set(&p,SUPPLY,399));
    assert(!hmi_parameter_set(&p,SUPPLY,1001));
    assert(hmi_parameter_set(&p,PERIOD,800000));
    assert(hmi_keypad_open(&k,&p,PERIOD,0u) && hmi_keypad_value(&k,&value) && value == 800000);
    assert(hmi_keypad_open(&k,&p,SUPPLY,0u));
    hmi_keypad_input(&k,'4'); hmi_keypad_input(&k,'0'); hmi_keypad_input(&k,'0');
    hmi_parameter_event(&p,SUPPLY,HMI_ENCODER_BUTTON,10);
    assert(p.selected[SUPPLY]);
    hmi_parameter_lock(&p,true);
    assert(p.locked && !p.selected[SUPPLY]);
    assert(!hmi_keypad_apply(&k,&p) && p.requested[SUPPLY] == 1000);
    assert(!hmi_keypad_open(&k,&p,FREQUENCY,0u));
    assert(!hmi_parameter_set(&p,SUPPLY,400));
    hmi_parameter_event(&p,SUPPLY,HMI_ENCODER_BUTTON,20);
    hmi_parameter_event(&p,SUPPLY,HMI_ENCODER_DECREASE,30);
    assert(!p.selected[SUPPLY] && p.requested[SUPPLY] == 1000);
    hmi_parameter_lock(&p,false);
    hmi_parameter_event(&p,SUPPLY,HMI_ENCODER_DECREASE,40);
    assert(!p.selected[SUPPLY] && p.requested[SUPPLY] == 1000);
    assert(hmi_keypad_open(&k,&p,SUPPLY,0u));
    hmi_keypad_input(&k,'4'); hmi_keypad_input(&k,'0'); hmi_keypad_input(&k,'0');
    assert(hmi_keypad_apply(&k,&p) && p.requested[SUPPLY] == 400);
    for(unsigned i=0;i<3;i++){
        uint16_t top=HMI_HOME_HIT_TOP+i*HMI_HOME_FIELD_PITCH;
        assert(hmi_home_touch_channel(4,top)==SUPPLY-i);
        assert(hmi_home_touch_channel(235,top+HMI_HOME_HIT_HEIGHT-1)==SUPPLY-i);
        assert(hmi_home_touch_channel(100,top+HMI_HOME_HIT_HEIGHT)==PARAMS);
        assert(hmi_home_touch_channel(3,top)==PARAMS);
        assert(hmi_home_touch_channel(236,top)==PARAMS);
    }
    assert(HMI_HOME_OUTPUT_Y+HMI_HOME_ACTION_H<HMI_NAV_Y);
    assert(!hmi_home_action_hit(100,HMI_HOME_OUTPUT_Y+HMI_HOME_ACTION_H,HMI_HOME_OUTPUT_Y));
    assert(!hmi_report_available(false,true,100,99,true));
    assert(!hmi_report_available(true,false,100,99,true));
    assert(hmi_report_available(true,true,1400,0,false));
    assert(!hmi_report_available(true,true,1500,0,false));
    assert(hmi_report_available(true,true,20000,0,true));
    assert(hmi_report_available(true,true,20,UINT32_MAX-20u,false));
    assert(hmi_lock_hit(4,HMI_LOCK_Y) && hmi_lock_hit(235,HMI_LOCK_END-1));
    assert(!hmi_lock_hit(3,HMI_LOCK_Y)&&!hmi_lock_hit(236,HMI_LOCK_Y)&&!hmi_lock_hit(4,HMI_LOCK_END));
    assert(hmi_set_button_hit(4,HMI_CAP_Y,HMI_CAP_Y)&&hmi_set_button_hit(235,HMI_CAP_END-1,HMI_CAP_Y));
    assert(!hmi_set_button_hit(4,HMI_CAP_Y-1,HMI_CAP_Y)&&!hmi_set_button_hit(4,HMI_CAP_END,HMI_CAP_Y));
    assert(hmi_keypad_hit(0,78)=='7' && hmi_keypad_hit(239,269)==HMI_KEY_DEL);
    assert(hmi_keypad_hit(80,78)=='8' && hmi_keypad_hit(0,222)=='.');
    assert(hmi_keypad_hit(0,270)==HMI_KEY_NONE);
    assert(hmi_keypad_hit(115,276)==HMI_KEY_CANCEL);
    assert(hmi_keypad_hit(120,276)==HMI_KEY_NONE);
    assert(hmi_keypad_hit(124,276)==HMI_KEY_APPLY);
    assert(hmi_page_next(HMI_KEYPAD)==HMI_HOME);
    assert(hmi_page_next(HMI_UNLOCK)==HMI_SETTINGS);
    assert(hmi_page_tap(HMI_KEYPAD,10,300)==HMI_KEYPAD);
    assert(hmi_page_tap(HMI_UNLOCK,10,300)==HMI_UNLOCK);
}

static void test_auto_units(void)
{
    HmiParameters p = HMI_PARAMETERS_INITIAL;
    HmiDisplayUnit u;
    HmiKeypad k;
    char field[13];
    int32_t v;
    u=hmi_width_unit(hmi_width_ms(999));
    assert(u.fraction==0 && u.count==6 && !strcmp(u.unit,HMI_US_UNIT));
    hmi_ui_number(field,999,u.count,u.fraction,true,-1);
    assert(!strcmp(field,"   999"));
    u=hmi_width_unit(hmi_width_ms(1000));
    assert(u.fraction==3 && !strcmp(u.unit,"ms"));
    hmi_ui_number(field,1000,u.count,u.fraction,true,-1);
    assert(!strcmp(field,"  1.000"));
    u=hmi_power_unit(999,true);
    assert(u.count==4 && u.fraction==0 && !strcmp(u.unit,"W"));
    u=hmi_power_unit(1000,true);
    assert(u.fraction==3 && !strcmp(u.unit,"kW"));
    hmi_ui_number(field,1234,u.count,u.fraction,true,-1);
    assert(!strcmp(field,"1.234"));
    hmi_ui_number(field,9999,u.count,u.fraction,true,-1);
    assert(!strcmp(field,"9.999"));
    u=hmi_power_unit(9999,false);
    assert(!u.fraction && !strcmp(u.unit,"W"));
    hmi_ui_number(field,9999,u.count,u.fraction,false,-1);
    assert(!strcmp(field,"----"));

    assert(hmi_parameter_set(&p,PERIOD,999));
    hmi_parameter_event(&p,PERIOD,HMI_ENCODER_BUTTON,100);
    assert(!hmi_parameter_width_ms(&p,100));
    hmi_parameter_event(&p,PERIOD,HMI_ENCODER_INCREASE,105);
    assert(p.requested[PERIOD]==1000 && !hmi_parameter_width_ms(&p,105));
    assert(hmi_digit_column(0,0)==17 && hmi_digit_column(5,0)==12);
    assert(hmi_keypad_open(&k,&p,PERIOD,106) && !k.width_ms && !strcmp(k.draft,"1000"));
    assert(hmi_keypad_value(&k,&v) && v==1000);
    assert(hmi_parameter_width_ms(&p,105+HMI_SELECT_MS));
    hmi_parameter_expire(&p,PERIOD,105+HMI_SELECT_MS);
    hmi_parameter_event(&p,PERIOD,HMI_ENCODER_BUTTON,70000);
    assert(hmi_parameter_width_ms(&p,70000));
    hmi_parameter_event(&p,PERIOD,HMI_ENCODER_DECREASE,70005);
    assert(p.requested[PERIOD]==999 && hmi_parameter_width_ms(&p,70005));
    assert(hmi_digit_column(0,3)==17 && hmi_digit_column(3,3)==13 && hmi_digit_column(5,3)==11);
    assert(hmi_keypad_open(&k,&p,PERIOD,70006) && k.width_ms && !strcmp(k.draft,"0.999"));
    assert(hmi_keypad_value(&k,&v) && v==999);
    hmi_clear_selection(&p);
    assert(!hmi_parameter_width_ms(&p,70006));
    assert(hmi_keypad_open(&k,&p,PERIOD,70007) && !k.width_ms);
    assert(hmi_parameter_set(&p,FREQUENCY,5));
    assert(hmi_keypad_open(&k,&p,PERIOD,70007));
    for(const char *s="800000";*s;++s) hmi_keypad_input(&k,(uint8_t)*s);
    assert(hmi_keypad_apply(&k,&p) && p.requested[PERIOD]==800000);
    assert(!k.width_ms && hmi_parameter_width_ms(&p,70008));
    assert(hmi_keypad_open(&k,&p,PERIOD,70008) && k.width_ms);
    for(const char *s="0.010";*s;++s) hmi_keypad_input(&k,(uint8_t)*s);
    assert(hmi_keypad_apply(&k,&p) && p.requested[PERIOD]==10);
    assert(k.width_ms && !hmi_parameter_width_ms(&p,70009));
    assert(hmi_keypad_open(&k,&p,PERIOD,70009) && !k.width_ms);
    hmi_keypad_input(&k,'.');
    assert(!strcmp(k.draft,"10"));
    hmi_keypad_input(&k,'9');
    assert(!hmi_keypad_apply(&k,&p) && p.requested[PERIOD]==10);
    hmi_parameter_lock(&p,true);
    assert(!hmi_keypad_open(&k,&p,PERIOD,70010));
}

static void test_encoder_rearm(void)
{
    HmiNavButton button[PARAMS] = {0};
    uint8_t armed = 0;
    assert(!hmi_home_edit_allowed(HMI_HOME,true,false,armed,PERIOD));
    // One encoder between detents, one held, and one idle.
    assert(hmi_digit_button(&button[FREQUENCY],true,10u)==HMI_PRESS_NONE);
    armed = hmi_home_rearm(armed,PERIOD,5u,&button[PERIOD],40u);
    armed = hmi_home_rearm(armed,FREQUENCY,3u,&button[FREQUENCY],40u);
    armed = hmi_home_rearm(armed,SUPPLY,7u,&button[SUPPLY],40u);
    assert(armed == ((1u<<PERIOD)|(1u<<SUPPLY)));
    assert(hmi_home_edit_allowed(HMI_HOME,true,false,armed,PERIOD));
    assert(hmi_home_edit_allowed(HMI_HOME,true,false,armed,SUPPLY));
    assert(!hmi_home_edit_allowed(HMI_HOME,true,false,armed,FREQUENCY));
    assert(!hmi_home_edit_allowed(HMI_HOME,true,true,armed,SUPPLY));
    assert(!hmi_home_edit_allowed(HMI_MEAS,true,false,armed,SUPPLY));
    assert(!hmi_home_edit_allowed(HMI_HOME,false,false,armed,SUPPLY));
    assert(!hmi_home_edit_allowed(HMI_HOME,true,false,armed,PARAMS));
    assert(hmi_digit_button(&button[FREQUENCY],true,40u)==HMI_PRESS_SHORT);
    assert(hmi_digit_button(&button[FREQUENCY],false,60u)==HMI_PRESS_NONE);
    assert(hmi_home_rearm(armed,FREQUENCY,7u,&button[FREQUENCY],89u)==armed);
    assert(hmi_digit_button(&button[FREQUENCY],false,90u)==HMI_PRESS_NONE);
    armed = hmi_home_rearm(armed,FREQUENCY,7u,&button[FREQUENCY],90u);
    assert(armed == 7u);
    // New HOME transition: still-held SUP cannot apply its release event.
    armed=0;
    assert(hmi_nav_button(&button[SUPPLY],true,100u)==HMI_PRESS_NONE);
    assert(hmi_nav_button(&button[SUPPLY],true,130u)==HMI_PRESS_NONE);
    assert(hmi_nav_button(&button[SUPPLY],false,150u)==HMI_PRESS_NONE);
    assert(hmi_home_rearm(armed,SUPPLY,7u,&button[SUPPLY],179u)==0);
    assert(hmi_nav_button(&button[SUPPLY],false,180u)==HMI_PRESS_SHORT);
    assert(!hmi_home_edit_allowed(HMI_HOME,true,false,armed,SUPPLY));
    armed = hmi_home_rearm(armed,SUPPLY,7u,&button[SUPPLY],180u);
    assert(hmi_home_edit_allowed(HMI_HOME,true,false,armed,SUPPLY));
}

static void test_ui_navigation(void)
{
    char diag[HMI_DIAG_COLS + 1u];
    assert(hmi_ui_diag_field(diag,"Frame:","19 bytes"));
    assert(strcmp(diag,"Frame:    19 bytes   ") == 0);
    assert(hmi_ui_diag_field(diag,"USB CDC:","READ ONLY"));
    assert(strcmp(diag,"USB CDC: READ ONLY   ") == 0);
    assert(hmi_ui_diag_field(diag,"Touch:","calibrated"));
    assert(strcmp(diag,"Touch:  calibrated   ") == 0);
    assert(hmi_ui_diag_field(diag,"Touch:","not cal."));
    assert(strcmp(diag,"Touch:    not cal.   ") == 0);
    assert(!hmi_ui_diag_field(diag,"Touch:","not calibrated"));
    assert(hmi_ui_diag_count(diag,"RX errors:",0));
    assert(strcmp(diag,"RX errors:       0   ") == 0);
    assert(hmi_ui_diag_count(diag,"RX timeout:",123456));
    assert(strcmp(diag,"RX timeout: 123456   ") == 0);
    assert(hmi_ui_diag_count(diag,"RX timeout:",UINT32_MAX));
    assert(strcmp(diag,"RX timeout: >99999   ") == 0);
    assert(hmi_ui_diag_count(diag,"RX errors:",UINT32_MAX));
    assert(strcmp(diag,"RX errors: >999999   ") == 0);
    char field[13];
    hmi_ui_number(field, 600, 4, 0, true, -1);
    assert(strcmp(field, " 600") == 0);
    hmi_ui_number(field, 100, 5, 2, true, -1);
    assert(strcmp(field, "  1.00") == 0);
    hmi_ui_number(field, 20, 6, 3, true, -1);
    assert(strcmp(field, "  0.020") == 0);
    hmi_ui_number(field, 0, 4, 0, true, -1);
    assert(strcmp(field, "   0") == 0);
    hmi_ui_number(field, 600, 4, 0, true, 3);
    assert(strcmp(field, "0600") == 0);
    hmi_ui_number(field, 20, 6, 3, false, -1);
    assert(strcmp(field, "---.---") == 0);
    hmi_ui_number(field, 800000, 6, 3, true, -1);
    assert(strcmp(field, "800.000") == 0);
    hmi_ui_number(field, 0, 0, 0, true, -1);
    assert(field[0] == '\0');
    HmiNavButton b = {0};
    uint32_t start = UINT32_MAX-100u;
    assert(hmi_nav_button(&b,true,start) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&b,false,start+10u) == HMI_PRESS_NONE); /* bounce */
    assert(hmi_nav_button(&b,true,start+20u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&b,true,start+50u) == HMI_PRESS_NONE && b.down);
    assert(hmi_nav_button(&b,true,start+1019u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&b,true,start+1020u) == HMI_PRESS_LONG);
    assert(hmi_nav_button(&b,true,start+5000u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&b,false,start+5010u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&b,true,start+5020u) == HMI_PRESS_NONE); /* release bounce */
    assert(hmi_nav_button(&b,false,start+5030u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&b,false,start+5060u) == HMI_PRESS_NONE && !b.down);
    b = (HmiNavButton){0};
    assert(hmi_nav_button(&b,true,2000u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&b,true,2030u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&b,false,2100u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&b,false,2130u) == HMI_PRESS_SHORT);
    assert(hmi_nav_button(&b,false,2300u) == HMI_PRESS_NONE);
    // A release just below threshold stays short despite release debounce.
    assert(hmi_nav_button(&b,true,3000u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&b,true,3030u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&b,true,3999u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&b,false,3999u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&b,false,4029u) == HMI_PRESS_SHORT);
    // If foreground sampling missed the threshold, classify on release.
    assert(hmi_nav_button(&b,true,5000u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&b,true,5030u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&b,false,6100u) == HMI_PRESS_NONE);
    assert(hmi_nav_button(&b,false,6130u) == HMI_PRESS_LONG);
    assert(hmi_nav_button(&b,false,7000u) == HMI_PRESS_NONE);
    assert(hmi_page_next(HMI_HOME) == HMI_MEAS);
    assert(hmi_page_next(HMI_MEAS) == HMI_SETTINGS);
    assert(hmi_page_next(HMI_SETTINGS) == HMI_DIAG);
    assert(hmi_page_next(HMI_DIAG) == HMI_HOME);
    const HmiPage remembered[]={HMI_SETTINGS,HMI_LIMIT_SET,HMI_LIMIT_REACTIONS};
    for(unsigned i=0;i<3;i++){
        HmiPage last=remembered[i];
        assert(hmi_top_page(hmi_page_tap(HMI_HOME,120,300),last)==last);
        assert(hmi_top_page(hmi_page_next(HMI_MEAS),last)==last);
        assert(hmi_page_next(last)==HMI_DIAG);
        assert(hmi_top_page(HMI_HOME,last)==HMI_HOME);
        assert(hmi_top_page(HMI_DIAG,last)==HMI_DIAG);
    }
    assert(hmi_top_page(HMI_SETTINGS,HMI_HOME)==HMI_SETTINGS);
    assert(hmi_page_next(HMI_CAL) == HMI_SETTINGS);
    assert(hmi_page_tap(HMI_HOME,120,300) == HMI_SETTINGS);
    assert(hmi_page_tap(HMI_HOME,120,276) == HMI_SETTINGS);
    assert(hmi_page_tap(HMI_HOME,120,275) == HMI_HOME);
    assert(hmi_page_tap(HMI_HOME,239,319) == HMI_DIAG);
    assert(hmi_page_tap(HMI_SETTINGS,10,37) == HMI_SETTINGS);
    assert(hmi_page_tap(HMI_SETTINGS,10,HMI_CAP_Y) == HMI_CAL);
    assert(hmi_page_tap(HMI_SETTINGS,235,HMI_CAP_END-1) == HMI_CAL);
    assert(hmi_page_tap(HMI_SETTINGS,236,75) == HMI_SETTINGS);
    assert(hmi_page_tap(HMI_SETTINGS,10,76) == HMI_SETTINGS);
    assert(hmi_page_tap(HMI_SETTINGS,10,HMI_CAP_END+2) == HMI_SETTINGS);
    assert(hmi_page_tap(HMI_CAL,10,300) == HMI_SETTINGS);
    assert(hmi_page_tap(HMI_HOME,240,300) == HMI_HOME);
    assert(hmi_page_tap(HMI_HOME,50,100) == HMI_HOME);
    assert(hmi_ui_can_edit(HMI_HOME,true,true));
    assert(!hmi_ui_can_edit(HMI_HOME,false,true));
    assert(!hmi_ui_can_edit(HMI_HOME,true,false));
    assert(!hmi_ui_can_edit(HMI_MEAS,true,true));
    HmiParameters p = HMI_PARAMETERS_INITIAL;
    p.selected[SUPPLY] = true;
    hmi_clear_selection(&p);
    assert(!p.selected[SUPPLY] && p.requested[SUPPLY] == 600);
    assert(hmi_est_width(8000,10000) == 5000);
    assert(hmi_est_width(20000,20000) == 2500);
    assert(hmi_est_width(10,5) == 10);
    assert(hmi_est_width(800000,3560) == 14000);
    assert(hmi_est_width(10,0) == 0);
}

int main(void)
{
    const int32_t request[3] = {20, 100, 600};
    uint8_t tx[HMI_TX_SIZE];
    const uint8_t expected[] = {20,0,0,100,0,0,88,2,0};
    hmi_encode_request(request, tx);
    assert(memcmp(tx, expected, sizeof expected) == 0);
    assert(hmi_crc8((const uint8_t *)"123456789", 9) == 0xF4);
    assert(tx[9] == 0xD0); /* independent fixture for default request */
    assert(hmi_elapsed(4, UINT32_MAX-4, 9));
    assert(!hmi_elapsed(3, UINT32_MAX-4, 9));
    assert(hmi_step(799999, 5, true, 10, 800000) == 799999);
    assert(hmi_step(11, 1, false, 10, 800000) == 11);
    assert(hmi_step(100, 2, true, 5, 20000) == 200);
    uint8_t a[10], b[19];
    make_frame(a, sizeof a); make_frame(b, sizeof b);
    HmiTelemetry t;
    assert(hmi_decode_telemetry(a, sizeof a, &t) && t.value[0] == 0x030201 && t.value[3] == 0);
    assert(hmi_decode_telemetry(b, sizeof b, &t) && t.value[5] == 0x121110);
    HmiFrameParser p = {0};
    /* A deliberately CRC-valid legacy prefix of an extended frame must not be emitted. */
    memcpy(b, a, sizeof a); b[18] = hmi_crc8(b, 18);
    for (uint8_t i = 0; i < 19; ++i) assert(!hmi_frame_byte(&p, b[i], i, &t));
    assert(!hmi_frame_idle(&p, 25, &t));
    assert(hmi_frame_idle(&p, 26, &t) && t.size == 19);
    for (uint8_t i = 0; i < 10; ++i) assert(!hmi_frame_byte(&p, a[i], 200+i, &t));
    assert(hmi_frame_idle(&p, 217, &t) && t.size == 10);
    a[0] ^= 1;
    for (uint8_t i = 0; i < 10; ++i) assert(!hmi_frame_byte(&p, a[i], 400+i, &t));
    assert(!hmi_frame_idle(&p, 417, &t)); a[0] ^= 1;
    for (uint8_t i = 0; i < 9; ++i) assert(!hmi_frame_byte(&p, a[i], 600+i, &t));
    assert(!hmi_frame_idle(&p, 617, &t));
    hmi_frame_loss(&p, 800);
    for (uint8_t i = 0; i < 10; ++i) assert(!hmi_frame_byte(&p, a[i], 801+i, &t));
    assert(!hmi_frame_idle(&p, 820, &t));
    for (uint8_t i = 0; i < 20; ++i) assert(!hmi_frame_byte(&p, 0, 1000+i, &t));
    assert(!hmi_frame_idle(&p, 1030, &t));
    for (uint8_t i = 0; i < 10; ++i) assert(!hmi_frame_byte(&p, a[i], UINT32_MAX-5+i, &t));
    assert(hmi_frame_idle(&p, 12, &t) && t.size == 10);
    HmiFormat f = {0};
    assert(!hmi_format_accept(&f, 10)); assert(hmi_format_accept(&f, 10));
    assert(!hmi_format_accept(&f, 19) && f.confirmed == 0);
    assert(hmi_format_accept(&f, 19));
    test_encoders();
    test_measurements();
    HmiMeasurements wire_m={0};
    HmiTelemetry wire_t={.size=126,.new_wire=true,.sender_boot=123,.local_boot=456};
    sw_put16(wire_t.payload+26,3u);
    sw_put16(wire_t.payload+28,2u);
    sw_put32(wire_t.payload+52,600123u);
    sw_put32(wire_t.payload+56,1234567u);
    hmi_measurements_accept(&wire_m,&wire_t);
    assert(wire_m.valid==1u&&wire_m.value[BUS]==600u&&wire_m.format.confirmed==126u);
    assert(sw_get32(wire_m.wire_payload+52)==600123u&&sw_get32(wire_m.wire_payload+56)==1234567u);
    assert(wire_m.sender_boot==123&&wire_m.local_boot==456);
    test_parameter_selection();
    {
        HmiDiagPeer peer={0};
        assert(!hmi_diag_peer_note(&peer,11)&&peer.changes==0);
        assert(!hmi_diag_peer_note(&peer,11)&&peer.changes==0);
        assert(hmi_diag_peer_note(&peer,22)&&peer.changes==1);
        assert(hmi_diag_peer_note(&peer,0)&&peer.changes==2);
        assert(!hmi_diag_peer_note(&peer,0));
        assert(!hmi_diag_invalid_pulse(0,0,0));
        assert(!hmi_diag_invalid_pulse(0,1,7));
        assert(hmi_diag_invalid_pulse(1,2,3));
        assert(!hmi_diag_invalid_pulse(2,2,3));
        assert(hmi_diag_invalid_pulse(2,3,4));
        assert(hmi_diag_invalid_pulse(UINT32_MAX,1,0));
        assert(!hmi_diag_fresh(false,5,0)&&hmi_diag_fresh(true,5,UINT32_MAX-2u));
        assert(!hmi_diag_fresh(true,3000,0));
        assert(hmi_diag_next(HD_MAIN)==HD_INFO&&hmi_diag_next(HD_INFO)==HD_STOP&&hmi_diag_next(HD_STOP)==HD_OVERVIEW&&hmi_diag_tab_hit(239,275)&&hmi_diag_tab_hit(0,0)&&!hmi_diag_tab_hit(0,276)&&!hmi_diag_tab_hit(240,10));
    }
    test_status_interface();
    test_link_recovery();
    test_stage4a_view();
    test_stage4a_refinements();
    test_touch_cal();
    test_cal_storage();
    test_digit_buttons();
    {
        HmiParameters cp=HMI_PARAMETERS_INITIAL; HmiKeypad ck;
        assert(cp.capacitance_uF==400&&hmi_keypad_open(&ck,&cp,HMI_CAP_CHANNEL,0));
        assert(!strcmp(ck.draft,"400"));
        for(const char *s="60000";*s;++s)hmi_keypad_input(&ck,(uint8_t)*s);
        assert(hmi_keypad_apply(&ck,&cp)&&cp.capacitance_uF==60000);
        assert(hmi_keypad_open(&ck,&cp,HMI_CAP_CHANNEL,0));
        for(const char *s="60001";*s;++s)hmi_keypad_input(&ck,(uint8_t)*s);
        assert(!hmi_keypad_apply(&ck,&cp)&&cp.capacitance_uF==60000);
        assert(hmi_keypad_open(&ck,&cp,HMI_CAP_CHANNEL,0));
        hmi_keypad_input(&ck,'0');assert(!hmi_keypad_apply(&ck,&cp));
        assert(hmi_keypad_open(&ck,&cp,HMI_CAP_CHANNEL,0));
        hmi_keypad_input(&ck,'1');assert(hmi_keypad_apply(&ck,&cp)&&cp.capacitance_uF==1);
        hmi_parameter_lock(&cp,true);assert(!hmi_keypad_open(&ck,&cp,HMI_CAP_CHANNEL,0));
    }
    test_keypad_and_lock();
    test_auto_units();
    test_encoder_rearm();
    test_ui_navigation();
    puts("HMI logic, encoder, parameter, measurement, USB/status, touch and UI navigation tests passed");
}


