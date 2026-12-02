// SPDX-License-Identifier: MIT
// Host MOCK bridge: tests the shipped ObjC forwarding, ABI, owners and refusals.
// Does not claim to execute the runtime validation or any GPU operation.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include "NativeMetalObjects.h"
#include <cassert>
#include <cstdio>
#include <cstring>
static_assert(sizeof(NmbTextureDescriptor)==112,"descriptor ABI112 must not change");

static unsigned calls,kind;
static NmbEncoder *seenEncoder;
static NmbTexture *seenTexture;
static uint64_t seenSlice,seenLevel;
static bool accept;
static bool record(unsigned k,NmbEncoder *e,NmbTexture *t,uint64_t s=0,uint64_t l=0) {
 ++calls;kind=k;seenEncoder=e;seenTexture=t;seenSlice=s;seenLevel=l;return accept;
}
extern "C" bool nmb_blit_optimize_contents_for_gpu_access(NmbEncoder *e,NmbTexture *t){return record(0,e,t);}
extern "C" bool nmb_blit_optimize_contents_for_gpu_access_slice_level(NmbEncoder *e,NmbTexture *t,uint64_t s,uint64_t l){return record(1,e,t,s,l);}
extern "C" bool nmb_blit_optimize_contents_for_cpu_access(NmbEncoder *e,NmbTexture *t){return record(2,e,t);}
extern "C" bool nmb_blit_optimize_contents_for_cpu_access_slice_level(NmbEncoder *e,NmbTexture *t,uint64_t s,uint64_t l){return record(3,e,t,s,l);}
static NSString *lastError(){return @"MOCK Invalid slice/level/device";}
@interface NBTexture : NSObject
@property(nonatomic) NmbTexture *handle;
@property(nonatomic) void *surface;
@end
@implementation NBTexture
@end
@interface MockCommandBuffer : NSObject
@property(nonatomic,strong) NSMutableSet *resourceOwners,*surfaces;
@property(nonatomic,copy) NSString *encodeFailure;
- (void)refuse:(NSString *)why;
@end
@implementation MockCommandBuffer
- (instancetype)init {if((self=[super init])){_resourceOwners=[NSMutableSet new];_surfaces=[NSMutableSet new];}return self;}
- (void)refuse:(NSString *)why {if(!_encodeFailure)_encodeFailure=why;}
@end
@interface NBBlitEncoder : NSObject
@property(nonatomic) NmbEncoder *handle;
@property(nonatomic,strong) MockCommandBuffer *commandBuffer;
@end
@implementation NBBlitEncoder
#define NB_OBJECTS(...) ((__unsafe_unretained id[]){__VA_ARGS__})
// These two methods are extracted byte-for-byte from the actual candidate frontend.
#include "actual_helpers.inc"
#include "blit_optimize.inc"
@end
static constexpr uint64_t SLICE=(1ull<<40)+23,LEVEL=(1ull<<33)+7;
static void invoke(NBBlitEncoder *b,id t,unsigned method) {
 switch(method) {
  case 0:[b optimizeContentsForGPUAccess:t];break;
  case 1:[b optimizeContentsForGPUAccess:t slice:SLICE level:LEVEL];break;
  case 2:[b optimizeContentsForCPUAccess:t];break;
  case 3:[b optimizeContentsForCPUAccess:t slice:SLICE level:LEVEL];break;
 }
}
int main(void) { @autoreleasepool {
 unsigned cases=0;
 SEL selectors[]={@selector(optimizeContentsForGPUAccess:),@selector(optimizeContentsForGPUAccess:slice:level:),
                  @selector(optimizeContentsForCPUAccess:),@selector(optimizeContentsForCPUAccess:slice:level:)};
 for(unsigned method=0;method<4;method++) {
  NBBlitEncoder *b=[NBBlitEncoder new];b.commandBuffer=[MockCommandBuffer new];b.handle=(NmbEncoder *)(uintptr_t)0x12345678;
  NSMethodSignature *sig=[b methodSignatureForSelector:selectors[method]];
  assert(sig && !strcmp(sig.methodReturnType,"v") && sig.numberOfArguments==((method&1)?5:3));
  if(method&1){assert(!strcmp([sig getArgumentTypeAtIndex:3],@encode(NSUInteger)));assert(!strcmp([sig getArgumentTypeAtIndex:4],@encode(NSUInteger)));}
  ++cases;
  for(unsigned surface=0;surface<2;surface++) {
   __weak NBTexture *weak;
   @autoreleasepool {
    NBTexture *t=[NBTexture new];t.handle=(NmbTexture *)(uintptr_t)0x87654321;t.surface=surface?(void *)1:nullptr;weak=t;
    calls=0;accept=true;invoke(b,t,method);
    assert(calls==1 && kind==method && seenEncoder==b.handle && seenTexture==t.handle);
    assert(seenSlice==((method&1)?SLICE:0) && seenLevel==((method&1)?LEVEL:0));
    assert([b.commandBuffer.resourceOwners containsObject:t] && b.commandBuffer.surfaces.count==surface && !b.commandBuffer.encodeFailure);
   }
   assert(weak);[b.commandBuffer.resourceOwners removeAllObjects];[b.commandBuffer.surfaces removeAllObjects];
   assert(!weak);++cases;
  }
  for(unsigned invalid=0;invalid<2;invalid++) {
   calls=0;b.commandBuffer.encodeFailure=nil;
   invoke(b,invalid?[NSObject new]:nil,method);
   assert(calls==0 && [b.commandBuffer.encodeFailure isEqualToString:@"missing or foreign blit texture"]);++cases;
  }
  b.commandBuffer.encodeFailure=nil;
  NBTexture *t=[NBTexture new];t.handle=(NmbTexture *)(uintptr_t)0x87654321;
  calls=0;accept=false;invoke(b,t,method);
  assert(calls==1 && [b.commandBuffer.encodeFailure containsString:@"MOCK Invalid"]);
  assert([b.commandBuffer.encodeFailure hasPrefix:(method<2?@"optimizeContentsForGPUAccess":@"optimizeContentsForCPUAccess")]);++cases;
 }
 printf("HOST MOCK forwarding/ObjC ABI/ownership/refusal PASS %u cases; not native runtime evidence\n",cases);
} }
