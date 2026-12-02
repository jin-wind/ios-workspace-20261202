// SPDX-License-Identifier: MIT
// Exact shipped ObjC wrappers/helpers with a MOCK C boundary, not GPU execution.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include "NativeMetalObjects.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
static_assert(sizeof(NmbTextureDescriptor)==112,"ABI112");
static unsigned calls;
static uint64_t values[13],seenMode;
static NmbEncoder *seenEncoder;
static NmbBuffer *seenBuffer;
static NmbTexture *seenTexture;
static bool accept;
extern "C" bool nmb_blit_buffer_to_texture_options(NmbEncoder *e,NmbBuffer *b,uint64_t o,uint64_t row,uint64_t image,const uint64_t z[3],NmbTexture *t,uint64_t slice,uint64_t level,const uint64_t origin[3],uint64_t options){
 ++calls;seenEncoder=e;seenBuffer=b;seenTexture=t;
 uint64_t v[]={o,row,image,z[0],z[1],z[2],slice,level,origin[0],origin[1],origin[2],options};memcpy(values,v,sizeof(v));return accept;
}
extern "C" bool nmb_render_set_depth_clip(NmbEncoder *e,uint64_t mode){++calls;seenEncoder=e;seenMode=mode;return accept;}
static NSString *lastError(){return @"MOCK core Unsupported/Invalid";}
@interface NBBuffer : NSObject
@property(nonatomic) NmbBuffer *handle;
@end
@implementation NBBuffer
@end
@interface NBTexture : NSObject
@property(nonatomic) NmbTexture *handle;
@property(nonatomic) void *surface;
@end
@implementation NBTexture
@end
@interface MockCB : NSObject
@property(nonatomic,strong) NSMutableSet *resourceOwners,*surfaces;
@property(nonatomic,copy) NSString *failure;
- (void)refuse:(NSString *)why;
@end
@implementation MockCB
- (instancetype)init{if((self=[super init])){_resourceOwners=[NSMutableSet new];_surfaces=[NSMutableSet new];}return self;}
- (void)refuse:(NSString *)why{if(!_failure)_failure=why;}
@end
@interface NBEncoder : NSObject
@property(nonatomic) NmbEncoder *handle;
@property(nonatomic,strong) MockCB *commandBuffer;
- (bool)check:(bool)ok what:(const char *)what;
@end
@implementation NBEncoder
#include "actual_check.inc"
@end
@interface NBBlitEncoder : NBEncoder
@end
@implementation NBBlitEncoder
#include "actual_owners.inc"
#include "blit_upload_options.inc"
@end
@interface NBRenderEncoder : NBEncoder
@end
@implementation NBRenderEncoder
#include "depth_clip.inc"
@end
static constexpr uint64_t BASE=1ull<<40;
static void upload(NBBlitEncoder *e,id b,id t,uint64_t options){
 [e copyFromBuffer:b sourceOffset:BASE+1 sourceBytesPerRow:BASE+2 sourceBytesPerImage:BASE+3 sourceSize:MTLSizeMake(11,12,13)
         toTexture:t destinationSlice:BASE+4 destinationLevel:BASE+5 destinationOrigin:MTLOriginMake(17,19,23) options:(MTLBlitOption)options];
}
int main(void){@autoreleasepool{
 unsigned cases=0;NBBlitEncoder *b=[NBBlitEncoder new];b.commandBuffer=[MockCB new];b.handle=(NmbEncoder *)(uintptr_t)0x1234;
 NBBuffer *src=[NBBuffer new];src.handle=(NmbBuffer *)(uintptr_t)0x4567;
 NBTexture *dst=[NBTexture new];dst.handle=(NmbTexture *)(uintptr_t)0x789a;dst.surface=(void *)1;
 SEL selector=@selector(copyFromBuffer:sourceOffset:sourceBytesPerRow:sourceBytesPerImage:sourceSize:toTexture:destinationSlice:destinationLevel:destinationOrigin:options:);
 NSMethodSignature *sig=[b methodSignatureForSelector:selector];
 assert(sig.numberOfArguments==12 && !strcmp(sig.methodReturnType,"v") && !strcmp([sig getArgumentTypeAtIndex:11],@encode(MTLBlitOption)));
 assert(!strcmp([sig getArgumentTypeAtIndex:6],@encode(MTLSize)) && !strcmp([sig getArgumentTypeAtIndex:10],@encode(MTLOrigin)));++cases;
 for(uint64_t options:{0ull,1ull,2ull,4ull,3ull,7ull,8ull,(1ull<<32)|4,~0ull}){
  calls=0;accept=true;b.commandBuffer.failure=nil;upload(b,src,dst,options);
  uint64_t wanted[]={BASE+1,BASE+2,BASE+3,11,12,13,BASE+4,BASE+5,17,19,23,options};
  assert(calls==1 && seenEncoder==b.handle && seenBuffer==src.handle && seenTexture==dst.handle && !memcmp(values,wanted,sizeof(wanted)));
  assert([b.commandBuffer.resourceOwners containsObject:src] && [b.commandBuffer.resourceOwners containsObject:dst] && [b.commandBuffer.surfaces containsObject:dst] && !b.commandBuffer.failure);++cases;
  accept=false;upload(b,src,dst,options);assert([b.commandBuffer.failure hasPrefix:@"copyFromBuffer:toTexture:options:"] && [b.commandBuffer.failure containsString:@"MOCK core"]);++cases;
 }
 for(unsigned invalid=0;invalid<4;invalid++){
  calls=0;b.commandBuffer.failure=nil;id from=invalid==0?nil:invalid==1?[NSObject new]:src;id to=invalid==2?nil:invalid==3?[NSObject new]:dst;
  upload(b,from,to,4);assert(!calls && b.commandBuffer.failure);++cases;
 }
 [b.commandBuffer.resourceOwners removeAllObjects];[b.commandBuffer.surfaces removeAllObjects];
 __weak NBTexture *weak;@autoreleasepool{NBTexture *t=[NBTexture new];weak=t;t.handle=dst.handle;t.surface=(void *)1;accept=true;upload(b,src,t,4);}
 assert(weak);[b.commandBuffer.resourceOwners removeAllObjects];[b.commandBuffer.surfaces removeAllObjects];assert(!weak);++cases;
 NBRenderEncoder *r=[NBRenderEncoder new];r.commandBuffer=[MockCB new];r.handle=b.handle;
 sig=[r methodSignatureForSelector:@selector(setDepthClipMode:)];assert(sig.numberOfArguments==3 && !strcmp([sig getArgumentTypeAtIndex:2],@encode(MTLDepthClipMode)));++cases;
 for(uint64_t mode:{0ull,1ull,2ull,(1ull<<32)|1,~0ull}){
  calls=0;accept=true;r.commandBuffer.failure=nil;[r setDepthClipMode:(MTLDepthClipMode)mode];assert(calls==1 && seenMode==mode && seenEncoder==r.handle && !r.commandBuffer.failure);++cases;
  accept=false;[r setDepthClipMode:(MTLDepthClipMode)mode];assert([r.commandBuffer.failure hasPrefix:@"setDepthClipMode"] && [r.commandBuffer.failure containsString:@"MOCK core"]);++cases;
 }
 printf("HOST MOCK options/depthClip ABI/full-width args/owners/refusal PASS %u cases; no core/GPU execution claim\n",cases);
}}
