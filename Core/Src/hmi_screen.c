/* Stage 3 row-based dashboard. RGB565 palette is intentionally provisional. */
#include "hmi_screen.h"
#include "hmi_telemetry_view.h"
#include "ILI9341_driver.h"
#include "fonts.h"
#include "stm32g4xx_ll_dma.h"
#include <string.h>

#define UI_COLS 21u
#define UI_ROWS 12u
#define UI_X 4u
#define UI_Y 6u
#define UI_PITCH 24u
#define UI_BG BLACK
#define UI_TITLE WHITE
#define UI_SETPOINT TURQUOISE
#define UI_MEASUREMENT GREEN
#define UI_WARN YELLOW
#define UI_MUTED 0x9cf3u
#define UI_INSTRUCTION 0x9cf3u
#define UI_DIAGNOSTIC 0x9cf3u
#define UI_RX_RECENT GREEN
#define UI_RX_STALE YELLOW
#define UI_TAB 0x2945u
#define UI_SET_BUTTON 0x2a2au /* blue-grey approved mock-up */
extern uint32_t e16_ui[12],e16_ui_id,e16_ui_ms;
extern uint32_t e17_ui[12],e17_ui_id,e17_ui_ms;
extern uint32_t e10_ui_state,e10_ui_raw[3],e10_ui_raw_valid;
extern uint32_t e11_ui_cap,e11_ui_generation,e11_ui_saved_mask,e11_ui_zero_mask,e11_ui_preview_mask,e11_ui_preview_id;
extern uint32_t e13_ui_count[2],e13_ui_err[2],e13_ui_confirm;
extern uint32_t e14_ui_extrap,e15_ui_arm_token,e15_ui_cal_open,e15_ui_current_ma,e15_ui_izero,e15_ui_ihigh,e15_ui_iref;
extern uint32_t e11_ui_scale_mask,e11_ui_scaled[2],e11_ui_ref,e11_ui_cal_raw[2],e11_ui_cal_result,e11_ui_slots,e11_ui_save_result,e11_ui_mask;
#define UI_ACTIVE_TAB 0x0473u
#define UI_KEY_ALT 0x18e3u
#define UI_KEY_CONFIRM 0x0473u

typedef struct {
    char text[UI_COLS + 1];
    uint16_t color;
    int8_t underline;
} UiRow;

static UiRow cache[UI_ROWS];
static uint16_t pending = 0x0fffu;
static uint8_t cursor;
static uint8_t previous_view = 0xffu;
static bool nav_changed;
static uint8_t nav_segment;
static HmiPage last_page;
static bool clear_pending;
static uint16_t clear_y;
static uint8_t key_segment;
static bool key_header_valid[3];
static HmiAckNotice ack_notice;
static bool home_ack_visible;
static bool settings_half; /* finish same cached label/color across two DMA strips */

static void put(UiRow *r, uint8_t col, const char *s)
{
    while (col < UI_COLS && *s) r->text[col++] = *s++;
}

static void right_value(UiRow *r, const char *label, uint32_t value,
                        uint8_t count, uint8_t fraction, const char *unit, bool valid, int8_t selected)
{
    char formatted[13];
    hmi_ui_number(formatted, value, count, fraction, valid, selected);
    uint8_t j = (uint8_t)strlen(formatted);
    put(r, 0, label);
    /* Leading padding must not erase a long label. Numeric right edge stays fixed. */
    uint8_t first=0;while(formatted[first]==' ')++first;
    put(r, (uint8_t)(18u-j+first), formatted+first);
    put(r, 19, unit);
}

static void requested(UiRow *r, const HmiParameters *p, uint8_t ch, uint32_t now)
{
    static const char *const labels[] = {"WIDTH", "FREQUENCY", "SUPPLY"};
    static const char *const units[] = {"ms", "Hz", "V"};
    static const uint8_t fractions[] = {3,2,0};
    HmiDisplayUnit u = ch == PERIOD ? hmi_width_unit(hmi_parameter_width_ms(p, now)) :
        (HmiDisplayUnit){hmi_parameter_digits(ch), fractions[ch], units[ch]};
    uint8_t frac = u.fraction;
    right_value(r, labels[ch], (uint32_t)p->requested[ch],
                u.count, frac, u.unit, true,
                hmi_parameter_active(p, ch, now) ? (int8_t)p->digit[ch] : -1);
    r->color = UI_SETPOINT;
    if (hmi_parameter_active(p, ch, now)) {
        uint8_t digit = p->digit[ch];
        r->underline = (int8_t)hmi_digit_column(digit, frac);
    }
}

