// Generic CoreImage/Metal regression: no Dazz, camera, Photos, or CPU render fallback.
#import <Foundation/Foundation.h>
#import <CoreImage/CoreImage.h>
#import <Metal/Metal.h>
#include <signal.h>
#include <mach-o/dyld.h>
#include <sys/ucontext.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
static void timedout(int sig) { (void)sig; write(1,"METAL_LARGE TIMEOUT\n",20); _exit(124); }
static void crashed(int sig,siginfo_t *info,void *context)
{
    ucontext_t *u=context; uintptr_t pc=0,lr=0,fp=0; char line[320];
    if(u && u->uc_mcontext){pc=u->uc_mcontext->__ss.__pc;lr=u->uc_mcontext->__ss.__lr;fp=u->uc_mcontext->__ss.__fp;}
    int n=snprintf(line,sizeof(line),"METAL_LARGE CRASH signal=%d address=%p pc=%#lx lr=%#lx fp=%#lx\n",
        sig,info?info->si_addr:NULL,pc,lr,fp);
    if(n>0) write(2,line,(size_t)n<sizeof(line)?(size_t)n:sizeof(line)-1);
    _exit(128+sig);
}
static int check(id<MTLDevice> device, size_t w, size_t h)
{
    @autoreleasepool {
        size_t bytes=w*h*4, stride=w*4;
        NSMutableData *in=[NSMutableData dataWithLength:bytes], *out=[NSMutableData dataWithLength:bytes];
        if(!in || !out) return 1;
        unsigned char *p=in.mutableBytes, *q=out.mutableBytes;
        for(size_t y=0;y<h;y++) for(size_t x=0;x<w;x++) {
            size_t i=(y*w+x)*4; p[i]=(x*3+y*5)&255; p[i+1]=(x+y*7)&255;
            p[i+2]=(x*11+y)&255; p[i+3]=255;
        }
        memset(q,0xa5,bytes);
        MTLTextureDescriptor *d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
            width:w height:h mipmapped:NO];
        d.storageMode=MTLStorageModeShared;
        d.usage=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite|MTLTextureUsageRenderTarget;
        id<MTLTexture> src=[device newTextureWithDescriptor:d], dst=[device newTextureWithDescriptor:d];
        if(!src || !dst) { puts("METAL_LARGE FAIL texture allocation"); return 1; }
        MTLRegion region=MTLRegionMake2D(0,0,w,h);
        [src replaceRegion:region mipmapLevel:0 withBytes:p bytesPerRow:stride];
        [dst replaceRegion:region mipmapLevel:0 withBytes:q bytesPerRow:stride];
        id space=CFBridgingRelease(CGColorSpaceCreateWithName(kCGColorSpaceLinearSRGB));
        CIContext *ci=[CIContext contextWithMTLDevice:device options:@{
            kCIContextWorkingColorSpace:space,kCIContextOutputColorSpace:space,
            kCIContextUseSoftwareRenderer:@NO,kCIContextCacheIntermediates:@NO}];
        CIImage *image=[CIImage imageWithMTLTexture:src options:@{kCIImageColorSpace:space}];
        CIImage *result=[image imageByApplyingFilter:@"CIColorMatrix" withInputParameters:@{
            @"inputRVector":[CIVector vectorWithX:0 Y:0 Z:1 W:0],
            @"inputGVector":[CIVector vectorWithX:1 Y:0 Z:0 W:0],
            @"inputBVector":[CIVector vectorWithX:0 Y:1 Z:0 W:0],
            @"inputAVector":[CIVector vectorWithX:0 Y:0 Z:0 W:1]}];
        id<MTLCommandQueue> queue=[device newCommandQueue]; id<MTLCommandBuffer> cb=[queue commandBuffer];
        if(!ci || !image || !result || !cb) { puts("METAL_LARGE FAIL setup"); return 1; }
        double start=CFAbsoluteTimeGetCurrent();
        printf("METAL_LARGE ENCODE width=%zu height=%zu bytes=%zu\n",w,h,bytes);
        [ci render:result toMTLTexture:dst commandBuffer:cb bounds:CGRectMake(0,0,w,h)
            colorSpace:(__bridge CGColorSpaceRef)space];
        [cb commit]; [cb waitUntilCompleted];
        [dst getBytes:q bytesPerRow:stride fromRegion:region mipmapLevel:0];
        size_t bad[2]={0}, untouched[2]={0}, zero[2]={0}; unsigned maxerr=0;
        for(size_t y=0;y<h;y++) for(size_t x=0;x<w;x++) {
            size_t i=(y*w+x)*4; unsigned half=y<h/2?0:1;
            unsigned char want[]={p[i+2],p[i],p[i+1],p[i+3]}; bool wrong=false;
            for(unsigned c=0;c<4;c++) { unsigned e=(unsigned)abs((int)q[i+c]-want[c]);
                if(e>maxerr) maxerr=e; wrong|=e>2;
            }
            bad[half]+=wrong;
            untouched[half]+=q[i]==0xa5 && q[i+1]==0xa5 && q[i+2]==0xa5 && q[i+3]==0xa5;
            zero[half]+=q[i]==0 && q[i+1]==0 && q[i+2]==0;
        }
        bool ok=bad[0]+bad[1]==0 && cb.status==MTLCommandBufferStatusCompleted;
        printf("METAL_LARGE RESULT %s width=%zu height=%zu pixels=%zu bad_top=%zu bad_bottom=%zu untouched_top=%zu untouched_bottom=%zu black_top=%zu black_bottom=%zu maxerr=%u status=%lu elapsed_ms=%.1f error=%s\n",
            ok?"PASS":"FAIL",w,h,w*h,bad[0],bad[1],untouched[0],untouched[1],zero[0],zero[1],maxerr,
            (unsigned long)cb.status,1000*(CFAbsoluteTimeGetCurrent()-start),cb.error.description.UTF8String?:"none");
        return ok?0:1;
    }
}
static int area_mean(id<MTLDevice> device)
{
    enum { W=64, H=64 }; unsigned char input[W*H*4], output[4]={0xa5,0xa5,0xa5,0xa5};
    unsigned sum[4]={0};
    for(unsigned y=0;y<H;y++) for(unsigned x=0;x<W;x++) {
        unsigned i=(y*W+x)*4;
        input[i]=(x*3+y*5)&255; input[i+1]=(x+y*7)&255;
        input[i+2]=(x*11+y)&255; input[i+3]=255;
        for(unsigned c=0;c<4;c++) sum[c]+=input[i+c];
    }
    MTLTextureDescriptor *d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO];
    d.storageMode=MTLStorageModeShared; d.usage=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite|MTLTextureUsageRenderTarget;
    id<MTLTexture> src=[device newTextureWithDescriptor:d]; d.width=1; d.height=1;
    id<MTLTexture> dst=[device newTextureWithDescriptor:d]; if(!src || !dst) return 1;
    [src replaceRegion:MTLRegionMake2D(0,0,W,H) mipmapLevel:0 withBytes:input bytesPerRow:W*4];
    [dst replaceRegion:MTLRegionMake2D(0,0,1,1) mipmapLevel:0 withBytes:output bytesPerRow:4];
    id space=CFBridgingRelease(CGColorSpaceCreateWithName(kCGColorSpaceLinearSRGB));
    CIContext *ci=[CIContext contextWithMTLDevice:device options:@{kCIContextWorkingColorSpace:space,kCIContextOutputColorSpace:space,kCIContextUseSoftwareRenderer:@NO}];
    CIImage *image=[CIImage imageWithMTLTexture:src options:@{kCIImageColorSpace:space}];
    CIImage *mean=[image imageByApplyingFilter:@"CIAreaAverage" withInputParameters:@{kCIInputExtentKey:[CIVector vectorWithCGRect:CGRectMake(0,0,W,H)]}];
    id<MTLCommandQueue> queue=[device newCommandQueue]; id<MTLCommandBuffer> cb=[queue commandBuffer];
    puts("METAL_MEAN ENCODE CIAreaAverage (real Apple CoreImage/MPS)");
    [ci render:mean toMTLTexture:dst commandBuffer:cb bounds:CGRectMake(0,0,1,1) colorSpace:(__bridge CGColorSpaceRef)space];
    [cb commit]; [cb waitUntilCompleted];
    [dst getBytes:output bytesPerRow:4 fromRegion:MTLRegionMake2D(0,0,1,1) mipmapLevel:0];
    unsigned bad=0,want[4]; for(unsigned c=0;c<4;c++) {want[c]=(sum[c]+W*H/2)/(W*H); bad+=abs((int)output[c]-(int)want[c])>2;}
    printf("METAL_MEAN RESULT %s got=%u,%u,%u,%u want=%u,%u,%u,%u status=%lu error=%s\n",bad?"FAIL":"PASS",
        output[0],output[1],output[2],output[3],want[0],want[1],want[2],want[3],(unsigned long)cb.status,cb.error.description.UTF8String?:"none");
    return bad || cb.status!=MTLCommandBufferStatusCompleted;
}
int main(int argc, char **argv)
{
    setbuf(stdout,NULL); signal(SIGALRM,timedout); alarm(70);
    struct sigaction action={.sa_sigaction=crashed,.sa_flags=SA_SIGINFO};sigemptyset(&action.sa_mask);
    int signals[]={SIGSEGV,SIGBUS,SIGABRT,SIGILL,SIGTRAP};
    for(unsigned i=0;i<sizeof(signals)/sizeof(*signals);i++)sigaction(signals[i],&action,NULL);
    @autoreleasepool { @try {
        id<MTLDevice> device=MTLCreateSystemDefaultDevice();
        printf("METAL_LARGE BEGIN device=%s class=%s\n",device.name.UTF8String?:"nil",
            device?NSStringFromClass([device class]).UTF8String:"nil");
        if(!device) return 1;
        for(uint32_t i=0;i<_dyld_image_count();i++) {
            const char *name=_dyld_get_image_name(i);
            if(strstr(name,"Metal") || strstr(name,"CoreImage") || strstr(name,"metal_test") ||
               strstr(name,"metal2vulkan") || strstr(name,"vulkan_freedreno"))
                printf("METAL_LARGE IMAGE header=%p slide=%#lx %s\n",_dyld_get_image_header(i),
                    (uintptr_t)_dyld_get_image_vmaddr_slide(i),name);
        }
        if(argc==2 && !strcmp(argv[1],"--mean")) return area_mean(device);
        if(argc==2 && !strcmp(argv[1],"--large")) return check(device,4032,3024);
        if(argc!=1) return 64;
        int small=check(device,64,64), large=check(device,4032,3024), mean=area_mean(device);
        printf("METAL_LARGE SUMMARY small=%d large=%d mean=%d\n",small,large,mean); return small||large||mean;
    } @catch(NSException *e) { printf("METAL_LARGE EXCEPTION %s: %s\n",e.name.UTF8String,e.reason.UTF8String); return 2; }}
}
