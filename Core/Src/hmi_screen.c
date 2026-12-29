/* Stage 3 row-based dashboard. RGB565 palette is intentionally provisional. */
#pragma GCC optimize ("Os")
#include "hmi_screen.h"
#include "e19_diag.h"
#include "hmi_telemetry_view.h"
#include "e25_hmi.h"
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
#define UI_MUTED 0xce79u
#define UI_INSTRUCTION UI_MUTED
#define UI_DIAGNOSTIC UI_MUTED
#define UI_RX_RECENT GREEN
#define UI_RX_STALE YELLOW
#define UI_TAB 0x2945u
#define UI_SET_BUTTON 0x2a2au /* blue-grey approved mock-up */
extern uint32_t e16_ui[12],e16_ui_id,e16_ui_ms;
extern uint32_t e17_ui[12],e17_ui_id,e17_ui_ms;
extern uint32_t e18_ui_fault,e18_ui_pulses,e18_ui_age,e18_ui_saved_count[2],e18_ui_saved_max[2];
extern uint32_t e18_ui_saved_gen[2],e18_ui_draft_max[2],e18_ui_draft_id[2],e18_review_token;
extern uint32_t e18_ui_extra[12],e18_ui_extra_id,e18_ui_extra_ms,e10_ui_last_status;
extern uint8_t e18_focus,e18_ui_reports;
extern bool e18_review_data_ready(void);
extern uint32_t e18_ui_current_draft;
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
    bool focused;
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
static uint8_t key_segment,key_focus_drawn=255;
static bool key_header_valid[3];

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

static void requested(UiRow *r, const HmiParameters *p, uint8_t ch, uint32_t now,uint8_t ack)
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
    r->color = ack==HA_UNKNOWN?UI_MUTED:ack==HA_CONFIGURED||(ack==HA_LIMITED&&ch!=PERIOD)?UI_MEASUREMENT:UI_WARN;
    if (hmi_parameter_active(p, ch, now)) {
        uint8_t digit = p->digit[ch];
        r->underline = (int8_t)hmi_digit_column(digit, frac);
    }
}