static void measured(UiRow *r,const HmiMeasurements *m,const HmiLinkStatus *link,uint8_t id)
{
    static const char *const labels[]={"BUS","POWER","IPEAK","ENERGY","BRES","VCOL ON","VCOFF","VIN","IIN","VOUT","IOUT","WIDTH","FREQ"};
    HmiReading v=hmi_view_reading(m,link,id);
    const char *label=labels[id];
    char tagged[13];uint8_t n=(uint8_t)strlen(label);
    memcpy(tagged,label,n);
    /* The widest labels + tag still leave room for a right-aligned number.
     * Compact names only for explicitly marked simulated/estimated fields. */
    bool show_est=v.estimated&&id!=POWER&&id!=ENERGY;
    if(n>5u&&(v.sim||show_est))n=5u;
    if(v.sim||show_est){
        const char *tag=v.sim?(show_est?" S/E":" SIM"):" EST";
        strcpy(tagged+n,tag);label=tagged;
    }
    if(v.overrange){put(r,0,label);put(r,10,"OVERRANGE");r->color=UI_WARN;return;}
    right_value(r,label,v.value,v.unit.count,v.unit.fraction,v.unit.unit,v.valid,-1);
    r->color=!v.valid?UI_MUTED:v.sim?UI_WARN:UI_MEASUREMENT;
}
static void sample_age(UiRow *r,const HmiMeasurements *m,const HmiLinkStatus *l,
                       uint32_t now,bool supply)
{
    uint32_t age=0;bool valid=hmi_view_age(m,l,now,supply,&age);
    /* 0.1 s display granularity; no pulse-age timeout because 0.05 Hz is legal. */
    right_value(r,supply?"SUP AGE":"PULS AGE",age/100u,8,1,"s",valid,-1);
    r->color=UI_MUTED;
}
static void configured(UiRow *r,const HmiMeasurements *m,const HmiLinkStatus *l,uint8_t i)
{
    static const char *const labels[]={"CFG WIDTH","CFG FREQ","DEM SUP","CFG CAP"};
    uint32_t v=0;bool valid=hmi_view_config(m,l,i,&v);
    HmiDisplayUnit u=i==0?hmi_width_unit(hmi_width_ms(v)):i==1?(HmiDisplayUnit){5,2,"Hz"}:
        i==2?(HmiDisplayUnit){4,0,"V"}:(HmiDisplayUnit){5,0,"\xb5" "F"};
    if(valid&&v>(i==0?999999u:i==1?99999u:i==2?9999u:99999u)){
        put(r,0,labels[i]);put(r,10,"OVERRANGE");r->color=UI_WARN;return;
    }
    right_value(r,labels[i],v,u.count,u.fraction,u.unit,valid,-1);
    r->color=valid?UI_SETPOINT:UI_MUTED;
}
static void ack_row(UiRow *r,uint8_t ack)
{
    static const char *const names[]={"CFG: UNKNOWN","CFG: WAITING","CFG: PENDING","CFG: ACK","CFG: ACK LIMITED","CFG: REJECTED","CFG: MISMATCH"};
    put(r,0,names[ack]);r->color=ack==HA_CONFIGURED?UI_MEASUREMENT:ack==HA_UNKNOWN||ack==HA_WAIT?UI_MUTED:UI_WARN;
}
static void hex_field(UiRow *r,const char *label,uint16_t value,bool valid)
{
    char field[5];static const char hex[]="0123456789ABCDEF";
    for(uint8_t i=0;i<4u;++i)field[i]=hex[(value>>(12u-4u*i))&15u];
    field[4]=0;(void)hmi_ui_diag_field(r->text,label,valid?field:"--");
    put(r,19,"H");
}
static void version_field(UiRow *r,const char *label,const uint8_t v[3],bool valid)
{
    char field[13];uint8_t n=0;
    for(uint8_t i=0;i<3u;++i){
        char part[13];hmi_ui_number(part,v[i],3,0,true,-1);
        for(uint8_t j=0;j<3u;++j)if(part[j]!=' ')field[n++]=part[j];
        if(i!=2u)field[n++]='.';
    }
    field[n]=0;if(!hmi_ui_diag_field(r->text,label,valid?field:"--"))
        (void)hmi_ui_diag_field(r->text,label,"OVR");
}

