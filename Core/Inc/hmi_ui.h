#ifndef HMI_UI_H
#define HMI_UI_H

#include "hmi_parameters.h"

typedef enum { HMI_HOME, HMI_MEAS, HMI_SETTINGS, HMI_DIAG, HMI_CAL, HMI_KEYPAD, HMI_UNLOCK, HMI_ARM_CONFIRM, HMI_VCAL, HMI_ICAL, HMI_REVIEW, HMI_LIMITS, HMI_TOUCH_CAL, HMI_LIMIT_SET, HMI_LIMIT_REACTIONS } HmiPage;
typedef enum { HMI_PRESS_NONE, HMI_PRESS_SHORT, HMI_PRESS_LONG } HmiPress;
#define HMI_NAV_HOLD_MS 1000u
#define HMI_BUTTON_DEBOUNCE_MS 30u
#define HMI_NAV_Y 276u
#define HMI_NAV_HEIGHT 44u
#define HMI_SET_X 4u
#define HMI_SET_WIDTH 232u
#define HMI_SET_HEIGHT 38u
#define HMI_SET_PITCH 42u
#define HMI_CAL_BUTTON_Y 54u
#define HMI_CAL_BUTTON_END (HMI_CAL_BUTTON_Y+HMI_SET_HEIGHT)
#define HMI_LOCK_Y (HMI_CAL_BUTTON_Y+HMI_SET_PITCH)
#define HMI_LOCK_END (HMI_LOCK_Y+HMI_SET_HEIGHT)
static inline bool hmi_set_button_hit(uint16_t x,uint16_t y,uint16_t top){
    return x>=HMI_SET_X && x<HMI_SET_X+HMI_SET_WIDTH &&
           y>=top && y<top+HMI_SET_HEIGHT;
}

/* Three SET pages; page 3 holds collector settings.
 * Page 1 and 2 have identical four-button geometry. */
static inline bool hmi_set_page(HmiPage p){
    return p==HMI_SETTINGS||p==HMI_LIMIT_SET||p==HMI_LIMIT_REACTIONS;
}
/* Only top-level navigation resolves SET to its remembered subpage.
 * Explicit modal returns retain their requested destination. */
static inline HmiPage hmi_top_page(HmiPage requested,HmiPage last_set){
    return requested==HMI_SETTINGS&&hmi_set_page(last_set)?last_set:requested;
}
static inline HmiPage hmi_set_next_page(HmiPage p){
    return p==HMI_SETTINGS?HMI_LIMIT_SET:p==HMI_LIMIT_SET?HMI_LIMIT_REACTIONS:HMI_SETTINGS;
}
static inline unsigned hmi_set_count(HmiPage p){
    return p==HMI_SETTINGS||p==HMI_LIMIT_SET?4u:p==HMI_LIMIT_REACTIONS?3u:0u;
}
static inline bool hmi_set_next_hit(HmiPage p,uint16_t x,uint16_t y){
    if(!hmi_set_page(p)||x>=240u||y>=320u)return false;
    return y<48u||(y>=HMI_CAL_BUTTON_Y+3u*HMI_SET_PITCH+HMI_SET_HEIGHT&&y<HMI_NAV_Y)||
        (y>=HMI_NAV_Y&&x>=120u&&x<180u);
}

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
    if (page == HMI_CAL || page == HMI_UNLOCK || page == HMI_ARM_CONFIRM) return HMI_SETTINGS;
    if (page == HMI_KEYPAD) return HMI_HOME;
    if (hmi_set_page(page)) return HMI_DIAG;
    return (HmiPage)((page + 1u) % 4u);
}

static inline HmiPage hmi_page_tap(HmiPage page, uint16_t x, uint16_t y)
{
    if (x >= 240u || y >= 320u || page == HMI_KEYPAD || page == HMI_UNLOCK || page == HMI_ARM_CONFIRM) return page;
    if (y >= HMI_NAV_Y) return page == HMI_CAL ? HMI_SETTINGS : (HmiPage)(x / 60u);
    if (page == HMI_SETTINGS && hmi_set_button_hit(x,y,HMI_CAL_BUTTON_Y+2u*HMI_SET_PITCH))
        return HMI_CAL;
    return page;
}

static inline bool hmi_ui_can_edit(HmiPage page, bool ready, bool armed)
{
    return page == HMI_HOME && ready && armed;
}

