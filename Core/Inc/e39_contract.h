#ifndef E39_CONTRACT_H
#define E39_CONTRACT_H
#include <stdint.h>
#include <stdbool.h>
/* Wire/semantic epoch, NOT a firmware release number. Bump on incompatible
 * command, unit, validity, calibration, ownership or protection semantics.
 * HELLO arg is the contract; DIAG reset word upper 16 bits advertises it.
 * Required legacy capabilities must all be present; unknown contract fails.
 */
#define E39_CONTRACT 0x3901u
#define E39_REQUIRED_CAPS 0xffu
static inline bool e39_compatible(uint32_t contract,uint32_t caps){
    return contract==E39_CONTRACT && (caps&E39_REQUIRED_CAPS)==E39_REQUIRED_CAPS;
}
#endif
