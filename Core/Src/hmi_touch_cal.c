/* Affine calibration adapted from Desk_controller_source/Core/Src/touch_calibration.c. */
#include "hmi_touch_cal.h"
#include <stddef.h>
#include <limits.h>
#define Q16 65536LL
#define DISPWIDTH ((int)HMI_TOUCH_WIDTH)
#define DISPHEIGHT ((int)HMI_TOUCH_HEIGHT)
static int64_t magnitude(int64_t v) { return v < 0 ? -v : v; }

bool hmi_touch_cal_valid(const HmiTouchCalibration *cal)
{
    if (cal == NULL) return false;
    for (unsigned i = 0; i < 6; ++i) {
        int64_t limit = (i == 2 || i == 5) ? 4096 * Q16 : 4 * Q16;
        if (magnitude(cal->c[i]) > limit) return false;
    }
    return magnitude((int64_t)cal->c[0] * cal->c[4] -
                     (int64_t)cal->c[1] * cal->c[3]) >= Q16;
}

bool hmi_touch_cal_build(HmiTouchCalibration *cal, const uint16_t raw[3][2],
                    const uint16_t screen[3][2])
{
    if (cal == NULL || raw == NULL || screen == NULL) return false;
    for (unsigned i = 0; i < 3; ++i) {
        if (raw[i][0] > 4095 || raw[i][1] > 4095 ||
            screen[i][0] >= DISPWIDTH || screen[i][1] >= DISPHEIGHT) return false;
    }
    int64_t dx1 = (int32_t)raw[1][0] - raw[0][0];
    int64_t dy1 = (int32_t)raw[1][1] - raw[0][1];
    int64_t dx2 = (int32_t)raw[2][0] - raw[0][0];
    int64_t dy2 = (int32_t)raw[2][1] - raw[0][1];
    int64_t det = dx1 * dy2 - dx2 * dy1;
    if (magnitude(det) < 100000) return false; /* Repeated/near-collinear taps. */
    HmiTouchCalibration next;
    for (unsigned axis = 0; axis < 2; ++axis) {
        int64_t ds1 = (int32_t)screen[1][axis] - screen[0][axis];
        int64_t ds2 = (int32_t)screen[2][axis] - screen[0][axis];
        int64_t a = (ds1 * dy2 - ds2 * dy1) * Q16 / det;
        int64_t b = (dx1 * ds2 - dx2 * ds1) * Q16 / det;
        int64_t c = screen[0][axis] * Q16 - a * raw[0][0] - b * raw[0][1];
        if (a < INT32_MIN || a > INT32_MAX || b < INT32_MIN || b > INT32_MAX ||
            c < INT32_MIN || c > INT32_MAX) return false;
        next.c[axis * 3] = (int32_t)a;
        next.c[axis * 3 + 1] = (int32_t)b;
        next.c[axis * 3 + 2] = (int32_t)c;
    }
    if (!hmi_touch_cal_valid(&next)) return false;
    *cal = next;
    return true;
}

bool hmi_touch_cal_apply(const HmiTouchCalibration *cal, uint16_t raw_x, uint16_t raw_y,
                    uint16_t *x, uint16_t *y)
{
    if (!hmi_touch_cal_valid(cal) || raw_x > 4095 || raw_y > 4095 || x == NULL || y == NULL)
        return false;
    int64_t sx = ((int64_t)cal->c[0] * raw_x + (int64_t)cal->c[1] * raw_y + cal->c[2]) / Q16;
    int64_t sy = ((int64_t)cal->c[3] * raw_x + (int64_t)cal->c[4] * raw_y + cal->c[5]) / Q16;
    /* Allow small edge excursions, but never turn far-off readings into button hits. */
    if (sx < -12 || sy < -12 || sx >= DISPWIDTH + 12 || sy >= DISPHEIGHT + 12)
        return false;
    *x = sx < 0 ? 0 : sx >= DISPWIDTH ? DISPWIDTH - 1 : (uint16_t)sx;
    *y = sy < 0 ? 0 : sy >= DISPHEIGHT ? DISPHEIGHT - 1 : (uint16_t)sy;
    return true;
}