/* Rearm each HOME encoder independently after a qualified button release.
 * A released encoder can be between detents (bins 4..6).
 * Direction decoding still requires the complete original rotary pattern.
 * Call AFTER processing this scan's events: a pending release cannot edit
 * a parameter on the same scan that arms an initially disabled channel. */
static inline uint8_t hmi_home_rearm(uint8_t armed, uint8_t ch, uint8_t bin,
                                     const HmiNavButton *button, uint32_t now)
{
    if (ch < PARAMS && bin >= 4u && bin <= 7u && !hmi_button_busy(button) &&
        hmi_elapsed(now, button->changed, HMI_BUTTON_DEBOUNCE_MS))
        armed |= (uint8_t)(1u << ch);
    return armed;
}

static inline bool hmi_home_edit_allowed(HmiPage page, bool ready, bool locked,
                                        uint8_t armed, uint8_t ch)
{
    return ch < PARAMS && !locked &&
           hmi_ui_can_edit(page, ready, (armed & (1u << ch)) != 0u);
}

typedef struct {
    uint16_t raw[PARAMS];
    bool fresh;
} HmiEncoderDiag;

static inline void hmi_clear_selection(HmiParameters *p)
{
    for (uint8_t i = 0; i < PARAMS; ++i) p->selected[i] = false;
    p->dirty = 0;
}

/* Reference main width limiter retained for native regression. */
static inline uint32_t hmi_est_width(uint32_t width, uint32_t freq)
{
    if (freq == 0) return 0;
    uint32_t limit = 50u * (1000000u / freq);
    return width < limit ? width : limit;
}

/* Preserve fixed positions, fractional digits and the units digit.
 * Reveal a selected leading zero so coarse encoder edits remain visible. */
