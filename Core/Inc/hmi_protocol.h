#ifndef HMI_PROTOCOL_H
#define HMI_PROTOCOL_H

#include <stdbool.h>
#include <stdint.h>
#include "hmi_logic.h"

#define HMI_TX_SIZE 10u
#define HMI_RX_LEGACY_SIZE 10u
#define HMI_RX_EXTENDED_SIZE 19u
/* At 9600 baud a byte takes about 1 ms; packets are sent every 200 ms. */
#define HMI_RX_GAP_MS 8u

typedef struct {
    uint8_t size;
    uint32_t value[6];
    bool new_wire;
    uint8_t payload[110];
    uint32_t sender_boot,sender_uptime,local_boot;
} HmiTelemetry;

typedef struct {
    uint8_t bytes[HMI_RX_EXTENDED_SIZE];
    uint8_t count;
    bool discard;
    uint32_t last_ms;
} HmiFrameParser;

typedef struct {
    uint8_t candidate;
    uint8_t consecutive;
    uint8_t confirmed;
} HmiFormat;

static inline uint8_t hmi_crc8(const uint8_t *data, uint8_t len)
{
    uint8_t crc = 0;
    for (uint8_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (uint8_t j = 0; j < 8; ++j)
            crc = (uint8_t)((crc & 0x80u) ? ((unsigned)crc << 1) ^ 0x07u : (unsigned)crc << 1);
    }
    return crc;
}

static inline void hmi_encode_request(const int32_t values[3], uint8_t out[HMI_TX_SIZE])
{
    for (uint8_t i = 0; i < 9; ++i)
        out[i] = (uint8_t)((uint32_t)values[i / 3] >> (8u * (i % 3)));
    out[9] = hmi_crc8(out, 9);
}

static inline bool hmi_decode_telemetry(const uint8_t *bytes, uint8_t size, HmiTelemetry *out)
{
    if (size != HMI_RX_LEGACY_SIZE && size != HMI_RX_EXTENDED_SIZE) return false;
    if (hmi_crc8(bytes, size - 1) != bytes[size - 1]) return false;
    out->size = size;
    out->new_wire = false;
    for (uint8_t i = 0; i < 6; ++i) {
        out->value[i] = 0;
        if (i < (size - 1) / 3) {
            const uint8_t *p = &bytes[3 * i];
            out->value[i] = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
        }
    }
    return true;
}

/* Only an entire idle-delimited frame is accepted, never a CRC-valid prefix. */
static inline bool hmi_frame_finish(HmiFrameParser *p, HmiTelemetry *out)
{
    bool valid = !p->discard && hmi_decode_telemetry(p->bytes, p->count, out);
    p->count = 0;
    p->discard = false;
    return valid;
}

static inline bool hmi_frame_byte(HmiFrameParser *p, uint8_t byte, uint32_t now, HmiTelemetry *out)
{
    bool valid = false;
    if ((p->count || p->discard) && hmi_elapsed(now, p->last_ms, HMI_RX_GAP_MS))
        valid = hmi_frame_finish(p, out);
    p->last_ms = now;
    if (!p->discard) {
        if (p->count < HMI_RX_EXTENDED_SIZE) p->bytes[p->count++] = byte;
        else p->discard = true;
    }
    return valid;
}

static inline bool hmi_frame_idle(HmiFrameParser *p, uint32_t now, HmiTelemetry *out)
{
    if ((p->count || p->discard) && hmi_elapsed(now, p->last_ms, HMI_RX_GAP_MS))
        return hmi_frame_finish(p, out);
    return false;
}

/* After loss/overrun, reject the remainder of the current burst. */
static inline void hmi_frame_loss(HmiFrameParser *p, uint32_t now)
{
    p->count = 0;
    p->discard = true;
    p->last_ms = now;
}

/* Require two matching complete valid frames before accepting a new layout. */
static inline bool hmi_format_accept(HmiFormat *f, uint8_t size)
{
    if (size != f->candidate) {
        f->candidate = size;
        f->consecutive = 1;
        f->confirmed = 0;
    } else if (f->consecutive < 2) {
        ++f->consecutive;
    }
    if (f->consecutive >= 2) f->confirmed = size;
    return f->confirmed == size;
}

#endif
