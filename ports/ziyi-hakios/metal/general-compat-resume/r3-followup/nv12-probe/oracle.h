// Authored neutral-grey oracle; independent of CoreImage and the bridge.
#ifndef ZIYI_NV12_ORACLE_H
#define ZIYI_NV12_ORACLE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
enum { PROBE_GUARD=64, PROBE_PAD=0x5a, PROBE_UNTOUCHED=0xa5 };
static inline uint8_t probe_gray(size_t x,size_t y,size_t w,size_t h) {
    // Different halves/quadrants plus row/column tags: range 48..220, never black.
    return (uint8_t)((y<h/2?48:176)+(x<w/2?0:32)+((y/16)&1)*8+((x/16)&1)*4);
}
typedef struct {
    uint64_t bad[2],untouched[2],black[2],alpha_bad[2],tinted[2];
    uint64_t sum[2][3],orientation_bad[4],padding_bad,guard_bad;
    unsigned min[2][3],max[2][3],maxerr,max_chroma_spread;
} ProbeStats;
static inline unsigned probe_absdiff(unsigned a,unsigned b){return a>b?a-b:b-a;}
static inline ProbeStats probe_oracle(const uint8_t *allocation,size_t stride,size_t w,size_t h,unsigned tolerance) {
    ProbeStats s={0};
    for(unsigned half=0;half<2;half++)for(unsigned c=0;c<3;c++)s.min[half][c]=255;
    const uint8_t *q=allocation+PROBE_GUARD;
    for(size_t y=0;y<h;y++) {
        unsigned half=y<h/2?0:1;
        for(size_t x=0;x<w;x++) {
            const uint8_t *p=q+y*stride+x*4;
            unsigned want[4]={probe_gray(x,y,w,h),probe_gray(x,h-1-y,w,h),probe_gray(w-1-x,y,w,h),probe_gray(w-1-x,h-1-y,w,h)};
            bool bad[4]={p[3]!=255,p[3]!=255,p[3]!=255,p[3]!=255};
            unsigned lo=255,hi=0;
            for(unsigned c=0;c<3;c++) {
                unsigned v=p[c],err=probe_absdiff(v,want[0]);
                if(err>s.maxerr)s.maxerr=err;
                if(v<s.min[half][c])s.min[half][c]=v;
                if(v>s.max[half][c])s.max[half][c]=v;
                if(v<lo)lo=v;if(v>hi)hi=v;
                s.sum[half][c]+=v;
                for(unsigned k=0;k<4;k++)bad[k]|=probe_absdiff(v,want[k])>tolerance;
            }
            for(unsigned k=0;k<4;k++)s.orientation_bad[k]+=bad[k];
            s.bad[half]+=bad[0];s.alpha_bad[half]+=p[3]!=255;
            s.untouched[half]+=p[0]==PROBE_UNTOUCHED&&p[1]==PROBE_UNTOUCHED&&p[2]==PROBE_UNTOUCHED&&p[3]==PROBE_UNTOUCHED;
            s.black[half]+=p[0]==0&&p[1]==0&&p[2]==0;
            s.tinted[half]+=hi-lo>2*tolerance;
            if(hi-lo>s.max_chroma_spread)s.max_chroma_spread=hi-lo;
        }
        for(size_t x=w*4;x<stride;x++)s.padding_bad+=q[y*stride+x]!=PROBE_PAD;
    }
    for(size_t i=0;i<PROBE_GUARD;i++) {
        s.guard_bad+=allocation[i]!=PROBE_PAD;
        s.guard_bad+=q[h*stride+i]!=PROBE_PAD;
    }
    return s;
}
static inline bool probe_pixels_ok(ProbeStats s) {
    return !s.bad[0]&&!s.bad[1]&&!s.padding_bad&&!s.guard_bad;
}
static inline const char *probe_orientation(ProbeStats s) {
    if(!s.orientation_bad[0])return "ROW0_IDENTITY";
    if(!s.orientation_bad[1])return "ORIENTATION_MISMATCH_Y_FLIP";
    if(!s.orientation_bad[2])return "ORIENTATION_MISMATCH_X_FLIP";
    if(!s.orientation_bad[3])return "ORIENTATION_MISMATCH_XY_FLIP";
    return "PIXEL_MISMATCH_NOT_A_PURE_FLIP";
}
#endif
