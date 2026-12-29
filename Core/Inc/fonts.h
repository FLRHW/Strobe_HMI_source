/* Original 11x23 glyphs; row dictionary is lossless. */
#ifndef INC_FONTS_H_
#define INC_FONTS_H_
#include <stdint.h>
#define CHARHEIGHT 23
#define CHARWIDTH 11
#define FONT_DELTA "\x80"
extern const uint16_t font_rows[92];
extern const uint8_t font11x23[97][CHARHEIGHT];
static inline const uint8_t *font_glyph(uint16_t c){
    return font11x23[c>=32u&&c<=126u?c-32u:c==0xb5u?95u:c==0x80u?96u:'?'-32u];
}
static inline uint16_t font_row(const uint8_t *glyph, uint16_t row){
    return font_rows[glyph[row]];
}
#endif

