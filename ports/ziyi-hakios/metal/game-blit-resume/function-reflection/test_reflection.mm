// SPDX-License-Identifier: MIT
// Synthetic metadata + pinned upstream recorded answers; MOCK functionType bridge.
// Executes the exact shipped parser/getters, not a GPU or shader compiler.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <vector>
#include <string>
#include <cassert>
#include <cstdio>
#include "function_patch_metadata.h"
struct NmbFunction { uint64_t type; };
static unsigned bridgeCalls;
static uint64_t nmb_function_type(const NmbFunction *f){++bridgeCalls;return f?f->type:0;}
@interface NBLibrary : NSObject
@property(nonatomic,strong) NSData *storage;
@property(nonatomic) const uint8_t *bytes;
@property(nonatomic) size_t length;
@property(nonatomic) BOOL bareAIR;
@end
@implementation NBLibrary
@end
@interface NBFunction : NSObject
@property(nonatomic) NmbFunction *handle;
@property(nonatomic,strong) NBLibrary *library;
@property(nonatomic,copy) NSString *name;
@end
@implementation NBFunction
#include "function_patch_methods.inc"
@end
using Bytes=std::vector<uint8_t>;
static unsigned parserCases,getterCases;
static void word(Bytes &b,size_t offset,uint64_t value,size_t size){for(size_t i=0;i<size;i++)b[offset+i]=(uint8_t)(value>>(8*i));}
static void tag(Bytes &b,const char *key,Bytes value){b.insert(b.end(),key,key+4);b.push_back(value.size()&255);b.push_back(value.size()>>8);b.insert(b.end(),value.begin(),value.end());}
static Bytes entry(const char *name,unsigned stage,int tess=-1){
 Bytes b(4,0),n(name,name+strlen(name)+1);tag(b,"NAME",n);tag(b,"TYPE",{(uint8_t)stage});
 if(tess>=0)tag(b,"TESS",{(uint8_t)tess});
 b.insert(b.end(),{'E','N','D','T'});word(b,0,b.size(),4);return b;
}
static Bytes file(std::vector<Bytes> entries){
 Bytes b(92,0);memcpy(b.data(),"MTLB",4);word(b,6,2,2);word(b,24,88,8);word(b,88,entries.size(),4);
 for(const auto &e:entries)b.insert(b.end(),e.begin(),e.end());
 word(b,32,b.size()-92,8);b.insert(b.end(),{'E','N','D','T'});word(b,16,b.size(),8);return b;
}
static void parse(const Bytes &b,const char *name,uint64_t actual,bool ok,uint64_t patch=0,int64_t points=-1){
 NBPatchMetadata answer{77,88};bool got=nbReadFunctionPatch(b.data(),b.size(),name,actual,&answer);
 assert(got==ok);
 if(ok){assert(answer.type==patch && answer.controlPoints==points);}else assert(answer.type==77 && answer.controlPoints==88);
 ++parserCases;
}
static NBFunction *function(const Bytes &b,NmbFunction *handle,const char *name){
 NBLibrary *l=[NBLibrary new];l.storage=[NSData dataWithBytes:b.data() length:b.size()];l.bytes=(const uint8_t *)l.storage.bytes;l.length=l.storage.length;
 NBFunction *f=[NBFunction new];f.library=l;f.handle=handle;f.name=[NSString stringWithUTF8String:name];return f;
}
static void getters(NBFunction *f,bool ok,uint64_t patch=0,int64_t points=-1){
 for(unsigned getter=0;getter<2;getter++){
  bool threw=false;
  @try {if(getter==0){uint64_t got=[f patchType];assert(ok && got==patch);}else{int64_t got=[f patchControlPointCount];assert(ok && got==points);}}
  @catch(NSException *e){threw=true;assert(!ok && [e.name isEqualToString:NSInvalidArgumentException] && [e.reason containsString:@"Unsupported(FunctionPatchReflection)"]);}
  assert(threw==!ok);++getterCases;
 }
}
struct Row {const char *name;unsigned stage;int tess;uint64_t actual,patch;int64_t points;};
#include "recorded_rows.inc"
int main(void){@autoreleasepool {
 unsigned recorded=0;
 for(const auto &r:rows){
  Bytes b=file({entry(r.name,r.stage,r.tess)});parse(b,r.name,r.actual,true,r.patch,r.points);
  NmbFunction h{r.actual};getters(function(b,&h,r.name),true,r.patch,r.points);++recorded;
 }
 // Exhaust the entire packed TESS byte domain, including unspecified count 63.
 for(unsigned t=0;t<256;t++){
  unsigned kind=t&3,points=t>>2;bool valid=(kind==1||kind==2)&&((points>=1&&points<=32)||points==63);
  Bytes b=file({entry("vertex",0,t)});parse(b,"vertex",1,valid,kind,points==63?-1:(int64_t)points);
  NmbFunction h{1};getters(function(b,&h,"vertex"),valid,kind,points==63?-1:(int64_t)points);
 }
 Bytes good=file({entry("vertex",0)});
 for(size_t size=0;size<good.size();size++){Bytes bad(good.begin(),good.begin()+size);parse(bad,"vertex",1,false);}
 for(uint64_t offset:{0ull,87ull,UINT64_MAX}){Bytes bad=good;word(bad,24,offset,8);parse(bad,"vertex",1,false);}
 {Bytes bad=good;word(bad,32,UINT64_MAX,8);parse(bad,"vertex",1,false);}
 {Bytes bad=good;word(bad,88,UINT32_MAX,4);parse(bad,"vertex",1,false);}
 {Bytes bad=good;word(bad,92,7,4);parse(bad,"vertex",1,false);}
 {Bytes bad=good;word(bad,16,87,8);parse(bad,"vertex",1,false);}
 {Bytes bad=good;bad[10]=3;parse(bad,"vertex",1,false);}
 {Bytes bad=good;bad[6]=9;parse(bad,"vertex",1,false);}
 {Bytes bad=good;bad[bad.size()-5]='X';parse(bad,"vertex",1,false);}
 parse(file({entry("vertex",0),entry("vertex",0)}),"vertex",1,false);
 parse(file({entry("prefix",0),entry("vertex",0,13)}),"vertex",1,true,1,3);
 parse(good,"missing",1,false);parse(good,"Vertex",1,false);parse(good,"vertex",0,false);parse(good,"vertex",2,false);
 parse(file({entry("unknown",3)}),"unknown",1,false);parse(file({entry("fragment",1,13)}),"fragment",2,false);
 for(const char *key:{"TESS","TYPE","NAME"}){
  Bytes e=entry("vertex",0,13);e.resize(e.size()-4);tag(e,key,{1});e.insert(e.end(),{'E','N','D','T'});word(e,0,e.size(),4);
  parse(file({e}),"vertex",1,false);
 }
 for(Bytes payload:{Bytes{},Bytes{13,0}}){Bytes e=entry("vertex",0);e.resize(e.size()-4);tag(e,"TESS",payload);e.insert(e.end(),{'E','N','D','T'});word(e,0,e.size(),4);parse(file({e}),"vertex",1,false);}
 NmbFunction h{1};NBFunction *f=function(good,&h,"vertex");
 NSMethodSignature *type=[f methodSignatureForSelector:@selector(patchType)],*count=[f methodSignatureForSelector:@selector(patchControlPointCount)];
 assert(type.numberOfArguments==2 && type.methodReturnLength==8 && !strcmp(type.methodReturnType,@encode(MTLPatchType)));
 assert(count.numberOfArguments==2 && count.methodReturnLength==8 && !strcmp(count.methodReturnType,@encode(NSInteger)));
 f.library.bareAIR=YES;getters(f,false);f.library.bareAIR=NO;
 f.handle=nullptr;getters(f,false);f.handle=&h;
 f.name=nil;getters(f,false);f.name=@"vertex";
 f.library=nil;getters(f,false);
 assert(bridgeCalls>0);
 printf("HOST reflection PASS recorded_rows=%u parser_cases=%u getter_cases=%u ABI=unsigned64/signed64 bridge=MOCK; no native GPU claim\n",recorded,parserCases,getterCases);
}}
