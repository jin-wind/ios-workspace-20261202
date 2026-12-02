/* Authored prospective native probe. CPU prepares input/expected data only; output is GPU readback.
 * Uses the selected public Metal device. No CoreImage SPI, GLES, storage driver, camera or fallback.
 * Built on host, NEVER executed on host. Name it metal_smoke for the unchanged diagnostic gate.
 */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include <CommonCrypto/CommonDigest.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "fixture.h"

static void timeout(int sig) { (void)sig; const char s[]="ziyi-ci-callable: TIMEOUT\n";write(1,s,sizeof(s)-1);_exit(124); }
static double now(void) { struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9; }
static int fail(const char *why,NSError *e) {
    printf("ziyi-ci-callable: FAIL %s error=%s\n",why,e?e.description.UTF8String:"none");return 1;
}
static uint32_t fnv(const void *p,size_t n) { uint32_t h=2166136261u;for(size_t i=0;i<n;i++)h=(h^((const unsigned char*)p)[i])*16777619u;return h; }

int main(int argc,char **argv) {
    setvbuf(stdout,NULL,_IONBF,0);signal(SIGALRM,timeout);alarm(20);
    @autoreleasepool { @try {
        if(argc!=2 || argv[1][0]!='/')return fail("absolute wrapped-metallib path required",nil);
        NSError *e=nil;NSData *bytes=[NSData dataWithContentsOfFile:[NSString stringWithUTF8String:argv[1]] options:0 error:&e];
        if(!bytes)return fail("read library",e);
        unsigned char hash[CC_SHA256_DIGEST_LENGTH];char hex[65];CC_SHA256(bytes.bytes,(CC_LONG)bytes.length,hash);
        for(unsigned i=0;i<32;i++)snprintf(hex+2*i,3,"%02x",hash[i]);
        if(strcmp(hex,CI_LIBRARY_SHA256))return fail("library SHA mismatch",nil);
        printf("ziyi-ci-callable: LIBRARY sha256=%s authored_wrapper=1 original_ci_body=_colorThreshold real_stdlib_compare=1\n",hex);
        id<MTLDevice> d=MTLCreateSystemDefaultDevice();
        if(!d)return fail("nil device",nil);
        printf("ziyi-ci-callable: DEVICE %s class=%s image=%s\n",d.name.UTF8String,class_getName([d class]),class_getImageName([d class]));
        if(strcmp(class_getName([d class]),"NativeBridgeMetalDevice"))return fail("unexpected device provider",nil);
        id<MTLLibrary> lib=[d newLibraryWithURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:argv[1]]] error:&e];
        if(!lib)return fail("load actual new kind0 wrapper",e);
        id<MTLFunction> f=[lib newFunctionWithName:@"ziyi_ci_threshold_wrapper"];
        if(!f || f.functionType!=MTLFunctionTypeKernel)return fail("wrapper entry is not an actual compute kernel",nil);
        id<MTLComputePipelineState> p=[d newComputePipelineStateWithFunction:f error:&e];
        if(!p)return fail("compile linked original bodies",e);
        id<MTLCommandQueue> q=[d newCommandQueue];if(!q)return fail("queue",nil);
        const NSUInteger len=(CI_N+2)*4*sizeof(uint32_t);
        for(unsigned round=0;round<CI_ROUNDS;round++) {
            id<MTLBuffer> c=[d newBufferWithBytes:ci_colors[round] length:sizeof ci_colors[round] options:MTLResourceStorageModeShared];
            id<MTLBuffer> t=[d newBufferWithBytes:ci_thresholds[round] length:sizeof ci_thresholds[round] options:MTLResourceStorageModeShared];
            id<MTLBuffer> dc=[d newBufferWithBytes:ci_coords[round] length:sizeof ci_coords[round] options:MTLResourceStorageModeShared];
            id<MTLBuffer> out=[d newBufferWithLength:len options:MTLResourceStorageModePrivate];
            id<MTLBuffer> rb=[d newBufferWithLength:len options:MTLResourceStorageModeShared];
            if(!c||!t||!dc||!out||!rb||!rb.contents||out.storageMode!=MTLStorageModePrivate)return fail("buffers",nil);
            memset(rb.contents,0xcd,len);
            id<MTLCommandBuffer> cb=[q commandBuffer];if(!cb)return fail("command buffer",nil);
            id<MTLBlitCommandEncoder> init=[cb blitCommandEncoder];if(!init)return fail("init blit",nil);
            [init fillBuffer:out range:NSMakeRange(0,len) value:0xa5];[init endEncoding];
            id<MTLComputeCommandEncoder> enc=[cb computeCommandEncoder];if(!enc)return fail("compute encoder",nil);
            [enc setComputePipelineState:p];[enc setBuffer:c offset:0 atIndex:0];[enc setBuffer:t offset:0 atIndex:1];
            [enc setBuffer:dc offset:0 atIndex:2];[enc setBuffer:out offset:0 atIndex:3];
            NSUInteger group=MIN((NSUInteger)16,p.maxTotalThreadsPerThreadgroup);if(!group)return fail("group size",nil);
            [enc dispatchThreadgroups:MTLSizeMake((32+group-1)/group,1,1) threadsPerThreadgroup:MTLSizeMake(group,1,1)];[enc endEncoding];
            id<MTLBlitCommandEncoder> blit=[cb blitCommandEncoder];if(!blit)return fail("readback blit",nil);
            [blit copyFromBuffer:out sourceOffset:0 toBuffer:rb destinationOffset:0 size:len];[blit endEncoding];
            double begin=now();[cb commit];
            while(cb.status!=MTLCommandBufferStatusCompleted && cb.status!=MTLCommandBufferStatusError) {
                if(now()-begin>4)_exit(124);usleep(1000);
            }
            printf("ziyi-ci-callable: COMMAND round=%u status=%lu wall_ms=%.3f\n",round,(unsigned long)cb.status,(now()-begin)*1000);
            if(cb.status!=MTLCommandBufferStatusCompleted||cb.error)return fail("command completion",cb.error);
            const uint32_t *got=rb.contents;unsigned bad=0,guards=0;
            for(unsigned i=0;i<4;i++)guards+=(got[i]!=0xa5a5a5a5u)+(got[4*(CI_N+1)+i]!=0xa5a5a5a5u);
            for(unsigned i=0;i<CI_N*4;i++)bad+=got[i+4]!=ci_expected[round][i];
            unsigned input_bad=memcmp(c.contents,ci_colors[round],sizeof ci_colors[round])!=0 ||
                memcmp(t.contents,ci_thresholds[round],sizeof ci_thresholds[round])!=0 || memcmp(dc.contents,ci_coords[round],sizeof ci_coords[round])!=0;
            printf("ziyi-ci-callable: CHECK round=%u floats=64 bad=%u guard_bad=%u input_bad=%u fnv=%08x first=%08x,%08x,%08x,%08x\n",round,bad,guards,input_bad,fnv(got,len),got[4],got[5],got[6],got[7]);
            if(bad||guards||input_bad)return fail("numerical readback or canaries",nil);
        }
        printf("ziyi-ci-callable: NUMERIC_PASS floats=128 rounds=2 original_CI_and_stdlib_bodies=1 CoreImage_framework=NOT_TESTED hardware=REQUIRES_GPU_LOG_CORRELATION\n");
        alarm(0);return 0;
    } @catch(NSException *e) { printf("ziyi-ci-callable: EXCEPTION %s %s\n",e.name.UTF8String,e.reason.UTF8String);return 2; } }
}
