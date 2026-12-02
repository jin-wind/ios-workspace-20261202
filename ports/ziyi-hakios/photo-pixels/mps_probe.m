// Real Apple MPS Gaussian blur, constant input -> constant output, numeric check.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalPerformanceShaders/MetalPerformanceShaders.h>
#include <signal.h>
#include <stdio.h>
#include <unistd.h>
static void timeout_handler(int sig) { (void)sig; write(1,"MPS_PROBE TIMEOUT\n",18); _exit(124); }
int main(void)
{
    setbuf(stdout,NULL); signal(SIGALRM,timeout_handler); alarm(65);
    @autoreleasepool { @try {
        id<MTLDevice> device=MTLCreateSystemDefaultDevice();
        printf("MPS_PROBE BEGIN device=%s class=%s\n", device.name.UTF8String ?: "nil",
            device ? NSStringFromClass([device class]).UTF8String : "nil");
        if(!device) return 1;
        NSString *path=@"/System/Library/Frameworks/MetalPerformanceShaders.framework/Frameworks/MPSImage.framework/default.metallib";
        NSDictionary *attrs=[[NSFileManager defaultManager] attributesOfItemAtPath:path error:nil];
        printf("MPS_PROBE resource_bytes=%llu\n",[attrs[NSFileSize] unsignedLongLongValue]);
        enum {W=64,H=64}; unsigned char input[W*H*4], output[W*H*4];
        for(unsigned i=0;i<W*H;i++){ input[4*i]=80; input[4*i+1]=120; input[4*i+2]=160; input[4*i+3]=255; }
        memset(output,0xa5,sizeof(output));
        MTLTextureDescriptor *desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
            width:W height:H mipmapped:NO];
        desc.storageMode=MTLStorageModeShared; desc.usage=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite;
        id<MTLTexture> src=[device newTextureWithDescriptor:desc], dst=[device newTextureWithDescriptor:desc];
        if(!src || !dst) { puts("MPS_PROBE FAIL textures"); return 2; }
        [src replaceRegion:MTLRegionMake2D(0,0,W,H) mipmapLevel:0 withBytes:input bytesPerRow:W*4];
        [dst replaceRegion:MTLRegionMake2D(0,0,W,H) mipmapLevel:0 withBytes:output bytesPerRow:W*4];
        id<MTLCommandQueue> queue=[device newCommandQueue];
        id<MTLCommandBuffer> cb=[queue commandBuffer];
        MPSImageGaussianBlur *blur=[[MPSImageGaussianBlur alloc] initWithDevice:device sigma:2.0f];
        blur.edgeMode=MPSImageEdgeModeClamp;
        puts("MPS_PROBE ENCODE");
        [blur encodeToCommandBuffer:cb sourceTexture:src destinationTexture:dst];
        [cb commit]; [cb waitUntilCompleted];
        [dst getBytes:output bytesPerRow:W*4 fromRegion:MTLRegionMake2D(0,0,W,H) mipmapLevel:0];
        unsigned bad=0;
        for(unsigned i=0;i<W*H;i++){ bool wrong=false;
            for(unsigned c=0;c<4;c++) wrong |= abs((int)input[4*i+c]-output[4*i+c])>2;
            bad+=wrong;
        }
        printf("MPS_PROBE RESULT %s pixels=%d bad=%u command_status=%lu error=%s first=%u,%u,%u,%u\n",
            !bad && cb.status==MTLCommandBufferStatusCompleted ? "PASS" : "FAIL",W*H,bad,
            (unsigned long)cb.status,cb.error.description.UTF8String ?: "none",output[0],output[1],output[2],output[3]);
        return bad || cb.status!=MTLCommandBufferStatusCompleted;
    } @catch(NSException *e) {
        printf("MPS_PROBE EXCEPTION %s: %s\n",e.name.UTF8String,e.reason.UTF8String); return 3;
    }}
}
