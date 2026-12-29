#include "fonts.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
int main(void){
    for(unsigned i=32;i<=126;++i)assert(font_glyph(i)==font11x23[i-32]);
    assert(font_glyph(0xb5)==font11x23[95]);
    for(unsigned i=0;i<256;++i)if((i<32||i>126)&&i!=0xb5&&i!=0x80)assert(font_glyph(i)==font_glyph('?'));
    assert(font_glyph(0x80)==font11x23[96]);
    assert(font_row(font_glyph(0x80),4)==0x0400&&font_row(font_glyph(0x80),17)==0x7fc0);
    assert(font_glyph(65535)==font_glyph('?'));
    assert(font_row(font_glyph(0xb5),8)==0x4040&&font_row(font_glyph(0xb5),19)==0x4000);
    /* FNV-1a over original glyph words (low byte then high byte). */
    uint32_t h=2166136261u;
    for(unsigned i=0;i<96;++i)for(unsigned j=0;j<CHARHEIGHT;++j){
        uint16_t w=font_row(font11x23[i],j);h=(h^(w&255u))*16777619u;h=(h^(w>>8))*16777619u;
    }
    assert(h==1121447868u);
    puts("Compact font: all retained glyph pixels identical, fallback verified");
}
