/*
 * fonts.h
 *
 *  Created on: Jul 13, 2025
 *      Author: Felipe
 */

#ifndef INC_FONTS_H_
#define INC_FONTS_H_

#include <stdint.h>

#define	CHARHEIGHT			23
#define CHARWIDTH			11

/* Preserve all printable ASCII bitmaps plus the original byte B5 (micro).
 * Unmapped bytes display '?' instead of indexing outside the compact table. */
extern const uint16_t font11x23[96][CHARHEIGHT];
static inline const uint16_t *font_glyph(uint16_t c){
    return font11x23[c>=32u&&c<=126u?c-32u:c==0xb5u?95u:'?'-32u];
}


#endif /* INC_FONTS_H_ */
