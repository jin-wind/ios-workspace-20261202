/* Same absolute tolerances as v1. Guards distinguish no-write from shader NaN.
 * There is deliberately no clamping, premultiplication or expected-value repair. */
#include <math.h>
#include <stdint.h>
#include <string.h>
struct pixel_readback { uint64_t before; float rgba[4] __attribute__((aligned(16))); uint64_t after; };
static const uint64_t pixel_guard=UINT64_C(0x647a763267756172);
static const uint32_t pixel_sentinel[4]={0x7fc0da00,0x7fc0da01,0x7fc0da02,0x7fc0da03};
static void readback_init(struct pixel_readback *p) {
    p->before=p->after=pixel_guard;memcpy(p->rgba,pixel_sentinel,sizeof(p->rgba));
}
static int readback_untouched(const struct pixel_readback *p) {
    return !memcmp(p->rgba,pixel_sentinel,sizeof(p->rgba));
}
static int readback_guards(const struct pixel_readback *p) {
    return p->before==pixel_guard&&p->after==pixel_guard;
}
static double readback_error(const struct pixel_readback *p,const double want[4]) {
    if(!readback_guards(p)||readback_untouched(p))return INFINITY;
    double e=0;
    for(int i=0;i<4;++i){
        if(!isfinite(p->rgba[i])||!isfinite(want[i]))return INFINITY;
        double d=fabs((double)p->rgba[i]-want[i]);if(d>e)e=d;
    }
    return e;
}
