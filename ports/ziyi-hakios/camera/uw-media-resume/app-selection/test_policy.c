#include "physical_policy.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
 const char *yes[]={"AVGQRearFacingCameraSuperWideCameraCapability","isBackSuperWideSupported","zoomControlSupported"};
 const char *no[]={"AVGQDeviceHasAggregateCamera","AVGQDeviceSupportsBravoCamera","AVGQDeviceSupportsWideBravoCamera","AVGQRearFacingTelephotoCameraCapability","isBackDualSupported","isBackWideDualSupported","isBackTripleCameraSupported","isBackTelephotoSupported"};
 const char *keep[]={"AVGQFrontFacingCameraCapability","isFrontCameraSupported","isFrontSuperWideSupported","4K60","maximumZoomFactor","unknown"};
 unsigned cases=0;
 for(unsigned i=0;i<sizeof(yes)/sizeof(*yes);i++){assert(ziyi_rear_policy(yes[i],true)==1);assert(ziyi_rear_policy(yes[i],false)==-1);cases+=2;}
 for(unsigned i=0;i<sizeof(no)/sizeof(*no);i++){assert(ziyi_rear_policy(no[i],true)==0);assert(ziyi_rear_policy(no[i],false)==-1);cases+=2;}
 for(unsigned i=0;i<sizeof(keep)/sizeof(*keep);i++){assert(ziyi_rear_policy(keep[i],true)==-1);assert(ziyi_rear_policy(keep[i],false)==-1);cases+=2;}
 for(int pair=0;pair<2;pair++)for(unsigned depth=0;depth<3;depth++)for(long device=0;device<12;device++){
  assert(ziyi_discrete_layout(pair,depth,device)==(pair && depth && (device==2 || device==5)));cases++;
 }
 printf("PASS %u host policy cases; no virtual/front/tele capability synthesized; discrete layout restricted to wide2/UW5 inside native layout only\n",cases);
}
