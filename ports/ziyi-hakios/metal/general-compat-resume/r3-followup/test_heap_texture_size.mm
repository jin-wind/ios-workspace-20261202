// SPDX-License-Identifier: MIT
// Contract/ABI tests only. The mock is not native GPU evidence.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#import <objc/message.h>
#include <cassert>
#include <cstring>
#include <cstdio>
#include <cstddef>
#include <initializer_list>
#include "bridge/NativeMetalObjects.h"

static_assert(sizeof(NmbTextureDescriptor)==112);
static_assert(offsetof(NmbTextureDescriptor,swizzle)==80);
static_assert(sizeof(MTLSizeAndAlign)==16);
static NmbDevice *gDevice=reinterpret_cast<NmbDevice *>(0x1230);
static unsigned calls=0,logs=0;
static bool accepted=true;
static NmbTextureDescriptor seen={};
static uint64_t wanted[2]={0x123456789abcdef0ULL,0x100000000ULL};
static NSString *lastError(){return @"mock backend refusal";}
#define NBLOG(...) do { ++logs; (void)[NSString stringWithFormat:__VA_ARGS__]; } while(0)
extern "C" bool nmb_device_heap_texture_size_and_align(const NmbDevice *dev,const NmbTextureDescriptor *d,uint64_t out[2]) {
 assert(dev==gDevice);assert(d);assert(out);++calls;seen=*d;
 out[0]=wanted[0];out[1]=wanted[1];
 return accepted;
}
// Extracted unchanged from the actual candidate, not a handwritten second converter.
#include "texture_descriptor.inc"
@interface HeapQueryMethods : NSObject
@end
@implementation HeapQueryMethods
#include "heap_texture_size.inc"
@end

int main(){@autoreleasepool {
 SEL sel=@selector(heapTextureSizeAndAlignWithDescriptor:);
 Class cls=objc_allocateClassPair([NSObject class],"ZiyiR3HeapQueryDynamicDevice",0);
 assert(!class_getInstanceMethod(cls,sel)); // baseline missing selector
 Method method=class_getInstanceMethod([HeapQueryMethods class],sel);
 assert(method);
 NSMethodSignature *sig=[HeapQueryMethods instanceMethodSignatureForSelector:sel];
 assert(!strcmp(sig.methodReturnType,@encode(MTLSizeAndAlign)));
 assert(sig.methodReturnLength==16 && sig.numberOfArguments==3);
 assert(class_addMethod(cls,sel,method_getImplementation(method),method_getTypeEncoding(method)));
 objc_registerClassPair(cls);
 id device=[cls new];
 auto query=(MTLSizeAndAlign(*)(id,SEL,MTLTextureDescriptor *))objc_msgSend;
 MTLSizeAndAlign nilResult=query(device,sel,nil);
 assert(nilResult.size==0 && nilResult.align==0 && calls==0 && logs==0);
 const NSUInteger widths[]={1,64,4032,16384};
 const MTLPixelFormat formats[]={MTLPixelFormatR8Unorm,MTLPixelFormatRGBA8Unorm,MTLPixelFormatRGBA16Float};
 unsigned rows=0;
 for(NSUInteger width:widths)for(MTLPixelFormat format:formats)for(NSUInteger levels:{1UL,4UL}) {
  MTLTextureDescriptor *d=[MTLTextureDescriptor new];
  d.textureType=MTLTextureType2DArray;d.pixelFormat=format;d.width=width;d.height=3024;d.depth=1;
  d.mipmapLevelCount=levels;d.sampleCount=1;d.arrayLength=5;d.usage=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite;
  d.resourceOptions=MTLResourceStorageModePrivate|MTLResourceHazardTrackingModeUntracked;
  d.swizzle=MTLTextureSwizzleChannelsMake(MTLTextureSwizzleBlue,MTLTextureSwizzleGreen,MTLTextureSwizzleRed,MTLTextureSwizzleOne);
  NmbTextureDescriptor expected={};assert(textureDescriptor(d,&expected));
  auto result=query(device,sel,d);++rows;
  assert(!memcmp(&seen,&expected,sizeof seen));
  assert(result.size==wanted[0] && result.align==wanted[1]); // full 64-bit aggregate return, no estimation
 }
 assert(calls==rows && logs==0);
 accepted=false;
 auto refused=query(device,sel,[MTLTextureDescriptor new]);
 assert(refused.size==0 && refused.align==0 && calls==rows+1 && logs==1);
 accepted=true;wanted[0]=0;wanted[1]=4096; // runtime's legitimate empty result is not fabricated
 auto empty=query(device,sel,[MTLTextureDescriptor new]);assert(empty.size==0 && empty.align==4096);
 assert(![device respondsToSelector:@selector(heapBufferSizeAndAlignWithLength:options:)]);
 assert(![device respondsToSelector:@selector(newHeapWithDescriptor:)]);
 printf("PASS: ABI112 descriptor, 16-byte MTLSizeAndAlign, copied IMP dispatch, %u forwarding rows, nil/refusal/empty propagation; no extra methods.\n",rows);
}}