static UiRow row_for(HmiPage page, uint8_t row, const HmiParameters *p,
    const HmiMeasurements *m, const HmiLinkStatus *link, HmiTouchView t, const HmiEncoderDiag *enc,const HmiLinkDiagnostics *diag,uint8_t diag_tab,uint8_t meas_tab,uint32_t request_id,uint32_t now)
{
    UiRow r = {.color = UI_TITLE, .underline = -1};
    memset(r.text, ' ', UI_COLS);
    r.text[UI_COLS] = '\0';
    if (row == 11) return r; /* navigation has its own colored segments */
    if (row == 10) {
        if (page == HMI_DIAG) {
            put(&r, 0, link->recovering ? "RX RECOVERING" : "RX");
            r.color = link->recent && !link->recovering ? UI_RX_RECENT : UI_RX_STALE;
        }
        return r;
    }
    if (page == HMI_UNLOCK) {
        if (row == 0) put(&r, 1, "UNLOCK PARAMETERS");
        if (row == 3) put(&r, 0, "Allow setpoint edits?");
        if (row == 5) { put(&r, 0, "Tap WIDTH to confirm"); r.color = UI_INSTRUCTION; }
        if (row == 6) { put(&r, 0, "Tap SUP to cancel"); r.color = UI_INSTRUCTION; }
        return r;
    }
    if(page==HMI_ARM_CONFIRM){
        if(row==0)put(&r,0,"CONFIRM OUTPUT ENABLE");
        if(row==1)put(&r,0,"HV OFF - BENCH TEST");
        if(row==3)put(&r,0,"Remove external volts");
        if(row==4)put(&r,0,"from LMP / MON_LMP");
        if(row==5)put(&r,0,"(COL) and disconnect");
        if(row==6)put(&r,0,"calibration source.");
        if(row==7)put(&r,0,"Restore lamp circuit.");
        if(row==9){put(&r,0,e15_ui_arm_token?"Ready - confirm below":"WAIT / CANCEL & RETRY");r.color=UI_WARN;}
        return r;
    }
    if (page == HMI_CAL) {
        (void)t;
        if(row==0)put(&r,0,e11_ui_mask==2u?"CURRENT CALIBRATION":"VOLT CAL (2-10 PT)");
        if(row==1){put(&r,0,e10_ui_state==1&&e15_ui_cal_open?"OUTPUT DISABLED":"WAIT / BACK & RETRY");r.color=UI_WARN;}
        if(row==2){put(&r,0,e11_ui_mask==5?"CHANNEL: BUS + COL":e11_ui_mask==1?"CHANNEL: BUS":e11_ui_mask==4?"CHANNEL: COL":"CHANNEL: CURRENT");r.color=UI_SETPOINT;}
        if(row==3){put(&r,0,"RESET + CAPTURE ZERO");r.color=UI_SETPOINT;}
        if(row==4){put(&r,0,e11_ui_mask==2u?"OPTIONAL GAIN (A)":"ADD REFERENCE (V)");r.color=UI_SETPOINT;}
        if(row==5&&e11_ui_mask==2u){put(&r,0,"Zero only: nominal");}
        else if(row==5)right_value(&r,"BUS LIN ERR",e13_ui_err[0],7,3,"V",(e11_ui_preview_mask&1u)!=0,-1);
        if(row==6&&e11_ui_mask==2u){put(&r,0,"Gain optional");}
        else if(row==6)right_value(&r,"COL LIN ERR",e13_ui_err[1],7,3,"V",(e11_ui_preview_mask&4u)!=0,-1);
        if(row==7){bool ready=(e11_ui_preview_mask&e11_ui_mask)==e11_ui_mask;
            put(&r,0,ready?(e13_ui_confirm==e11_ui_preview_id?"CONFIRM SAVE + RESET":"REVIEW / SAVE FIT"):"NEED VALID POINTS");r.color=ready?UI_SETPOINT:UI_MUTED;}
        if(row==8&&e11_ui_mask==2u){right_value(&r,"I ZERO",e11_ui_cal_raw[0],7,3,"cnt",(e11_ui_zero_mask&2u)!=0,-1);}
        else if(row==8){char msg[]="BUS 00/10 COL 00/10";msg[4]='0'+(char)(e13_ui_count[0]/10u);msg[5]='0'+(char)(e13_ui_count[0]%10u);msg[14]='0'+(char)(e13_ui_count[1]/10u);msg[15]='0'+(char)(e13_ui_count[1]%10u);put(&r,0,msg);}
        if(row==9){put(&r,0,e11_ui_save_result==2?"SAVE FAILED":e11_ui_save_result==3?"SAVING / RESTART":e11_ui_cal_result==3?"CAPTURING":e11_ui_cal_result==2?"CAPTURE REJECTED":e11_ui_cal_result==1?((e11_ui_ref==0&&(e11_ui_zero_mask&e11_ui_mask)==e11_ui_mask)?"ZERO CAPTURED":(e11_ui_preview_mask&e11_ui_mask)==e11_ui_mask?"REFERENCE CAPTURED":"REJECTED / RETRY"):"START WITH ZERO");r.color=UI_WARN;}
        return r;
    }
    if (row == 0) {
        if(page==HMI_DIAG){static const char *const dt[]={"E17 DIAG OVERVIEW","E17 UART ERRORS","E17 FRAME COUNTS","E17 MAIN COUNTS","E17 FIRMWARE / LINK"};put(&r,(uint8_t)((UI_COLS-strlen(dt[diag_tab]))/2u),dt[diag_tab]);return r;}
        if(page==HMI_MEAS){static const char *const mt[]={"E17 PULSE MEAS","E17 PULSE / TIMING","E17 SUPPLY MEAS","E17 MAIN CONFIG"};put(&r,(uint8_t)((UI_COLS-strlen(mt[meas_tab]))/2u),mt[meas_tab]);return r;}
        static const char *const titles[] = {"E17 MEASUREMENT","E17 MEASUREMENTS","E17 SETTINGS","E17 DIAGNOSTICS"};
        put(&r, (uint8_t)((UI_COLS-strlen(titles[page]))/2), titles[page]);
    } else if (page == HMI_HOME) {
        if(row==1){static const char *const states[]={"WAITING FOR MAIN","OUTPUT INHIBITED","OUTPUT ARMED","OUTPUT RUNNING","OUTPUT STOPPING","MAIN FAULT"};
            put(&r,0,e10_ui_state<6?states[e10_ui_state]:"UNKNOWN STATE");r.color=e10_ui_state==3?UI_MEASUREMENT:UI_WARN;}
        if (row >= 2 && row <= 4) requested(&r, p, (uint8_t)(4u-row), now);
        if(row>=6&&row<=8){
            static const char *const labels[]={"BUS RAW","I RAW","COL RAW"};
            if(row==6&&(e11_ui_scale_mask&1u))right_value(&r,(e14_ui_extrap&1u)?"BUS EST":"BUS",e11_ui_scaled[0],7,3,"V",e10_ui_raw_valid,-1);
            else if(row==7&&(e11_ui_saved_mask&2u))right_value(&r,"I",e15_ui_current_ma,7,3,"A",e10_ui_raw_valid,-1);
            else if(row==8&&(e11_ui_scale_mask&4u))right_value(&r,(e14_ui_extrap&4u)?"COL EST":"COL",e11_ui_scaled[1],7,3,"V",e10_ui_raw_valid,-1);
            else right_value(&r,labels[row-6],e10_ui_raw[row-6],7,3,"cnt",e10_ui_raw_valid,-1);
        }
        if (row == 9&&home_ack_visible) ack_row(&r,hmi_view_ack(m,link,p,request_id));
    } else if (page == HMI_MEAS) {
        static const char *const tabs[]={"Next: timing     1/4","Next: supply     2/4","Next: config     3/4","Next: pulse      4/4"};
        if(row==1){put(&r,0,tabs[meas_tab]);r.color=UI_SETPOINT;}
        else if(meas_tab==HV_PULSE){
            bool fresh=(uint32_t)(now-e16_ui_ms)<1000u&&hmi_view_fresh(m,link)&&e10_ui_state!=5;
            uint32_t f=fresh&&e16_ui_id?e16_ui[1]:0u;
            if(row==2){put(&r,0,"CAP LOSS ESTIMATE");r.color=UI_WARN;}
            if(row==3)right_value(&r,(f&32u)?"PRE EST":"BUS PRE",e16_ui[2],7,1,"V",f&1u,-1);
            if(row==4)right_value(&r,(f&64u)?"POST EST":"BUS POST",e16_ui[3],7,1,"V",f&2u,-1);
            if(row==5)right_value(&r,(f&128u)&&!(f&512u)?"IPEAK":"IPEAK EST",e16_ui[4],7,1,"A",f&4u,-1);
            if(row==6)right_value(&r,"CAP E EST",(e16_ui[5]+50u)/100u,8,1,"J",f&8u,-1);
            if(row==7)right_value(&r,"CAP P AVG",e17_ui[10],9,1,"W",fresh&&(uint32_t)(now-e17_ui_ms)<1000u&&(e17_ui[1]&16u),-1);
            if(row==8)right_value(&r,"LAMP E EST",(e17_ui[2]+50u)/100u,8,1,"J",fresh&&(uint32_t)(now-e17_ui_ms)<1000u&&e17_ui_id&&(e17_ui[1]&1u),-1);
            if(row==9){put(&r,0,(f&512u)?"SHORT: SAMPLED PEAK":!(e11_ui_saved_mask&1u)?"BUS CAL REQUIRED":(f&256u)?"BUS VOLTAGE ROSE":"EDGE SAMPLE EST");r.color=UI_WARN;}
        }else if(meas_tab==HV_TIMING){
            if(row>=2&&row<=4){static const uint8_t ids[]={HV_OFF,HV_WIDTH,HV_FREQ};measured(&r,m,link,ids[row-2u]);}
            if(row==5)sample_age(&r,m,link,now,false);
            if(row==7){put(&r,0,"PA11 edge timing");r.color=UI_WARN;}
            if(row==8){put(&r,0,"LOGIC-ONLY BENCH");r.color=UI_MUTED;}
        }else if(meas_tab==HV_SUPPLY){
            if(row>=2&&row<=5)measured(&r,m,link,(uint8_t)(HV_VIN+row-2u));
            if(row==6)sample_age(&r,m,link,now,true);
            if(row==8){put(&r,0,"SIM = synthetic");r.color=UI_WARN;}
        }else{
            if(row>=2&&row<=5)configured(&r,m,link,(uint8_t)(row-2u));
            if(row==6)ack_row(&r,hmi_view_ack(m,link,p,request_id));
            bool fresh=hmi_view_fresh(m,link);const uint8_t *q=m->wire_payload;
            if(row==7){
                const char *state="OUTPUT: UNKNOWN";
                if(fresh&&(q[23]&8u)){
                    if(q[22]==1)state="OUTPUT: DISABLED";
                    else if(q[22]==2)state="OUTPUT: ENABLED";
                    else if(q[22]==3)state="OUTPUT: INHIBITED";
                }
                put(&r,0,state);r.color=UI_MUTED;
            }
            if(row==8){hex_field(&r,"FAULT MASK",sw_get16(q+24),fresh&&(q[23]&16u));r.color=UI_MUTED;}
            if(row==9){
                if(fresh&&(q[23]&32u))(void)hmi_ui_diag_count(r.text,"DRIVE COUNT",sw_get32(q+48));
                else (void)hmi_ui_diag_field(r.text,"DRIVE COUNT","--");
                r.color=UI_MUTED;
            }
        }
    } else if (page == HMI_SETTINGS) {
        /* Button labels are zero-terminated, not padded row strings. */
        memset(r.text,0,sizeof r.text);
        if(row==1){
            put(&r,0,e10_ui_state==3||e10_ui_state==2?"DISARM OUTPUT":"ARM OUTPUT");
            r.color=e10_ui_state==3?UI_WARN:UI_TITLE;
        }else if(row==2){
            put(&r,0,p->locked?"UNLOCK PARAM":"LOCK PARAM");
            r.color=p->locked?UI_WARN:UI_TITLE;
        }else if(row==3){
            char field[13];hmi_ui_number(field,p->capacitance_uF,5,0,true,-1);
            const char *v=field;while(*v==' ')++v;
            put(&r,0,"CAPACITANCE: ");put(&r,13,v);
            put(&r,(uint8_t)(13u+strlen(v))," \xb5" "F");
            uint8_t state=hmi_cap_state(m,link,p,request_id);
            r.color=state==HCAP_ACCEPTED?UI_MEASUREMENT:state==HCAP_WAIT?UI_SETPOINT:UI_WARN;
        }else if(row==4){put(&r,0,"CALIBRATE V / I");r.color=UI_TITLE;}
        else if(row==5){put(&r,0,e11_ui_save_result==2?"SAVE CAP FAILED":e11_ui_save_result==3?"SAVING / RESTART":p->capacitance_uF==e11_ui_cap&&e11_ui_generation?"CAP SAVED":"SAVE CAP + RESTART");r.color=p->capacitance_uF==e11_ui_cap&&e11_ui_generation?UI_MEASUREMENT:UI_WARN;}
    } else if (page == HMI_DIAG) {
        r.color = UI_DIAGNOSTIC;
        static const char *const tabs[]={"Next: UART      1/5","Next: frames    2/5","Next: main      3/5","Next: info      4/5","Next: overview  5/5"};
        if(row==1){put(&r,0,tabs[diag_tab]);r.color=UI_SETPOINT;}
        if(diag_tab==HD_OVERVIEW){
            if(row==2)right_value(&r,"HMI uptime:",now/1000u,7,0,"s",true,-1);
            if(row==3)right_value(&r,"MAIN up:",m->sender_uptime/1000u,7,0,"s",link->recent&&m->format.confirmed==126u,-1);
            if(row==4)(void)hmi_ui_diag_count(r.text,"RX errors:",link->losses);
            if(row==5)(void)hmi_ui_diag_count(r.text,"RX timeout:",link->timeouts);
            if(row==6)(void)hmi_ui_diag_count(r.text,"Peer change:",diag->peer_changes);
            if(row==7)(void)hmi_ui_diag_count(r.text,"Invalid B/I:",diag->invalid_samples);
            if(row==8){(void)hmi_ui_diag_field(r.text,"ADC W/F/S:",enc->fresh?"OK":"STALE");if(!enc->fresh)r.color=UI_WARN;}
            if(row==9){
                for(uint8_t ch=0;ch<PARAMS;++ch){
                    char field[13];hmi_ui_number(field,enc->raw[ch],4,0,true,-1);
                    put(&r,ch*7u,field);r.text[ch*7u+4u]='/';r.text[ch*7u+5u]=(char)('0'+hmi_encoder_bin(enc->raw[ch]));
                }
                if(!enc->fresh)r.color=UI_WARN;
            }
        }else if(diag_tab==HD_UART){
            static const char *const names[]={"UART ORE:","UART FE:","UART NE:","UART PE:","RX DMA TE:","TX DMA TE:","Ring full:"};
            if(row>=2&&row<=8)(void)hmi_ui_diag_count(r.text,names[row-2u],diag->hw[row-2u]);
            if(row==9)(void)hmi_ui_diag_count(r.text,"Loss events:",diag->local[4]);
        }else if(diag_tab==HD_INFO){
            static const uint8_t version[]={HMI_FW_MAJOR,HMI_FW_MINOR,HMI_FW_PATCH};
            if(row==2)version_field(&r,"HMI FW:",version,true);
            if(row==3)version_field(&r,"MAIN FW:",diag->main_version,diag->main_valid);
            if(row==4)hex_field(&r,"HMI RESET:",diag->local_reset,true);
            if(row==5)hex_field(&r,"MAIN RESET:",diag->main_reset,diag->main_reset_valid);
            if(row==6)hex_field(&r,"MAIN CAPS:",diag->main_caps,diag->main_valid);
            if(row==7)right_value(&r,"TEL RATE:",diag->telemetry_rate,4,0,"Hz",true,-1);
            if(row==8)right_value(&r,"RX AGE:",(now-link->last_ms)/100u,4,1,"s",link->recent,-1);
        }else{
            static const char *const names[]={"Valid RX:","CRC errors:","Frame errors:","Type/len:","Loss events:","Seq gaps:","Dup/order:","Timeouts:"};
            if(row>=2&&row<=9){
                uint8_t i=row-2u;
                if(diag_tab==HD_MAIN&&!diag->main_valid)(void)hmi_ui_diag_field(r.text,names[i],"--");
                else (void)hmi_ui_diag_count(r.text,names[i],diag_tab==HD_MAIN?diag->main[i]:diag->local[i]);
            }
        }
    }
    return r;
}

