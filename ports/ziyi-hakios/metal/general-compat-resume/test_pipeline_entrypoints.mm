// Host-only routing tests of the EXACT include compiled into the candidate.
// A spy replaces the canonical pipeline factory. These are not GPU/reflection
// implementation tests; both real compilation and runtime refusals remain native work.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include <cstdio>
#include <cstdlib>

static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); abort(); } } while (0)

@interface RoutingDevice : NSObject
@property BOOL reject;
@property NSUInteger factoryCalls;
@property MTLPipelineOption seenOptions;
@property(strong) id seenInput;
@property BOOL sawReflectionOutput;
@property(strong) id pipelineToken, reflectionToken;
@property(strong) NSError *errorToken;
- (id<MTLComputePipelineState>)newComputePipelineStateWithDescriptor:(MTLComputePipelineDescriptor *)d error:(NSError **)error;
@end
@implementation RoutingDevice
- (id)record:(id)input options:(MTLPipelineOption)options reflection:(id *)reflection error:(NSError **)error {
 self.factoryCalls++;self.seenInput=input;self.seenOptions=options;self.sawReflectionOutput=reflection!=nullptr;
 if(reflection)*reflection=self.reject?nil:self.reflectionToken;
 if(error)*error=self.reject?self.errorToken:nil;
 return self.reject?nil:self.pipelineToken;
}
- (id<MTLComputePipelineState>)newComputePipelineStateWithDescriptor:(MTLComputePipelineDescriptor *)d options:(MTLPipelineOption)o
 reflection:(MTLAutoreleasedComputePipelineReflection *)r error:(NSError **)e {
 id out=nil;id result=[self record:d options:o reflection:r?&out:nullptr error:e];if(r)*r=out;return result;
}
- (id<MTLComputePipelineState>)newComputePipelineStateWithFunction:(id<MTLFunction>)f options:(MTLPipelineOption)o
 reflection:(MTLAutoreleasedComputePipelineReflection *)r error:(NSError **)e {
 id out=nil;id result=[self record:f options:o reflection:r?&out:nullptr error:e];if(r)*r=out;return result;
}
- (id<MTLComputePipelineState>)newComputePipelineStateWithFunction:(id<MTLFunction>)f error:(NSError **)e {
 return [self newComputePipelineStateWithFunction:f options:MTLPipelineOptionNone reflection:nil error:e];
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithDescriptor:(MTLRenderPipelineDescriptor *)d options:(MTLPipelineOption)o
 reflection:(MTLAutoreleasedRenderPipelineReflection *)r error:(NSError **)e {
 id out=nil;id result=[self record:d options:o reflection:r?&out:nullptr error:e];if(r)*r=out;return result;
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithDescriptor:(MTLRenderPipelineDescriptor *)d error:(NSError **)e {
 return [self newRenderPipelineStateWithDescriptor:d options:MTLPipelineOptionNone reflection:nil error:e];
}
#include "pipeline_entrypoints.inc"
@end

int main() { @autoreleasepool {
 RoutingDevice *d=[RoutingDevice new];d.pipelineToken=[NSObject new];d.reflectionToken=[NSObject new];
 d.errorToken=[NSError errorWithDomain:@"host-sentinel-compiler-refusal" code:712 userInfo:nil];
 MTLComputePipelineDescriptor *compute=[MTLComputePipelineDescriptor new];
 MTLRenderPipelineDescriptor *render=[MTLRenderPipelineDescriptor new];
 id<MTLFunction> function=(id<MTLFunction>)[NSObject new];
 const MTLPipelineOption options=(MTLPipelineOption)(MTLPipelineOptionArgumentInfo|MTLPipelineOptionBufferTypeInfo|0x8000);
 NSThread *caller=[NSThread currentThread];
 for(NSNumber *mode in @[@NO,@YES]) {
  d.reject=mode.boolValue;
  for(unsigned entry=0;entry<6;entry++) {
   d.factoryCalls=0;d.sawReflectionOutput=NO;
   __block unsigned callbacks=0;
   void (^verify)(id,id,NSError *)=^(id pipeline,id reflection,NSError *error) {
    callbacks++;CHECK([NSThread currentThread]==caller);
    CHECK(pipeline==(d.reject?nil:d.pipelineToken));
    CHECK(error==(d.reject?d.errorToken:nil));
    CHECK(reflection==(d.reject?nil:d.reflectionToken));
   };
   switch(entry) {
    case 0: {
     NSError *error=d.errorToken;
     id state=[d newComputePipelineStateWithDescriptor:compute error:&error];
     CHECK(state==(d.reject?nil:d.pipelineToken));CHECK(error==(d.reject?d.errorToken:nil));
     CHECK(!d.sawReflectionOutput);break;
    }
    case 1: [d newComputePipelineStateWithDescriptor:compute options:options completionHandler:verify];break;
    case 2: [d newComputePipelineStateWithFunction:function options:options completionHandler:verify];break;
    case 3: [d newRenderPipelineStateWithDescriptor:render options:options completionHandler:verify];break;
    case 4: { [d newComputePipelineStateWithFunction:function completionHandler:^(id s,NSError *e) {
     callbacks++;CHECK(s==(d.reject?nil:d.pipelineToken));CHECK(e==(d.reject?d.errorToken:nil));
    }];break; }
    case 5: { [d newRenderPipelineStateWithDescriptor:render completionHandler:^(id s,NSError *e) {
     callbacks++;CHECK(s==(d.reject?nil:d.pipelineToken));CHECK(e==(d.reject?d.errorToken:nil));
    }];break; }
   }
   CHECK(d.factoryCalls==1);CHECK(callbacks==(entry?1:0));
   CHECK(d.seenInput==(entry<2?compute:(entry==2||entry==4)?(id)function:render));
   CHECK(d.seenOptions==((entry>=1&&entry<=3)?options:MTLPipelineOptionNone));
   CHECK(d.sawReflectionOutput==(entry>=1&&entry<=3));
  }
 }
 // Nil output/error and nil callback do not crash or fabricate a result.
 CHECK([d newComputePipelineStateWithDescriptor:compute error:nil]==nil);
 d.factoryCalls=0;
 [d newComputePipelineStateWithDescriptor:compute options:options completionHandler:nil];
 [d newComputePipelineStateWithFunction:function options:options completionHandler:nil];
 [d newRenderPipelineStateWithDescriptor:render options:options completionHandler:nil];
 [d newComputePipelineStateWithFunction:function completionHandler:nil];
 [d newRenderPipelineStateWithDescriptor:render completionHandler:nil];
 CHECK(d.factoryCalls==5);
 Method method=class_getInstanceMethod([RoutingDevice class],@selector(newComputePipelineStateWithDescriptor:error:));
 CHECK(method!=nullptr);CHECK(method_getNumberOfArguments(method)==4);
 char returnType[16]={};method_getReturnType(method,returnType,sizeof returnType);CHECK(!strcmp(returnType,"@"));
 printf("PASS %u assertions: exact production entrypoints, forwarding success/failure/options/reflection, once-only callback; no GPU.\n",checks);
} return 0; }
