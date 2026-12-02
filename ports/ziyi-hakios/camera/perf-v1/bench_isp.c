/* Authored RAW10 bytes, existing ISP, host CPU ONLY. No target/app code run.
 * Shape contrast is diagnostic, not permission to change graph buffer sizes. */
#include <assert.h>
#include <dispatch/dispatch.h>
#include <mach/mach_time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "camera_isp.h"

struct job { struct isp *isp; struct hakios_camera_frame *f; uint8_t *raw,*out;unsigned w,h,pieces,kind; };
static void piece(void *arg,size_t i)
{
    struct job *j=arg;unsigned rows=(j->h+j->pieces-1)/j->pieces;
    unsigned first=((unsigned)i*rows)&~1u,end=i+1==j->pieces?j->h:(((unsigned)i+1)*rows)&~1u;
    if(j->kind==0) isp_render_bgra(j->isp,j->f,j->raw,j->out,4*j->w,j->w,j->h,first,end);
    else isp_render_still_nv12(j->isp,j->f,j->raw,j->out,j->w,j->out+(size_t)j->w*j->h,j->w,j->w,j->h,first,end,false);
}
static int cmp(const void *a,const void *b) { double x=*(const double *)a,y=*(const double *)b;return (x>y)-(x<y); }
static uint64_t hash(const uint8_t *p,size_t n) { uint64_t h=14695981039346656037ull;for(size_t i=0;i<n;i++)h=(h^p[i])*1099511628211ull;return h; }
int main(void)
{
    mach_timebase_info_data_t tb;assert(!mach_timebase_info(&tb));
    struct isp isp;isp_init(&isp);isp.wb[0]=1.14f;isp.wb[2]=1.04f;
    struct hakios_camera_frame f={.width=2048,.height=1536,.stride=2560,.bayer=3,.black=64};
    size_t raw_n=(size_t)f.stride*f.height;
    uint8_t *raw=malloc(raw_n),*out=malloc(4032ull*3024*4),*check=malloc(4032ull*3024*4);
    assert(raw&&out&&check);uint32_t seed=766;
    for(size_t i=0;i<raw_n;i++){seed=seed*1664525u+1013904223u;raw[i]=(uint8_t)(seed>>24);}
    printf("kind,width,height,pieces,p50_ms,p95_ms,hash\n");
    for(unsigned shape=0;shape<3;shape++) for(unsigned pieces=1;pieces<=8;pieces*=8) {
        unsigned w=shape==0?1504:shape==1?1024:4032,h=shape==0?1128:shape==1?768:3024;
        size_t n=(size_t)w*h*(shape==2?3:8)/2;
        struct job j={&isp,&f,raw,out,w,h,pieces,shape==2};double times[20];
        for(unsigned r=0;r<23;r++) {
            uint64_t start=mach_absolute_time();
            if(pieces==1)piece(&j,0);else dispatch_apply_f(pieces,dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE,0),&j,piece);
            if(r>=3)times[r-3]=(double)(mach_absolute_time()-start)*tb.numer/tb.denom/1e6;
        }
        qsort(times,20,sizeof(double),cmp);
        if(pieces==1)memcpy(check,out,n);else assert(!memcmp(check,out,n));
        printf("%s,%u,%u,%u,%.6f,%.6f,%016llx\n",shape==2?"still_nv12":"preview_bgra",w,h,pieces,times[10],times[18],(unsigned long long)hash(out,n));
    }
    struct isp_stats stats;double times[20];
    for(unsigned r=0;r<23;r++) {uint64_t start=mach_absolute_time();isp_measure(&isp,&f,raw,&stats);if(r>=3)times[r-3]=(double)(mach_absolute_time()-start)*tb.numer/tb.denom/1e6;}
    assert(stats.cells==49152);qsort(times,20,sizeof(double),cmp);
    printf("measure,2048,1536,1,%.6f,%.6f,%u_cells\n",times[10],times[18],stats.cells);
    free(check);free(out);free(raw);return 0;
}
