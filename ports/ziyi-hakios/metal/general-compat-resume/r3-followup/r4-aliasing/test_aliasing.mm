// SPDX-License-Identifier: MIT
// Host-only forwarding tests. Backend below is an explicit mock, not GPU proof.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include "bridge/NativeMetalObjects.h"
struct State {bool aliasable=false,heap=true,placement=false,fail=false;unsigned calls=0,returnedRanges=0;uint64_t offset=0;};
struct NmbBuffer {State *state;};
struct NmbTexture {State *state;};
static bool make(State *s){++s->calls;if(s->fail)return false;if(s->heap&&!s->placement&&!s->aliasable){s->aliasable=true;++s->returnedRanges;}return true;}
extern "C" bool nmb_buffer_make_aliasable(const NmbBuffer *b){return make(b->state);}
extern "C" bool nmb_texture_make_aliasable(const NmbTexture *t){return make(t->state);}
extern "C" bool nmb_buffer_is_aliasable(const NmbBuffer *b){return b->state->aliasable;}
extern "C" bool nmb_texture_is_aliasable(const NmbTexture *t){return t->state->aliasable;}
extern "C" uint64_t nmb_buffer_heap_offset(const NmbBuffer *b){return b->state->offset;}
extern "C" uint64_t nmb_texture_heap_offset(const NmbTexture *t){return t->state->offset;}
static unsigned problems=0;
static NSString *lastError(){return @"mock refused alias operation";}
static void noteProblem(NSString *why){assert(why.length);++problems;}
#define NBLOG(...) do { (void)[NSString stringWithFormat:__VA_ARGS__]; } while(0)
@interface NBBuffer : NSObject
@property NmbBuffer *handle;
@property(strong) id parentHeap;
@end
@implementation NBBuffer
- (id)heap{return _parentHeap;}
#include "buffer_aliasing.inc"
@end
@interface NBTexture : NSObject
@property NmbTexture *handle;
@property(strong) id parentHeap;
@property(strong) NBTexture *parent;
@property(strong) NBBuffer *buffer;
@end
@implementation NBTexture
- (id)heap{return _parentHeap;}
- (id)parentTexture{return _parent;}
#include "texture_aliasing.inc"
@end
static id cleanupResource(id resource) {
 // Original 20F66 release classification at 0x1d32b8880..0x1d32b88b8.
 if(![resource conformsToProtocol:@protocol(MTLBuffer)]) {
  (void)[(id<MTLTexture>)resource parentTexture];
  if([(id<MTLTexture>)resource buffer])resource=[(id<MTLTexture>)resource buffer];
 }
 if([(id<MTLResource>)resource heap])[(id<MTLResource>)resource makeAliasable];
 return resource;
}
int main(){@autoreleasepool {
 static_assert(sizeof(NmbTextureDescriptor)==112);
 State bs,ts;NmbBuffer bh{&bs};NmbTexture th{&ts},vh{&ts};
 NBBuffer *b=[NBBuffer new];b.handle=&bh;b.parentHeap=[NSObject new];
 NBTexture *t=[NBTexture new];t.handle=&th;t.parentHeap=[NSObject new];
 assert(![b conformsToProtocol:@protocol(MTLBuffer)]);
 bool baselineThrew=false;@try{cleanupResource(b);}@catch(NSException *e){baselineThrew=true;}
 assert(baselineThrew && !bs.calls);
 Method oldIMP=class_getInstanceMethod([NBBuffer class],@selector(makeAliasable));
 IMP old=method_getImplementation(oldIMP);
#include "resource_protocols.inc"
#include "resource_protocols.inc"
 assert(method_getImplementation(oldIMP)==old);
 assert([b conformsToProtocol:@protocol(MTLBuffer)] && ![b conformsToProtocol:@protocol(MTLTexture)]);
 assert([t conformsToProtocol:@protocol(MTLTexture)] && ![t conformsToProtocol:@protocol(MTLBuffer)]);
 assert(![[NSObject new] conformsToProtocol:@protocol(MTLTexture)]);
 assert(![b respondsToSelector:@selector(parentTexture)]);
 assert(!b.isAliasable && !t.isAliasable);
 cleanupResource(b);assert(b.isAliasable && bs.calls==1 && bs.returnedRanges==1);
 cleanupResource(b);assert(bs.calls==2 && bs.returnedRanges==1); // still forwarded, backend owns idempotence
 NBTexture *v=[NBTexture new];v.handle=&vh;v.parent=t;v.parentHeap=t.parentHeap;
 cleanupResource(v);assert(v.isAliasable && t.isAliasable && ts.returnedRanges==1);
 assert(v.heap==t.heap && v.parentTexture==t);
 State plain;plain.heap=false;NmbTexture ph{&plain};NBTexture *p=[NBTexture new];p.handle=&ph;
 [p makeAliasable];assert(!p.isAliasable && plain.calls==1 && plain.returnedRanges==0);
 State placement;placement.placement=true;placement.aliasable=true;placement.offset=0x123456789abcdef0ULL;
 NmbTexture pth{&placement};NBTexture *pt=[NBTexture new];pt.handle=&pth;
 [pt makeAliasable];assert(pt.isAliasable && pt.heapOffset==placement.offset && placement.returnedRanges==0);
 bs.offset=0x1234567890ULL;assert(b.heapOffset==bs.offset);
 State backed;backed.heap=false;NmbTexture backedh{&backed};NBTexture *bt=[NBTexture new];bt.handle=&backedh;bt.buffer=b;
 assert(!bt.heap && cleanupResource(bt)==b && backed.calls==0 && bs.calls==3);
 ts.fail=true;bs.fail=true;
 bool threw=false;@try{[t makeAliasable];}@catch(NSException *e){threw=[e.name isEqual:NSInvalidArgumentException];}assert(threw);
 threw=false;@try{[b makeAliasable];}@catch(NSException *e){threw=[e.name isEqual:NSInvalidArgumentException];}assert(threw&&problems==2);
 assert(![t respondsToSelector:@selector(newSharedTextureHandle)]); // no blanket selector success
 printf("PASS: real production aliasing IMP forwarding; buffer/texture/view/placement/outside-heap/refusal cases; 2 exact protocols; no added IMPs from registration. Mock backend only.\n");
}}
