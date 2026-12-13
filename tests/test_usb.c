#include "hmi_usb.h"
#include <assert.h>
#include <stdio.h>
static uint8_t command(HmiUsbCommand *p,const char *s){
    uint8_t c=0;while(*s)c|=hmi_usb_command(p,(uint8_t)*s++);return c;
}
static unsigned commas(const char *s){unsigned n=0;while(*s)if(*s++==',')++n;return n;}
int main(void){
    HmiUsbCommand c={0};
    assert(command(&c,"STA")==0&&command(&c,"TUS\r\n")==HU_STATUS);
    assert(command(&c,"STREAM START\r\n")==HU_START);
    assert(command(&c,"STREAM STOP\n")==HU_STOP);
    assert(command(&c,"INFO\nMEAS\nCONFIG\nDIAG\nHELP\n")== (HU_INFO|HU_MEAS|HU_CONFIG|HU_DIAG|HU_HELP));
    assert(command(&c,"SET 100\nARM\nSTATUSX\nSTREAM STARTX\nSTATUS\rX\n")==0);
    assert(command(&c,"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\nSTATUS\n")==HU_STATUS);
    HmiParameters p=HMI_PARAMETERS_INITIAL;HmiMeasurements m={0};HmiLinkStatus l={0};
    char b[HMI_USB_CAPACITY];uint16_t n=hu_snapshot(b,1,2,3,&l,&p,&m,0);
    assert(n==strlen(b)&&commas(b)==44);
    assert(strncmp(b,"HMI2,1,2,3,0,0,NA,NA,NA,NA,0,0,0,",strlen("HMI2,1,2,3,0,0,NA,NA,NA,NA,0,0,0,"))==0);
    m.format.confirmed=126;l.recent=true;l.last_ms=100;m.sender_boot=1;m.local_boot=2;m.sender_uptime=120;
    sw_put16(m.wire_payload+26,5);sw_put16(m.wire_payload+28,4);sw_put32(m.wire_payload+52,123456);
    n=hu_snapshot(b,120,4,0,&l,&p,&m,0);
    assert(commas(b)==44&&strstr(b,",123456,NA,0,NA,")!=NULL);
    l.recovering=true;assert(hu_snapshot(b,120,5,0,&l,&p,&m,0)<sizeof b);
    memset(m.wire_payload,255,sizeof m.wire_payload);
    n=hu_snapshot(b,UINT32_MAX,UINT32_MAX,UINT32_MAX,&l,&p,&m,UINT32_MAX);
    assert(n<sizeof b&&commas(b)==44);
    HmiLinkDiagnostics d={0};HmiEncoderDiag enc={0};
    assert(hu_info(b,&d)==strlen(b)&&commas(b)==10);
    assert(hu_diag(b,1,2,&l,&d,&enc)==strlen(b)&&commas(b)==35);
    puts("USB command and snapshot format tests passed");
}
