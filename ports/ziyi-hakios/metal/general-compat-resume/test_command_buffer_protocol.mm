// Test the exact registration fragment, not Apple MPS or a GPU on the host.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include <cassert>
#include <cstdio>
@interface NBCommandBuffer : NSObject
- (id)userDictionary;
@end
@implementation NBCommandBuffer
// Same retained per-command-buffer storage as the unchanged r1 implementation.
static char key;
- (id)userDictionary {
 @synchronized(self) {
  NSMutableDictionary *d=objc_getAssociatedObject(self,&key);
  if(!d){d=[NSMutableDictionary dictionary];objc_setAssociatedObject(self,&key,d,OBJC_ASSOCIATION_RETAIN_NONATOMIC);}
  return d;
 }
}
@end
@interface Unrelated : NSObject
@end
@implementation Unrelated
@end
static void installExactRow() {
#include "command_buffer_protocol.inc"
}
// Precisely the observed initializer's protocol gate. No emulation of its GPU work.
static id cacheGate(id commandBuffer) {
 if(!commandBuffer || ![commandBuffer conformsToProtocol:@protocol(MTLCommandBuffer)])return nil;
 return [commandBuffer userDictionary];
}
int main() { @autoreleasepool {
 Protocol *p=objc_getProtocol("MTLCommandBuffer");assert(p);
 NBCommandBuffer *before=[NBCommandBuffer new];
 assert(!class_conformsToProtocol([NBCommandBuffer class],p));
 assert(![before conformsToProtocol:p]);assert(cacheGate(before)==nil);
 IMP conform=class_getMethodImplementation([NBCommandBuffer class],@selector(conformsToProtocol:));
 IMP missing=class_getMethodImplementation([NBCommandBuffer class],@selector(doesNotRecognizeSelector:));
 unsigned countBefore=0;Method *methods=class_copyMethodList([NBCommandBuffer class],&countBefore);free(methods);
 installExactRow();
 assert(class_conformsToProtocol([NBCommandBuffer class],p));assert([before conformsToProtocol:p]);
 id cache=cacheGate(before);assert(cache && cache==[before userDictionary]);
 cache[@"existing-state"]=@17;
 assert([cacheGate(before)[@"existing-state"] isEqual:@17]);
 assert([NBCommandBuffer new].userDictionary!=cache);
 assert(!class_conformsToProtocol([Unrelated class],p));
 assert(![before conformsToProtocol:@protocol(MTLLibrary)]);
 assert(![before conformsToProtocol:@protocol(MTLDevice)]);
 assert(![before conformsToProtocol:@protocol(MTLComputeCommandEncoder)]);
 assert(conform==class_getMethodImplementation([NBCommandBuffer class],@selector(conformsToProtocol:)));
 assert(missing==class_getMethodImplementation([NBCommandBuffer class],@selector(doesNotRecognizeSelector:)));
 unsigned countAfter=0;methods=class_copyMethodList([NBCommandBuffer class],&countAfter);free(methods);assert(countBefore==countAfter);
 assert(![before respondsToSelector:NSSelectorFromString(@"ziyiUnsupportedSelector")]);
 BOOL threw=NO;@try{[before doesNotRecognizeSelector:NSSelectorFromString(@"ziyiUnsupportedSelector")];}
 @catch(NSException *e){threw=[e.name isEqual:NSInvalidArgumentException];}assert(threw);
 for(unsigned i=0;i<1024;i++)installExactRow();
 assert([before conformsToProtocol:p] && cacheGate(before)==cache);
 assert(cacheGate(nil)==nil);
 puts("PASS: original protocol gate rejects r1 shape; exact one-row fix admits command buffer; idempotence/state isolation; no new IMPs, unrelated protocols, blanket conformance, or missing-selector success. ASan/UBSan; no GPU.");
}return 0;}
