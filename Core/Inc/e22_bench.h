#ifndef E22_BENCH_H
#define E22_BENCH_H
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
enum {E22_NONE,E22_START,E22_KEEP,E22_SET,E22_END,E24_AUTO_ARM,E37_WATCHDOG};
#define E22_USB_STATUS 33u
#define E22_LEASE_MS 2000u
typedef struct {uint32_t freq,width;uint8_t op;} E22Command;
static inline bool e22_profile(uint32_t f,uint32_t w){
    return f>=5u&&f<=29999u&&w>=10u&&w<=800000u&&w<=50u*(1000000u/f);
}
static inline bool e22_expired(bool active,uint32_t now,uint32_t stamp){
    return active&&(uint32_t)(now-stamp)>=E22_LEASE_MS;
}
/* Strict bounded unsigned decimal, no whitespace/sign/overflow. */
static inline bool e22_number(const char *s,uint8_t n,uint32_t *out){
    if(!n||n>6u)return false;
    uint32_t v=0;for(uint8_t i=0;i<n;++i){
        if(s[i]<'0'||s[i]>'9')return false;
        v=v*10u+(uint32_t)(s[i]-'0');
    }
    *out=v;return true;
}
static inline E22Command e22_parse(const char *s,uint8_t n){
    E22Command c={0};
    if(n==11u&&!memcmp(s,"BENCH START",11))c.op=E22_START;
    else if(n==10u&&!memcmp(s,"BENCH KEEP",10))c.op=E22_KEEP;
    else if(n==9u&&!memcmp(s,"BENCH END",9))c.op=E22_END;
    else if(n==14u&&!memcmp(s,"BENCH WATCHDOG",14))c.op=E37_WATCHDOG;
    else if(n==14u&&!memcmp(s,"BENCH AUTO ARM",14))c.op=E24_AUTO_ARM;
    else if(n>=13u&&n<=23u&&!memcmp(s,"BENCH SET ",10)){
        uint8_t i=10;while(i<n&&s[i]!=' ')++i;
        if(i<n&&e22_number(s+10,i-10,&c.freq)&&e22_number(s+i+1,n-i-1,&c.width))c.op=E22_SET;
    }
    return c;
}
#endif

