#include "hmi_ui.h"
#include <assert.h>
#include <stdio.h>
int main(void){
    HmiKeypad k={.channel=HMI_VCAL_CHANNEL,.maximum=1000000u};
    const char *p="603.8";while(*p)hmi_keypad_input(&k,*p++);
    int32_t v=0;assert(hmi_keypad_value(&k,&v)&&v==603800);
    k=(HmiKeypad){.channel=HMI_VCAL_CHANNEL,.maximum=1000000u};
    p="1000.001";while(*p)hmi_keypad_input(&k,*p++);
    assert(!hmi_keypad_value(&k,&v));
    HmiParameters settings=HMI_PARAMETERS_INITIAL;
    assert(!hmi_keypad_apply(&k,&settings));assert(settings.requested[SUPPLY]==600);
    puts("E11 reference entry, decimal scaling and settings separation PASS");
}
