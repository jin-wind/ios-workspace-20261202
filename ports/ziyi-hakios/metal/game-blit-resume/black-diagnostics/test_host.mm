// SPDX-License-Identifier: MIT
// Exact observer include, mocked runtime status and cached texture metadata.
#import <Foundation/Foundation.h>
#include <atomic>
#include <mutex>
#include <thread>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cassert>
#include <pthread.h>
#include <unistd.h>
#include <time.h>
#include "NativeMetalObjects.h"
static_assert(sizeof(NmbTextureDescriptor)==112,"ABI112");
static std::atomic<uint64_t> gCommits,gCommitFailures,gCompleted,gPasses,gDraws,gDispatches,gBlits;
static std::atomic<uint64_t> gSurfaceFlushBytes,gSurfaceFlushDuplicates,gSurfaceTextures,gSurfaceRefusals,gSurfaceImportsMade;
struct {std::atomic<uint64_t> count{0};} gTimeSurfaceFlush;
static uint64_t nowUs(){return clock_gettime_nsec_np(CLOCK_UPTIME_RAW)/1000;}
struct NmbCommandBuffer {uint64_t state;};
static unsigned statusQueries,textureQueries;
extern "C" uint64_t nmb_command_buffer_status(const NmbCommandBuffer *h){++statusQueries;assert(h);return h->state;}
@interface NBDrawableProvenance : NSObject
@property(atomic) BOOL markedDrawable;
@end
@implementation NBDrawableProvenance
@end
@interface NBTexture : NSObject
@property(nonatomic) NmbTextureDescriptor descriptor;
@property(nonatomic) void *surface;
@property(nonatomic,strong) NBDrawableProvenance *drawableProvenance;
@end
@implementation NBTexture
@end
@interface HostDrawable : NSObject
@property(nonatomic,strong) id backing;
@end
@implementation HostDrawable
- (id)texture{++textureQueries;return self.backing;}
@end
@interface HostBrokenDrawable : NSObject
@end
@implementation HostBrokenDrawable
- (id)texture{[NSException raise:NSInvalidArgumentException format:@"mock metadata failure"];return nil;}
@end
#include "skp_metal_diag.inc"
int main(int argc,char **argv){@autoreleasepool{
 assert(argc==2);bool enabled=!strcmp(argv[1],"enabled");assert(skpEnabled()==enabled);
 NmbCommandBuffer cb{4};NmbEncoder *encoder=(NmbEncoder *)(uintptr_t)0x1234;
 assert(skpNewCommand(&cb)==&cb);assert(skpNewCommand(nullptr)==nullptr);
 assert(skpRenderHandle(encoder)==encoder);assert(skpRenderHandle(nullptr)==nullptr);
 assert(skpDrawResult(true));assert(!skpDrawResult(false));
 skpCompleteStatus(&cb);cb.state=5;skpCompleteStatus(&cb);cb.state=3;skpCompleteStatus(&cb);
 skpCount(SkpSubmitted);skpCount(SkpRefused);skpCount(SkpRenderRequests,2);
 skpCount(SkpPresentBegin);skpCount(SkpPresentReturned);
 skpFlushPhase(false,3);skpFlushPhase(true,2);
 __weak NBTexture *weak;
 @autoreleasepool{
  NBTexture *t=[NBTexture new];weak=t;NmbTextureDescriptor d={};d.width=1125;d.height=2436;d.format=80;t.descriptor=d;t.surface=(void *)1;
  t.drawableProvenance=[NBDrawableProvenance new];t.drawableProvenance.markedDrawable=YES;
  HostDrawable *drawable=[HostDrawable new];drawable.backing=t;
  skpObserveTexture(t,false);skpPresentNote(drawable,false);skpPresentNote(drawable,true);
  skpPresentNote(nil,false);skpPresentNote([NSObject new],false);skpPresentNote([HostBrokenDrawable new],false);
 }
 assert(!weak); // observer must not extend resource ownership beyond the call
 if(!enabled){
  for(unsigned i=0;i<SkpMetricCount;i++)assert(!gSkpMetrics[i].load());
  assert(!statusQueries && !textureQueries);skpDiagStart();assert(!gSkpDeviceStage.load());
  puts("HOST gate-denied PASS no queries/counters/timer");return 0;
 }
 assert(statusQueries==3 && textureQueries==2);
 assert(gSkpMetrics[SkpDoneOK]==1 && gSkpMetrics[SkpDoneError]==1 && gSkpMetrics[SkpDoneOther]==1);
 assert(gSkpMetrics[SkpPresentRequests]==5 && gSkpMetrics[SkpPresentTimed]==1 && gSkpMetrics[SkpPresentNil]==1);
 assert(gSkpMetrics[SkpPresentUnknown]==1 && gSkpMetrics[SkpMetadataError]==1);
 assert(gSkpPresentTexture.seen==2 && gSkpPresentTexture.width==1125 && gSkpPresentTexture.height==2436 && gSkpPresentTexture.format==80 && gSkpPresentTexture.surface==1);
 assert(gSkpColor0Texture.seen==1 && gSkpMetrics[SkpRenderDrawable]==1 && gSkpMetrics[SkpRenderSurface]==1);
 gCommits=2;gCommitFailures=1;gCompleted=3;gPasses=2;gDraws=2;gBlits=1;
 gTimeSurfaceFlush.count=7;gSurfaceFlushBytes=4096;gSurfaceFlushDuplicates=2;gSurfaceTextures=1;gSurfaceImportsMade=1;
 skpDiagStart();skpDiagStart();gSkpDeviceStage=3;
 usleep(4300000);
 ++gDraws;skpDrawResult(true);
 usleep(4100000);
 puts("HOST exact-name timer PASS two 4s ticks; transparent returns, errors, ownership, metadata and gate checked; runtime MOCK");
}}
