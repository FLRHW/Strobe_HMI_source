#ifndef HMI_CAL_STORE_H
#define HMI_CAL_STORE_H
#include "hmi_touch_cal.h"

#define HMI_CAL_PAGE_BYTES 2048u
#define HMI_CAL_RECORD_BYTES 64u
#define HMI_CAL_SLOTS (HMI_CAL_PAGE_BYTES / HMI_CAL_RECORD_BYTES)
#define HMI_CAL_WORDS (HMI_CAL_RECORD_BYTES / 4u)
#define HMI_CAL_COMMIT_WORD 14u

typedef struct { uint32_t word[HMI_CAL_WORDS]; } HmiCalRecord;
typedef bool (*HmiCalReadSlot)(void *context, uint32_t slot, HmiCalRecord *record);
typedef struct {
    bool found;
    uint32_t next_slot;
    HmiTouchCalibration cal;
} HmiCalScan;

/* Pure record/journal logic (also compiled in native tests). */
bool hmi_cal_record_make(HmiCalRecord *record, const HmiTouchCalibration *cal);
bool hmi_cal_record_decode(const HmiCalRecord *record, HmiTouchCalibration *cal);
HmiCalScan hmi_cal_scan(HmiCalReadSlot read_slot, void *context);

/* Target backend; only the dedicated linker-reserved page may be written. */
bool hmi_cal_load(HmiTouchCalibration *cal);
bool hmi_cal_save(const HmiTouchCalibration *cal);
/* NMI hook handles ECCD only during an explicit reserved-page read. */
bool hmi_cal_handle_ecc_nmi(void);
#endif
