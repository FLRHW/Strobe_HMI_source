#ifndef HMI_LOGIC_H
#define HMI_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

/* Elapsed intervals must be shorter than the uint32_t clock wrap period. */
static inline bool hmi_elapsed(uint32_t now, uint32_t start, uint32_t interval)
{
    return (uint32_t)(now - start) >= interval;
}

/* Parameters are nonnegative and bounded by the existing wire limits. */
static inline int32_t hmi_step(int32_t value, uint8_t digit, bool increase,
                               int32_t minimum, int32_t maximum)
{
    int32_t step = 1;
    if (digit > 5) return value;
    while (digit--) step *= 10;
    int32_t result = increase ? value + step : value - step;
    if (result < minimum) return minimum;
    if (result > maximum) return maximum;
    return result;
}

#endif
