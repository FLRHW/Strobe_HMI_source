#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "hmi_protocol.h"

static void make_frame(uint8_t *b, uint8_t size)
{
    for (uint8_t i = 0; i < size - 1; ++i) b[i] = i + 1;
    b[size - 1] = hmi_crc8(b, size - 1);
}

int main(void)
{
    const int32_t request[3] = {20, 100, 600};
    uint8_t tx[HMI_TX_SIZE];
    const uint8_t expected[] = {20,0,0,100,0,0,88,2,0};
    hmi_encode_request(request, tx);
    assert(memcmp(tx, expected, sizeof expected) == 0);
    assert(hmi_crc8((const uint8_t *)"123456789", 9) == 0xF4);
    assert(tx[9] == 0xD0); /* independent fixture for default request */
    assert(hmi_elapsed(4, UINT32_MAX-4, 9));
    assert(!hmi_elapsed(3, UINT32_MAX-4, 9));
    assert(hmi_step(799999, 5, true, 10, 800000) == 800000);
    assert(hmi_step(11, 1, false, 10, 800000) == 10);
    assert(hmi_step(100, 2, true, 5, 20000) == 200);
    uint8_t a[10], b[19];
    make_frame(a, sizeof a); make_frame(b, sizeof b);
    HmiTelemetry t;
    assert(hmi_decode_telemetry(a, sizeof a, &t) && t.value[0] == 0x030201 && t.value[3] == 0);
    assert(hmi_decode_telemetry(b, sizeof b, &t) && t.value[5] == 0x121110);
    HmiFrameParser p = {0};
    /* A deliberately CRC-valid legacy prefix of an extended frame must not be emitted. */
    memcpy(b, a, sizeof a); b[18] = hmi_crc8(b, 18);
    for (uint8_t i = 0; i < 19; ++i) assert(!hmi_frame_byte(&p, b[i], i, &t));
    assert(!hmi_frame_idle(&p, 25, &t));
    assert(hmi_frame_idle(&p, 26, &t) && t.size == 19);
    for (uint8_t i = 0; i < 10; ++i) assert(!hmi_frame_byte(&p, a[i], 200+i, &t));
    assert(hmi_frame_idle(&p, 217, &t) && t.size == 10);
    a[0] ^= 1;
    for (uint8_t i = 0; i < 10; ++i) assert(!hmi_frame_byte(&p, a[i], 400+i, &t));
    assert(!hmi_frame_idle(&p, 417, &t)); a[0] ^= 1;
    for (uint8_t i = 0; i < 9; ++i) assert(!hmi_frame_byte(&p, a[i], 600+i, &t));
    assert(!hmi_frame_idle(&p, 617, &t));
    hmi_frame_loss(&p, 800);
    for (uint8_t i = 0; i < 10; ++i) assert(!hmi_frame_byte(&p, a[i], 801+i, &t));
    assert(!hmi_frame_idle(&p, 820, &t));
    for (uint8_t i = 0; i < 20; ++i) assert(!hmi_frame_byte(&p, 0, 1000+i, &t));
    assert(!hmi_frame_idle(&p, 1030, &t));
    for (uint8_t i = 0; i < 10; ++i) assert(!hmi_frame_byte(&p, a[i], UINT32_MAX-5+i, &t));
    assert(hmi_frame_idle(&p, 12, &t) && t.size == 10);
    HmiFormat f = {0};
    assert(!hmi_format_accept(&f, 10)); assert(hmi_format_accept(&f, 10));
    assert(!hmi_format_accept(&f, 19) && f.confirmed == 0);
    assert(hmi_format_accept(&f, 19));
    puts("HMI logic tests passed");
}
