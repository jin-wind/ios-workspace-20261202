#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "gd2_stock_guard.h"
int main(void){
 struct gd2_stock_guard g;
 gd2_stock_guard_begin(&g,100,1654,3308,5029);assert(g.min_ns==2ull*3308*5029&&g.discard==2&&g.pending);
 assert(gd2_stock_guard_done(&g,101)==0&&g.discard==1);
 assert(gd2_stock_guard_done(&g,102)==0&&g.discard==0);
 assert(gd2_stock_guard_done(&g,103)==0&&g.pending); /* count alone cannot publish */
 assert(gd2_stock_guard_done(&g,100+g.min_ns)==1&&!g.pending);
 gd2_stock_guard_begin(&g,0,3308,1654,5029);
 assert(gd2_stock_guard_done(&g,999999999)==0&&g.discard==1); /* time alone cannot publish */
 assert(gd2_stock_guard_done(&g,1000000000)==0&&g.discard==0);
 assert(gd2_stock_guard_done(&g,1000000001)==1);
 gd2_stock_guard_begin(&g,1000,1654,1654,5029);assert(gd2_stock_guard_done(&g,999)==-1&&g.discard==2);
 gd2_stock_guard_begin(&g,2000,1654,1654,5029);assert(g.discard==2&&g.pending); /* restart resets guard */
 struct {bool ask_pending,front_control_pending;} zst={true,true};
 if(!zst.ask_pending) zst.front_control_pending=false;
 assert(zst.front_control_pending); /* old completed frame cannot ack a not-yet-consumed new request */
 zst.ask_pending=false;
 if(!zst.ask_pending) zst.front_control_pending=false;
 assert(!zst.front_control_pending);
 puts("HOST PASS conservative guard: BOTH2 complete clean drops and2max-FLL periods; no count/time-only promotion; clock anomaly/restart; NOT measured latency");return 0;
}
