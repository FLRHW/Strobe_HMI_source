/* XPT2046-compatible touch transport and local diagnostic/calibration.
 * Adapted from Desk Controller; all calls in foreground only. */
#include "hmi_touch.h"
#include "hmi_screen.h"
#include "hmi_logic.h"
#include "main.h"
#include "ILI9341_driver.h"
#include <stddef.h>

#define TOUCH_PERIOD_MS 25u
#define TOUCH_HOLD_MS 1000u
#define TOUCH_CAL_TIMEOUT_MS 20000u
#define TOUCH_SPI_LIMIT 100000u
#define TOUCH_IRQ LL_GPIO_PIN_4

static HmiTouchCalibration calibration;
static bool calibrated, init_pending = true;
static uint32_t last_point;
static uint16_t shown_x, shown_y;
static bool shown;
static uint32_t last_poll, hold_start, cal_start;
static bool holding, calibrating, wait_release, sampled;
static uint8_t target, stable;
static uint16_t previous_x, previous_y;
static uint16_t raw[3][2];
static const uint16_t points[3][2] = {{15,31},{224,31},{224,280}};

static bool pressed(void)
{
    return !LL_GPIO_IsInputPinSet(GPIOB, TOUCH_IRQ);
}

static void cs_delay(void)
{
    for (unsigned i = 0; i < 160; ++i) __NOP();
}

static bool transfer(uint8_t tx, uint8_t *rx)
{
    uint32_t n = TOUCH_SPI_LIMIT;
    while (!LL_SPI_IsActiveFlag_TXE(SPI1)) if (--n == 0) return false;
    LL_SPI_TransmitData8(SPI1, tx);
    n = TOUCH_SPI_LIMIT;
    while (!LL_SPI_IsActiveFlag_RXNE(SPI1)) if (--n == 0) return false;
    *rx = LL_SPI_ReceiveData8(SPI1);
    return true;
}

static bool read12(uint8_t cmd, uint16_t *value)
{
    uint8_t dummy, hi, lo;
    if (!transfer(cmd, &dummy) || !transfer(0, &hi) || !transfer(0, &lo)) return false;
    *value = (((uint16_t)hi << 8 | lo) >> 3) & 0xfffu;
    return true;
}

static bool average(uint8_t cmd, uint16_t *value)
{
    uint16_t v;
    uint32_t sum = 0;
    if (!read12(cmd, &v)) return false;
    for (unsigned i = 0; i < 5; ++i) {
        if (!read12(cmd, &v)) return false;
        sum += v;
    }
    *value = (uint16_t)(sum / 5u);
    return true;
}

/* Do not claim the bus while a display DMA is pending; just retry next poll.
 * Restore the exact original LCD prescaler after every transaction. */
static bool begin(uint32_t *saved)
{
    if (LL_DMA_IsEnabledChannel(DMA1, LL_DMA_CHANNEL_2)) return false;
    if (!ILI9341_TryWaitForIdle()) return false;
    LL_GPIO_SetOutputPin(DISP_CS_GPIO_Port, DISP_CS_Pin);
    *saved = LL_SPI_GetBaudRatePrescaler(SPI1);
    LL_SPI_Disable(SPI1);
    LL_SPI_SetBaudRatePrescaler(SPI1, LL_SPI_BAUDRATEPRESCALER_DIV128);
    LL_SPI_SetRxFIFOThreshold(SPI1, LL_SPI_RX_FIFO_TH_QUARTER);
    LL_SPI_Enable(SPI1);
    LL_GPIO_ResetOutputPin(TCH_CS_GPIO_Port, TCH_CS_Pin);
    __DSB();
    cs_delay();
    return true;
}

static bool end(uint32_t saved)
{
    bool ok = ILI9341_TryWaitForIdle();
    LL_GPIO_SetOutputPin(TCH_CS_GPIO_Port, TCH_CS_Pin);
    __DSB();
    cs_delay();
    LL_SPI_Disable(SPI1);
    LL_SPI_SetBaudRatePrescaler(SPI1, saved);
    LL_SPI_Enable(SPI1);
    return ok;
}

