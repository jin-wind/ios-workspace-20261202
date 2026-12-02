// SPDX-License-Identifier: MIT
// Exact ObjC methods and check:, MOCK C bridge: forwarding/ABI/errors only.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include "NativeMetalObjects.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
static_assert(sizeof(NmbTextureDescriptor)==112,"ABI112");
static unsigned calls,seenKind;
static uint64_t seenAction,seenIndex;
static NmbEncoder *seenHandle;
static bool accept;
static bool record(unsigned kind,NmbEncoder *h,uint64_t action,uint64_t index=0){++calls;seenKind=kind;seenHandle=h;seenAction=action;seenIndex=index;return accept;}
extern "C" bool nmb_render_set_color_store_action(NmbEncoder *h,uint64_t a,uint64_t i){return record(0,h,a,i);}
extern "C" bool nmb_render_set_depth_store_action(NmbEncoder *h,uint64_t a){return record(1,h,a);}
extern "C" bool nmb_render_set_stencil_store_action(NmbEncoder *h,uint64_t a){return record(2,h,a);}
static NSString *lastError(){return @"MOCK core Invalid store action/index";}
@interface MockCB : NSObject
@property(nonatomic,copy) NSString *failure;
- (void)refuse:(NSString *)text;
@end
@implementation MockCB
- (void)refuse:(NSString *)text{if(!_failure)_failure=text;}
@end
@interface NBRenderEncoder : NSObject
@property(nonatomic) NmbEncoder *handle;
@property(nonatomic,strong) MockCB *commandBuffer;
@end
@implementation NBRenderEncoder
#include "actual_check.inc"
#include "store_actions.inc"
@end
static void invoke(NBRenderEncoder *e,unsigned kind,uint64_t action,uint64_t index){
 if(kind==0)[e setColorStoreAction:(MTLStoreAction)action atIndex:(NSUInteger)index];
 else if(kind==1)[e setDepthStoreAction:(MTLStoreAction)action];
 else [e setStencilStoreAction:(MTLStoreAction)action];
}
int main(void){@autoreleasepool{
 unsigned cases=0;NBRenderEncoder *e=[NBRenderEncoder new];e.commandBuffer=[MockCB new];e.handle=(NmbEncoder *)(uintptr_t)0x12345678;
 SEL selectors[]={@selector(setColorStoreAction:atIndex:),@selector(setDepthStoreAction:),@selector(setStencilStoreAction:)};
 const char *labels[]={"setColorStoreAction:atIndex:","setDepthStoreAction:","setStencilStoreAction:"};
 for(unsigned kind=0;kind<3;kind++){
  NSMethodSignature *sig=[e methodSignatureForSelector:selectors[kind]];
  assert(sig && sig.numberOfArguments==(kind==0?4:3) && !strcmp(sig.methodReturnType,"v"));
  assert(!strcmp([sig getArgumentTypeAtIndex:2],@encode(MTLStoreAction)));
  if(kind==0)assert(!strcmp([sig getArgumentTypeAtIndex:3],@encode(NSUInteger)));++cases;
  for(uint64_t a:{0ull,1ull,2ull,3ull,4ull,5ull,6ull,(1ull<<32)|1,~0ull}){
   accept=true;calls=0;e.commandBuffer.failure=nil;invoke(e,kind,a,7);
   assert(calls==1 && seenKind==kind && seenHandle==e.handle && seenAction==a && seenIndex==(kind==0?7:0) && !e.commandBuffer.failure);++cases;
   accept=false;calls=0;invoke(e,kind,a,7);
   assert(calls==1 && [e.commandBuffer.failure hasPrefix:@(labels[kind])] && [e.commandBuffer.failure containsString:@"MOCK core Invalid"]);++cases;
  }
 }
 for(uint64_t index:{0ull,7ull,8ull,0xffffffffull,1ull<<32,~0ull}){
  calls=0;accept=true;e.commandBuffer.failure=nil;invoke(e,0,1,index);assert(calls==1 && seenIndex==index);++cases;
 }
 printf("HOST MOCK store-action forwarding/error/ObjC ABI PASS %u cases; core validation/native execution not claimed\n",cases);
}}
