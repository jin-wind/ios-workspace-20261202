/* HOST TEST ONLY: C ABI/sysctl adapter mocks, no kernel or device access. */
#ifndef TEST_BSD_MOCK_H
#define TEST_BSD_MOCK_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
static uint64_t mock_ns;
static uint64_t mach_continuous_time(void) { return mock_ns; }
static void absolutetime_to_nanoseconds(uint64_t ticks, uint64_t *ns) {*ns=ticks;}
struct hakios_battery_state {
    uint32_t size;
    int32_t percent_hundredths, voltage_uv, current_ua, temperature_hundredths;
    int32_t present, external, status, charge_uah, full_uah, design_uah, cycles;
    int32_t usb_type, usb_voltage_uv, usb_current_ua;
};
struct sysctl_oid { int unused; };
struct sysctl_req { int output, writes; };
#define SYSCTL_HANDLER_ARGS (struct sysctl_oid *oidp, void *arg1, int arg2, struct sysctl_req *req)
static int mock_sysctl_out(struct sysctl_req *req, const void *p, unsigned n) {
    if (n!=sizeof(req->output)) return EINVAL;
    memcpy(&req->output,p,n); ++req->writes; return 0;
}
#define SYSCTL_OUT(R,P,N) mock_sysctl_out(R,P,N)
#define SYSCTL_NODE(...) _Static_assert(1,"node mock")
#define SYSCTL_PROC(...) _Static_assert(1,"proc mock")
#endif
