#import <Foundation/Foundation.h>
#import <objc/runtime.h>
#include <atomic>
#include <cassert>
#include <cstdio>
@interface IdentityEncoder : NSObject
- (uint64_t)globalTraceObjectID;
@end
@implementation IdentityEncoder
#include "encoder_trace_identity.inc"
@end
int main() { @autoreleasepool {
 Method m=class_getInstanceMethod([IdentityEncoder class],@selector(globalTraceObjectID));
 assert(m && !strcmp(method_getTypeEncoding(m),"Q16@0:8"));
 NSMutableArray *objects=[NSMutableArray new];NSMutableSet *ids=[NSMutableSet new];
 for(unsigned i=0;i<1024;i++) {
  IdentityEncoder *e=[IdentityEncoder new];[objects addObject:e];
  uint64_t value=[e globalTraceObjectID];assert(value && value==(uintptr_t)(__bridge void *)e);
  assert(value==[e globalTraceObjectID]);[ids addObject:@(value)];
 }
 assert(ids.count==objects.count);
 IdentityEncoder *e=objects[0];const uint64_t expected=[e globalTraceObjectID];
 std::atomic<bool> mismatch{false};std::atomic<bool> *bad=&mismatch;
 dispatch_apply(4096,dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^(size_t i) {
  (void)i;if([e globalTraceObjectID]!=expected)bad->store(true);
 });
 assert(!mismatch.load());
 __weak IdentityEncoder *weak=nil;
 @autoreleasepool { IdentityEncoder *temporary=[IdentityEncoder new];weak=temporary;
  NSNumber *n=@([temporary globalTraceObjectID]);[ids addObject:n];
 }
 assert(weak==nil); // trace metadata must not retain its encoder
 puts("PASS trace identity: exact Q16@0:8 ABI, 1024 distinct live objects, 4096 concurrent stable reads, no extra lifetime; no GPU.");
} return 0; }
