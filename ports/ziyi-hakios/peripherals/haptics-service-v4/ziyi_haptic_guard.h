/* Generation-tagged timer token: old callbacks cannot reset a newer request.
 * A normal request may rearm only after disarm successfully wins this CAS. */
#ifndef ZIYI_HAPTIC_GUARD_H
#define ZIYI_HAPTIC_GUARD_H
#include <stdint.h>
#include <stdbool.h>
static inline bool zhg_claim(uint64_t *state,uint64_t token)
{
    return (token&1) && __atomic_compare_exchange_n(state,&token,token&~1ULL,false,
                                                  __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}
#endif