/* One footer segment per foreground pass: no multi-tab blocking redraw. */
static bool draw_nav(HmiPage page, HmiTouchView t)
{
    static const char *const names[] = {"HOME","MEAS","SET","DIAG"};
    if (page == HMI_ARM_CONFIRM) {
        ILI9341_DrawCenteredD((uint16_t)(nav_segment*120u), HMI_NAV_Y, 120u,HMI_NAV_HEIGHT,nav_segment?"ARM OUTPUT":"KEEP OFF",UI_TITLE,nav_segment?UI_KEY_CONFIRM:UI_TAB);
        return ++nav_segment==2;
    }
    if (page == HMI_UNLOCK) {
        ILI9341_DrawCenteredD((uint16_t)(nav_segment*120u), HMI_NAV_Y, 120u,
            HMI_NAV_HEIGHT, nav_segment ? "UNLOCK" : "CANCEL", UI_TITLE,
            nav_segment ? UI_KEY_CONFIRM : UI_TAB);
        return ++nav_segment == 2;
    }
    if (page == HMI_CAL) {
        static const uint16_t xs[] = {0,60,180};
        static const uint16_t widths[] = {60,120,60};
        ILI9341_DrawCenteredD(xs[nav_segment], HMI_NAV_Y, widths[nav_segment],
            HMI_NAV_HEIGHT, nav_segment == 1 && !t.calibrating ? "BACK" : "", UI_TITLE, UI_BG);
        return ++nav_segment == 3;
    }
    ILI9341_DrawCenteredD((uint16_t)(nav_segment*60u), HMI_NAV_Y, 60u,
        HMI_NAV_HEIGHT, names[nav_segment], UI_TITLE,
        page == (HmiPage)nav_segment ? UI_ACTIVE_TAB : UI_TAB);
    return ++nav_segment == 4;
}