#ifndef HMI_UI_FORMAT_FN
#define HMI_UI_FORMAT_FN static inline
#endif
HMI_UI_FORMAT_FN void hmi_ui_number(char out[13], uint32_t value, uint8_t count,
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
HMI_UI_FORMAT_FN bool hmi_ui_diag_field(char out[HMI_DIAG_COLS + 1u],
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
HMI_UI_FORMAT_FN bool hmi_ui_diag_count(char out[HMI_DIAG_COLS + 1u],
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

/* Modal keypad: unit captured from HOME on opening and fixed until exit. No float math,
 * rounding, silent clipping, direct transmission or nonvolatile writes. */
/* Font is a byte-indexed bitmap, not UTF-8. Slot B5 is reserved for µ. */
#define HMI_US_UNIT "\xb5" "s"
typedef struct {
    uint8_t count, fraction;
    const char *unit;
} HmiDisplayUnit;

static inline HmiDisplayUnit hmi_width_unit(bool ms)
{
    return (HmiDisplayUnit){6u, ms ? 3u : 0u, ms ? "ms" : HMI_US_UNIT};
}

static inline HmiDisplayUnit hmi_power_unit(uint32_t watts, bool valid)
{
    return (HmiDisplayUnit){4u, valid && watts >= 1000u ? 3u : 0u,
        valid && watts >= 1000u ? "kW" : "W"};
}

static inline uint8_t hmi_digit_column(uint8_t digit, uint8_t fraction)
{
    return (uint8_t)(17u - digit - (fraction && digit >= fraction ? 1u : 0u));
}

#define HMI_KEYPAD_Y 78u
#define HMI_KEYPAD_KEY_H 48u
#define HMI_KEYPAD_KEY_W 80u
#define HMI_KEYPAD_MAX 9u
#define HMI_VCAL_CHANNEL (PARAMS+2u)
#define HMI_ICAL_CHANNEL (PARAMS+3u)
#define HMI_ENERGY_LIMIT_CHANNEL (PARAMS+4u)
#define HMI_POWER_LIMIT_CHANNEL (PARAMS+5u)
#define HMI_COL_LIMIT_CHANNEL (PARAMS+6u)
#define HMI_COL_BLANK_CHANNEL (PARAMS+7u)
static inline bool hmi_limit_channel(uint8_t ch){return ch>=HMI_ENERGY_LIMIT_CHANNEL&&ch<=HMI_COL_BLANK_CHANNEL;}
#define HMI_CAP_CHANNEL (PARAMS+1u) /* separate from three physical encoders */
#define HMI_CAP_Y (HMI_LOCK_Y+HMI_SET_PITCH)
#define HMI_CAP_END (HMI_CAP_Y+HMI_SET_HEIGHT)
typedef enum {
    HMI_KEY_NONE = 0, HMI_KEY_DEL = 127, HMI_KEY_CANCEL = 128, HMI_KEY_APPLY
} HmiKey;
typedef struct {
    char draft[HMI_KEYPAD_MAX + 1u];
    uint8_t channel, length;
    uint32_t maximum; /* dynamic width limit captured when modal opens */
    bool replace_first, error, width_ms;
    uint8_t focus; /* 0..11, 12 means touch-only */
} HmiKeypad;

static inline uint8_t hmi_keypad_fraction(const HmiKeypad *k)
{
    return (k->channel == HMI_VCAL_CHANNEL || k->channel == HMI_ICAL_CHANNEL || k->channel == HMI_ENERGY_LIMIT_CHANNEL || k->channel == HMI_POWER_LIMIT_CHANNEL || k->channel == HMI_COL_LIMIT_CHANNEL) ? 1u : k->channel == PERIOD ? (k->width_ms ? 3u : 0u) :
        k->channel == FREQUENCY ? 2u : 0u;
}
#define HMI_HOME_HIT_TOP 37u
#define HMI_HOME_HIT_HEIGHT 28u
#define HMI_HOME_FIELD_PITCH 32u
#define HMI_HOME_FIELD_Y (HMI_HOME_HIT_TOP+(HMI_HOME_HIT_HEIGHT-23u)/2u)
#define HMI_HOME_LIMIT_Y 198u
#define HMI_HOME_OUTPUT_Y 236u
#define HMI_HOME_ACTION_H 34u
static inline bool hmi_home_action_hit(uint16_t x,uint16_t y,uint16_t top){
    return x>=HMI_SET_X&&x<HMI_SET_X+HMI_SET_WIDTH&&y>=top&&y<top+HMI_HOME_ACTION_H;
}
static inline uint8_t hmi_home_touch_channel(uint16_t x, uint16_t y)
{
    if(x<HMI_SET_X||x>=HMI_SET_X+HMI_SET_WIDTH||y<HMI_HOME_HIT_TOP)return PARAMS;
    uint16_t offset=y-HMI_HOME_HIT_TOP;
    uint16_t row=offset/HMI_HOME_FIELD_PITCH;
    if(row>=3u||offset%HMI_HOME_FIELD_PITCH>=HMI_HOME_HIT_HEIGHT)return PARAMS;
    return (uint8_t)(SUPPLY-row);
}
static inline bool hmi_lock_hit(uint16_t x, uint16_t y)
{
    return hmi_set_button_hit(x,y,HMI_LOCK_Y);
}
static inline uint8_t hmi_modal_footer_key(uint16_t x, uint16_t y)
{
    if (x >= 240u || y < HMI_NAV_Y || y >= 320u) return HMI_KEY_NONE;
    if (x < 116u) return HMI_KEY_CANCEL;
    if (x >= 124u) return HMI_KEY_APPLY;
    return HMI_KEY_NONE;
}
static inline uint8_t hmi_keypad_hit(uint16_t x, uint16_t y)
{
    static const uint8_t keys[] = {'7','8','9','4','5','6','1','2','3','.','0',HMI_KEY_DEL};
    if (x >= 240u || y >= 320u) return HMI_KEY_NONE;
    if (y >= HMI_NAV_Y) return hmi_modal_footer_key(x,y);
    if (y < HMI_KEYPAD_Y || y >= HMI_KEYPAD_Y + 4u * HMI_KEYPAD_KEY_H) return HMI_KEY_NONE;
    return keys[(y-HMI_KEYPAD_Y)/HMI_KEYPAD_KEY_H*3u+x/HMI_KEYPAD_KEY_W];
}
static inline bool hmi_keypad_open(HmiKeypad *k, const HmiParameters *p, uint8_t ch, uint32_t now)
{
    if (p->locked || (ch >= PARAMS && ch != HMI_CAP_CHANNEL)) return false;
    *k = (HmiKeypad){.channel = ch, .replace_first = true, .focus=12,
        .maximum=ch==HMI_CAP_CHANNEL?SW_CAP_MAX:(uint32_t)hmi_parameter_edit_max(p,ch),
        .width_ms = ch == PERIOD && hmi_parameter_width_ms(p, now)};
    char field[13];
    hmi_ui_number(field, ch==HMI_CAP_CHANNEL?p->capacitance_uF:(uint32_t)p->requested[ch],
                  ch==HMI_CAP_CHANNEL?5u:hmi_parameter_digits(ch),
                  hmi_keypad_fraction(k), true, -1);
    uint8_t i = 0;
    while (field[i] == ' ') ++i;
    while (field[i] && k->length < HMI_KEYPAD_MAX)
        k->draft[k->length++] = field[i++];
    return true;
}
static inline bool hmi_limit_keypad_open(HmiKeypad *k,uint8_t ch,uint32_t value){
    uint32_t max=ch==HMI_COL_LIMIT_CHANNEL?200u:ch==HMI_COL_BLANK_CHANNEL?200u:99990u;
    if(!hmi_limit_channel(ch)||value>max)return false;
    *k=(HmiKeypad){.channel=ch,.maximum=max,.focus=12,.replace_first=true};
    char field[13];hmi_ui_number(field,value,ch==HMI_COL_BLANK_CHANNEL?6:5,hmi_keypad_fraction(k),true,-1);
    uint8_t i=0;while(field[i]==' ')++i;
    while(field[i])k->draft[k->length++]=field[i++];
    return true;
}
static inline void hmi_keypad_input(HmiKeypad *k, uint8_t key)
{
    if (key == HMI_KEY_DEL) {
        if (k->replace_first) k->length = 0;
        else if (k->length) --k->length;
        k->draft[k->length] = '\0';
        k->replace_first = false;
        k->error = false;
        return;
    }
    if (!(key >= '0' && key <= '9') && key != '.') return;
    if (key == '.' && !hmi_keypad_fraction(k)) return;
    if (k->replace_first) {
        k->length = 0;
        k->draft[0] = '\0';
        k->replace_first = false;
    }
    if (key == '.') {
        for (uint8_t i = 0; i < k->length; ++i)
            if (k->draft[i] == '.') return;
        if (!k->length) k->draft[k->length++] = '0';
    }
    if (k->length < HMI_KEYPAD_MAX) {
        k->draft[k->length++] = (char)key;
        k->draft[k->length] = '\0';
        k->error = false;
    }
}
static inline bool hmi_keypad_value(const HmiKeypad *k, int32_t *value)
{
    if ((k->channel >= PARAMS && k->channel != HMI_CAP_CHANNEL && k->channel != HMI_VCAL_CHANNEL && k->channel != HMI_ICAL_CHANNEL && !hmi_limit_channel(k->channel)) || !k->length || k->length > HMI_KEYPAD_MAX) return false;
    uint8_t frac = hmi_keypad_fraction(k), after = 0;
    uint32_t n = 0, max = k->maximum;
    bool dot = false, digits = false;
    for (uint8_t i = 0; i < k->length; ++i) {
        char c = k->draft[i];
        if (c == '.' && !dot && frac) { dot = true; continue; }
        if (c < '0' || c > '9' || (dot && ++after > frac)) return false;
        uint32_t d = (uint32_t)(c-'0');
        if (n > (max-d)/10u) return false;
        n = n*10u+d;
        digits = true;
    }
    if (!digits || (dot && !after)) return false;
    while (after < frac) {
        if (n > max/10u) return false;
        n *= 10u;
        ++after;
    }
    if (n < (k->channel==HMI_CAP_CHANNEL?SW_CAP_MIN:(k->channel==HMI_VCAL_CHANNEL||k->channel==HMI_ICAL_CHANNEL||hmi_limit_channel(k->channel))?0u:(uint32_t)hmi_parameter_min(k->channel)) || n > max) return false;
    *value = (int32_t)n;
    return true;
}
static inline bool hmi_keypad_apply(HmiKeypad *k, HmiParameters *p)
{
    int32_t n;
    bool ok = hmi_keypad_value(k, &n) && (k->channel==HMI_CAP_CHANNEL?
        hmi_cap_set(p,(uint32_t)n):hmi_parameter_set(p, k->channel, n));
    k->error = !ok;
    return ok;
}

#endif



