#ifndef HMI_UI_H
#define HMI_UI_H

#include "hmi_parameters.h"

typedef enum { HMI_HOME, HMI_MEAS, HMI_SETTINGS, HMI_DIAG, HMI_CAL } HmiPage;
typedef enum { HMI_PRESS_NONE, HMI_PRESS_SHORT, HMI_PRESS_LONG } HmiPress;
#define HMI_NAV_HOLD_MS 1000u
#define HMI_BUTTON_DEBOUNCE_MS 30u
#define HMI_NAV_Y 276u
#define HMI_NAV_HEIGHT 44u
#define HMI_CAL_BUTTON_Y 54u
#define HMI_CAL_BUTTON_END 78u

typedef struct {
    bool raw, down, long_sent;
    uint32_t changed, started;
} HmiNavButton;

/* Common time-based debounce for all three ADC-encoded push buttons.
 * Return true only when the qualified state changes. */
static inline bool hmi_button_update(HmiNavButton *b, bool raw, uint32_t now)
{
    if (b->raw != raw) {
        b->raw = raw;
        b->changed = now;
    }
    if (b->down == raw || !hmi_elapsed(now, b->changed, HMI_BUTTON_DEBOUNCE_MS))
        return false;
    b->down = raw;
    if (raw) {
        b->started = b->changed;
        b->long_sent = false;
    }
    return true;
}

static inline bool hmi_button_busy(const HmiNavButton *b)
{
    return b->raw || b->down;
}

/* WIDTH/FREQUENCY select on the debounced press edge, not repeatedly on hold. */
static inline HmiPress hmi_digit_button(HmiNavButton *b, bool raw, uint32_t now)
{
    return hmi_button_update(b, raw, now) && b->down ? HMI_PRESS_SHORT : HMI_PRESS_NONE;
}

/* SUP long press fires once while held; short press fires on debounced release. */
static inline HmiPress hmi_nav_button(HmiNavButton *b, bool raw, uint32_t now)
{
    if (hmi_button_update(b, raw, now) && !b->down) {
        if (b->long_sent) return HMI_PRESS_NONE;
        return hmi_elapsed(b->changed, b->started, HMI_NAV_HOLD_MS)
            ? HMI_PRESS_LONG : HMI_PRESS_SHORT;
    }
    if (b->down && raw && !b->long_sent &&
        hmi_elapsed(now, b->started, HMI_NAV_HOLD_MS)) {
        b->long_sent = true;
        return HMI_PRESS_LONG;
    }
    return HMI_PRESS_NONE;
}

static inline HmiPage hmi_page_next(HmiPage page)
{
    if (page == HMI_CAL) return HMI_SETTINGS;
    return (HmiPage)((page + 1u) % 4u);
}

static inline HmiPage hmi_page_tap(HmiPage page, uint16_t x, uint16_t y)
{
    if (x >= 240u || y >= 320u) return page;
    if (y >= HMI_NAV_Y) return page == HMI_CAL ? HMI_SETTINGS : (HmiPage)(x / 60u);
    if (page == HMI_SETTINGS && y >= HMI_CAL_BUTTON_Y && y < HMI_CAL_BUTTON_END)
        return HMI_CAL;
    return page;
}

static inline bool hmi_ui_can_edit(HmiPage page, bool ready, bool armed)
{
    return page == HMI_HOME && ready && armed;
}

static inline void hmi_clear_selection(HmiParameters *p)
{
    for (uint8_t i = 0; i < PARAMS; ++i) p->selected[i] = false;
    p->dirty = 0;
}

/* Main main/dev use integer division before multiplication. Estimate only. */
static inline uint32_t hmi_est_width(uint32_t width, uint32_t freq)
{
    if (freq == 0) return 0;
    uint32_t limit = 50u * (1000000u / freq);
    return width < limit ? width : limit;
}

/* Preserve fixed positions, fractional digits and the units digit.
 * Reveal a selected leading zero so coarse encoder edits remain visible. */
static inline void hmi_ui_number(char out[13], uint32_t value, uint8_t count,
    uint8_t fraction, bool valid, int8_t selected)
{
    if (count == 0 || count > 10 || fraction >= count) {
        out[0] = '\0';
        return;
    }
    uint8_t len = (uint8_t)(count + (fraction != 0));
    out[len] = '\0';
    bool leading = true;
    char raw[10];
    for (uint8_t i = count; i > 0;) {
        raw[--i] = (char)('0' + value % 10u);
        value /= 10u;
    }
    uint8_t j = 0;
    for (uint8_t i = 0; i < count; ++i) {
        uint8_t digit = (uint8_t)(count - i - 1u);
        if (fraction && digit == fraction - 1u) out[j++] = '.';
        if (raw[i] != '0' || digit <= fraction) leading = false;
        out[j++] = !valid ? '-' :
            (leading && selected != (int8_t)digit ? ' ' : raw[i]);
    }
}

/* Diagnostic text shares the numeric right edge (column 17).
 * Always preserve at least one blank between label and value. */
#define HMI_DIAG_COLS 21u
#define HMI_DIAG_VALUE_END 18u
static inline bool hmi_ui_diag_field(char out[HMI_DIAG_COLS + 1u],
                                    const char *label, const char *value)
{
    uint8_t l = 0, v = 0;
    while (label[l] && l < HMI_DIAG_VALUE_END) ++l;
    while (value[v] && v < HMI_DIAG_VALUE_END) ++v;
    if (l + v >= HMI_DIAG_VALUE_END) return false;
    for (uint8_t i = 0; i < HMI_DIAG_COLS; ++i) out[i] = ' ';
    out[HMI_DIAG_COLS] = '\0';
    for (uint8_t i = 0; i < l; ++i) out[i] = label[i];
    for (uint8_t i = 0; i < v; ++i) out[HMI_DIAG_VALUE_END - v + i] = value[i];
    return true;
}

/* Counters normally fit; explicitly show overflow rather than losing digits
 * or overwriting the colon. ">" followed by nines is a display lower bound. */
static inline bool hmi_ui_diag_count(char out[HMI_DIAG_COLS + 1u],
                                    const char *label, uint32_t count)
{
    char value[13];
    hmi_ui_number(value, count, 10, 0, true, -1);
    uint8_t first = 0, l = 0;
    while (value[first] == ' ') ++first;
    while (label[l] && l < HMI_DIAG_VALUE_END) ++l;
    if (l >= HMI_DIAG_VALUE_END - 2u) return false;
    uint8_t room = (uint8_t)(HMI_DIAG_VALUE_END - l - 1u);
    if (10u - first <= room) return hmi_ui_diag_field(out, label, value + first);
    value[0] = '>';
    for (uint8_t i = 1; i < room; ++i) value[i] = '9';
    value[room] = '\0';
    return hmi_ui_diag_field(out, label, value);
}

#endif