/* Full-width clear in DMA-buffer-sized strips on keypad entry/exit only.
 * The regular dashboard row spacing differs from keypad cells. */
static void clear_strip(void)
{
    uint16_t y = clear_y;
    if (y + CHARHEIGHT >= DISPHEIGHT) {
        y = DISPHEIGHT - CHARHEIGHT;
        clear_pending = false;
    } else clear_y += CHARHEIGHT;
    ILI9341_DrawCenteredD(0, y, DISPWIDTH, CHARHEIGHT, "", UI_BG, UI_BG);
}

static UiRow keypad_header(uint8_t row, const HmiKeypad *k)
{
    static const char *const titles[] = {"EDIT WIDTH (ms)","EDIT FREQUENCY (Hz)","EDIT SUPPLY (V)"};
    static const char *const ranges[] = {"","0.05 - 299.99 Hz","400 - 1000 V"};
    UiRow r = {.color = UI_TITLE, .underline = -1};
    memset(r.text, ' ', UI_COLS);
    r.text[UI_COLS] = '\0';
    uint8_t ch = k->channel < PARAMS ? k->channel : PERIOD;
    bool cap=k->channel==HMI_CAP_CHANNEL,ref=k->channel==HMI_VCAL_CHANNEL||k->channel==HMI_ICAL_CHANNEL;
    if (row == 0) put(&r, 0, ref?(k->channel==HMI_ICAL_CHANNEL?"REFERENCE (A)":"REFERENCE (V)"):cap?"EDIT CAP (" "\xb5" "F)" : ch == PERIOD && !k->width_ms ? "EDIT WIDTH (" HMI_US_UNIT ")" : titles[ch]);
    if (row == 1) {
        put(&r, 0, "NEW:");
        put(&r, 5, k->length ? k->draft : "_");
        r.color = UI_SETPOINT;
    }
    if (row == 2) {
        if(!k->error&&!cap&&!ref&&ch==PERIOD){
            HmiDisplayUnit u=hmi_width_unit(k->width_ms);
            right_value(&r,"MAX WIDTH",k->maximum,u.count,u.fraction,u.unit,true,-1);
        }else put(&r, 0, k->error ? "INVALID / RANGE" : ref?(k->channel==HMI_ICAL_CHANNEL?"1 - 660 A":"10 - 1000 V"):cap?"1 - 60000 " "\xb5" "F":ranges[ch]);
        r.color = k->error ? UI_WARN : UI_INSTRUCTION;
    }
    return r;
}

