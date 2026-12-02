/* HOST replay of the exact candidate zfr_clocks_up() with native logged values.
 * No MMIO, sensor or generated native-looking log. Includes are generated from
 * the frozen rx-v1 source and the candidate function, not a duplicate predicate. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "front_id.h"
#define ZFR_COUNT(a) (sizeof(a)/sizeof((a)[0]))
#define ZFR_PHY_PA 0x0ac72000ULL
#define CAM(r) (0x0ad00000ULL+(r))
static uint64_t rx_phy_pa;
static bool pll_saved,phy_started,csid_started,sensor_started,zfr_clock_attempted;
#include "clock_arrays.inc"
static bool enabled,underlying_ok;
static int bad_gate,bad_rcg,busy_gate;
static char last_failure[256];static unsigned core_notes;
static const uint32_t native_gate[]={0,1,0x221,1,1,1,1,0x221,1,1,1};
static uint32_t rd(uint64_t pa)
{
    for (unsigned i=0;i<ZFR_COUNT(rx_gates);i++) if (pa==CAM(rx_gates[i].off))
        return !enabled ? (busy_gate==(int)i?1:0) : (bad_gate==(int)i?0:native_gate[i]);
    for (unsigned i=0;i<ZFR_COUNT(rx_rcgs);i++) {
        if (pa==CAM(rx_rcgs[i].cmd)) return 0;
        if (pa==CAM(rx_rcgs[i].cmd+4)) return !enabled?0:(rx_rcgs[i].cfg^(bad_rcg==(int)i?1:0));
    }
    assert(!"unexpected address in candidate clock readback");return UINT32_MAX;
}
static bool rx_clocks_up(void) {enabled=true;return underlying_ok;}
static void say(const char *format,...)
{
    char line[256];va_list ap;va_start(ap,format);vsnprintf(line,sizeof(line),format,ap);va_end(ap);
    if (strstr(line,"CORE_AHB")) {core_notes++;assert(strstr(line,"off=0x15134") && strstr(line,"not_clock_proof=1"));}
    if (strstr(line,"CLOCK_FAIL")) strcpy(last_failure,line);
}
#include "clocks_up.inc"
static void reset_test(void)
{
    enabled=false;underlying_ok=true;bad_gate=bad_rcg=busy_gate=-1;core_notes=0;last_failure[0]=0;
    pll_saved=phy_started=csid_started=sensor_started=zfr_clock_attempted=false;
}
int main(void)
{
    unsigned cases=0;
    reset_test();assert(zfr_clocks_up()==ZFI_OK && core_notes==1 && !last_failure[0]);cases++;
    assert(rx_phy_pa==0x0ac72000 && rx_rcgs[2].cmd==0x17128 && rx_gates[9].off==0x17140 && rx_gates[10].off==0x17144);
    for (unsigned i=1;i<ZFR_COUNT(rx_gates);i++) {
        reset_test();bad_gate=(int)i;assert(zfr_clocks_up()==ZFI_IO);
        char off[32];snprintf(off,sizeof(off),"off=%#x",rx_gates[i].off);
        assert(strstr(last_failure,"CLOCK_FAIL gate") && strstr(last_failure,off) && strstr(last_failure,"raw=0"));cases++;
    }
    for (unsigned i=0;i<ZFR_COUNT(rx_rcgs);i++) {
        reset_test();bad_rcg=(int)i;assert(zfr_clocks_up()==ZFI_IO);
        char off[32];snprintf(off,sizeof(off),"off=%#x",rx_rcgs[i].cmd+4);
        assert(strstr(last_failure,"CLOCK_FAIL RCG") && strstr(last_failure,off) && strstr(last_failure,"mask=0x10371f"));cases++;
    }
    reset_test();underlying_ok=false;assert(zfr_clocks_up()==ZFI_IO && core_notes==0);cases++;
    reset_test();busy_gate=0;assert(zfr_clocks_up()==ZFI_BUSY && !enabled);cases++;
    reset_test();pll_saved=true;assert(zfr_clocks_up()==ZFI_BUSY && !enabled);cases++;
    printf("HOST REPLAY ONLY: %u cases; native CORE_AHB=0 no longer rejected; other 10 gates and all 6 RCG mismatches still fail with location; PHY4 exact. NOT native RX.\n",cases);
    return 0;
}
