/* Native phone-only reader for the existing camera cdev. No filesystem writes.
 * Checks delivery/timestamps and a bounded exposure echo, NOT visual image quality.
 */
#include <errno.h>
#include <fcntl.h>
#include <mach/mach_time.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "hakios.camera.h"

static mach_timebase_info_data_t tb;
static double ms(uint64_t d) { return (double)d*tb.numer/tb.denom/1e6; }
static bool header_ok(const struct hakios_camera_frame *h) {
    return !memcmp(h->magic,HAKIOS_CAMERA_MAGIC,8) && h->header_bytes==120 &&
        h->width==2048 && h->height==1536 && h->stride==2560 && h->format==1 &&
        h->sensor==1 && h->bayer==3 && h->reserved[0]==0 && h->line_ns && h->gain_unity;
}
static ssize_t frame_read(int fd,void *p,size_t n) {
    for(unsigned retries=0;retries<10;retries++) {
        ssize_t got=read(fd,p,n);
        if(got<0 && (errno==EINTR || errno==EAGAIN)) continue;
        return got;
    }
    return -1;
}
static int session(unsigned run,unsigned count) {
    int ok=0,fd=open(HAKIOS_CAMERA_DEVICE,O_RDWR);void *buf=NULL;
    if(fd<0) { printf("CAMREAD FAIL open errno=%d\n",errno);return 1; }
    struct hakios_camera_frame first;
    if(frame_read(fd,&first,sizeof(first))!=sizeof(first) || !header_ok(&first)) goto out;
    size_t bytes=sizeof(first)+(size_t)first.stride*first.height;
    buf=malloc(bytes);if(!buf) goto out;
    uint64_t last=first.sequence,t0=0,t1=0,wall=mach_absolute_time(),gaps=0;
    unsigned request=0,echo=0;uint32_t requested=0,fll=first.frame_lines;
    for(unsigned i=0;i<count;i++) {
        if(frame_read(fd,buf,bytes)!=(ssize_t)bytes) {printf("CAMREAD FAIL read n=%u errno=%d\n",i,errno);goto out;}
        const struct hakios_camera_frame *h=buf;
        if(!header_ok(h) || h->sequence<=last || (t1 && h->time<=t1) || h->frame_lines!=fll) {
            printf("CAMREAD FAIL contract n=%u seq=%llu last=%llu fll=%u expected=%u\n",i,h->sequence,last,h->frame_lines,fll);goto out;
        }
        gaps+=h->sequence-last-1;last=h->sequence;t1=h->time;if(!t0)t0=t1;
        if(i==50 && h->exposure_lines>=64) {
            struct hakios_camera_command c={HAKIOS_CAMERA_EXPOSURE,0,h->exposure_lines-32,h->gain,fll,0};
            if(write(fd,&c,sizeof(c))!=sizeof(c)) {printf("CAMREAD FAIL exposure errno=%d\n",errno);goto out;}
            request=i+1;requested=c.a;
        }
        if(request && h->exposure_lines==requested && !echo) echo=i+1;
        if(request && !echo && i>=request+60) {puts("CAMREAD FAIL exposure echo timeout");goto out;}
        if(i<3 || (i+1)%100==0) {
            const uint8_t *raw=(const uint8_t*)buf+sizeof(*h);uint32_t hash=2166136261u,min=1023,max=0;uint64_t sum=0;
            /* Sample RAW10 from six rows, not a full-frame CPU checksum bottleneck. */
            for(unsigned y=0;y<6;y++) for(unsigned x=0;x<256;x++) {
                unsigned xx=x*8;const uint8_t *p=raw+(size_t)(y*307)*h->stride+(xx/4)*5;
                unsigned v=((unsigned)p[xx%4]<<2)|((p[4]>>(2*(xx%4)))&3);
                if(v<min)min=v;if(v>max)max=v;sum+=v;hash=(hash^v)*16777619u;
            }
            printf("CAMREAD sample run=%u n=%u seq=%llu fll=%u exposure=%u gain=%u rowhash=%08x min=%u max=%u mean=%.1f\n",run,i+1,h->sequence,h->frame_lines,h->exposure_lines,h->gain,hash,min,max,(double)sum/1536);
        }
    }
    if(request && !echo) goto out;
    printf("CAMREAD PASS run=%u frames=%u sensor_fps=%.4f delivery_wall_ms=%.3f timestamp_ms=%.3f gaps=%llu exposure_echo_frames=%u\n",run,count,(count-1)*1000.0/ms(t1-t0),ms(mach_absolute_time()-wall),ms(t1-t0),gaps,echo?echo-request:0);
    ok=1;
out:
    free(buf);if(close(fd))ok=0;
    printf("CAMREAD close run=%u status=%s\n",run,ok?"PASS":"FAIL");return !ok;
}
int main(void) {
    setbuf(stdout,NULL);if(mach_timebase_info(&tb)!=KERN_SUCCESS || !tb.denom)return 2;
    puts("CAMREAD BEGIN real rear camera, no image file/save/network, two sessions");
    int r=session(1,300);if(!r)r=session(2,120);
    printf("CAMREAD SUMMARY %s; raw delivery only, not Dazz/display FPS\n",r?"FAIL":"PASS");return r;
}