static bool draw_keypad(const HmiKeypad *k)
{
    static const char *const keys[] = {"7","8","9","4","5","6","1","2","3",".","0","DEL"};
    // Only the changing header is redrawn while entering digits.
    for (uint8_t row = 0; row < 3; ++row) {
        UiRow r = keypad_header(row,k);
        if (!key_header_valid[row] || cache[row].color != r.color ||
            memcmp(cache[row].text,r.text,UI_COLS)) {
            ILI9341_DrawStringD(UI_X, UI_Y+UI_PITCH*row, r.text, r.color, UI_BG);
            cache[row] = r;
            key_header_valid[row] = true;
            return false;
        }
    }
    if (key_segment < 12u) {
        uint8_t i = key_segment++;
        uint16_t colour = i == 9u && !hmi_keypad_fraction(k) ? UI_MUTED : UI_TITLE;
        ILI9341_DrawCenteredD((i%3u)*HMI_KEYPAD_KEY_W,
            HMI_KEYPAD_Y+(i/3u)*HMI_KEYPAD_KEY_H, HMI_KEYPAD_KEY_W,
            HMI_KEYPAD_KEY_H, keys[i], colour,
            ((i%3u+i/3u)&1u) ? UI_KEY_ALT : UI_TAB);
        return false;
    }
    if (key_segment < 14u) {
        bool apply = key_segment++ == 13u;
        ILI9341_DrawCenteredD(apply ? 120u : 0u,HMI_NAV_Y,120u,HMI_NAV_HEIGHT,
            apply ? "APPLY" : "CANCEL",UI_TITLE,apply ? UI_KEY_CONFIRM : UI_TAB);
        return false;
    }
    return true;
}