static void measured(UiRow *r,const HmiMeasurements *m,const HmiLinkStatus *link,uint8_t id)
{
    static const char *const labels[]={"BUS","POWER","IPEAK","ENERGY","BUS POST","VCOL ON","VCOL OFF","VIN","IIN","VOUT","IOUT","WIDTH","FREQ"};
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
    right_value(r,supply?"SUP AGE":"LAST PULSE",age/100u,8,1,"s",valid,-1);
    r->color=UI_MUTED;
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
    bool fresh=hmi_view_fresh(m,link)&&!hmi_elapsed(now,e10_ui_last_status,500u);
    bool status_fresh=diag->status_seen&&!hmi_elapsed(now,diag->status_stamp,1000u);
    bool main_fault=status_fresh&&diag->status_fault;
    bool usable=fresh&&e10_ui_state!=5, idle=e10_ui_state==1u;
    bool pulse=hmi_report_available(usable,e18_ui_reports&1u,now,e16_ui_ms,idle)&&e16_ui_id;
    uint32_t f=pulse?e16_ui[1]:0u;
    bool col=hmi_report_available(usable,e18_ui_reports&4u,now,e18_ui_extra_ms,idle)&&e18_ui_extra_id;
    bool lamp=hmi_report_available(usable,e18_ui_reports&2u,now,e17_ui_ms,idle)&&e17_ui_id;
    bool extra=hmi_report_available(usable,e18_ui_reports&4u,now,e18_ui_extra_ms,false)&&e18_ui_extra[8];
    bool est=hmi_report_available(usable,e18_ui_reports&2u,now,e17_ui_ms,false);
    uint8_t ack=hmi_view_ack(m,link,p,request_id);
    if(page==HMI_UNLOCK){
        if(row==0)put(&r,1,"UNLOCK PARAMETERS");
        if(row==3)put(&r,0,"Allow setpoint edits?");
        if(row==5)put(&r,0,"Tap WIDTH to confirm");
        if(row==6)put(&r,0,"Tap SUPPLY to cancel");
        return r;
    }
    if(page==HMI_ARM_CONFIRM){
        static const char *const lines[]={"Ensure the","calibration source","is disconnected and","the lamp circuit is","restored before","continuing."};
        if(row==0)put(&r,0,"CONFIRM OUTPUT ENABLE");
        if(row>=2&&row<=7)put(&r,0,lines[row-2]);
        if(row==9){put(&r,0,e15_ui_arm_token?"Ready - confirm below":"WAIT / CANCEL & RETRY");r.color=UI_WARN;}
        return r;
    }
    if(page==HMI_LIMITS){
        if(row==0)put(&r,4,"LIMIT STATUS");
        bool known=fresh&&e25_fresh(now);
        if(row==1){
            static const char *const why[]={"","NO UART LINK","PROTOCOL MISMATCH","MAIN FW UNKNOWN",
                "LIMIT DATA INVALID","LIMIT SAVE REJECTED","LIMIT SAVE PENDING","LIMIT DATA INVALID",
                "STORAGE FULL","LIMIT SYNC PENDING","CALIBRATION ACTIVE","COMMAND PENDING","SETTINGS PENDING",
                "ADC DATA NOT READY","CALIBRATION ACTIVE","LIMIT CAL INVALID","LIMIT SYNC PENDING",
                "CAP NOT SAVED","SETTINGS PENDING","VCOL CAL INVALID","MAIN CMD REJECTED"};
            uint32_t b=e37_blocker(now);
            if(!fresh||!known||b||p->locked||!(e25_ui[3]&E25_SAVE)){
                put(&r,0,b==2u?why[b]:!fresh?"NO UART LINK":b&&b<sizeof why/sizeof *why?why[b]:p->locked?"PARAMETERS LOCKED":"LIMIT DATA INVALID");r.color=RED;
            }
        }
        if(row>=2&&row<=9){
            uint8_t i=(row-2u)/2u,bit=(uint8_t)(i==3?E29_COL:1u<<i);
            static const char *const names[]={"MAX ENERGY","MAX POWER","NEXT E","MAX COL ON"};
            bool enabled=known&&(e25_enabled(e25_saved)&bit);
            if(!(row&1u))put(&r,0,names[i]);
            else{
                const char *label=!known?"---":!enabled?"OFF":
                    e25_ui[7]&bit?"INVALID MEASUREMENT":e25_ui[4]&bit?"ACTIVE":
                    (e25_ui[5]|e25_ui[8])&bit?"CLEARED / LATCHED":e25_ui[6]&bit?"NO VALUE":"CLEAR";
                /* Unknown after rearm may still have a historical latch; do
                   not claim it cleared without a replacement observation. */
                if(enabled&&((e25_ui[5]|e25_ui[8])&bit)&&(e25_ui[6]&bit)&&!(e25_ui[4]&bit)&&!(e25_ui[7]&bit))label="LATCHED / NO VALUE";
                if(known&&!enabled&&((e25_ui[5]|e25_ui[8])&bit))label="OFF / LATCHED";
                put(&r,0,label);
                r.color=!known?UI_MUTED:((e25_ui[4]|e25_ui[7])&bit)?RED:((e25_ui[5]|e25_ui[8])&bit)?YELLOW:(!enabled||e25_ui[6]&bit)?UI_MUTED:GREEN;
            }
        }
        if(row==10&&main_fault)right_value(&r,"MAIN FAULT:",diag->status_fault,5,0,"",status_fresh,-1);
        if(row==10&&e25_rejected&&!main_fault){put(&r,0,"LIMIT SAVE REJECTED");r.color=RED;}
        return r;
    }
    if(page==HMI_TOUCH_CAL){
        if(row==0)put(&r,2,"TOUCH CALIBRATION");
        if(t.calibrating){
            if(t.target<2&&row==1)put(&r,t.target?19:1,"+");
            if(t.target==2&&row==9)put(&r,19,"+");
            if(row==4)put(&r,0,"TAP + THEN RELEASE");
        }else if(row==4){put(&r,0,t.result==1?(t.saved?"TOUCH CAL SAVED":"CAL NOT SAVED"):"TOUCH CAL FAILED");r.color=t.result==1&&t.saved?GREEN:YELLOW;}
        if(row==7)put(&r,0,t.calibrating?"HOLD 3s TO CANCEL":"Tap SUPPLY to return");
        return r;
    }
    if(page==HMI_CAL||page==HMI_VCAL||page==HMI_ICAL){
        bool current=page==HMI_ICAL;
        if(row==0)put(&r,0,page==HMI_CAL?"V/I CALIBRATION":current?"CURRENT CALIBRATION":"VOLT CAL (2-10 PT)");
        if(row>=1&&row<= (page==HMI_VCAL?3u:2u)){
            memset(r.text,0,sizeof r.text);r.color=UI_SETPOINT;r.focused=e18_focus==row-1;
            if(page==HMI_CAL){put(&r,0,row==1?"VOLTAGE":"CURRENT");return r;}
            unsigned idx=row-1;
            if(!current&&idx==0){put(&r,0,e11_ui_mask==5?"CHANNEL: BUS + COL":e11_ui_mask==1?"CHANNEL: BUS":"CHANNEL: COL");return r;}
            if(!current)--idx;
            if(idx==0){
                put(&r,0,"ADD REFERENCE");
                if(!current){
                    uint32_t n0=(e11_ui_zero_mask&1u)?e13_ui_count[0]:0,n1=(e11_ui_zero_mask&4u)?e13_ui_count[1]:0;
                    if(e11_ui_mask==5&&n0!=n1){
                        char count[]="B00 C00";count[1]='0'+n0/10;count[2]='0'+n0%10;count[5]='0'+n1/10;count[6]='0'+n1%10;put(&r,14,count);
                    }else{uint32_t n=e11_ui_mask==4?n1:n0;char count[]="00/10";count[0]='0'+n/10;count[1]='0'+n%10;put(&r,14,count);}
                }
            }else{
                put(&r,0,"REVIEW / SAVE FIT");
                r.color=fresh&&((e11_ui_preview_mask&e11_ui_mask)==e11_ui_mask||(e11_ui_saved_mask&e11_ui_mask))?GREEN:UI_MUTED;
            }
        }
        if(row==8&&page!=HMI_CAL){
            put(&r,0,!fresh||!e15_ui_cal_open?"WAIT / BACK & RETRY":e11_ui_save_result==2?"SAVE FAILED":e11_ui_save_result==3?"SAVING / RESTART":e11_ui_cal_result==3?"CAPTURING":e11_ui_cal_result==2?"CAPTURE REJECTED":e11_ui_cal_result==1?(e11_ui_ref?((e11_ui_preview_mask&e11_ui_mask)==e11_ui_mask?"REFERENCE CAPTURED":"CAPTURE REJECTED"):((e11_ui_zero_mask&e11_ui_mask)==e11_ui_mask?"ZERO CAPTURED":"CAPTURE REJECTED")):"ZERO FIRST");
            r.color=UI_WARN;
        }
        return r;
    }
    if(page==HMI_REVIEW){
        if(row==0)put(&r,1,e18_review_token?"REVIEW CALIBRATION":"STORED CALIBRATION");
        unsigned mask=e11_ui_mask;
        if(mask==2){
            if(row==2)right_value(&r,"CURRENT POINTS",e18_review_token?(e18_ui_current_draft?2:1):(e15_ui_iref?2:1),2,0,"",fresh,-1);
            if(row==3)right_value(&r,"CURRENT MAX",e18_review_token?e18_ui_current_draft/100u:e15_ui_iref/100u,6,1,"A",fresh,-1);
        }else for(unsigned i=0;i<2;++i){
            if(!(mask&(1u<<(2*i))))continue;
            unsigned base=(mask==5&&i)?4:2;
            bool ok=fresh&&(e18_review_token?e18_ui_draft_id[i]==e18_review_token:e18_ui_saved_gen[i]==e11_ui_generation&&(e11_ui_saved_mask&(1u<<(2*i))));
            if(row==base)right_value(&r,i?"COL POINTS":"BUS POINTS",e18_review_token?e13_ui_count[i]:e18_ui_saved_count[i],2,0,"",ok,-1);
            if(row==base+1)right_value(&r,i?"COL MAX":"BUS MAX",(e18_review_token?e18_ui_draft_max[i]:e18_ui_saved_max[i])/100u,6,1,"V",ok,-1);
        }
        if(row==8&&e18_review_token)put(&r,0,e18_review_data_ready()?"Save and reset Main?":"WAIT FOR POINT DATA");
        return r;
    }
    if(row==0){
        static const char *const dt[]={"DIAG OVERVIEW","HMI UART ERRORS","HMI FRAME COUNTS","MAIN LINK COUNTS","FIRMWARE / LINK","LAST DISARM"};
        static const char *const mt[]={"PULSE MEASUREMENTS","ENERGY ESTIMATES","SUPPLY MEASUREMENTS"};
        const char *title=page==HMI_DIAG?dt[diag_tab]:page==HMI_MEAS?mt[meas_tab]:page==HMI_HOME?"1 kV STROBE":page==HMI_LIMIT_SET?"LIMIT SETTINGS":page==HMI_LIMIT_REACTIONS?"COLLECTOR SETTINGS":"SETTINGS";
        put(&r,(UI_COLS-strlen(title))/2u,title);return r;
    }
    if(page==HMI_HOME){
        if(row>=2&&row<=4){
            uint8_t ch=4u-row,a=ack;uint32_t v=0;
            if(fresh&&m->local_boot&&sw_get32(m->wire_payload)==m->local_boot&&sw_get32(m->wire_payload+8)&&hmi_view_config(m,link,ch,&v))
                a=v==(uint32_t)p->requested[ch]?HA_CONFIGURED:HA_PENDING;
            requested(&r,p,ch,now,a);if(p->locked)r.color=UI_MUTED;
        }
        if(row==6){HmiReading v=hmi_view_reading(m,link,BUS);right_value(&r,"BUS",(v.value+50u)/100u,6,1,"V",v.valid&&fresh,-1);r.color=v.valid&&fresh?GREEN:UI_MUTED;}
        if(row==7){right_value(&r,"IPEAK",e16_ui[4],7,1,"A",f&4u,-1);r.color=f&4u?GREEN:UI_MUTED;}
        if(row==8||row==9){
            memset(r.text,0,sizeof r.text);
            if(row==8){
                bool known=e25_fresh(now),alarm=known&&((e25_ui[4]|e25_ui[5]|e25_ui[7]|e25_ui[8])!=0);
                bool invalid=known&&!(e25_ui[3]&E25_SAVE);
                uint32_t blocker=e37_blocker(now);bool blocked=blocker!=0;
                put(&r,0,main_fault?"MAIN FAULT":blocker==2u?"LIMIT STATUS":!fresh?"NO UART LINK":alarm?"LIMIT WARNING":invalid?"LIMIT DATA INVALID":blocked?"LIMIT STATUS":known&&!e25_ui[6]?"LIMITS OK":"LIMIT STATUS");
                r.color=!fresh||main_fault||alarm||invalid||blocked?RED:known&&!e25_ui[6]?GREEN:UI_MUTED;
            }
            else {put(&r,0,e10_ui_state>=2&&e10_ui_state<=4?"DISABLE OUTPUT":"ENABLE OUTPUT");r.color=!fresh||main_fault?UI_MUTED:e10_ui_state>=2&&e10_ui_state<=4?YELLOW:e25_arm_ready(now)?WHITE:UI_MUTED;}
        }
    }else if(page==HMI_MEAS){
        if(row==1){char count[]="1/3";count[0]='1'+meas_tab;put(&r,HMI_DIAG_VALUE_END-3u,count);r.color=UI_SETPOINT;}
        else if(meas_tab==HV_SUPPLY){
            if(row>=2&&row<=5)measured(&r,m,link,HV_VIN+row-2);
            if(row==10)sample_age(&r,m,link,now,true);
        }else{
            bool valid=false;r.color=GREEN;
            if(row==2||row==3){valid=(f&(row==2?1u:2u))!=0;right_value(&r,row==2?"BUS PRE":"BUS POST",e16_ui[row],7,1,"V",valid,-1);}
            else if(meas_tab==HV_PULSE){
                if(row==4){valid=f&4u;right_value(&r,"IPEAK",e16_ui[4],7,1,"A",valid,-1);}
                if(row==5||row==6){valid=col&&(e18_ui_extra[0]&(row==5?8u:4u));right_value(&r,row==5?"VCE ON":"VCOL OFF",row==5?e18_ui_extra[0]>>16:e18_ui_extra[3],7,1,"V",valid,-1);}
                if(row==7||row==8){measured(&r,m,link,row==7?HV_WIDTH:HV_FREQ);return r;}
                if(row==10){valid=pulse&&e18_ui_age<0x80000000u;right_value(&r,"LAST PULSE",(e18_ui_age+now-e16_ui_ms)/100u,8,1,"s",valid,-1);r.color=UI_MUTED;return r;}
            }else{
                if(row==4){valid=f&8u;right_value(&r,"CAP " FONT_DELTA "E",(e16_ui[5]+50u)/100u,8,1,"J",valid,-1);}
                if(row==5){valid=lamp&&(e17_ui[1]&1u);right_value(&r,"LAMP E",(e17_ui[2]+50u)/100u,8,1,"J",valid,-1);}
                if(row==6){valid=est&&(e17_ui[1]&128u);right_value(&r,"NEXT E",(e17_ui[11]+50u)/100u,8,1,"J",valid,-1);}
                if(row==7||row==8){
                    valid=row==7?est&&(e17_ui[1]&16u):extra&&(e18_ui_extra[0]&1u);
                    uint32_t dw=row==7?e17_ui[10]:e18_ui_extra[1];bool kw=dw>=1000000u;
                    right_value(&r,row==7?"CAP POWER":"LAMP POWER",kw?dw/1000u:dw,7,1,kw?"kW":"W",valid,-1);
                }
                if(row==10){right_value(&r,"AVG WINDOW",e17_ui[7]/50000u,4,1,"s",est&&e17_ui[7],-1);r.color=UI_MUTED;return r;}
            }
            if(!valid)r.color=UI_MUTED;
        }
    }else if(page==HMI_SETTINGS||page==HMI_LIMIT_SET||page==HMI_LIMIT_REACTIONS){
        if(page==HMI_LIMIT_REACTIONS){
            memset(r.text,0,sizeof r.text);r.focused=e18_focus==row-1u;
            E25Settings x=e25_pending?e25_wanted:e25_saved;
            bool known=e25_fresh(now)&&(diag->main_caps&128u),editable=e25_editable(now)&&!p->locked;
            if(row>=1&&row<=3){
                const char *name=row==1?"MAX VC ON: ":row==2?"BLANKING: ":"REACTION: ";
                put(&r,0,name);uint8_t col=(uint8_t)strlen(name);
                if(!known&&!e25_pending)put(&r,col,"---");
                else if(row==3)put(&r,col,!hmi_reaction_enabled(x,2u)?"OFF":x.policy&4u?"DISARM":x.policy&E30_COL_WARN?"WARN":"LIMIT");
                else if(row==1&&!x.col_dv)put(&r,col,"OFF");
                else{
                    char field[13];hmi_ui_number(field,row==1?x.col_dv:x.blank_us,row==1?5:6,row==1?1:0,true,-1);
                    const char *q=field;while(*q==' ')++q;put(&r,col,q);put(&r,col+strlen(q),row==1?" V":" " HMI_US_UNIT);
                }
                bool alert=known&&((e25_ui[4]|e25_ui[5]|e25_ui[7]|e25_ui[8])&E29_COL);
                bool off=row==3&&!hmi_reaction_enabled(x,2u);
                r.color=off?UI_MUTED:alert?RED:!known||p->locked?UI_MUTED:e25_pending?YELLOW:!editable?UI_MUTED:
                    !(e25_ui[3]&E25_SAVE)||e25_rejected?YELLOW:GREEN;
            }
            return r;
        }
        memset(r.text,0,sizeof r.text);
        if(page==HMI_LIMIT_SET){
            r.focused=e18_focus==row-1u;
            E25Settings x=e25_pending?e25_wanted:e25_saved;
            bool known=e25_fresh(now),editable=e25_editable(now)&&!p->locked;
            if(row>=1&&row<=4){
                bool power=row>=3u;uint32_t v=power?x.power_dw:x.energy_mj/100u;
                const char *name=power?"MAX POWER: ":"MAX ENERGY: ";
                if(!(row&1u)){put(&r,0,power?"P REACTION: ":"E REACTION: ");put(&r,12,
                    (!known||!(e25_ui[3]&E25_SAVE))&&!e25_pending?"---":!hmi_reaction_enabled(x,power?1u:0u)?"OFF":x.policy&(power?2u:1u)?"DISARM":"WARN");}
                else{
                    put(&r,0,name);uint8_t col=(uint8_t)strlen(name);
                    if((!known||!(e25_ui[3]&E25_SAVE))&&!e25_pending)put(&r,col,"---");
                    else if(!v)put(&r,col,"OFF");
                    else {char field[13];hmi_ui_number(field,v,5,1,true,-1);const char *q=field;while(*q==' ')++q;
                        put(&r,col,q);put(&r,col+strlen(q),power?" W":" J");}
                }
                uint8_t bit=power?E23_POWER:E25_ENERGY_MASK;
                bool alert=known&&((e25_ui[4]|e25_ui[5]|e25_ui[7]|e25_ui[8])&bit);
                bool off=!(row&1u)&&!hmi_reaction_enabled(x,power?1u:0u);
                r.color=off?UI_MUTED:alert?RED:!known||p->locked?UI_MUTED:e25_pending?YELLOW:!editable?UI_MUTED:
                    !(e25_ui[3]&E25_SAVE)||e25_rejected?YELLOW:GREEN;
            }
            return r;
        }
        r.focused=e18_focus==row-1;
        if(row==1){put(&r,0,p->locked?"UNLOCK PARAM":"LOCK PARAM");r.color=p->locked?YELLOW:GREEN;}
        else if(row==2){
            char field[13];hmi_ui_number(field,p->capacitance_uF,5,0,true,-1);
            const char *v=field;while(*v==' ')++v;
            put(&r,0,"CAPACITANCE: ");put(&r,13,v);put(&r,13+strlen(v)," \xb5" "F");
            uint32_t cap=0;
            bool accepted=fresh&&m->local_boot&&sw_get32(m->wire_payload)==m->local_boot&&sw_get32(m->wire_payload+8)&&hmi_view_config(m,link,3u,&cap)&&cap==p->capacitance_uF&&e11_ui_cap==cap;
            r.color=!fresh||!diag->cap_editable||e10_ui_state!=1?UI_MUTED:accepted?GREEN:YELLOW;
        }else if(row==3){put(&r,0,"CALIBRATE V / I");r.color=!fresh||!diag->cap_editable||e10_ui_state!=1||p->locked?UI_MUTED:(e11_ui_saved_mask&7)==7?GREEN:YELLOW;}
        else if(row==4){put(&r,0,"CALIBRATE TOUCH");r.color=t.saved?GREEN:WHITE;}
    } else if (page == HMI_DIAG) {
        r.color = UI_DIAGNOSTIC;
        if(row==1){char count[]="1/6";count[0]='1'+diag_tab;put(&r,HMI_DIAG_VALUE_END-3u,count);if(!link->recent)put(&r,0,"RX LOST");r.color=link->recent?UI_SETPOINT:YELLOW;}
        if(diag_tab==HD_OVERVIEW){
            if(row==2)right_value(&r,"HMI uptime:",now/1000u,7,0,"s",true,-1);
            if(row==3)right_value(&r,"MAIN up:",diag->status_uptime/1000u,7,0,"s",status_fresh,-1);
            if(row==4)(void)hmi_ui_diag_count(r.text,"RX errors:",link->losses);
            if(row==5)(void)hmi_ui_diag_count(r.text,"RX timeout:",link->timeouts);
            if(row==6)(void)hmi_ui_diag_count(r.text,"Sessions:",diag->peer_changes);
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
            if(row==9)(void)hmi_ui_diag_count(r.text,"RX DMA seq:",diag->dma_both+diag->dma_phase+diag->dma_snapshot);
            if(row==10)(void)hmi_ui_diag_count(r.text,"RX empty IRQ:",diag->dma_empty);
            
        }else if(diag_tab==HD_INFO){
            static const uint8_t version[]={HMI_FW_MAJOR,HMI_FW_MINOR,HMI_FW_PATCH};
            if(row==2)version_field(&r,"HMI FW:",version,true);
            if(row==3)version_field(&r,"MAIN FW:",diag->main_version,diag->main_valid);
            if(row==4)hex_field(&r,"HMI RESET:",diag->local_reset,true);
            if(row==5)hex_field(&r,"MAIN RESET:",diag->main_reset,diag->main_valid);
            if(row==6)hex_field(&r,"MAIN CAPS:",diag->main_caps,diag->main_valid);
            if(row==7)right_value(&r,"TEL RATE:",diag->telemetry_rate,4,0,"Hz",true,-1);
            if(row==8)right_value(&r,"FAULT CODE:",diag->status_fault,5,0,"",status_fresh,-1);
            if(row==9){if(status_fresh)(void)hmi_ui_diag_count(r.text,"PULSE COUNT:",diag->status_pulses);else (void)hmi_ui_diag_field(r.text,"PULSE COUNT:","--");}
            if(row==10)right_value(&r,"RX AGE:",(now-link->last_ms)/100u,6,1,"s",link->recent,-1);
        }else if(diag_tab==HD_STOP){
            static const char *const reasons[]={"NONE","SESSION","FRAME","SEQ","UART","TIMEOUT","COMMAND","CAL","FAULT","LIMIT"};
            if(row==3){put(&r,0,"MAIN");r.color=UI_SETPOINT;}
            if(row==4)(void)hmi_ui_diag_field(r.text,"STOP:",diag->main_valid&&diag->stop_reason<10u?reasons[diag->stop_reason]:"--");
            if(row==5)right_value(&r,"Uptime:",diag->stop_ms/1000u,7,0,"s",diag->main_valid&&diag->stop_reason,-1);
            if(row==6){if(diag->main_valid&&diag->stop_reason)(void)hmi_ui_diag_count(r.text,"Pulse count:",diag->stop_pulses);else (void)hmi_ui_diag_field(r.text,"Pulse count:","--");}
            if(row==8){put(&r,0,"HMI");r.color=UI_SETPOINT;}
            if(row==9)(void)hmi_ui_diag_field(r.text,"Last rec:",diag->hmi_reason<10u?reasons[diag->hmi_reason]:"--");
        }else{
            static const char *const hn[]={"HMI RX OK:","HMI CRC:","HMI frame:","HMI type/len:","HMI losses:","HMI seq gaps:","HMI dup/order:","HMI timeout:"};
            static const char *const mn[]={"MAIN RX OK:","MAIN CRC:","MAIN frame:","MAIN type/len:","MAIN losses:","MAIN seq gaps:","MAIN dup/order:","MAIN timeout:"};
            const char *const *names=diag_tab==HD_MAIN?mn:hn;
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
    if(page==HMI_TOUCH_CAL&&t.calibrating){ILI9341_DrawCenteredSliceD(0,HMI_NAV_Y,240u,HMI_NAV_HEIGHT,nav_segment*22u,22u,"",UI_BG,UI_BG);return ++nav_segment==2;}
    static const char *const names[] = {"HOME","MEAS","SET","DIAG"};
    if (page == HMI_ARM_CONFIRM) {
        ILI9341_DrawCenteredD((uint16_t)(nav_segment*120u), HMI_NAV_Y, 120u,HMI_NAV_HEIGHT,nav_segment?"ENABLE":"KEEP OFF",UI_TITLE,nav_segment?UI_KEY_CONFIRM:UI_TAB);
        return ++nav_segment==2;
    }
    if (page == HMI_UNLOCK) {
        ILI9341_DrawCenteredD((uint16_t)(nav_segment*120u), HMI_NAV_Y, 120u,
            HMI_NAV_HEIGHT, nav_segment ? "UNLOCK" : "CANCEL", UI_TITLE,
            nav_segment ? UI_KEY_CONFIRM : UI_TAB);
        return ++nav_segment == 2;
    }
    if(page==HMI_REVIEW&&e18_review_token){
        ILI9341_DrawCenteredD(nav_segment*120u,HMI_NAV_Y,120u,HMI_NAV_HEIGHT,nav_segment?"SAVE+RESET":"BACK",WHITE,nav_segment?UI_KEY_CONFIRM:UI_TAB);
        return ++nav_segment==2;
    }
    if(page==HMI_LIMITS){
        ILI9341_DrawCenteredD(nav_segment*120u,HMI_NAV_Y,120u,HMI_NAV_HEIGHT,nav_segment?"ACK CLEAR":"BACK",WHITE,nav_segment?UI_KEY_CONFIRM:UI_TAB);
        return ++nav_segment==2;
    }
    if(page==HMI_LIMIT_SET||page==HMI_LIMIT_REACTIONS)page=HMI_SETTINGS;
    if(page>=HMI_CAL){
        ILI9341_DrawCenteredSliceD(0,HMI_NAV_Y,240u,HMI_NAV_HEIGHT,nav_segment*22u,22u,"BACK",WHITE,UI_KEY_CONFIRM);
        return ++nav_segment==2;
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
    bool limit=hmi_limit_channel(k->channel);
    if (row == 0) put(&r, 0, limit?(k->channel==HMI_ENERGY_LIMIT_CHANNEL?"MAX ENERGY (J)":k->channel==HMI_POWER_LIMIT_CHANNEL?"MAX POWER (W)":k->channel==HMI_COL_LIMIT_CHANNEL?"MAX VC ON (V)":"BLANKING (" HMI_US_UNIT ")"):ref?(k->channel==HMI_ICAL_CHANNEL?"REFERENCE (A)":"REFERENCE (V)"):cap?"EDIT CAP (" "\xb5" "F)" : ch == PERIOD && !k->width_ms ? "EDIT WIDTH (" HMI_US_UNIT ")" : titles[ch]);
    if (row == 1) {
        put(&r, 0, "NEW:");
        put(&r, 5, k->length ? k->draft : "_");
        r.color = UI_SETPOINT;
    }
    if (row == 2) {
        if(!k->error&&!cap&&!ref&&!limit&&ch==PERIOD){
            bool ms=hmi_width_ms(k->maximum);
            uint32_t value=k->maximum;
            uint8_t fraction=ms?3u:0u;
            while(fraction&&value%10u==0u){value/=10u;--fraction;}
            char formatted[13];
            hmi_ui_number(formatted,value,6u,fraction,true,-1);
            const char *first=formatted;
            while(*first==' ')++first;
            put(&r,0,"10 " HMI_US_UNIT " - ");
            put(&r,8,first);
            put(&r,9u+(uint8_t)strlen(first),ms?"ms":HMI_US_UNIT);
        }else put(&r, 0, k->error ? "INVALID / RANGE" : limit?(k->channel==HMI_COL_LIMIT_CHANNEL?"0 OFF / MAX 20.0":k->channel==HMI_COL_BLANK_CHANNEL?"0 - 200 " HMI_US_UNIT:"0 OFF / MAX 9999.0"):ref?(k->channel==HMI_ICAL_CHANNEL?"0 - 660 A":"0 - 1000 V"):cap?"1 - 60000 " "\xb5" "F":ranges[ch]);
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
    if(key_segment>=14u&&key_focus_drawn!=k->focus)key_segment=0;
    /* Latch focus before drawing: otherwise completion restarts forever. */
    if(key_segment==0u)key_focus_drawn=k->focus;
    if (key_segment < 12u) {
        uint8_t i = key_segment++;
        uint16_t colour = i == 9u && !hmi_keypad_fraction(k) ? UI_MUTED : UI_TITLE;
        ILI9341_DrawCenteredD((i%3u)*HMI_KEYPAD_KEY_W,
            HMI_KEYPAD_Y+(i/3u)*HMI_KEYPAD_KEY_H, HMI_KEYPAD_KEY_W,
            HMI_KEYPAD_KEY_H, keys[i], colour,
            i==key_focus_drawn?UI_ACTIVE_TAB:((i%3u+i/3u)&1u) ? UI_KEY_ALT : UI_TAB);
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

    /* A new page/target must be visible before input is accepted. */
    uint8_t key = (uint8_t)page;
    if (page == HMI_TOUCH_CAL) key = (uint8_t)(60u + (t.calibrating ? t.target : 3u));
    if (page == HMI_SETTINGS && p->locked) key = 20u;
    if(page==HMI_DIAG)key=(uint8_t)(30u+diag_tab);
    if(page==HMI_MEAS)key=(uint8_t)(40u+meas_tab);
    if (key != previous_view) {
        if(page!=last_page||page==HMI_TOUCH_CAL){clear_pending=true;clear_y=0;}
        key_segment = 0;
        memset(key_header_valid, 0, sizeof key_header_valid);
        previous_view = key;
        pending=0x0fffu;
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
        UiRow r = row_for(page,row,p,m,link,t,enc,diag,diag_tab,meas_tab,request_id,now);
        uint16_t top=0,height=HMI_SET_HEIGHT;
        if(hmi_set_page(page)&&row==0){
            if(settings_half||(pending&bit)||cache[row].color!=r.color||memcmp(cache[row].text,r.text,UI_COLS)){
                if(!settings_half){
                    cache[row]=r;ILI9341_DrawStringD(UI_X,UI_Y,r.text,r.color,UI_BG);
                    settings_half=true;cursor=row;
                }else{
                    ILI9341_DrawStringD(UI_X+CHARWIDTH*(HMI_DIAG_VALUE_END-3u),UI_Y+UI_PITCH,
                        page==HMI_SETTINGS?"1/3":page==HMI_LIMIT_SET?"2/3":"3/3",UI_SETPOINT,UI_BG);
                    settings_half=false;pending&=(uint16_t)~bit;
                }
                break;
            }
            continue;
        }
        if(page==HMI_DIAG&&row==1){
            if(settings_half||(pending&bit)||cache[row].color!=r.color||memcmp(cache[row].text,r.text,UI_COLS)){
                if(!settings_half){
                    cache[row]=r;
                    char left[HMI_DIAG_VALUE_END-2u];
                    memcpy(left,r.text,sizeof left-1u);left[sizeof left-1u]=0;
                    ILI9341_DrawStringD(UI_X,UI_Y+UI_PITCH*row,left,r.color,UI_BG);
                    settings_half=true;cursor=row;
                }else{
                    ILI9341_DrawStringD(UI_X+CHARWIDTH*(HMI_DIAG_VALUE_END-3u),UI_Y+UI_PITCH*row,cache[row].text+HMI_DIAG_VALUE_END-3u,UI_SETPOINT,UI_BG);
                    settings_half=false;pending&=(uint16_t)~bit;
                }
                break;
            }
            continue;
        }
        if(hmi_set_page(page)&&row>=1&&row<=hmi_set_count(page))top=HMI_CAL_BUTTON_Y+(row-1)*HMI_SET_PITCH;
        if((page==HMI_CAL||page==HMI_ICAL||page==HMI_VCAL)&&row>=1&&row<=(page==HMI_VCAL?3:2))top=54+(row-1)*HMI_SET_PITCH;
        if(page==HMI_HOME){
            if(row>=2u&&row<=4u){top=HMI_HOME_HIT_TOP+(row-2u)*HMI_HOME_FIELD_PITCH;height=HMI_HOME_HIT_HEIGHT;}
            else if(row==8||row==9){top=row==8?HMI_HOME_LIMIT_Y:HMI_HOME_OUTPUT_Y;height=HMI_HOME_ACTION_H;}
        }
        if(top){
            if(settings_half||(pending&bit)||cache[row].color!=r.color||cache[row].focused!=r.focused||cache[row].underline!=r.underline||memcmp(cache[row].text,r.text,UI_COLS)){
                if(!settings_half)cache[row]=r;
                ILI9341_DrawCenteredSliceD(HMI_SET_X,top,HMI_SET_WIDTH,height,settings_half?height/2u:0u,height/2u,cache[row].text,cache[row].color,cache[row].focused?UI_ACTIVE_TAB:UI_SET_BUTTON);
                if(settings_half){
                    if(cache[row].underline>=0)drawTrace((uint16_t)(UI_X+CHARWIDTH*cache[row].underline),top+(height-CHARHEIGHT)/2u+CHARHEIGHT-1u,UI_TITLE);
                    settings_half=false;pending&=(uint16_t)~bit;
                }
                else{settings_half=true;cursor=row;}
                break;
            }
            continue;
        }
        /* Skip text strips that geometrically overlap button rows. Clear on entry. */
        if((hmi_set_page(page)&&row>hmi_set_count(page)&&row<=9)||
           ((page==HMI_CAL||page==HMI_ICAL||page==HMI_VCAL)&&row>=(page==HMI_VCAL?4:3)&&row<=7)||
           (page==HMI_HOME&&(row==1||row==5||row==10))){pending&=(uint16_t)~bit;continue;}
        if ((pending & bit) || cache[row].color != r.color ||
            cache[row].underline != r.underline || memcmp(cache[row].text,r.text,UI_COLS)) {
            uint16_t y = (uint16_t)(UI_Y+UI_PITCH*row);
            if(page==HMI_HOME){
                if(row==6u||row==7u)y=HMI_HOME_FIELD_Y+(row-3u)*HMI_HOME_FIELD_PITCH;
            }
            ILI9341_DrawStringD(UI_X,y,r.text,r.color,UI_BG);
            if (r.underline >= 0) drawTrace((uint16_t)(UI_X+CHARWIDTH*r.underline),y+CHARHEIGHT-1u,UI_TITLE);
            cache[row] = r;
            pending &= (uint16_t)~bit;
            break;
        }
    }
    return pending == 0;
}



