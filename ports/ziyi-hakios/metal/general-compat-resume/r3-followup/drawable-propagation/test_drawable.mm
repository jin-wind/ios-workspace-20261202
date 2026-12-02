// Metadata-only host contract. Actual Apple descriptor SPI; no GPU/app rendering.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOSurface/IOSurfaceRef.h>
#import <objc/runtime.h>
#import <objc/message.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include "bridge/NativeMetalObjects.h"
struct NmbTexture {NmbTextureDescriptor descriptor;uint64_t offset;};
extern "C" void nmb_texture_describe(const NmbTexture *t,NmbTextureDescriptor *out){*out=t->descriptor;}
extern "C" uint64_t nmb_texture_heap_offset(const NmbTexture *t){return t?t->offset:0;}
static unsigned refusedViews;
static NSString *lastError(){return @"mock missing view handle";}
#define NBLOG(...) do {++refusedViews;(void)[NSString stringWithFormat:__VA_ARGS__];} while(0)
@interface NBObject : NSObject
@end
@implementation NBObject
@end
@class NBBuffer;
// Exact class declarations and init/isDrawable/setIsDrawable/view methods from
// the compiled candidate; only the backend handle describer is an explicit mock.
#include "metadata_objects.inc"
@implementation NBTexture
#include "metadata_methods.inc"
- (void)dealloc {if(_surface)CFRelease(_surface);}
@end
#include "drawable_descriptor.inc"
static void mark(id d,BOOL value){((void (*)(id,SEL,BOOL))objc_msgSend)(d,sel_registerName("setIsDrawable:"),value);}
static BOOL marked(id d){return ((BOOL (*)(id,SEL))objc_msgSend)(d,sel_registerName("isDrawable"));}
static NBTexture *make(MTLTextureDescriptor *d,IOSurfaceRef s) {
 NBTexture *t=[NBTexture new];if(s)t.surface=(IOSurfaceRef)CFRetain(s);
 nbCopyDrawableDescriptor(t,d);return t;
}
int main(){@autoreleasepool {
 static_assert(sizeof(NmbTextureDescriptor)==112);
 MTLTextureDescriptor *d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:16 height:16 mipmapped:NO];
 d.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;
 assert([(id)d respondsToSelector:sel_registerName("isDrawable")]);
 assert([(id)d respondsToSelector:sel_registerName("setIsDrawable:")]);
 Method get=class_getInstanceMethod(object_getClass(d),sel_registerName("isDrawable"));
 assert(!strcmp(method_getTypeEncoding(get),"B16@0:8"));
 assert(!marked(d));
 IOSurfaceRef surface=IOSurfaceCreate((__bridge CFDictionaryRef)@{(id)kIOSurfaceWidth:@16,(id)kIOSurfaceHeight:@16,(id)kIOSurfaceBytesPerElement:@4});assert(surface);
 NBTexture *plain=make(d,NULL),*ordinarySurface=make(d,surface);
 assert(!plain.isDrawable&&!ordinarySurface.isDrawable); // BGRA/renderTarget/surface is NOT a drawable heuristic
 assert(!make(nil,surface).isDrawable);
 assert(!make((id)[NSObject new],surface).isDrawable); // missing SPI means ordinary, not blanket YES
 mark(d,YES);assert(marked(d));
 NBTexture *caSurface=make(d,surface),*direct=make(d,NULL);
 assert(caSurface.isDrawable&&direct.isDrawable);
 assert(!ordinarySurface.isDrawable); // same IOSurface is independently unmarked
 mark(d,NO);assert(caSurface.isDrawable&&direct.isDrawable); // snapshot, not retained mutable descriptor
 assert(!make(d,surface).isDrawable);
 NmbTexture handle={};handle.descriptor.type=2;handle.descriptor.width=16;handle.descriptor.height=16;
 caSurface.parentHeap=(id<MTLHeap>)[NSObject new];
 NBTexture *v=(NBTexture *)[caSurface view:&handle];
 NBTexture *vv=(NBTexture *)[v view:&handle];
 assert(v.isDrawable&&vv.isDrawable&&v.drawableProvenance==caSurface.drawableProvenance&&vv.drawableProvenance==v.drawableProvenance);
 assert(v.parent==caSurface&&vv.parent==v&&v.surface==surface&&vv.surface==surface);
 assert(v.parentHeap==caSurface.parentHeap&&vv.parentHeap==caSurface.parentHeap); // r4 alias owner retained
 [v setIsDrawable:NO];assert(!caSurface.isDrawable&&!vv.isDrawable); // existing shared provenance semantics unchanged
 [caSurface setIsDrawable:YES];assert(v.isDrawable&&vv.isDrawable);
 NBTexture *offView=(NBTexture *)[ordinarySurface view:&handle];assert(!offView.isDrawable&&offView.drawableProvenance!=caSurface.drawableProvenance);
 assert([caSurface view:NULL]==nil&&refusedViews==1);
 assert(![caSurface respondsToSelector:sel_registerName("thisSelectorMustRemainMissing")]);
 CFRelease(surface);
 printf("PASS metadata: actual Apple descriptor %s / B16@0:8; explicit false/true snapshots, ordinary BGRA render-target IOSurface false, same-surface isolation, nil/missing SPI false, production views share provenance and preserve r4 heap owner; no GPU/native/app claim.\n",class_getName(object_getClass(d)));
}}
