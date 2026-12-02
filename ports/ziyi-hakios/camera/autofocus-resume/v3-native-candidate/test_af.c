/* Original HakiOS AF state machine, with synthetic metric and fake cdev. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <sys/types.h>
#include "hakios.camera.h"
#include <ziyi_af_profile.h>
static unsigned writes;
static uint32_t position=370;
static bool reject;
static ssize_t write(int fd,const void *p,size_t n)
{
    const struct hakios_camera_command *c=p; (void)fd;
    assert(n==sizeof(*c) && c->command==HAKIOS_CAMERA_FOCUS);
    if(reject) return -1;
    unsigned d=c->a>position?c->a-position:position-c->a;
    assert(c->a>=ZIYI_AF_MIN_CODE && c->a<=ZIYI_AF_MAX_CODE && d<=ZIYI_AF_COARSE_STEP);
    position=c->a;writes++;return (ssize_t)n;
}
static void say(const char *s,...) { (void)s; }
static float isp_sharpness(const struct hakios_camera_frame *f,const uint8_t *raw,
                          float x0,float y0,float x1,float y1,float *level)
{
    (void)f;(void)raw;(void)x0;(void)y0;(void)x1;(void)y1;
    *level=100.0f;float d=(float)position-600.0f;return 1000.0f-d*d/500.0f;
}
#include "extracted_af.inc"
int main(void)
{
    const float window[4]={0,0,1,1};
    struct hakios_camera_frame f={.sensor=1,.focus=HAKIOS_CAMERA_NO_FOCUS,.gain=1024,.gain_unity=1024};
    struct af af={.state=AF_STEADY,.now=true,.sweep=true};
    af_frame(0,&af,&f,NULL,window,false);assert(!writes && af.halted);
    af=(struct af){.state=AF_STEADY,.now=true,.sweep=true};
    for(unsigned i=0;i<180;i++) {
        f.focus=position;af_frame(0,&af,&f,NULL,window,false);
        if(af.state==AF_WATCH && af.sharpness>0) break;
    }
    assert(writes && af.state==AF_WATCH && abs((int)position-600)<=20);
    unsigned count=writes;f.focus=HAKIOS_CAMERA_NO_FOCUS;
    for(unsigned i=0;i<3;i++) af_frame(0,&af,&f,NULL,window,false);
    assert(writes==count);
    /* Old command metadata is not a successful movement. */
    af.halted=false;f.focus=370;af.at=386;af.target=420;af.wait=0;af.state=AF_FINE_SEARCH;
    af_frame(0,&af,&f,NULL,window,false);
    assert(af.halted && writes==count);
    af.now=true;af.sweep=true;af_frame(0,&af,&f,NULL,window,false);assert(writes==count);
    reject=true;position=370;af=(struct af){.at=370,.target=370};af_go(0,&af,386);
    assert(af.halted && writes==count);
    puts("HOST PASS reused HakiOS AF (synthetic metric only): mock peak search, bounded steps, NO_FOCUS, rejected/unacknowledged commands");
}
