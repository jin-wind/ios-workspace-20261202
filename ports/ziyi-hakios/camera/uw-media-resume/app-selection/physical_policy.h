#include <stdbool.h>
#include <string.h>
/* -1 = preserve original. Never synthesize an aggregate/tele/front capability. */
static inline int ziyi_rear_policy(const char *key, bool verified_pair) {
    if(!verified_pair)return -1;
    if(!strcmp(key,"AVGQRearFacingCameraSuperWideCameraCapability") ||
       !strcmp(key,"isBackSuperWideSupported") || !strcmp(key,"zoomControlSupported"))return 1;
    if(!strcmp(key,"AVGQDeviceHasAggregateCamera") || !strcmp(key,"AVGQDeviceSupportsBravoCamera") ||
       !strcmp(key,"AVGQDeviceSupportsWideBravoCamera") || !strcmp(key,"AVGQRearFacingTelephotoCameraCapability") ||
       !strcmp(key,"isBackDualSupported") || !strcmp(key,"isBackWideDualSupported") ||
       !strcmp(key,"isBackTripleCameraSupported") || !strcmp(key,"isBackTelephotoSupported"))return 0;
    return -1;
}
static inline bool ziyi_discrete_layout(bool pair, unsigned depth, long device) {
    return pair && depth != 0 && (device == 2 || device == 5); /* CameraUI wide / physical UW */
}
