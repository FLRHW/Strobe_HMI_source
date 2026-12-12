/* Stage 3 row-based dashboard. RGB565 palette is intentionally provisional. */
#include "hmi_screen.h"
#include "ILI9341_driver.h"
#include "fonts.h"
#include "stm32g4xx_ll_dma.h"
#include <string.h>

#define UI_COLS 21u
#define UI_ROWS 13u
#define UI_X 4u
#define UI_Y 6u
#define UI_PITCH 24u
#define UI_BG BLACK
#define UI_TITLE WHITE
#define UI_REQ TURQUOISE
#define UI_MEAS GREEN
#define UI_WARN YELLOW
#define UI_MUTED 0x9cf3u
#define UI_TAB 0x2945u
#define UI_ACTIVE_TAB 0x0473u

typedef struct {
    char text[UI_COLS + 1];
    uint16_t color;
    int8_t underline;
} UiRow;

static UiRow cache[UI_ROWS];
static uint16_t pending = 0x1fffu;
static uint8_t cursor;
static uint8_t previous_view = 0xffu;
static bool nav_changed;
static HmiPage last_page;

static void put(UiRow *r, uint8_t col, const char *s)
{
    while (col < UI_COLS && *s) r->text[col++] = *s++;
}

static void digits(char *out, uint32_t value, uint8_t count)
{
    out[count] = '\0';
    while (count) { out[--count] = (char)('0' + value % 10u); value /= 10u; }
}

static void right_value(UiRow *r, const char *label, uint32_t value,
                        uint8_t count, uint8_t fraction, const char *unit, bool valid)
{
    char number[12], formatted[13];
    digits(number, value, count);
    uint8_t j = 0;
    for (uint8_t i = 0; i < count; ++i) {
        if (fraction && i == count - fraction) formatted[j++] = '.';
        formatted[j++] = valid ? number[i] : '-';
    }
    formatted[j] = '\0';
    put(r, 0, label);
    put(r, (uint8_t)(18u-j), formatted);
    put(r, 19, unit);
}

static void requested(UiRow *r, const HmiParameters *p, uint8_t ch, uint32_t now)
{
    static const char *const labels[] = {"WIDTH", "FREQUENCY", "SUPPLY"};
    static const char *const units[] = {"ms", "Hz", "V"};
    static const uint8_t fractions[] = {3,2,0};
    uint8_t frac = fractions[ch];
    right_value(r, labels[ch], (uint32_t)p->requested[ch],
                hmi_parameter_digits(ch), frac, units[ch], true);
    r->color = UI_REQ;
    if (hmi_parameter_active(p, ch, now)) {
        uint8_t digit = p->digit[ch];
        r->underline = (int8_t)(17u - digit - (frac && digit >= frac ? 1u : 0u));
    }
}

static void measured(UiRow *r, const HmiMeasurements *m, const HmiLinkStatus *link, uint8_t id)
{
    static const char *const labels[] = {"BUS","POWER","IPEAK","ENERGY","BRES","VCOL"};
    static const char *const units[] = {"V","W","A","J","V","V"};
    static const uint8_t count[] = {4,4,3,3,4,3};
    bool valid = link->recent && (m->valid & (1u << id));
    right_value(r, labels[id], m->value[id], count[id], 0, units[id], valid);
    r->color = valid ? UI_MEAS : UI_MUTED;
}

