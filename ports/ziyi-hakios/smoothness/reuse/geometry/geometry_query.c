/* Optional single-process identity probe; no UIKit load, launch, input or state write.
 * Uses FGSCREEN prefix so main's existing probe_capture retains it without new tracing.
 */
#include <CoreFoundation/CoreFoundation.h>
#include <stdio.h>
#include <signal.h>
#include <unistd.h>
#include <math.h>
#include "screen_identity_policy.h"
extern CFTypeRef MGCopyAnswer(CFStringRef);
extern CFTypeRef MGCopyAnswerWithError(CFStringRef,CFDictionaryRef,int *);
extern SInt32 MGGetSInt32Answer(CFStringRef,SInt32);
extern int32_t MobileGestalt_get_mainScreenClass(void *);
extern void *MobileGestalt_get_current_device(void);
extern void *objc_autoreleasePoolPush(void);
extern void objc_autoreleasePoolPop(void *);
static void timeout(int sig) { (void)sig; _exit(124); }
static int value(CFTypeRef v) {
    int n=-777;
    if (v && CFGetTypeID(v)==CFNumberGetTypeID()) (void)CFNumberGetValue(v,kCFNumberSInt32Type,&n);
    if (v) CFRelease(v);
    return n;
}
int main(void) {
    setbuf(stdout,NULL); signal(SIGALRM,timeout); alarm(10);
    void *pool=objc_autoreleasePoolPush();
    CFStringRef key=CFSTR("main-screen-class");
    int plain=value(MGCopyAnswer(key));
    int hashed=value(MGCopyAnswer(CFSTR("fdh+s6j3VijuyrK7xLjd7g")));
    int scalar=MGGetSInt32Answer(key,-777), error=-777;
    int with_error=value(MGCopyAnswerWithError(key,NULL,&error));
    int modern=MobileGestalt_get_mainScreenClass(MobileGestalt_get_current_device());
    CFTypeRef raw=MGCopyAnswer(CFSTR("oBbtJ8x+s1q0OkaiocPuog"));
    struct zsi_screen_info s={0}; bool valid=raw && CFGetTypeID(raw)==CFDataGetTypeID() && CFDataGetLength(raw)==24;
    if (valid) memcpy(&s,CFDataGetBytePtr(raw),24);
    valid=valid && isfinite(s.scale) && isfinite(s.rotation);
    char raw_json[256]="null";
    if (valid) snprintf(raw_json,sizeof(raw_json),
        "{\"width\":%d,\"height\":%d,\"pitch\":%d,\"scale\":%.9g,\"rotation\":%.9g,\"class\":%d}",
        s.width,s.height,s.pitch,(double)s.scale,(double)s.rotation,s.screen_class);
    printf("FGSCREEN {\"probe\":\"geometry_identity\",\"copy\":%d,\"hashed\":%d,\"int32\":%d,\"modern\":%d,"
           "\"copy_error_value\":%d,\"copy_error\":%d,\"raw_valid\":%s,\"raw\":%s,\"unavailable_sentinel\":-777}\n",
           plain,hashed,scalar,modern,with_error,error,valid?"true":"false",raw_json);
    bool ok=valid && zsi_raw_eligible(&s,24) && plain==15 && hashed==15 && scalar==15 && modern==15 && with_error==15 && error==0;
    if (raw) CFRelease(raw);
    objc_autoreleasePoolPop(pool);
    return ok?0:4;
}
