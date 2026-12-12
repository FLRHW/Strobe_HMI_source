#include "hmi_encoder.h"

uint8_t hmi_encoder_bin(uint16_t adc)
{
    static const uint16_t thresholds[] = {393, 944, 1501, 2046, 2603, 3195, 3979};
    int8_t left = 0, right = 6;
    while (left <= right) {
        int8_t mid = left + (right - left) / 2;
        if (adc < thresholds[mid]) right = mid - 1;
        else left = mid + 1;
    }
    return (uint8_t)left;
}

static bool insert(HmiEncoder *state, uint8_t bin)
{
    if (state->history[0] == bin) return false;
    for (uint8_t i = HMI_ENCODER_HISTORY - 1; i > 0; --i)
        state->history[i] = state->history[i - 1];
    state->history[0] = bin;
    return true;
}

HmiEncoderEvent hmi_encoder_sample(HmiEncoder *state, uint16_t adc)
{
    static const uint8_t patterns[2][5] = {
        {7,5,4,6,7}, {7,6,4,5,7}
    };
    uint8_t bin = hmi_encoder_bin(adc);
    /* Button qualification is handled separately using elapsed time.
     * Do not carry a partial rotary gesture across a button press. */
    if (bin <= 3) {
        *state = (HmiEncoder){0};
        return HMI_ENCODER_NONE;
    }
    if (bin != state->previous_bin) {
        state->previous_bin = bin;
        state->count = 1;
        return HMI_ENCODER_NONE;
    }
    if (state->count++ < HMI_ENCODER_SETTLE) return HMI_ENCODER_NONE;
    state->count = HMI_ENCODER_SETTLE;
    if (!insert(state, bin)) return HMI_ENCODER_NONE;
    for (uint8_t action = 0; action < 2; ++action) {
        bool match = true;
        for (uint8_t i = 0; i < 5; ++i) {
            if (state->history[i] != patterns[action][i]) {
                match = false;
                break;
            }
        }
        if (match) {
            insert(state, 0);
            return (HmiEncoderEvent)(action + 1u);
        }
    }
    return HMI_ENCODER_NONE;
}
