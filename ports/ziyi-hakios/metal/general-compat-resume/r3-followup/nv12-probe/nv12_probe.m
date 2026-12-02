// Generic NV12 IOSurface -> original CoreImage -> real Metal RGBA8 diagnostic.
// No camera/app/core changes, no CPU-render fallback, no orientation transform.
#import <Foundation/Foundation.h>
#import <CoreVideo/CoreVideo.h>
#import <CoreImage/CoreImage.h>
#import <Metal/Metal.h>
#import <IOSurface/IOSurfaceRef.h>
#include <signal.h>
#include <mach-o/dyld.h>
#include <sys/ucontext.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "oracle.h"

static const char *phase="startup",*case_name="none";
// Same signal-PC / image-slide pattern as large-image-probe/large_image.m.
static void timedout(int sig){(void)sig;write(2,"NV12_PROBE TIMEOUT (FAIL)\n",26);_exit(124);}
static void crashed(int sig,siginfo_t *info,void *context) {
    ucontext_t *u=context;uintptr_t pc=0,lr=0,fp=0;char line[384];
    if(u&&u->uc_mcontext){pc=u->uc_mcontext->__ss.__pc;lr=u->uc_mcontext->__ss.__lr;fp=u->uc_mcontext->__ss.__fp;}
    int n=snprintf(line,sizeof line,"NV12_PROBE CRASH case=%s phase=%s signal=%d address=%p pc=%#lx lr=%#lx fp=%#lx\n",case_name,phase,sig,info?info->si_addr:NULL,pc,lr,fp);
    if(n>0)write(2,line,(size_t)n<sizeof line?(size_t)n:sizeof line-1);
    _exit(128+sig);
}
typedef struct {
    uint8_t *base,*start;size_t stride,w,h,bpp,l,r,t,b,span;uint64_t hash;
} Plane;
static uint64_t hash_bytes(const uint8_t *p,size_t n) {
    uint64_t h=14695981039346656037ULL;for(size_t i=0;i<n;i++){h^=p[i];h*=1099511628211ULL;}return h;
}
static size_t bounded(long x,size_t n){return x<0?0:(size_t)x>=n?n-1:(size_t)x;}
static int attachment(CVPixelBufferRef pb,CFStringRef key,CFTypeRef want) {
    CFTypeRef got=CVBufferCopyAttachment(pb,key,NULL);int ok=want?(got&&CFEqual(got,want)):got==NULL;
    if(got)CFRelease(got);return ok;
}
static void set_metadata(CVPixelBufferRef pb,bool nv12) {
    // Exact current photo-output-resume/src/photo_contract.inc photo_colour contract.
    CVBufferSetAttachment(pb,kCVImageBufferColorPrimariesKey,kCVImageBufferColorPrimaries_ITU_R_709_2,kCVAttachmentMode_ShouldPropagate);
    CVBufferSetAttachment(pb,kCVImageBufferTransferFunctionKey,kCVImageBufferTransferFunction_sRGB,kCVAttachmentMode_ShouldPropagate);
    if(nv12) {
        CVBufferSetAttachment(pb,kCVImageBufferYCbCrMatrixKey,kCVImageBufferYCbCrMatrix_ITU_R_601_4,kCVAttachmentMode_ShouldPropagate);
        CVBufferSetAttachment(pb,kCVImageBufferChromaLocationTopFieldKey,kCVImageBufferChromaLocation_Center,kCVAttachmentMode_ShouldPropagate);
    } else {
        CVBufferRemoveAttachment(pb,kCVImageBufferYCbCrMatrixKey);
        CVBufferRemoveAttachment(pb,kCVImageBufferChromaLocationTopFieldKey);
    }
    CVBufferRemoveAttachment(pb,kCVImageBufferChromaLocationBottomFieldKey);
}
static int check_metadata(CVPixelBufferRef pb,bool nv12) {
    return attachment(pb,kCVImageBufferColorPrimariesKey,kCVImageBufferColorPrimaries_ITU_R_709_2)&&
      attachment(pb,kCVImageBufferTransferFunctionKey,kCVImageBufferTransferFunction_sRGB)&&
      attachment(pb,kCVImageBufferYCbCrMatrixKey,nv12?kCVImageBufferYCbCrMatrix_ITU_R_601_4:NULL)&&
      attachment(pb,kCVImageBufferChromaLocationTopFieldKey,nv12?kCVImageBufferChromaLocation_Center:NULL)&&
      attachment(pb,kCVImageBufferChromaLocationBottomFieldKey,NULL);
}
static bool plane_layout(Plane *p,uintptr_t allocation,size_t bytes) {
    if(!p->base||!p->w||!p->h||!p->stride||p->stride>65536||p->l>4096||p->r>4096||p->t>4096||p->b>4096)return false;
    size_t active=(p->l+p->w+p->r)*p->bpp,back=p->t*p->stride+p->l*p->bpp;
    if(p->stride<active||(uintptr_t)p->base<allocation||back>(uintptr_t)p->base-allocation)return false;
    p->start=p->base-back;
    p->span=(p->t+p->h+p->b-1)*p->stride+active;
    return (uintptr_t)p->start-allocation<=bytes&&p->span<=bytes-((uintptr_t)p->start-allocation);
}
static void fill_plane(Plane *p,bool uv,bool bgra,size_t w,size_t h) {
    // Poison the bounded plane span, including padding and requested extended rows.
    memset(p->start,0xcd,p->span);
    for(size_t y=0;y<p->h;y++)for(size_t x=0;x<p->w;x++) {
        uint8_t *q=p->base+y*p->stride+x*p->bpp;
        if(uv){q[0]=128;q[1]=128;}
        else {uint8_t v=probe_gray(x,y,w,h);q[0]=v;if(bgra){q[1]=v;q[2]=v;q[3]=255;}}
    }
}
static uint64_t inspect_plane(Plane *p,bool uv,bool bgra,size_t w,size_t h,uint64_t *extended_bad) {
    uint64_t bad=0;*extended_bad=0;
    for(long y=-(long)p->t;y<(long)(p->h+p->b);y++)for(long x=-(long)p->l;x<(long)(p->w+p->r);x++) {
        const uint8_t *q=p->base+y*(long)p->stride+x*(long)p->bpp;
        uint8_t v=uv?128:probe_gray(bounded(x,p->w),bounded(y,p->h),w,h);
        bool wrong=q[0]!=v;
        if(uv)wrong|=q[1]!=128;
        if(bgra)wrong|=q[1]!=v||q[2]!=v||q[3]!=255;
        if(y<0||x<0||(size_t)y>=p->h||(size_t)x>=p->w)*extended_bad+=wrong;else bad+=wrong;
    }
    return bad;
}
static int run_case(id<MTLDevice> device,CIContext *ci,id<MTLCommandQueue> queue,size_t w,size_t h,bool nv12,bool extended) {
    @autoreleasepool {
        CVPixelBufferRef pb=NULL;uint8_t *memory=NULL;bool locked=false;Plane planes[2]={{0}};
        size_t nplanes=nv12?2:1;unsigned tolerance=nv12?2:1;
        char name[80];snprintf(name,sizeof name,"%s_%zux%zu_%s",nv12?"NV12_420f":"BGRA",w,h,extended?"extended":"plain");case_name=name;
        @try {
            phase="CVPixelBufferCreate";
            NSDictionary *attrs=@{(id)kCVPixelBufferIOSurfacePropertiesKey:@{},(id)kCVPixelBufferMetalCompatibilityKey:@YES,
                (id)kCVPixelBufferBytesPerRowAlignmentKey:@512,(id)kCVPixelBufferPlaneAlignmentKey:@4096,
                (id)kCVPixelBufferExtendedPixelsLeftKey:@0,(id)kCVPixelBufferExtendedPixelsRightKey:@0,
                (id)kCVPixelBufferExtendedPixelsTopKey:@(extended?4:0),(id)kCVPixelBufferExtendedPixelsBottomKey:@(extended?8:0)};
            CVReturn cr=CVPixelBufferCreate(kCFAllocatorDefault,w,h,nv12?kCVPixelFormatType_420YpCbCr8BiPlanarFullRange:kCVPixelFormatType_32BGRA,(__bridge CFDictionaryRef)attrs,&pb);
            printf("NV12_PROBE CASE %s create=%d width=%zu height=%zu requested_top=%d requested_bottom=%d\n",name,(int)cr,w,h,extended?4:0,extended?8:0);
            if(cr!=kCVReturnSuccess||!pb)return 1;
            IOSurfaceRef surface=CVPixelBufferGetIOSurface(pb);
            if(!surface||CVPixelBufferGetWidth(pb)!=w||CVPixelBufferGetHeight(pb)!=h||CVPixelBufferIsPlanar(pb)!=nv12||CVPixelBufferGetPlaneCount(pb)!=(nv12?2u:0u)||IOSurfaceGetPixelFormat(surface)!=CVPixelBufferGetPixelFormatType(pb)) {
                puts("NV12_PROBE FAIL IOSurface/active shape/plane count");return 1;
            }
            CFDictionaryRef created=CVPixelBufferCopyCreationAttributes(pb);
            bool metal=created&&CFEqual(CFDictionaryGetValue(created,kCVPixelBufferMetalCompatibilityKey)?:kCFBooleanFalse,kCFBooleanTrue);
            if(created)CFRelease(created);
            if(!metal){puts("NV12_PROBE FAIL missing Metal-compatible creation attribute");return 1;}
            set_metadata(pb,nv12);if(!check_metadata(pb,nv12))return 1;
            printf("NV12_PROBE METADATA %s matrix=%s primaries=709 transfer=sRGB chromaTop=%s chromaBottom=absent metalCompatible=1\n",name,nv12?"601":"absent",nv12?"center":"absent");
            phase="lock/fill/extended-check";cr=CVPixelBufferLockBaseAddress(pb,0);
            if(cr!=kCVReturnSuccess){printf("NV12_PROBE FAIL lock=%d\n",cr);return 1;}locked=true;
            size_t l=0,r=0,t=0,b=0;CVPixelBufferGetExtendedPixels(pb,&l,&r,&t,&b);
            uintptr_t alloc=(uintptr_t)IOSurfaceGetBaseAddress(surface);size_t allocBytes=IOSurfaceGetAllocSize(surface);
            printf("NV12_PROBE LAYOUT %s cv_data=%zu surface_bytes=%zu surface_planes=%zu format=%#x extended_lrtb=%zu,%zu,%zu,%zu\n",name,CVPixelBufferGetDataSize(pb),allocBytes,IOSurfaceGetPlaneCount(surface),(unsigned)IOSurfaceGetPixelFormat(surface),l,r,t,b);
            if(!alloc||!allocBytes||(nv12&&((l|r|t|b)&1))||(extended&&(t<4||b<8))) {
                puts("NV12_PROBE FAIL extended-row coverage/layout unavailable (not skipped)");return 1;
            }
            for(size_t i=0;i<nplanes;i++) {
                Plane *p=&planes[i];size_t div=nv12&&i?2:1;
                p->base=nv12?CVPixelBufferGetBaseAddressOfPlane(pb,i):CVPixelBufferGetBaseAddress(pb);
                p->stride=nv12?CVPixelBufferGetBytesPerRowOfPlane(pb,i):CVPixelBufferGetBytesPerRow(pb);
                p->w=nv12?CVPixelBufferGetWidthOfPlane(pb,i):w;p->h=nv12?CVPixelBufferGetHeightOfPlane(pb,i):h;
                p->bpp=nv12?(i?2:1):4;p->l=l/div;p->r=r/div;p->t=t/div;p->b=b/div;
                uintptr_t surfacePlane=(uintptr_t)IOSurfaceGetBaseAddressOfPlane(surface,i);
                printf("NV12_PROBE PLANE %s p=%zu active=%zux%zu bpp=%zu stride=%zu surface=%zux%zu surface_stride=%zu active_offset=%lld surface_plane_offset=%lld active_minus_surface=%lld\n",name,i,p->w,p->h,p->bpp,p->stride,IOSurfaceGetWidthOfPlane(surface,i),IOSurfaceGetHeightOfPlane(surface,i),IOSurfaceGetBytesPerRowOfPlane(surface,i),(long long)((intptr_t)p->base-(intptr_t)alloc),(long long)((intptr_t)surfacePlane-(intptr_t)alloc),(long long)((intptr_t)p->base-(intptr_t)surfacePlane));
                if(p->w!=w/div||p->h!=h/div||p->stride<=p->w*p->bpp||p->stride%512||p->stride!=IOSurfaceGetBytesPerRowOfPlane(surface,i)||!plane_layout(p,alloc,allocBytes)) {
                    puts("NV12_PROBE FAIL bounded plane span / padded-stride coverage");return 1;
                }
            }
            if(nv12&&(uintptr_t)planes[0].start+planes[0].span>(uintptr_t)planes[1].start){puts("NV12_PROBE FAIL overlapping planes");return 1;}
            for(size_t i=0;i<nplanes;i++)fill_plane(&planes[i],nv12&&i,!nv12,w,h);
            cr=CVPixelBufferFillExtendedPixels(pb);
            if(cr!=kCVReturnSuccess){printf("NV12_PROBE FAIL fillExtended=%d\n",cr);return 1;}
            for(size_t i=0;i<nplanes;i++) {
                uint64_t extra=0,bad=inspect_plane(&planes[i],nv12&&i,!nv12,w,h,&extra);
                planes[i].hash=hash_bytes(planes[i].start,planes[i].span);
                printf("NV12_PROBE INPUT %s p=%zu active_bad=%llu extended_bad=%llu bounded_span=%zu hash=%016llx\n",name,i,(unsigned long long)bad,(unsigned long long)extra,planes[i].span,(unsigned long long)planes[i].hash);
                if(bad||extra)return 1;
            }
            cr=CVPixelBufferUnlockBaseAddress(pb,0);locked=false;if(cr!=kCVReturnSuccess)return 1;
#ifdef HOST_LAYOUT_ONLY
            (void)device;(void)ci;(void)queue;(void)tolerance;
            printf("NV12_PROBE HOST_LAYOUT PASS %s (no GPU/CI render performed)\n",name);return 0;
#else
            phase="CIImage imageWithCVPixelBuffer";
            CIImage *image=[CIImage imageWithCVPixelBuffer:pb];
            if(!image||!CGRectEqualToRect(image.extent,CGRectMake(0,0,w,h))){puts("NV12_PROBE FAIL CIImage extent");return 1;}
            CFStringRef cname=image.colorSpace?CGColorSpaceCopyName(image.colorSpace):NULL;
            printf("NV12_PROBE IMPORT %s ci_colorspace=%s no_orientation_transform=1 no_input_colorspace_override=1\n",name,cname?[(__bridge NSString *)cname UTF8String]:"nil/inferred");if(cname)CFRelease(cname);
            size_t outStride=(w*4+64+255)&~(size_t)255,bytes=outStride*h;
            memory=malloc(bytes+2*PROBE_GUARD);if(!memory)return 1;
            memset(memory,PROBE_PAD,bytes+2*PROBE_GUARD);uint8_t *out=memory+PROBE_GUARD;
            for(size_t y=0;y<h;y++)memset(out+y*outStride,PROBE_UNTOUCHED,w*4);
            MTLTextureDescriptor *td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:w height:h mipmapped:NO];
            td.storageMode=MTLStorageModeShared;td.usage=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite|MTLTextureUsageRenderTarget;
            id<MTLTexture> dst=[device newTextureWithDescriptor:td];id<MTLCommandBuffer> cb=[queue commandBuffer];
            if(!dst||!cb){puts("NV12_PROBE FAIL output/command allocation");return 1;}
            MTLRegion region=MTLRegionMake2D(0,0,w,h);
            [dst replaceRegion:region mipmapLevel:0 withBytes:out bytesPerRow:outStride];
            phase="CI render/commit/wait";double start=CFAbsoluteTimeGetCurrent();
            CGColorSpaceRef srgb=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
            @try{[ci render:image toMTLTexture:dst commandBuffer:cb bounds:CGRectMake(0,0,w,h) colorSpace:srgb];}@finally{CGColorSpaceRelease(srgb);}
            [cb commit];[cb waitUntilCompleted];phase="MTLTexture getBytes/oracle";
            [dst getBytes:out bytesPerRow:outStride fromRegion:region mipmapLevel:0];
            ProbeStats s=probe_oracle(memory,outStride,w,h,tolerance);
            uint64_t sourceChanged=0;
            cr=CVPixelBufferLockBaseAddress(pb,kCVPixelBufferLock_ReadOnly);
            if(cr==kCVReturnSuccess) {
                for(size_t i=0;i<nplanes;i++) {
                    const uint8_t *now=nv12?CVPixelBufferGetBaseAddressOfPlane(pb,i):CVPixelBufferGetBaseAddress(pb);
                    const uint8_t *begin=now-planes[i].t*planes[i].stride-planes[i].l*planes[i].bpp;
                    sourceChanged+=hash_bytes(begin,planes[i].span)!=planes[i].hash;
                }
                if(CVPixelBufferUnlockBaseAddress(pb,kCVPixelBufferLock_ReadOnly)!=kCVReturnSuccess)sourceChanged++;
            } else sourceChanged++;
            bool ok=probe_pixels_ok(s)&&!sourceChanged&&check_metadata(pb,nv12)&&cb.status==MTLCommandBufferStatusCompleted&&!cb.error;
            printf("NV12_PROBE RESULT %s case=%s pixels=%zu tolerance_rgb=%u alpha_tolerance=0 bad_top=%llu bad_bottom=%llu untouched_top=%llu untouched_bottom=%llu black_top=%llu black_bottom=%llu maxerr=%u chroma_spread=%u source_changed=%llu padding_bad=%llu guard_bad=%llu status=%lu elapsed_ms=%.1f error=%s\n",ok?"PASS":"FAIL",name,w*h,tolerance,(unsigned long long)s.bad[0],(unsigned long long)s.bad[1],(unsigned long long)s.untouched[0],(unsigned long long)s.untouched[1],(unsigned long long)s.black[0],(unsigned long long)s.black[1],s.maxerr,s.max_chroma_spread,(unsigned long long)sourceChanged,(unsigned long long)s.padding_bad,(unsigned long long)s.guard_bad,(unsigned long)cb.status,1000*(CFAbsoluteTimeGetCurrent()-start),cb.error.description.UTF8String?:"none");
            printf("NV12_PROBE ORIENTATION case=%s %s identity_bad=%llu yflip_bad=%llu xflip_bad=%llu xyflip_bad=%llu flip_never_accepted=1\n",name,probe_orientation(s),(unsigned long long)s.orientation_bad[0],(unsigned long long)s.orientation_bad[1],(unsigned long long)s.orientation_bad[2],(unsigned long long)s.orientation_bad[3]);
            for(unsigned half=0;half<2;half++) {
                size_t count=w*(half?h-h/2:h/2);
                printf("NV12_PROBE HALF case=%s half=%u RGB_min=%u,%u,%u RGB_max=%u,%u,%u RGB_mean=%.3f,%.3f,%.3f alpha_bad=%llu tinted=%llu\n",name,half,s.min[half][0],s.min[half][1],s.min[half][2],s.max[half][0],s.max[half][1],s.max[half][2],(double)s.sum[half][0]/count,(double)s.sum[half][1]/count,(double)s.sum[half][2]/count,(unsigned long long)s.alpha_bad[half],(unsigned long long)s.tinted[half]);
            }
            for(unsigned gy=0;gy<2;gy++)for(unsigned gx=0;gx<2;gx++) {
                size_t x=gx?w-1:0,y=gy?h-1:0;const uint8_t *q=out+y*outStride+x*4;
                printf("NV12_PROBE CORNER case=%s x=%zu row=%zu got=%u,%u,%u,%u want=%u,%u,%u,255\n",name,x,y,q[0],q[1],q[2],q[3],probe_gray(x,y,w,h),probe_gray(x,y,w,h),probe_gray(x,y,w,h));
            }
            return ok?0:1;
#endif
        } @catch(NSException *e) {
            printf("NV12_PROBE EXCEPTION case=%s phase=%s %s: %s\n",name,phase,e.name.UTF8String,e.reason.UTF8String);
            unsigned i=0;for(NSNumber *address in e.callStackReturnAddresses){printf("NV12_PROBE EXCEPTION_PC frame=%u pc=%#llx\n",i,address.unsignedLongLongValue);if(++i==16)break;}
            return 2;
        } @finally {if(locked)CVPixelBufferUnlockBaseAddress(pb,0);if(pb)CVPixelBufferRelease(pb);free(memory);case_name="between-cases";}
    }
}
int main(int argc,char **argv) {
    setbuf(stdout,NULL);signal(SIGALRM,timedout);alarm(25);
    struct sigaction action={.sa_sigaction=crashed,.sa_flags=SA_SIGINFO};sigemptyset(&action.sa_mask);
    int signals[]={SIGSEGV,SIGBUS,SIGABRT,SIGILL,SIGTRAP};for(unsigned i=0;i<sizeof signals/sizeof *signals;i++)sigaction(signals[i],&action,NULL);
    bool small=true,large=true;if(argc==2){small=!strcmp(argv[1],"--small");large=!strcmp(argv[1],"--large");if(!small&&!large)return 64;}else if(argc!=1)return 64;
    @autoreleasepool {
        id<MTLDevice> device=nil;CIContext *ci=nil;id<MTLCommandQueue> queue=nil;
#ifndef HOST_LAYOUT_ONLY
        phase="MTLCreateSystemDefaultDevice";device=MTLCreateSystemDefaultDevice();
        printf("NV12_PROBE BEGIN device=%s class=%s oracle=source-row0-to-texture-row0\n",device.name.UTF8String?:"nil",device?NSStringFromClass(device.class).UTF8String:"nil");
        if(!device||![NSStringFromClass(device.class) isEqual:@"NativeBridgeMetalDevice"]||![device.name containsString:@"Adreno"]){puts("NV12_PROBE FAIL expected actual ziyi Metal device");return 1;}
        for(uint32_t i=0;i<_dyld_image_count();i++){const char *n=_dyld_get_image_name(i);if(strstr(n,"Metal")||strstr(n,"CoreImage")||strstr(n,"CoreVideo")||strstr(n,"metal_test")||strstr(n,"metal2vulkan")||strstr(n,"vulkan_freedreno"))printf("NV12_PROBE IMAGE header=%p slide=%#lx %s\n",_dyld_get_image_header(i),(uintptr_t)_dyld_get_image_vmaddr_slide(i),n);}
        id linear=CFBridgingRelease(CGColorSpaceCreateWithName(kCGColorSpaceLinearSRGB)),srgb=CFBridgingRelease(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
        ci=[CIContext contextWithMTLDevice:device options:@{kCIContextWorkingColorSpace:linear,kCIContextOutputColorSpace:srgb,kCIContextUseSoftwareRenderer:@NO,kCIContextCacheIntermediates:@NO}];queue=[device newCommandQueue];
        if(!ci||!queue)return 1;
#else
        puts("NV12_PROBE HOST_LAYOUT_ONLY: no Metal device, no CoreImage rendering, not phone evidence");
#endif
        unsigned cases=0,failed=0;
        // Each size: padded NV12, padded BGRA control, extended NV12. A packed
        // BGRA extended buffer has a different base-address convention on the
        // host; do not invent an active offset or silently call that coverage.
        // Retain both formats even when one import throws.
        for(unsigned size=0;size<2;size++)if(size?large:small)
            for(unsigned ext=0;ext<2;ext++)for(unsigned fmt=0;fmt<(ext?1u:2u);fmt++) {
                int rc=run_case(device,ci,queue,size?4032:64,size?3024:64,fmt==0,ext!=0);
                failed+=rc!=0;cases++;printf("NV12_PROBE CASE_EXIT index=%u code=%d\n",cases,rc);
            }
        printf("NV12_PROBE SUMMARY cases=%u expected=%u failed=%u result=%s native_render=%u\n",cases,(small&&large)?6:3,failed,failed?"FAIL":"PASS",
#ifdef HOST_LAYOUT_ONLY
        0u
#else
        1u
#endif
        );alarm(0);return failed?1:0;
    }
}
