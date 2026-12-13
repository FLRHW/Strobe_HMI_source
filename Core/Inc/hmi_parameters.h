#ifndef HMI_PARAMETERS_H
#define HMI_PARAMETERS_H
#include "hmi_logic.h"
#include "hmi_encoder.h"
#include "strobe_wire.h"

/* Wire order and units: width (us), frequency (0.01 Hz), supply (V). */
enum ParamTypes { PERIOD, FREQUENCY, SUPPLY, PARAMS };
#define HMI_SELECT_MS 60000u
#define HMI_STEP_MS 5u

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
    static const int32_t limits[PARAMS] = {800000, 20000, 1000};
    return ch < PARAMS ? limits[ch] : 0;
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
        value > hmi_parameter_max(ch)) return false;
    p->requested[ch] = value;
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
                event == HMI_ENCODER_INCREASE, hmi_parameter_min(ch), hmi_parameter_max(ch));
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
