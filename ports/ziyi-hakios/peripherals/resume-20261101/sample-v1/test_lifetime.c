/* HOST contract test, no physical address/MMIO/phone operation. */
#include "zrp_rpc.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
 struct zrp_session s={.phase=ZRP_SERVE,.began_ms=100,.last_ms=100,.waiting=1,.calls=2541};
 zrp_tick(&s,20100);assert(s.phase==ZRP_SERVE&&s.waiting&&s.calls==2541);
 zrp_tick(&s,35100);assert(s.phase==ZRP_SERVE&&s.waiting);
 zrp_stop(&s);assert(s.phase==ZRP_STOPPED&&!s.waiting&&s.poisoned);
 s=(struct zrp_session){.phase=ZRP_ATTACH,.began_ms=100,.last_ms=100,.request_ms=100,.waiting=1};
 zrp_tick(&s,1600);assert(s.phase==ZRP_ERROR&&s.last_error==ZRP_TIMEOUT);
 s=(struct zrp_session){.phase=ZRP_OPEN,.began_ms=100,.last_ms=100};
 zrp_tick(&s,20100);assert(s.phase==ZRP_STOPPED);
 s=(struct zrp_session){.phase=ZRP_SERVE,.began_ms=100,.last_ms=200};
 zrp_tick(&s,199);assert(s.phase==ZRP_ERROR&&s.last_error==ZRP_TIMEOUT);
 puts("PASS6 HOST lifetime checks: SERVE stays through35s; explicit stop/setup timeout/clock checks unchanged");
 return 0;
}
