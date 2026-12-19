/* Exercise the actual HMI keypad renderer with a synchronous LCD test double. */
#include <assert.h>
#include <stdio.h>
#include "../Core/Src/hmi_screen.c"
static unsigned draws;
static uint16_t highlighted;
void ILI9341_DrawStringD(uint16_t x,uint16_t y,const char *str,uint16_t colour,uint16_t bg){
    (void)x;(void)y;(void)str;(void)colour;(void)bg;++draws;
}
void ILI9341_DrawCenteredD(uint16_t x,uint16_t y,uint16_t w,uint16_t h,const char *str,uint16_t colour,uint16_t bg){
    (void)str;(void)colour;
    assert((uint32_t)w*h<=DISPWIDTH*CHARHEIGHT);
    if(y>=HMI_KEYPAD_Y&&y<HMI_NAV_Y&&bg==UI_ACTIVE_TAB)
        highlighted=(y-HMI_KEYPAD_Y)/HMI_KEYPAD_KEY_H*3u+x/HMI_KEYPAD_KEY_W;
    ++draws;
}
static void finish(const HmiKeypad *k){
    for(unsigned i=0;i<24;i++)if(draw_keypad(k))return;
    assert(!"keypad never ready");
}
int main(void){
    const uint8_t channels[]={PERIOD,FREQUENCY,SUPPLY,HMI_CAP_CHANNEL,HMI_VCAL_CHANNEL,HMI_ICAL_CHANNEL};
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
