#include "oracle.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
static void fill(uint8_t *m,size_t s,size_t w,size_t h,unsigned flip,int delta) {
    memset(m,PROBE_PAD,2*PROBE_GUARD+s*h);
    for(size_t y=0;y<h;y++)for(size_t x=0;x<w;x++) {
        uint8_t *p=m+PROBE_GUARD+y*s+x*4;
        size_t sx=flip&2?w-1-x:x,sy=flip&1?h-1-y:y;
        uint8_t v=(uint8_t)(probe_gray(sx,sy,w,h)+delta);p[0]=v;p[1]=v;p[2]=v;p[3]=255;
    }
}
int main(void) {
    const size_t w=64,h=64,s=w*4+64;uint8_t *m=malloc(s*h+2*PROBE_GUARD);assert(m);
    fill(m,s,w,h,0,0);ProbeStats q=probe_oracle(m,s,w,h,2);assert(probe_pixels_ok(q));assert(q.maxerr==0);
    assert(!strcmp(probe_orientation(q),"ROW0_IDENTITY"));
    for(unsigned flip=1;flip<4;flip++) {
        fill(m,s,w,h,flip,0);q=probe_oracle(m,s,w,h,2);
        assert(!probe_pixels_ok(q)&&q.orientation_bad[flip]==0&&q.orientation_bad[0]>0);
        assert(strstr(probe_orientation(q),"ORIENTATION_MISMATCH"));
    }
    fill(m,s,w,h,0,2);assert(probe_pixels_ok(probe_oracle(m,s,w,h,2)));
    assert(!probe_pixels_ok(probe_oracle(m,s,w,h,1)));
    fill(m,s,w,h,0,3);assert(!probe_pixels_ok(probe_oracle(m,s,w,h,2)));
    fill(m,s,w,h,0,0);
    for(size_t y=0;y<h/2;y++)for(size_t x=0;x<w;x++)memset(m+PROBE_GUARD+y*s+x*4,0,3);
    q=probe_oracle(m,s,w,h,2);assert(q.bad[0]==w*h/2&&!q.bad[1]&&q.black[0]==w*h/2&&!probe_pixels_ok(q));
    fill(m,s,w,h,0,0);
    for(size_t y=h/2;y<h;y++)memset(m+PROBE_GUARD+y*s,PROBE_UNTOUCHED,w*4);
    q=probe_oracle(m,s,w,h,2);assert(q.untouched[1]==w*h/2&&!q.bad[0]&&!probe_pixels_ok(q));
    fill(m,s,w,h,0,0);m[PROBE_GUARD+3]=254;q=probe_oracle(m,s,w,h,2);assert(q.alpha_bad[0]==1&&!probe_pixels_ok(q));
    fill(m,s,w,h,0,0);m[PROBE_GUARD+1]+=8;q=probe_oracle(m,s,w,h,2);assert(q.tinted[0]==1&&!probe_pixels_ok(q));
    fill(m,s,w,h,0,0);m[PROBE_GUARD+w*4]=0;q=probe_oracle(m,s,w,h,2);assert(q.padding_bad==1&&!probe_pixels_ok(q));
    fill(m,s,w,h,0,0);m[0]=0;m[PROBE_GUARD+s*h]=0;q=probe_oracle(m,s,w,h,2);assert(q.guard_bad==2&&!probe_pixels_ok(q));
    fill(m,s,w,h,0,0);q=probe_oracle(m,w*4,w,h,2);assert(!probe_pixels_ok(q)); // wrong readback stride rejected
    free(m);puts("PASS oracle: identity only; Y/X/XY flips, top-black, bottom-untouched, tint, alpha, stride and guards rejected; RGB tolerance boundaries checked.");
}
