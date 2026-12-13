#ifndef HMI_STATUS_H
#define HMI_STATUS_H

#include "hmi_parameters.h"
#include "hmi_measurements.h"

/* Indicates recent confirmed telemetry, not output state or a safety interlock. */
#define HMI_LINK_TIMEOUT_MS 1000u
typedef struct {
    uint32_t last_ms;
    bool recent,recovering;
    uint32_t losses, timeouts;
} HmiLinkStatus;

static inline void hmi_link_note(HmiLinkStatus *link, bool confirmed, uint32_t now)
{
    link->recent = confirmed;
    link->recovering = false;
    if (confirmed) link->last_ms = now;
}

/* A damaged burst is not new telemetry and must not extend freshness.
 * A peer session change invalidates the old snapshot immediately. */
static inline void hmi_link_fault(HmiLinkStatus *link,HmiMeasurements *m,bool peer_changed)
{
    ++link->losses;
    if(peer_changed){hmi_measurements_invalidate(m);hmi_link_note(link,false,0);}
    else if(link->recent)link->recovering=true;
}
static inline void hmi_link_poll(HmiLinkStatus *link, uint32_t now)
{
    // A caller snapshot just before an RX callback is not elapsed time.
    uint32_t age = now - link->last_ms;
    if (link->recent && age >= HMI_LINK_TIMEOUT_MS && age < 0x80000000u) {
        link->recent = false;
        link->recovering = false;
        ++link->timeouts;
    }
}

/* Slow short heartbeat when fresh; fast blink otherwise. */
static inline bool hmi_led_on(const HmiLinkStatus *link, uint32_t now)
{
    return link->recent ? now % 1000u < 100u : now % 500u < 250u;
}

/* Exact ASCII STATUS line, LF or CRLF; never forwards input to the main board. */
typedef struct {
    uint8_t pos;
    bool bad;
} HmiUsbParser;

static inline bool hmi_usb_feed(HmiUsbParser *p, uint8_t byte)
{
    static const char command[] = "STATUS";
    if (byte == '\n') {
        bool ready = !p->bad && (p->pos == 6 || p->pos == 7);
        *p = (HmiUsbParser){0};
        return ready;
    }
    if (!p->bad) {
        if (p->pos < 6 && byte == (uint8_t)command[p->pos]) ++p->pos;
        else if (p->pos == 6 && byte == '\r') ++p->pos;
        else p->bad = true;
    }
    return false;
}

/* Fixed field order, units in docs. All uint32_t fields fit even at their
 * maximum: 12 numeric fields * (comma + 10 digits) + prefix + CRLF < 140.
 * This formatter is bounded independently of the current display limits. */
#define HMI_STATUS_CAPACITY 144u

static inline void hmi_status_number(char *out, uint16_t *n, uint32_t value)
{
    char reversed[10];
    uint8_t i = 0;
    out[(*n)++] = ',';
    do {
        reversed[i++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (i) out[(*n)++] = reversed[--i];
}

static inline uint16_t hmi_status_line(char out[HMI_STATUS_CAPACITY], uint32_t now,
    const HmiLinkStatus *link, const HmiParameters *p, const HmiMeasurements *m)
{
    uint16_t n = 0;
    out[n++] = 'H'; out[n++] = 'M'; out[n++] = 'I'; out[n++] = '1';
    hmi_status_number(out, &n, now);
    hmi_status_number(out, &n, link->recent ? 1u : 0u);
    hmi_status_number(out, &n, link->recent ? m->format.confirmed : 0u);
    for (uint8_t i = 0; i < PARAMS; ++i)
        hmi_status_number(out, &n, (uint32_t)p->requested[i]);
    for (uint8_t i = 0; i < MEASUREMENTS; ++i) {
        if (link->recent && (m->valid & (1u << i)))
            hmi_status_number(out, &n, m->value[i]);
        else {
            out[n++] = ','; out[n++] = 'N'; out[n++] = 'A';
        }
    }
    out[n++] = '\r'; out[n++] = '\n'; out[n] = '\0';
    return n;
}
#endif
