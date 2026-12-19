/* XPT2046-compatible touch transport and local diagnostic/calibration.
 * Adapted from Desk Controller; all calls in foreground only. */
#include "hmi_touch.h"
#include "hmi_cal_store.h"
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
static HmiTouchView view;
static uint16_t tap_x, tap_y;
static bool tap_valid;
static uint32_t last_poll, hold_start, cal_start;
static bool holding, calibrating, wait_release, sampled, cal_hold;
static uint8_t target, stable;
static uint16_t previous_x, previous_y;
static uint16_t raw[3][2];
static const uint16_t points[3][2] = {{20,41},{218,41},{218,233}};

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
    calibrated = hmi_cal_load(&calibration);
    view.saved = calibrated;
    init_pending = true;
}

void hmi_touch_discard(void)
{
    holding = false;
    tap_valid = false;
    wait_release = true;
}

void hmi_touch_start(uint32_t now)
{
    hmi_touch_discard();
    calibrating = true;
    cal_hold = false;
    cal_start = now;
    target = 0;
    stable = 0;
    sampled = false;
    view.result = 0;
    view.point_valid = false;
}

void hmi_touch_cancel(void)
{
    calibrating = false;
    cal_hold = false;
    stable = 0;
    sampled = false;
    hmi_touch_discard();
}

HmiTouchView hmi_touch_view(void)
{
    view.calibrated = calibrated;
    view.calibrating = calibrating;
    view.target = target;
    return view;
}

static void finish_cal(bool success)
{
    hmi_touch_cancel();
    view.result = success ? 1 : -1;
    view.point_valid = false;
}

bool hmi_touch_due(uint32_t now){return hmi_elapsed(now,last_poll,TOUCH_PERIOD_MS);}

HmiTouchEvent hmi_touch_poll(uint32_t now, bool ready)
{
    if (!hmi_touch_due(now)) return HMI_TOUCH_NONE;
    /* Do not consume the poll deadline while LCD owns SPI. Foreground
     * reserves the next free slot by deferring new display DMA while due. */
    if (LL_DMA_IsEnabledChannel(DMA1, LL_DMA_CHANNEL_2)) return HMI_TOUCH_NONE;
    last_poll = now;
    if (init_pending) {
        uint32_t saved;
        uint16_t unused;
        if (!begin(&saved)) return HMI_TOUCH_NONE;
        (void)read12(0xb0, &unused);
        (void)end(saved);
        init_pending = false;
        return HMI_TOUCH_NONE;
    }
    if (calibrating && hmi_elapsed(now, cal_start, TOUCH_CAL_TIMEOUT_MS)) {
        finish_cal(false);
        return HMI_TOUCH_NONE;
    }
    bool down=pressed();
    if(calibrating&&!wait_release){
        if(down&&!cal_hold){cal_hold=true;hold_start=now;}
        if(cal_hold&&hmi_elapsed(now,hold_start,3000u)){hmi_touch_cancel();return HMI_TOUCH_CAL_CANCEL;}
        if(!down)cal_hold=false;
    }
    if (!down) {
        bool short_tap = ready && holding && tap_valid && !wait_release &&
                         !hmi_elapsed(now, hold_start, TOUCH_HOLD_MS);
        holding = false;
        tap_valid = false;
        if (calibrating && sampled) {
            sampled = false;
            stable = 0;
            if (++target == 3) {
                HmiTouchCalibration next;
                bool ok = hmi_touch_cal_build(&next, (const uint16_t (*)[2])raw, points);
                if (ok) {
                    // Persist only here, after the final qualified tap/release.
                    // On failure retain usable RAM calibration; report unsaved.
                    view.saved = hmi_cal_save(&next);
                    calibration = next;
                    calibrated = true;
                }
                finish_cal(ok);
                return HMI_TOUCH_NONE;
            }
        }
        wait_release = false;
        stable = 0;
        if (!calibrating && short_tap) {
            view.x = tap_x;
            view.y = tap_y;
            view.point_valid = true;
            return HMI_TOUCH_TAP;
        }
        return HMI_TOUCH_NONE;
    }
    if (!ready) { hmi_touch_discard(); return HMI_TOUCH_NONE; }
    if (wait_release || sampled) return HMI_TOUCH_NONE;
    uint16_t x, y;
    if (!sample(&x, &y)) {
        /* Retry initial unqualified contact on a later poll. Once a tap is
         * qualified, discard on an invalid sample rather than risk a drag. */
        if(!calibrating&&!holding&&!tap_valid)return HMI_TOUCH_NONE;
        holding = false;
        tap_valid = false;
        stable = 0;
        /* Do not reinterpret a failed/long contact as a second gesture. */
        if (!calibrating) wait_release = true;
        return HMI_TOUCH_NONE;
    }
    if (calibrating) {
        int dx = (int)x - previous_x, dy = (int)y - previous_y;
        if (stable == 0 || dx < -80 || dx > 80 || dy < -80 || dy > 80) stable = 1;
        else ++stable;
        previous_x = x; previous_y = y;
        if (stable >= 3) {
            raw[target][0] = x; raw[target][1] = y;
            sampled = true;
        }
        return HMI_TOUCH_NONE;
    }
    if (!holding) {
        holding = true;
        hold_start = now;
        tap_valid = false;
    }
    if (hmi_elapsed(now, hold_start, TOUCH_HOLD_MS)) {
        hmi_touch_discard();
        /* Keep the original uncalibrated hold shortcut; calibrated users use SET. */
        return calibrated ? HMI_TOUCH_NONE : HMI_TOUCH_CAL_REQUEST;
    }
    if (calibrated && hmi_touch_cal_apply(&calibration, x, y, &x, &y)) {
        if (!tap_valid) {
            tap_x = x; tap_y = y;
            tap_valid = true;
        } else {
            int dx = (int)x - tap_x, dy = (int)y - tap_y;
            if (dx < -20 || dx > 20 || dy < -20 || dy > 20) {
                hmi_touch_discard(); /* drag is not a button press */
            }
        }
    }
    return HMI_TOUCH_NONE;
}
