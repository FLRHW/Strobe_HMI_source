#ifndef E42_CONTROL_H
#define E42_CONTROL_H
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "e22_bench.h" /* shared actual Main profile bounds, not a bench lease */
enum {E42_NONE,E42_REDUCE,E42_DISABLE};
enum {E42_ACCEPTED,E42_NOT_READY,E42_LOCAL_DENIED,E42_BAD_PROFILE};
typedef struct {uint32_t tag,f,w;uint8_t op;} E42Command;
static inline E42Command e42_parse(const char *s,uint8_t n){
    E42Command c={0};
    if(n<5u)return c;
    if(!memcmp(s,"D42 ",4u)){
        if(e22_number(s+4,n-4,&c.tag)&&c.tag&&c.tag<=65535u)c.op=E42_DISABLE;
    }else if(!memcmp(s,"R42 ",4u)){
        uint8_t i=4,j;
        while(i<n&&s[i]!=' ')++i;
        j=i+1u;while(j<n&&s[j]!=' ')++j;
        if(i<n&&j<n&&e22_number(s+4,i-4,&c.tag)&&c.tag&&c.tag<=65535u&&
           e22_number(s+i+1,j-i-1,&c.f)&&e22_number(s+j+1,n-j-1,&c.w))c.op=E42_REDUCE;
    }
    return c;
}
static inline bool e42_nonincrease(uint32_t f,uint32_t w,uint32_t old_f,uint32_t old_w){
    return f<=old_f&&w<=old_w&&e22_profile(f,w);
}
#endif
