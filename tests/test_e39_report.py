"""Verify the actual shared HMI report encoder against old packet semantics."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[1]
src=(root/"Core/Src/main.c").read_text()
body=src[src.index("static __attribute__((noinline)) bool usb_control_report"):src.index("static void usb_report")]
test=r'''
#include <stdint.h>
#include <stdbool.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define SW_MAX_WIRE 256
#define SW_CONTROL 0x34
#define E10_USB_BOOT 0xe1000002u
static uint32_t session=7,usb_seq=1,miliseconds=20;
static uint32_t usbq,expected_op,expected_id,expected[12],offers;
static bool fail;
static void sw_put32(uint8_t *p,uint32_t n){memcpy(p,&n,4);}
static uint32_t get(const uint8_t *p){uint32_t n;memcpy(&n,p,4);return n;}
static void e10_packet(uint8_t *p,uint32_t op,uint32_t peer,uint32_t id){
    memset(p,0,64);sw_put32(p,0x30314c45);sw_put32(p+4,op);
    sw_put32(p+8,peer);sw_put32(p+12,id);
}
static uint8_t sw_encode(uint8_t type,uint16_t seq,uint32_t ms,uint32_t boot,const uint8_t *p,uint8_t *b){
    assert(type==SW_CONTROL&&seq==(uint16_t)usb_seq&&ms==miliseconds&&boot==E10_USB_BOOT);
    assert(get(p)==0x30314c45&&get(p+4)==expected_op&&get(p+8)==session&&get(p+12)==expected_id);
    for(unsigned i=0;i<12;i++)assert(get(p+16+4*i)==expected[i]);
    b[0]=42;return fail?0:2;
}
static bool e06_offer(uint32_t *q,uint8_t *b,uint32_t n){assert(q==&usbq&&b[0]==42&&n==1);++offers;return true;}
'''+body+r'''
int main(void){
    for(unsigned i=0;i<12;i++)expected[i]=i*1234u;
    expected_op=32;expected_id=2;assert(usb_control_report(32,0,expected)&&offers==1);
    for(unsigned op=39;op<=43;op++)if(op!=41){
        expected_op=op;expected_id=0x020118;assert(usb_control_report(op,expected_id,expected));
    }
    assert(offers==5&&usb_seq==6);
    fail=true;expected_op=32;expected_id=7;assert(!usb_control_report(32,0,expected)&&offers==5);
    puts("E39 shared USB report packing and sequence PASS");
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/"t.c";p.write_text(test);exe=Path(d)/"t"
    subprocess.run(["gcc","-std=c11","-Wall","-Wextra","-Werror",str(p),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