void hmi_screen_init(void)
{
    ILI9341_Init();
    ILI9341_FillScreen(UI_BG);
}

bool hmi_screen_service(HmiPage page, const HmiParameters *p,
    const HmiMeasurements *m, const HmiLinkStatus *link, HmiTouchView t, const HmiKeypad *keypad, const HmiEncoderDiag *enc,const HmiLinkDiagnostics *diag,uint8_t diag_tab,uint8_t meas_tab,uint32_t request_id,uint32_t now)
{
    home_ack_visible=hmi_ack_home_visible(&ack_notice,hmi_view_ack(m,link,p,request_id),request_id,m->sender_boot,now);
    /* A new page/target must be visible before input is accepted. */
    uint8_t key = (uint8_t)page;
    if (page == HMI_CAL) key = (uint8_t)(10u + (t.calibrating ? t.target : 3u));
    if (page == HMI_SETTINGS && p->locked) key = 20u;
    if(page==HMI_DIAG)key=(uint8_t)(30u+diag_tab);
    if(page==HMI_MEAS)key=(uint8_t)(40u+meas_tab);
    if (key != previous_view) {
        if (page == HMI_KEYPAD || last_page == HMI_KEYPAD ||
            (page!=last_page&&(page==HMI_SETTINGS||last_page==HMI_SETTINGS))) {
            clear_pending = true;
            clear_y = 0;
        }
        key_segment = 0;
        memset(key_header_valid, 0, sizeof key_header_valid);
        previous_view = key;
        pending = page==HMI_SETTINGS?0x083fu:0x0fffu;
        settings_half=false;
        cursor = 0;
        nav_changed = true;
        nav_segment = 0;
        last_page = page;
    }
    if (LL_DMA_IsEnabledChannel(DMA1, LL_DMA_CHANNEL_2))
        return !clear_pending && page != HMI_KEYPAD && pending == 0;
    if (clear_pending) { clear_strip(); return false; }
    if (page == HMI_KEYPAD) return draw_keypad(keypad);
    for (uint8_t n = 0; n < UI_ROWS; ++n) {
        uint8_t row = cursor;
        cursor = (uint8_t)((cursor+1u)%UI_ROWS);
        uint16_t bit = (uint16_t)(1u << row);
        if (row == 11) {
            if (nav_changed) {
                if (draw_nav(last_page, t)) {
                    nav_changed = false;
                    pending &= (uint16_t)~bit;
                } else {
                    cursor = row; // finish remaining segments on subsequent passes
                }
                break;
            }
            continue;
        }
        if(page==HMI_SETTINGS && row>=6u)continue;
        UiRow r = row_for(page,row,p,m,link,t,enc,diag,diag_tab,meas_tab,request_id,now);
        if(page==HMI_SETTINGS&&row>=1u&&row<=5u){
            /* Full-width button does not fit the row DMA buffer. Split into
             * two 19-row strips; no new pixel buffer or blocking multi-draw. */
            if(settings_half || (pending&bit) || cache[row].color!=r.color ||
                memcmp(cache[row].text,r.text,UI_COLS)){
                if(!settings_half)cache[row]=r;
                ILI9341_DrawCenteredSliceD(HMI_SET_X,HMI_CAL_BUTTON_Y+(row-1u)*HMI_SET_PITCH,
                    HMI_SET_WIDTH,HMI_SET_HEIGHT,settings_half?HMI_SET_HEIGHT/2u:0u,
                    HMI_SET_HEIGHT/2u,cache[row].text,cache[row].color,UI_SET_BUTTON);
                if(settings_half){settings_half=false;pending&=(uint16_t)~bit;}
                else {settings_half=true;cursor=row;}
                break;
            }
            continue;
        }
        if ((pending & bit) || cache[row].color != r.color ||
            cache[row].underline != r.underline || memcmp(cache[row].text,r.text,UI_COLS)) {
            uint16_t y = (uint16_t)(UI_Y+UI_PITCH*row);
            ILI9341_DrawStringD(UI_X,y,r.text,r.color,UI_BG);
            if (r.underline >= 0) drawTrace((uint16_t)(UI_X+CHARWIDTH*r.underline),y+CHARHEIGHT-1u,UI_TITLE);
            cache[row] = r;
            pending &= (uint16_t)~bit;
            break;
        }
    }
    return pending == 0;
}
