#ifndef HMI_USB_H
#define HMI_USB_H
#include "hmi_telemetry_view.h"
#include "hmi_link_diag.h"

/* Fixed exact command lines; never forwarded to the main board. */
enum { HU_STATUS=1, HU_INFO=2, HU_MEAS=4, HU_CONFIG=8, HU_DIAG=16,
       HU_HELP=32, HU_START=64, HU_STOP=128 };
typedef struct { char text[13]; uint8_t n; bool bad; } HmiUsbCommand;
static inline uint8_t hmi_usb_command(HmiUsbCommand *p,uint8_t c){
    if(c=='\n'){
        static const char *const names[]={"STATUS","INFO","MEAS","CONFIG","DIAG","HELP","STREAM START","STREAM STOP"};
        uint8_t result=0;
        if(!p->bad){
            uint8_t n=p->n;
            if(n&&p->text[n-1]=='\r')--n;
            for(uint8_t i=0;i<8;++i)
                if(strlen(names[i])==n&&!memcmp(names[i],p->text,n))result=(uint8_t)(1u<<i);
        }
        *p=(HmiUsbCommand){0};return result;
    }
    if(!p->bad){
        if(p->n>=sizeof p->text)p->bad=true;
        else p->text[p->n++]=(char)c;
    }
    return 0;
}
#define HMI_USB_CAPACITY 512u
typedef struct { char *s; uint16_t n; } HmiUsbWriter;
static inline HmiUsbWriter hu_begin(char *out,const char *prefix){
    uint16_t n=(uint16_t)strlen(prefix);memcpy(out,prefix,n);return (HmiUsbWriter){out,n};
}
static inline void hu_num(HmiUsbWriter *w,uint32_t value){hmi_status_number(w->s,&w->n,value);}
static inline void hu_optional(HmiUsbWriter *w,uint32_t value,bool valid){
    if(valid)hu_num(w,value);
    else {w->s[w->n++]=',';w->s[w->n++]='N';w->s[w->n++]='A';}
}
static inline uint16_t hu_end(HmiUsbWriter *w){
    w->s[w->n++]='\r';w->s[w->n++]='\n';w->s[w->n]=0;return w->n;
}
/* HMI2: 44 fields, each at most comma + ten digits; maximum 491 bytes
 * including terminator. Snapshot is not a per-pulse event record. */
static inline uint16_t hu_snapshot(char out[HMI_USB_CAPACITY],uint32_t now,uint32_t seq,uint32_t dropped,
    const HmiLinkStatus *l,const HmiParameters *p,const HmiMeasurements *m,uint32_t id){
    HmiUsbWriter w=hu_begin(out,"HMI2");const uint8_t *q=m->wire_payload;
    bool fresh=hmi_view_fresh(m,l);
    uint16_t valid=fresh?sw_get16(q+26)&0x1fffu:0;
    hu_num(&w,now);hu_num(&w,seq);hu_num(&w,dropped);
    hu_num(&w,fresh);hu_num(&w,l->recovering);
    hu_optional(&w,now-l->last_ms,fresh);
    hu_optional(&w,m->local_boot,fresh);hu_optional(&w,m->sender_boot,fresh);hu_optional(&w,m->sender_uptime,fresh);
    hu_num(&w,valid);hu_num(&w,sw_get16(q+28)&valid);hu_num(&w,sw_get16(q+30)&valid);
    for(uint8_t i=0;i<4;++i)hu_optional(&w,sw_get32(q+32u+4u*i),fresh);
    hu_optional(&w,sw_get32(q+104),fresh);
    for(uint8_t i=0;i<HV_COUNT;++i)hu_optional(&w,sw_get32(q+52u+4u*i),(valid&(1u<<i))!=0);
    for(uint8_t i=0;i<PARAMS;++i)hu_num(&w,(uint32_t)p->requested[i]);
    hu_num(&w,p->capacitance_uF);hu_num(&w,id);hu_num(&w,hmi_view_ack(m,l,p,id));
    for(uint8_t i=0;i<4;++i){uint32_t v=0;bool ok=hmi_view_config(m,l,i,&v);hu_optional(&w,v,ok);}
    hu_optional(&w,q[22],fresh&&(q[23]&8u));
    hu_optional(&w,sw_get16(q+24),fresh&&(q[23]&16u));
    hu_optional(&w,sw_get32(q+48),fresh&&(q[23]&32u));
    hu_num(&w,p->locked);
    return hu_end(&w);
}
static inline uint16_t hu_info(char out[HMI_USB_CAPACITY],const HmiLinkDiagnostics *d){
    HmiUsbWriter w=hu_begin(out,"INFO2");
    hu_num(&w,HMI_FW_MAJOR);hu_num(&w,HMI_FW_MINOR);hu_num(&w,HMI_FW_PATCH);
    for(uint8_t i=0;i<3;++i)hu_optional(&w,d->main_version[i],d->main_valid);
    hu_num(&w,d->local_reset);hu_optional(&w,d->main_reset,d->main_reset_valid);
    hu_optional(&w,d->main_caps,d->main_valid);hu_num(&w,d->main_valid);
    return hu_end(&w);
}
static inline uint16_t hu_diag(char out[HMI_USB_CAPACITY],uint32_t now,uint32_t dropped,
    const HmiLinkStatus *l,const HmiLinkDiagnostics *d,const HmiEncoderDiag *enc){
    HmiUsbWriter w=hu_begin(out,"DIAG2");
    hu_num(&w,now);hu_num(&w,dropped);hu_num(&w,d->telemetry_rate);
    hu_optional(&w,now-l->last_ms,l->recent);
    hu_num(&w,l->losses);hu_num(&w,l->timeouts);hu_num(&w,d->peer_changes);hu_num(&w,d->invalid_samples);
    for(uint8_t i=0;i<HD_HW_COUNT;++i)hu_num(&w,d->hw[i]);
    for(uint8_t i=0;i<8;++i)hu_num(&w,d->local[i]);
    for(uint8_t i=0;i<8;++i)hu_optional(&w,d->main[i],d->main_valid);
    hu_num(&w,enc->fresh);for(uint8_t i=0;i<PARAMS;++i)hu_optional(&w,enc->raw[i],enc->fresh);
    return hu_end(&w);
}
#endif
