#include "hmi_cal_store.h"
#include <string.h>

#define CAL_MAGIC 0x484D4341u
#define CAL_VERSION 1u
#define CAL_COMMIT_LO 0x53544F52u
#define CAL_COMMIT_HI 0x43414C31u
_Static_assert(sizeof(HmiCalRecord) == HMI_CAL_RECORD_BYTES, "Unexpected record layout");
_Static_assert(sizeof(HmiTouchCalibration) == 24u, "Unexpected calibration layout");

/* CRC-32/ISO-HDLC, explicitly little-endian word encoding. */
static uint32_t record_crc(const HmiCalRecord *r)
{
    uint32_t crc = UINT32_MAX;
    for (uint32_t i = 0; i < 12u; ++i) {
        uint32_t w = r->word[i];
        for (uint32_t j = 0; j < 4u; ++j) {
            crc ^= w & 0xffu;
            for (uint32_t bit = 0; bit < 8u; ++bit)
                crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
            w >>= 8;
        }
    }
    return ~crc;
}

bool hmi_cal_record_make(HmiCalRecord *r, const HmiTouchCalibration *cal)
{
    if (!r || !hmi_touch_cal_valid(cal)) return false;
    *r = (HmiCalRecord){0};
    r->word[0] = CAL_MAGIC;
    r->word[1] = CAL_VERSION;
    r->word[2] = HMI_TOUCH_WIDTH;
    r->word[3] = HMI_TOUCH_HEIGHT;
    r->word[4] = HMI_TOUCH_ORIENTATION;
    memcpy(&r->word[5], cal->c, sizeof cal->c);
    r->word[12] = record_crc(r);
    r->word[13] = ~r->word[12];
    r->word[14] = CAL_COMMIT_LO;
    r->word[15] = CAL_COMMIT_HI;
    return true;
}

bool hmi_cal_record_decode(const HmiCalRecord *r, HmiTouchCalibration *cal)
{
    if (!r || !cal || r->word[14] != CAL_COMMIT_LO ||
        r->word[15] != CAL_COMMIT_HI || r->word[0] != CAL_MAGIC ||
        r->word[1] != CAL_VERSION || r->word[2] != HMI_TOUCH_WIDTH ||
        r->word[3] != HMI_TOUCH_HEIGHT || r->word[4] != HMI_TOUCH_ORIENTATION ||
        r->word[11] != 0u || r->word[12] != record_crc(r) ||
        r->word[13] != ~r->word[12]) return false;
    HmiTouchCalibration next;
    memcpy(next.c, &r->word[5], sizeof next.c);
    if (!hmi_touch_cal_valid(&next)) return false;
    *cal = next;
    return true;
}

/* Never fill a hole ahead of an occupied slot: physical append order is
 * the generation order. Unreadable/torn slots are consumed, not reused. */
HmiCalScan hmi_cal_scan(HmiCalReadSlot read_slot, void *context)
{
    HmiCalScan scan = {0};
    for (uint32_t slot = 0; slot < HMI_CAL_SLOTS; ++slot) {
        HmiCalRecord r;
        if (!read_slot(context, slot, &r)) {
            scan.next_slot = slot + 1u;
            continue;
        }
        bool empty = true;
        for (uint32_t i = 0; i < HMI_CAL_WORDS; ++i)
            if (r.word[i] != UINT32_MAX) empty = false;
        if (empty) continue;
        scan.next_slot = slot + 1u;
        HmiTouchCalibration next;
        if (hmi_cal_record_decode(&r, &next)) {
            scan.found = true;
            scan.cal = next;
        }
    }
    return scan;
}
