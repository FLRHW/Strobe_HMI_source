#ifndef HMI_ENCODER_H
#define HMI_ENCODER_H
#include <stdint.h>
#include <stdbool.h>

#define HMI_ENCODER_HISTORY 20u
#define HMI_ENCODER_SETTLE 10u
typedef enum { HMI_ENCODER_NONE, HMI_ENCODER_INCREASE, HMI_ENCODER_DECREASE, HMI_ENCODER_BUTTON } HmiEncoderEvent;
typedef struct {
    uint8_t history[HMI_ENCODER_HISTORY];
    uint8_t previous_bin;
    uint8_t count;
} HmiEncoder;

uint8_t hmi_encoder_bin(uint16_t adc);
HmiEncoderEvent hmi_encoder_sample(HmiEncoder *state, uint16_t adc);
#endif
