/* HMI-local persistent calibration, STM32G431K8 single-bank 64 KiB.
 * Only explicit successful manual calibration calls save. No option bytes,
 * mass erase, strobe setpoints or output state are stored/modified. */
#include "hmi_cal_store.h"
#include "main.h"
#include "stm32g4xx_hal_flash.h"
#include "stm32g4xx_hal_flash_ex.h"
#include "ILI9341_driver.h"
#include <string.h>

extern const uint8_t _hmi_nv_start[], _hmi_nv_end[];
#define NV_START 0x0800F800u
#define NV_END 0x08010000u
#define NV_PAGE 31u
_Static_assert(FLASH_PAGE_SIZE == HMI_CAL_PAGE_BYTES, "Wrong erase geometry");
_Static_assert(DISPWIDTH == HMI_TOUCH_WIDTH && DISPHEIGHT == HMI_TOUCH_HEIGHT &&
               ILI9341_ORIENTATION == HMI_TOUCH_ORIENTATION, "Calibration geometry changed");

static volatile bool reading, read_error;
static uint32_t attempted_end; /* Do not retry an attempted slot in this boot. */

static bool geometry_ok(void)
{
    return (uintptr_t)_hmi_nv_start == NV_START &&
           (uintptr_t)_hmi_nv_end == NV_END &&
           *(const volatile uint16_t *)FLASHSIZE_BASE == 64u &&
           NV_START == FLASH_BASE + NV_PAGE * FLASH_PAGE_SIZE;
}

/* Only recover from a data ECC NMI in the reserved page, and only while
 * explicitly reading it. Do not consume a clock-security or firmware ECC NMI.
 * A torn doubleword can fail ECC even before record CRC is checked. */
bool hmi_cal_handle_ecc_nmi(void)
{
    uint32_t ecc = FLASH->ECCR;
    uint32_t offset = ecc & FLASH_ECCR_ADDR_ECC;
    if (!reading || !(ecc & FLASH_ECCR_ECCD) || (ecc & FLASH_ECCR_SYSF_ECC) ||
        (RCC->CIFR & RCC_CIFR_CSSF) ||
        offset < NV_START - FLASH_BASE || offset >= NV_END - FLASH_BASE)
        return false;
    read_error = true;
    FLASH->ECCR = (ecc & FLASH_ECCR_ECCIE) | FLASH_ECCR_ECCD | FLASH_ECCR_ECCC;
    __DSB();
    return true;
}

static bool read_slot(void *context, uint32_t slot, HmiCalRecord *r)
{
    (void)context;
    if (slot >= HMI_CAL_SLOTS) return false;
    const volatile uint32_t *src =
        (const volatile uint32_t *)(uintptr_t)(NV_START + slot * HMI_CAL_RECORD_BYTES);
    /* Avoid stale data cache hits masking ECC on a previously read word. */
    bool cache = (FLASH->ACR & FLASH_ACR_DCEN) != 0u;
    if (cache) {
        __HAL_FLASH_DATA_CACHE_DISABLE();
        __HAL_FLASH_DATA_CACHE_RESET();
    }
    /* Never suppress an unrelated pre-existing flash ECC flag. */
    if (FLASH->ECCR & (FLASH_ECCR_ECCD | FLASH_ECCR_ECCC)) {
        if (cache) __HAL_FLASH_DATA_CACHE_ENABLE();
        return false;
    }
    read_error = false;
    reading = true;
    __DMB();
    for (uint32_t i = 0; i < HMI_CAL_WORDS; ++i) {
        r->word[i] = src[i];
        __DSB();
        uint32_t ecc = FLASH->ECCR;
        if (ecc & FLASH_ECCR_ECCC) {
            uint32_t offset = ecc & FLASH_ECCR_ADDR_ECC;
            if (!(ecc & FLASH_ECCR_SYSF_ECC) &&
                offset >= NV_START - FLASH_BASE && offset < NV_END - FLASH_BASE)
                FLASH->ECCR = (ecc & FLASH_ECCR_ECCIE) | FLASH_ECCR_ECCC;
            read_error = true;
        }
        if (read_error) break;
    }
    __DMB();
    reading = false;
    if (cache) __HAL_FLASH_DATA_CACHE_ENABLE();
    return !read_error;
}

bool hmi_cal_load(HmiTouchCalibration *cal)
{
    if (!cal || !geometry_ok()) return false;
    HmiCalScan scan = hmi_cal_scan(read_slot, NULL);
    if (!scan.found) return false;
    *cal = scan.cal;
    return true;
}

bool hmi_cal_save(const HmiTouchCalibration *cal)
{
    HmiCalRecord r;
    if (!geometry_ok() || !hmi_cal_record_make(&r, cal)) return false;
    // An unrelated ECC indication must not be interpreted as a full journal.
    if (FLASH->ECCR & (FLASH_ECCR_ECCD | FLASH_ECCR_ECCC)) return false;
    HmiCalScan scan = hmi_cal_scan(read_slot, NULL);
    if (FLASH->ECCR & (FLASH_ECCR_ECCD | FLASH_ECCR_ECCC)) return false;
    if (scan.found && memcmp(&scan.cal, cal, sizeof *cal) == 0) return true;
    uint32_t slot = scan.next_slot > attempted_end ? scan.next_slot : attempted_end;
    if (HAL_FLASH_Unlock() != HAL_OK) return false;
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_SR_ERRORS | FLASH_FLAG_EOP);
    bool ok = true;
    if (slot >= HMI_CAL_SLOTS) {
        /* Only after all append slots consumed. Interrupted erase can lose
         * calibration; the independent physical calibration path remains. */
        FLASH_EraseInitTypeDef erase = {
            .TypeErase = FLASH_TYPEERASE_PAGES, .Banks = FLASH_BANK_1,
            .Page = NV_PAGE, .NbPages = 1u
        };
        uint32_t page_error = UINT32_MAX;
        ok = HAL_FLASHEx_Erase(&erase, &page_error) == HAL_OK && page_error == UINT32_MAX;
        if (ok) { slot = 0; attempted_end = 0; }
    }
    HmiCalRecord blank;
    if (ok) {
        ok = read_slot(NULL, slot, &blank);
        for (uint32_t i = 0; ok && i < HMI_CAL_WORDS; ++i)
            ok = blank.word[i] == UINT32_MAX;
        attempted_end = slot + 1u;
    }
    /* Commit doubleword programmed last. Never write all-ones data: it can
     * consume an erased ECC code without changing the visible data bits. */
    for (uint32_t i = 0; ok && i < HMI_CAL_WORDS; i += 2u) {
        uint64_t dw = (uint64_t)r.word[i] | ((uint64_t)r.word[i+1u] << 32);
        if (dw == UINT64_MAX) continue;
        uint32_t addr = NV_START + slot * HMI_CAL_RECORD_BYTES + i * 4u;
        ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, addr, dw) == HAL_OK;
    }
    if (HAL_FLASH_Lock() != HAL_OK) ok = false;
    HmiCalRecord check;
    HmiTouchCalibration decoded;
    return ok && read_slot(NULL, slot, &check) &&
        hmi_cal_record_decode(&check, &decoded) &&
        memcmp(&decoded, cal, sizeof decoded) == 0;
}