static bool sample(uint16_t *x, uint16_t *y)
{
    uint32_t saved;
    uint16_t z1, z2;
    if (!pressed() || !begin(&saved)) return false;
    bool ok = read12(0xb0, &z1) && read12(0xc0, &z2) &&
              z1 >= 80 && z2 > z1 && z2 < 4095 &&
              average(0xd0, x) && average(0x90, y);
    bool ended = end(saved);
    return ok && ended && pressed() && *x > 0 && *x < 4095 && *y > 0 && *y < 4095;
}

void hmi_touch_init(void)
{
    /* Pull-up makes an unpopulated/open IRQ inactive. No touch-based controls. */
    LL_GPIO_SetPinMode(GPIOB, TOUCH_IRQ, LL_GPIO_MODE_INPUT);
    LL_GPIO_SetPinPull(GPIOB, TOUCH_IRQ, LL_GPIO_PULL_UP);
    LL_GPIO_SetOutputPin(TCH_CS_GPIO_Port, TCH_CS_Pin);
    init_pending = true;
}

static void finish_cal(bool success)
{
    hmi_screen_touch_marker(target, false);
    calibrating = false;
    holding = false;
    wait_release = true;
    stable = 0;
    sampled = false;
    shown = false;
    hmi_screen_touch_message(success ? "TOUCH CAL OK" : "TOUCH CAL FAILED");
}

void hmi_touch_poll(uint32_t now)
{
    if (!hmi_elapsed(now, last_poll, TOUCH_PERIOD_MS)) return;
    last_poll = now;
    // First screen render can still own DMA; initialize once when the bus is idle.
    if (LL_DMA_IsEnabledChannel(DMA1, LL_DMA_CHANNEL_2)) return;
    if (init_pending) {
        uint32_t saved;
        uint16_t unused;
        if (!begin(&saved)) return;
        (void)read12(0xb0, &unused);
        (void)end(saved);
        init_pending = false;
        return;
    }
    if (calibrating && hmi_elapsed(now, cal_start, TOUCH_CAL_TIMEOUT_MS)) {
        finish_cal(false);
        return;
    }
    if (!pressed()) {
        holding = false;
        if (calibrating && sampled) {
            hmi_screen_touch_marker(target, false);
            sampled = false;
            stable = 0;
            if (++target == 3) {
                HmiTouchCalibration next;
                bool ok = hmi_touch_cal_build(&next, (const uint16_t (*)[2])raw, points);
                if (ok) { calibration = next; calibrated = true; }
                finish_cal(ok);
                return;
            }
            hmi_screen_touch_marker(target, true);
        }
        wait_release = false;
        stable = 0;
        return;
    }
    if (wait_release || sampled) return;
    uint16_t x, y;
    if (!sample(&x, &y)) { holding = false; stable = 0; return; }
    if (calibrating) {
        /* Require three nearby readings, then a release before the next target. */
        int dx = (int)x - previous_x, dy = (int)y - previous_y;
        if (stable == 0 || dx < -80 || dx > 80 || dy < -80 || dy > 80) stable = 1;
        else ++stable;
        previous_x = x; previous_y = y;
        if (stable >= 3) {
            raw[target][0] = x; raw[target][1] = y;
            sampled = true;
        }
        return;
    }
    if (!holding) { holding = true; hold_start = now; }
    if (hmi_elapsed(now, hold_start, TOUCH_HOLD_MS)) {
        calibrating = true;
        cal_start = now;
        target = 0; stable = 0; sampled = false;
        wait_release = true;
        hmi_screen_touch_message("TAP + THEN RELEASE");
        hmi_screen_touch_marker(0, true);
        return;
    }
    if (calibrated && hmi_touch_cal_apply(&calibration, x, y, &x, &y) &&
        (!shown || (hmi_elapsed(now, last_point, 100u) && (x != shown_x || y != shown_y)))) {
        hmi_screen_touch_point(x, y);
        shown = true; shown_x = x; shown_y = y; last_point = now;
    }
}
