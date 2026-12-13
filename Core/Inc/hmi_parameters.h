#ifndef HMI_PARAMETERS_H
#define HMI_PARAMETERS_H
#include "hmi_logic.h"
#include "hmi_encoder.h"
#include "strobe_wire.h"

/* Wire order and units: width (us), frequency (0.01 Hz), supply (V). */
enum ParamTypes { PERIOD, FREQUENCY, SUPPLY, PARAMS };
#define HMI_SELECT_MS 60000u
#define HMI_STEP_MS 5u
#define HMI_WIDTH_MAX_US 999999u
#define HMI_FREQ_MAX_CHZ 29999u

typedef struct {
    int32_t requested[PARAMS];
    uint32_t last_action[PARAMS];
    uint8_t digit[PARAMS];
    bool selected[PARAMS];
    uint8_t dirty;
    bool locked;
    uint16_t capacitance_uF;
    bool cap_selected; /* user edit or initial peer configuration adopted */
    bool width_edit_ms; /* unit latched for the current encoder selection */
} HmiParameters;

#define HMI_PARAMETERS_INITIAL {  .requested = {20, 100, 600}, .capacitance_uF=SW_CAP_DEFAULT }

static inline int32_t hmi_parameter_min(uint8_t ch)
{
    static const int32_t limits[PARAMS] = {10, 5, 400};
    return ch < PARAMS ? limits[ch] : 0;
}
static inline int32_t hmi_parameter_max(uint8_t ch)
{
    static const int32_t limits[PARAMS] = {HMI_WIDTH_MAX_US, HMI_FREQ_MAX_CHZ, 1000};
    return ch < PARAMS ? limits[ch] : 0;
}
/* Same integer rounding as the present main controller. Local edit bounds
 * intentionally exceed current main acceptance bounds; do not alter codec. */
static inline uint32_t hmi_width_limit(uint32_t freq){
    if(!freq)return 0;
    uint32_t limit=50u*(1000000u/freq);
    return limit<HMI_WIDTH_MAX_US?limit:HMI_WIDTH_MAX_US;
}
static inline int32_t hmi_parameter_edit_max(const HmiParameters *p,uint8_t ch){
    return ch==PERIOD?(int32_t)hmi_width_limit((uint32_t)p->requested[FREQUENCY]):hmi_parameter_max(ch);
}
static inline void hmi_parameter_fit_width(HmiParameters *p){
    int32_t limit=hmi_parameter_edit_max(p,PERIOD);
    if(p->requested[PERIOD]>limit){
        p->requested[PERIOD]=limit;
        p->selected[PERIOD]=false;
        p->dirty|=1u<<PERIOD;
    }
}
static inline void hmi_parameter_lock(HmiParameters *p, bool locked)
{
    p->locked = locked;
    for (uint8_t i = 0; i < PARAMS; ++i) p->selected[i] = false;
    p->dirty = (1u << PARAMS) - 1u;
}
/* All direct edits pass this shared integer range and lock check. */
static inline bool hmi_parameter_set(HmiParameters *p, uint8_t ch, int32_t value)
{
    if (p->locked || ch >= PARAMS || value < hmi_parameter_min(ch) ||
        value > hmi_parameter_edit_max(p,ch)) return false;
    p->requested[ch] = value;
    if(ch==FREQUENCY)hmi_parameter_fit_width(p);
    p->selected[ch] = false;
    p->dirty |= (uint8_t)(1u << ch);
    return true;
}

static inline bool hmi_cap_set(HmiParameters *p,uint32_t c){
    if(p->locked||!sw_cap_valid(c))return false;
    p->capacitance_uF=(uint16_t)c;p->cap_selected=true;return true;
}
static inline uint8_t hmi_parameter_digits(uint8_t ch)
{
    static const uint8_t digits[PARAMS] = {6, 5, 4};
    return digits[ch];
}

static inline bool hmi_parameter_active(const HmiParameters *p, uint8_t ch, uint32_t now)
{
    return ch < PARAMS && !p->locked && p->selected[ch] && !hmi_elapsed(now, p->last_action[ch], HMI_SELECT_MS);
}

/* Display-only unit choice; digit indexes always refer to wire-unit
 * powers of ten (1, 10, 100 ... microseconds). */
static inline bool hmi_width_ms(uint32_t us)
{
    return us >= 1000u;
}

static inline bool hmi_parameter_width_ms(const HmiParameters *p, uint32_t now)
{
    return hmi_parameter_active(p, PERIOD, now) ? p->width_edit_ms :
        hmi_width_ms((uint32_t)p->requested[PERIOD]);
}

static inline void hmi_parameter_event(HmiParameters *p, uint8_t ch, HmiEncoderEvent event, uint32_t now)
{
    if (p->locked || ch >= PARAMS || event == HMI_ENCODER_NONE) return;
    p->dirty |= (uint8_t)(1u << ch);
    bool active = hmi_parameter_active(p, ch, now);
    switch (event) {
    case HMI_ENCODER_INCREASE:
    case HMI_ENCODER_DECREASE:
        if (active && hmi_elapsed(now, p->last_action[ch], HMI_STEP_MS)) {
            p->requested[ch] = hmi_step(p->requested[ch], p->digit[ch],
                event == HMI_ENCODER_INCREASE, hmi_parameter_min(ch), hmi_parameter_edit_max(p,ch));
            if(ch==FREQUENCY)hmi_parameter_fit_width(p);
            p->last_action[ch] = now;
        }
        break;
    case HMI_ENCODER_BUTTON:
        /* Input layer emits one qualified button event per physical press. */
        if (ch == PERIOD && !active)
            p->width_edit_ms = hmi_width_ms((uint32_t)p->requested[PERIOD]);
        if (active && ++p->digit[ch] >= hmi_parameter_digits(ch)) p->digit[ch] = 0;
        p->selected[ch] = true;
        p->last_action[ch] = now;
        break;
    default:
        break;
    }
}

static inline void hmi_parameter_expire(HmiParameters *p, uint8_t ch, uint32_t now)
{
    if (p->selected[ch] && !hmi_parameter_active(p, ch, now)) {
        p->selected[ch] = false;
        p->dirty |= (uint8_t)(1u << ch);
    }
}

#endif
