#include <stdint.h>
#include <assert.h>
#include "fonts.h"
int main(void){
    uint32_t hash=2166136261u;
    for(unsigned i=0;i<97;i++){
        unsigned c=i<95?i+32:i==95?0xb5:0x80;
        const uint8_t *g=font_glyph(c);
        for(unsigned r=0;r<CHARHEIGHT;r++){
            assert(g[r]<sizeof(font_rows)/sizeof(font_rows[0]));
            uint16_t v=font_row(g,r);
            hash=(hash^(v&255u))*16777619u;
            hash=(hash^(v>>8))*16777619u;
        }
    }
    assert(hash==0x5e6fdc69u);
    assert(font_glyph(0)==font_glyph('?'));
    assert(font_glyph(255)==font_glyph('?'));
    return 0;
}

