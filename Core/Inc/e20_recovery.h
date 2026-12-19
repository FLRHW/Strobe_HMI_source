#ifndef E20_RECOVERY_H
#define E20_RECOVERY_H
#include <stdbool.h>
#include <stdint.h>
#define E20_QUIET_MS 250u
enum { E20_WIRE=1u, E20_GAP=2u, E20_UART=4u };
typedef struct {uint32_t last; uint8_t seen;} E20Recovery;
/* One event of each kind during a noisy episode, separated by 250 ms
 * without anomalies. One wire+gap+UART event can describe the same frame.
 * A gap of more than one frame, repeat category or backward seq is fatal.
 * This budget never refreshes the heartbeat. */
static inline bool e20_recover(E20Recovery *r,uint32_t now,uint8_t event,uint32_t count){
    if(count!=1u)return false;
    if((uint32_t)(now-r->last)>=E20_QUIET_MS)r->seen=0;
    if(r->seen&event)return false;
    r->seen|=event;r->last=now;return true;
}
#endif
