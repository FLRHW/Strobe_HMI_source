/* Exercise the actual HMI keypad renderer with a synchronous LCD test double. */
#include <assert.h>
#include <stdio.h>
#include "../Core/Src/hmi_screen.c"
E25Settings e25_saved,e25_wanted;
uint32_t e25_ui[12];
bool e25_pending,e25_rejected;
static bool limit_online;
bool e25_fresh(uint32_t now){(void)now;return limit_online;}
bool e25_editable(uint32_t now){return e25_fresh(now);}
bool e25_arm_ready(uint32_t now){return e25_fresh(now);}
uint32_t e37_blocker(uint32_t now){(void)now;return 0;}
uint32_t e16_ui[12],e16_ui_id,e16_ui_ms;
uint32_t e17_ui[12],e17_ui_id,e17_ui_ms;
uint32_t e18_ui_fault,e18_ui_pulses,e18_ui_age,e18_ui_saved_count[2],e18_ui_saved_max[2];
uint32_t e18_ui_saved_gen[2],e18_ui_draft_max[2],e18_ui_draft_id[2],e18_review_token;
uint32_t e18_ui_extra[12],e18_ui_extra_id,e18_ui_extra_ms,e10_ui_last_status;
uint8_t e18_focus,e18_ui_reports;
uint32_t e18_ui_current_draft;
uint32_t e10_ui_state,e10_ui_raw[3],e10_ui_raw_valid;
uint32_t e11_ui_cap,e11_ui_generation,e11_ui_saved_mask,e11_ui_zero_mask,e11_ui_preview_mask,e11_ui_preview_id;
uint32_t e13_ui_count[2],e13_ui_err[2],e13_ui_confirm;
uint32_t e14_ui_extrap,e15_ui_arm_token,e15_ui_cal_open,e15_ui_current_ma,e15_ui_izero,e15_ui_ihigh,e15_ui_iref;
uint32_t e11_ui_scale_mask,e11_ui_scaled[2],e11_ui_ref,e11_ui_cal_raw[2],e11_ui_cal_result,e11_ui_slots,e11_ui_save_result,e11_ui_mask;
bool e18_review_data_ready(void){return false;}
uint8_t hmi_encoder_bin(uint16_t adc){(void)adc;return 0;}
static unsigned draws,home_buttons,home_measured,diag_counter_color,diag_rx_color;
static uint8_t inspect;
static uint16_t highlighted;
void ILI9341_DrawStringD(uint16_t x,uint16_t y,const char *str,uint16_t colour,uint16_t bg){
    (void)bg;++draws;
    if(inspect==1&&x==UI_X){
        if(y==HMI_HOME_FIELD_Y+3*HMI_HOME_FIELD_PITCH&&strncmp(str,"BUS",3)==0)home_measured|=1u;
        if(y==HMI_HOME_FIELD_Y+4*HMI_HOME_FIELD_PITCH&&strncmp(str,"IPEAK",5)==0)home_measured|=2u;
    }
    if(inspect==2&&y==UI_Y+UI_PITCH){
        if(x==UI_X)diag_rx_color=colour;
        if(x==UI_X+CHARWIDTH*(HMI_DIAG_VALUE_END-3u))diag_counter_color=colour;
    }
}
void ILI9341_DrawCenteredD(uint16_t x,uint16_t y,uint16_t w,uint16_t h,const char *str,uint16_t colour,uint16_t bg){
    (void)str;(void)colour;
    assert((uint32_t)w*h<=DISPWIDTH*CHARHEIGHT);
    if(y>=HMI_KEYPAD_Y&&y<HMI_NAV_Y&&bg==UI_ACTIVE_TAB)
        highlighted=(y-HMI_KEYPAD_Y)/HMI_KEYPAD_KEY_H*3u+x/HMI_KEYPAD_KEY_W;
    ++draws;
}
void ILI9341_DrawCenteredSliceD(uint16_t x,uint16_t y,uint16_t w,uint16_t h,uint16_t offset,uint16_t rows,const char *str,uint16_t colour,uint16_t bg){
    (void)str;(void)colour;(void)bg;
    assert((uint32_t)w*rows<=DISPWIDTH*CHARHEIGHT&&offset+rows<=h);
    assert(x+w<=DISPWIDTH&&y+h<=DISPHEIGHT);
    if(inspect==1&&x==HMI_SET_X&&offset==0){
        for(unsigned i=0;i<3;i++)if(y==HMI_HOME_HIT_TOP+i*HMI_HOME_FIELD_PITCH&&h==HMI_HOME_HIT_HEIGHT)home_buttons|=1u<<i;
        if(y==HMI_HOME_LIMIT_Y&&h==HMI_HOME_ACTION_H)home_buttons|=8u;
        if(y==HMI_HOME_OUTPUT_Y&&h==HMI_HOME_ACTION_H)home_buttons|=16u;
    }
    ++draws;
}
void drawTrace(uint16_t x,uint16_t y,uint16_t colour){(void)x;(void)y;(void)colour;}
static void finish(const HmiKeypad *k){
    for(unsigned i=0;i<24;i++)if(draw_keypad(k))return;
    assert(!"keypad never ready");
}
static UiRow render(HmiPage page,uint8_t row,uint8_t tab,uint32_t now,bool online){
    HmiParameters p={0};HmiMeasurements m={0};m.format.confirmed=126;
    HmiLinkStatus l={.recent=online};HmiTouchView t={0};HmiEncoderDiag e={0};HmiLinkDiagnostics d={.main_caps=255};
    e10_ui_last_status=now;
    return row_for(page,row,&p,&m,&l,t,&e,&d,tab,tab,0,now);
}
static void finish_dashboard(HmiPage page){
    HmiParameters p=HMI_PARAMETERS_INITIAL;HmiMeasurements m={0};m.format.confirmed=126;
    HmiLinkStatus l={.recent=true};HmiTouchView t={0};HmiEncoderDiag e={0};HmiLinkDiagnostics d={.main_caps=255};
    e10_ui_last_status=1000;
    for(unsigned i=0;i<100;i++)if(hmi_screen_service(page,&p,&m,&l,t,0,&e,&d,HD_OVERVIEW,HV_PULSE,0,1000))return;
    assert(!"dashboard never ready");
}
static void measurement_regression(void){
    e10_ui_state=3;e18_ui_reports=7;
    e16_ui_id=10;e17_ui_id=9;e18_ui_extra_id=8;
    e16_ui_ms=e17_ui_ms=e18_ui_extra_ms=1000;
    e16_ui[1]=15;e17_ui[1]=1u|16u|128u;e18_ui_extra[0]=15u|(18u<<16);e18_ui_extra[8]=1;
    assert(render(HMI_MEAS,5,HV_PULSE,1200,true).color==GREEN);
    assert(strstr(render(HMI_MEAS,5,HV_PULSE,1200,true).text,"VCE ON")&&strstr(render(HMI_MEAS,5,HV_PULSE,1200,true).text,"1.8"));
    assert(render(HMI_MEAS,6,HV_PULSE,1200,true).color==GREEN);
    assert(render(HMI_MEAS,5,HV_ENERGY,1200,true).color==GREEN);
    assert(render(HMI_MEAS,7,HV_ENERGY,1200,true).color==GREEN);
    assert(render(HMI_MEAS,8,HV_ENERGY,1200,true).color==GREEN);
    assert(render(HMI_MEAS,5,HV_PULSE,2500,true).color==UI_MUTED);
    e10_ui_state=1;assert(render(HMI_MEAS,5,HV_PULSE,21000,true).color==GREEN);
    assert(render(HMI_MEAS,5,HV_PULSE,21000,false).color==UI_MUTED);
    e18_ui_extra[0]&=~8u;assert(render(HMI_MEAS,5,HV_PULSE,1200,true).color==UI_MUTED);
    e17_ui[1]&=~1u;assert(render(HMI_MEAS,5,HV_ENERGY,1200,true).color==UI_MUTED);
    e17_ui[1]&=~16u;assert(render(HMI_MEAS,7,HV_ENERGY,1200,true).color==UI_MUTED);
    e18_ui_reports=0;assert(render(HMI_MEAS,6,HV_PULSE,1200,true).color==UI_MUTED);
    UiRow cnt=render(HMI_MEAS,1,HV_PULSE,1200,true);
    assert(!memcmp(cnt.text+HMI_DIAG_VALUE_END-3,"1/3",3));
    cnt=render(HMI_DIAG,1,HD_OVERVIEW,1200,true);
    assert(!memcmp(cnt.text+HMI_DIAG_VALUE_END-3,"1/6",3));
    assert(HMI_HOME_FIELD_Y+4*HMI_HOME_FIELD_PITCH+CHARHEIGHT<=HMI_HOME_LIMIT_Y);
    HmiParameters p=HMI_PARAMETERS_INITIAL;HmiMeasurements m={0};HmiLinkStatus l={.recent=true};HmiTouchView t={0};HmiEncoderDiag e={0};
    HmiLinkDiagnostics d={.main_valid=true,.stop_reason=D_HEARTBEAT,.stop_ms=141000,.stop_pulses=9};
    m.format.confirmed=126;sw_put16(m.wire_payload+26,1u<<HV_WIDTH);sw_put32(m.wire_payload+96,107u);
    UiRow lastwidth=row_for(HMI_MEAS,7,&p,&m,&l,t,&e,&d,HD_STOP,HV_PULSE,0,1200);
    assert(lastwidth.color==UI_MEASUREMENT&&strstr(lastwidth.text,"107"));
    assert(row_for(HMI_MEAS,8,&p,&m,&l,t,&e,&d,HD_STOP,HV_PULSE,0,1200).color==UI_MUTED);
    l.recent=false;assert(row_for(HMI_MEAS,7,&p,&m,&l,t,&e,&d,HD_STOP,HV_PULSE,0,1200).color==UI_MUTED);
    l.recent=true;sw_put16(m.wire_payload+26,0);

    d.status_seen=true;d.status_stamp=1150;d.status_fault=7;d.status_uptime=970000;d.status_pulses=93;
    l.recent=false;
    UiRow fault_row=row_for(HMI_HOME,8,&p,&m,&l,t,&e,&d,HD_STOP,0,0,1200);
    assert(!memcmp(fault_row.text,"MAIN FAULT",10)&&fault_row.color==RED);
    fault_row=row_for(HMI_HOME,8,&p,&m,&l,t,&e,&d,HD_STOP,0,0,2300);
    assert(!memcmp(fault_row.text,"NO UART LINK",12));
    fault_row=row_for(HMI_DIAG,8,&p,&m,&l,t,&e,&d,HD_INFO,0,0,1200);
    assert(strchr(fault_row.text,'7')!=NULL);
    assert(row_for(HMI_DIAG,3,&p,&m,&l,t,&e,&d,HD_STOP,0,0,1200).color==UI_SETPOINT);
    assert(row_for(HMI_DIAG,8,&p,&m,&l,t,&e,&d,HD_STOP,0,0,1200).color==UI_SETPOINT);
    UiRow stop=row_for(HMI_DIAG,4,&p,&m,&l,t,&e,&d,HD_STOP,0,0,1200);
    assert(!memcmp(stop.text,"STOP:",5)&&!memcmp(stop.text+HMI_DIAG_VALUE_END-7,"TIMEOUT",7));
    UiRow recovery=row_for(HMI_DIAG,9,&p,&m,&l,t,&e,&d,HD_STOP,0,0,1200);
    assert(!memcmp(recovery.text,"Last rec:",9)&&!memcmp(recovery.text+HMI_DIAG_VALUE_END-4,"NONE",4));
    assert(render(HMI_SETTINGS,3,HD_STOP,1200,false).color==UI_MUTED);
    inspect=1;finish_dashboard(HMI_HOME);assert(home_buttons==31u&&home_measured==3u);
    inspect=2;finish_dashboard(HMI_DIAG);assert(diag_rx_color==UI_SETPOINT&&diag_counter_color==UI_SETPOINT);
    inspect=0;
    puts("Dashboard: independent report IDs, invalid flags, idle history, link loss, counter alignment and geometry PASS");
}
int main(void){
    measurement_regression();
    limit_online=false;
    assert(!strncmp(render(HMI_LIMITS,1,0,1200,true).text,"LIMIT DATA INVALID",18));
    assert(!strncmp(render(HMI_LIMITS,1,0,1200,false).text,"NO UART LINK",12));
    limit_online=true;e25_saved=(E25Settings){9999000,99990,3,0,0};e25_ui[3]=E25_SAVE;
    UiRow lim=render(HMI_LIMIT_SET,1,0,1200,true);
    assert(!strcmp(lim.text,"MAX ENERGY: 9999.0 J")&&lim.color==GREEN);
    lim=render(HMI_LIMIT_SET,3,0,1200,true);assert(!strcmp(lim.text,"MAX POWER: 9999.0 W"));
    e25_ui[5]=E23_ENERGY;assert(render(HMI_LIMIT_SET,1,0,1200,true).color==RED);
    e25_ui[5]=0;e25_saved.energy_mj=0;lim=render(HMI_LIMIT_SET,1,0,1200,true);assert(!strcmp(lim.text,"MAX ENERGY: OFF"));
    lim=render(HMI_LIMIT_SET,2,0,1200,true);assert(!strcmp(lim.text,"E REACTION: OFF")&&lim.color==UI_MUTED);
    assert(!hmi_reaction_enabled(e25_saved,0));
    e25_saved.energy_mj=100;assert(!strcmp(render(HMI_LIMIT_SET,2,0,1200,true).text,"E REACTION: DISARM"));
    e25_saved.power_dw=0;lim=render(HMI_LIMIT_SET,4,0,1200,true);assert(!strcmp(lim.text,"P REACTION: OFF")&&lim.color==UI_MUTED);
    assert(!hmi_reaction_enabled(e25_saved,1));e25_saved.power_dw=10;
    lim=render(HMI_LIMIT_REACTIONS,3,0,1200,true);assert(!strcmp(lim.text,"REACTION: OFF")&&lim.color==UI_MUTED);
    assert(!hmi_reaction_enabled(e25_saved,2));
    assert(!strcmp(render(HMI_LIMIT_SET,4,0,1200,true).text,"P REACTION: DISARM"));
    e25_saved.col_dv=200;e25_saved.blank_us=20;e25_saved.policy|=4;
    assert(!strcmp(render(HMI_LIMIT_REACTIONS,1,0,1200,true).text,"MAX VC ON: 20.0 V"));
    assert(!strcmp(render(HMI_LIMIT_REACTIONS,2,0,1200,true).text,"BLANKING: 20 " HMI_US_UNIT));
    assert(!strcmp(render(HMI_LIMIT_REACTIONS,3,0,1200,true).text,"REACTION: DISARM"));
    e25_saved.policy=e30_col_next(e25_saved.policy);
    assert(!strcmp(render(HMI_LIMIT_REACTIONS,3,0,1200,true).text,"REACTION: WARN"));
    e25_saved.policy=e30_col_next(e25_saved.policy);
    assert(!strcmp(render(HMI_LIMIT_REACTIONS,3,0,1200,true).text,"REACTION: LIMIT"));
    for(unsigned i=0;i<3;i++){
        uint32_t policy=e25_saved.policy;e25_saved.col_dv=0;
        lim=render(HMI_LIMIT_REACTIONS,3,0,1200,true);assert(!strcmp(lim.text,"REACTION: OFF")&&lim.color==UI_MUTED);
        assert(e25_saved.policy==policy&&!hmi_reaction_enabled(e25_saved,2));e25_saved.col_dv=200;
        assert(hmi_reaction_enabled(e25_saved,2)&&e25_saved.policy==policy);e25_saved.policy=e30_col_next(policy);
    }
    HmiKeypad ck;int32_t cv;
    assert(hmi_limit_keypad_open(&ck,HMI_COL_LIMIT_CHANNEL,200)&&hmi_keypad_value(&ck,&cv)&&cv==200);
    assert(hmi_limit_keypad_open(&ck,HMI_COL_BLANK_CHANNEL,200)&&hmi_keypad_value(&ck,&cv)&&cv==200);
    assert(!hmi_limit_keypad_open(&ck,HMI_COL_LIMIT_CHANNEL,201));
    assert(!hmi_limit_keypad_open(&ck,HMI_COL_BLANK_CHANNEL,201));
    const HmiPage sp[]={HMI_SETTINGS,HMI_LIMIT_SET,HMI_LIMIT_REACTIONS};
    for(unsigned i=0;i<3;++i){
        UiRow header=render(sp[i],0,0,1200,true);
        const char *title=i==1?"LIMIT SETTINGS":i==2?"COLLECTOR SETTINGS":"SETTINGS";
        assert(!memcmp(header.text+(UI_COLS-strlen(title))/2u,title,strlen(title))&&header.color==UI_TITLE);
        assert(hmi_set_next_page(sp[i])==sp[(i+1)%3]);
        assert(hmi_set_next_hit(sp[i],120,20)&&hmi_set_next_hit(sp[i],120,240)&&hmi_set_next_hit(sp[i],150,300));
        assert(!hmi_set_next_hit(sp[i],120,217)&&!hmi_set_next_hit(sp[i],210,300));
        assert(hmi_set_count(sp[i])==(i==2?3u:4u));
        inspect=2;diag_counter_color=0;finish_dashboard(sp[i]);assert(diag_counter_color==UI_SETPOINT);inspect=0;
    }
    e25_ui[3]=0;assert(!strcmp(render(HMI_LIMIT_SET,1,0,1200,true).text,"MAX ENERGY: ---"));
    e25_ui[3]=E25_SAVE;finish_dashboard(HMI_LIMITS);
    HmiKeypad lk;int32_t val;
    assert(hmi_limit_keypad_open(&lk,HMI_ENERGY_LIMIT_CHANNEL,99990)&&hmi_keypad_value(&lk,&val)&&val==99990);
    assert(hmi_limit_keypad_open(&lk,HMI_POWER_LIMIT_CHANNEL,0)&&hmi_keypad_value(&lk,&val)&&val==0);
    limit_online=false;assert(render(HMI_LIMIT_SET,1,0,1200,false).color==UI_MUTED);

    const unsigned max_widths[]={800000,500000,123456,999,10,1000};
    const char *const ranges[]={"10 " HMI_US_UNIT " - 800 ms","10 " HMI_US_UNIT " - 500 ms",
        "10 " HMI_US_UNIT " - 123.456 ms","10 " HMI_US_UNIT " - 999 " HMI_US_UNIT,
        "10 " HMI_US_UNIT " - 10 " HMI_US_UNIT,"10 " HMI_US_UNIT " - 1 ms"};
    for(unsigned i=0;i<6;++i)for(unsigned ms=0;ms<2;++ms){
        HmiKeypad k={.channel=PERIOD,.maximum=max_widths[i],.width_ms=ms};
        UiRow row=keypad_header(2,&k);
        assert(!memcmp(row.text,ranges[i],strlen(ranges[i])));
    }
    const uint8_t channels[]={PERIOD,FREQUENCY,SUPPLY,HMI_CAP_CHANNEL,HMI_VCAL_CHANNEL,HMI_ICAL_CHANNEL,HMI_ENERGY_LIMIT_CHANNEL,HMI_POWER_LIMIT_CHANNEL};
    for(unsigned i=0;i<sizeof channels/sizeof channels[0];i++){
        HmiKeypad k={.channel=channels[i],.focus=12,.draft="500",.length=3,.maximum=1000};
        key_segment=0;memset(key_header_valid,0,sizeof key_header_valid);
        highlighted=255;finish(&k);assert(highlighted==255);
        unsigned n=draws;assert(draw_keypad(&k)&&draws==n);
        k.focus=4;finish(&k);assert(highlighted==4);
        n=draws;assert(draw_keypad(&k)&&draws==n);
        k.focus=9;finish(&k);assert(highlighted==9);
        k.draft[0]='6';finish(&k);n=draws;assert(draw_keypad(&k)&&draws==n);
    }
    puts("Keypad renderer completes entry, focus changes and digit redraws");
}
