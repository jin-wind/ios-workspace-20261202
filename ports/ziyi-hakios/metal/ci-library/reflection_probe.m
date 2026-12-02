/* Authored prospective iOS16.5 metadata probe. No shader/CI graph executes here.
 * Build only on host; main may run it after verified full-root recovery.
 */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include <CommonCrypto/CommonDigest.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "reflection-golden.h"

@protocol CIObservedType
- (NSUInteger)dataType;
- (NSUInteger)textureDataType;
- (NSUInteger)textureType;
- (NSUInteger)access;
- (BOOL)isDepthTexture;
@end
@protocol CIObservedArgument
- (NSString *)name;
- (NSInteger)type;
- (NSUInteger)access;
- (NSUInteger)index;
- (BOOL)isActive;
- (NSUInteger)arrayLength;
- (id<CIObservedType>)dataTypeDescription;
@end
@protocol CIObservedFunction <MTLFunction>
- (id<CIObservedType>)returnType;
- (NSArray<id<CIObservedArgument>> *)arguments;
@end
@protocol CIObservedLibrary <MTLLibrary>
- (NSArray<NSString *> *)externFunctionNames;
- (id<CIObservedFunction>)newExternFunctionWithName:(NSString *)name;
@end
static void timeout(int sig){(void)sig;static const char s[]="ci-reflection: TIMEOUT\n";write(1,s,sizeof(s)-1);_exit(124);}
static int fail(const char *why){printf("ci-reflection: FAIL %s\n",why);return 1;}
int main(int argc,char **argv) {
 setvbuf(stdout,NULL,_IONBF,0);signal(SIGALRM,timeout);alarm(20);
 @autoreleasepool { @try {
  if(argc!=2 || argv[1][0]!='/')return fail("absolute original ci_stdlib.metallib path required");
  NSError *error=nil;NSData *data=[NSData dataWithContentsOfFile:[NSString stringWithUTF8String:argv[1]] options:0 error:&error];
  if(!data)return fail("original library unreadable");
  unsigned char digest[32];char hex[65];CC_SHA256(data.bytes,(CC_LONG)data.length,digest);
  for(unsigned i=0;i<32;i++)snprintf(hex+2*i,3,"%02x",digest[i]);
  if(strcmp(hex,CI_REFLECTION_LIBRARY_SHA))return fail("original library hash mismatch");
  id<MTLDevice> device=MTLCreateSystemDefaultDevice();if(!device)return fail("nil device");
  printf("ci-reflection: DEVICE %s class=%s\n",device.name.UTF8String,class_getName([device class]));
  if(strcmp(class_getName([device class]),"NativeBridgeMetalDevice"))return fail("unexpected provider");
  id<CIObservedLibrary> lib=(id)[device newLibraryWithURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:argv[1]]] error:&error];
  if(!lib){printf("ci-reflection: ERROR %s\n",error.description.UTF8String);return fail("library load");}
  NSArray *names=lib.externFunctionNames;printf("ci-reflection: EXTERNS %lu expected=192\n",(unsigned long)names.count);
  if(names.count!=192)return fail("extern count");
  NSMutableArray *held=[NSMutableArray array];unsigned arguments=0;
  for(unsigned i=0;i<6;i++) {
   const CIReflectionGolden *gold=&ci_reflection_golden[i];NSString *name=[NSString stringWithUTF8String:gold->name];
   id<CIObservedFunction> f=[lib newExternFunctionWithName:name];
   if(!f)return fail(gold->name);
   if(![f conformsToProtocol:@protocol(MTLFunction)] || (NSUInteger)f.functionType!=4 || f.device!=device || ![f.name isEqualToString:name])return fail("genuine extern identity/type/protocol");
   id<CIObservedType> ret=f.returnType;NSArray<id<CIObservedArgument>> *args=f.arguments;
   if(!ret || ret.dataType!=gold->ret || args.count!=gold->count)return fail("return/argument count");
   for(unsigned j=0;j<gold->count;j++) {
    id<CIObservedArgument> arg=args[j];id<CIObservedType> ty=arg.dataTypeDescription;
    if(![(id)arg isKindOfClass:objc_getClass("MTLBindingInternal")] || arg.type!=18 || arg.access!=0 || arg.index!=0 || !arg.isActive || arg.arrayLength!=1 || ![arg.name isEqualToString:[NSString stringWithUTF8String:gold->args[j].name]])return fail("original argument object fields");
    if(!ty || ty.dataType!=gold->args[j].type)return fail("argument dataTypeDescription");
    if(ty.dataType==58 && (![(id)ty isKindOfClass:objc_getClass("MTLTextureReferenceTypeInternal")] || ty.textureDataType!=3 || ty.textureType!=2 || ty.access!=gold->args[j].texture_access || ty.isDepthTexture))return fail("texture reflection shape/access");
    if(ty.dataType!=58 && ![(id)ty isKindOfClass:objc_getClass("MTLTypeInternal")])return fail("real Metal type object class");
    arguments++;
   }
   [held addObject:f];printf("ci-reflection: CHECK %s type=4 ret=%lu args=%lu real_objects=1\n",gold->name,(unsigned long)ret.dataType,(unsigned long)args.count);
  }
  // Unknown/unqualified shapes must not become placeholder functions.
  if([lib newExternFunctionWithName:@"_ci_write_block_h"] || [lib newExternFunctionWithName:@"not_a_real_ci_export"])return fail("unsupported shape/unknown name accepted");
  id<CIObservedFunction> plain=(id)[lib newFunctionWithName:@"_ci_read_pixel"];
  if(!plain || plain.arguments.count!=4 || (NSUInteger)plain.functionType!=4)return fail("plain lookup lost true CI reflection");
  MTLFunctionConstantValues *values=[MTLFunctionConstantValues new];error=nil;
  if([lib newFunctionWithName:@"_ci_read_pixel" constantValues:values error:&error] || !error)return fail("unqualified specialization was not explicit refusal");
  lib=nil; // real function holds the immutable original library/IR independently
  for(id<CIObservedFunction> f in held)if(!f.returnType || !f.arguments)return fail("function lifetime after library release");
  printf("ci-reflection: API_REFLECTION_PASS functions=6 arguments=%u returns=6 unsupported_refused=1 shader_execution=0 CI_render=NOT_TESTED\n",arguments);
  alarm(0);return 0;
 } @catch(NSException *e){printf("ci-reflection: EXCEPTION %s %s\n",e.name.UTF8String,e.reason.UTF8String);return 2;} }
}