static UiRow row_for(HmiPage page, uint8_t row, const HmiParameters *p,
    const HmiMeasurements *m, const HmiLinkStatus *link, HmiTouchView t, uint32_t now)
{
    UiRow r = {.color = UI_TITLE, .underline = -1};
    memset(r.text, ' ', UI_COLS);
    r.text[UI_COLS] = '\0';
    if (row == 12) return r; /* navigation has its own four colored segments */
    if (page == HMI_CAL) {
        if (row == 0) put(&r, 1, "TOUCH CALIBRATION");
        else if (t.calibrating) {
            if ((t.target < 2 && row == 1) || (t.target == 2 && row == 10)) {
                put(&r, t.target == 0 ? 1 : 19, "+");
                r.color = UI_WARN;
            }
            if (row == 3) put(&r, 1, "TAP + THEN RELEASE");
            if (row == 5) put(&r, 1, "Short SUP: cancel");
            if (row == 7) put(&r, 1, link->recent ? "RX RECENT" : "RX WAIT/STALE");
        } else {
            if (row == 3) {
                put(&r, 1, t.result > 0 ? "TOUCH CAL OK" : t.result < 0 ? "TOUCH CAL FAILED" : "CALIBRATION");
                r.color = t.result > 0 ? UI_MEAS : UI_WARN;
            }
            if (row == 5 && t.point_valid) {
                char xy[9];
                digits(xy, t.x, 3); xy[3] = ',';
                digits(xy+4, t.y, 3);
                put(&r, 1, "TOUCH "); put(&r, 7, xy);
            }
            if (row == 7) put(&r, 1, "Short SUP: back");
            if (row == 9) put(&r, 1, "RAM only");
        }
        return r;
    }
    if (row == 0) {
        static const char *const titles[] = {"1 kV STROBE","MEASUREMENTS","SETTINGS","DIAGNOSTICS"};
        put(&r, (uint8_t)((UI_COLS-strlen(titles[page]))/2), titles[page]);
    } else if (row == 1) {
        put(&r, 0, link->recent ? "RX RECENT" : "RX WAIT/STALE");
        r.color = link->recent ? UI_MEAS : UI_WARN;
    } else if (page == HMI_HOME) {
        if (row >= 2 && row <= 4) requested(&r, p, (uint8_t)(4u-row), now);
        if (row == 5) {
            uint32_t width = (uint32_t)p->requested[PERIOD];
            uint32_t est = hmi_est_width(width, (uint32_t)p->requested[FREQUENCY]);
            right_value(&r, "EST WIDTH", est, 6, 3, "ms", true);
            r.color = est < width ? UI_WARN : UI_MUTED;
        }
        if (row == 6 && hmi_est_width((uint32_t)p->requested[PERIOD], (uint32_t)p->requested[FREQUENCY]) < (uint32_t)p->requested[PERIOD]) {
            put(&r, 0, "WIDTH LIMITED (EST)");
            r.color = UI_WARN;
        }
        if (row == 8) measured(&r, m, link, BUS);
        if (row == 9) measured(&r, m, link, IPEAK);
    } else if (page == HMI_MEAS) {
        if (row >= 3 && row <= 8) measured(&r, m, link, (uint8_t)(row-3u));
        if (row == 10) { put(&r, 0, "Not a safety signal"); r.color = UI_MUTED; }
    } else if (page == HMI_SETTINGS) {
        if (row == 2) { put(&r, 0, "CALIBRATE TOUCH"); r.color = UI_REQ; }
        if (row == 3) put(&r, 0, "Tap or short SUP");
        if (row == 5) put(&r, 0, t.calibrated ? "Touch: calibrated" : "Touch: not calibrated");
        if (row == 7) put(&r, 0, "Hold SUP: next page");
        if (row == 9) { put(&r, 0, "RAM calibration"); r.color = UI_MUTED; }
    } else if (page == HMI_DIAG) {
        if (row == 3) {
            put(&r, 0, "Frame:");
            put(&r, 8, !link->recent ? "--" : m->format.confirmed == 19 ? "19 bytes" : "10 bytes");
        }
        if (row == 4) put(&r, 0, "USB CDC: READ ONLY");
        if (row == 5) put(&r, 0, t.calibrated ? "Touch: calibrated" : "Touch: not calibrated");
        if (row == 7) {
            char up[11];
            digits(up, now / 1000u, 7);
            put(&r, 0, "Uptime:"); put(&r, 9, up); put(&r, 17, "s");
        }
        if (row == 9) put(&r, 0, "No output status");
    }
    return r;
}

static void draw_nav(HmiPage page, HmiTouchView t)
{
    static const char *const names[] = {"HOME ","MEAS "," SET ","DIAG "};
    if (page == HMI_CAL) {
        ILI9341_DrawStringD(UI_X, HMI_NAV_Y, t.calibrating ? "                     " : "        BACK         ", UI_TITLE, UI_BG);
        return;
    }
    /* Five glyphs per tab; physical hitboxes are 60 pixels wide. */
    for (uint8_t i = 0; i < 4; ++i)
        ILI9341_DrawStringD((uint16_t)(i*60u+2u), HMI_NAV_Y, names[i],
            UI_TITLE, page == (HmiPage)i ? UI_ACTIVE_TAB : UI_TAB);
}

void hmi_screen_init(void)
{
    ILI9341_Init();
    ILI9341_FillScreen(UI_BG);
}

bool hmi_screen_service(HmiPage page, const HmiParameters *p,
    const HmiMeasurements *m, const HmiLinkStatus *link, HmiTouchView t, uint32_t now)
{
    /* A new page/target must be visible before input is accepted. */
    uint8_t key = (uint8_t)page;
    if (page == HMI_CAL) key = (uint8_t)(10u + (t.calibrating ? t.target : 3u));
    if (key != previous_view) {
        previous_view = key;
        pending = 0x1fffu;
        cursor = 0;
        nav_changed = true;
        last_page = page;
    }
    if (LL_DMA_IsEnabledChannel(DMA1, LL_DMA_CHANNEL_2)) return pending == 0;
    for (uint8_t n = 0; n < UI_ROWS; ++n) {
        uint8_t row = cursor;
        cursor = (uint8_t)((cursor+1u)%UI_ROWS);
        uint16_t bit = (uint16_t)(1u << row);
        if (row == 12) {
            if (nav_changed) {
                draw_nav(last_page, t);
                nav_changed = false;
                pending &= (uint16_t)~bit;
                break;
            }
            continue;
        }
        UiRow r = row_for(page,row,p,m,link,t,now);
        if ((pending & bit) || cache[row].color != r.color ||
            cache[row].underline != r.underline || memcmp(cache[row].text,r.text,UI_COLS)) {
            uint16_t y = (uint16_t)(UI_Y+UI_PITCH*row);
            ILI9341_DrawStringD(UI_X,y,r.text,r.color,UI_BG);
            if (r.underline >= 0) drawTrace((uint16_t)(UI_X+CHARWIDTH*r.underline),y+CHARHEIGHT-1u,UI_TITLE);
            cache[row] = r;
            pending &= (uint16_t)~bit;
            break;
        }
    }
    return pending == 0;
}
