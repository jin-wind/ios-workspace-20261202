/* Tests the actual wrapper implementation with host-only MG stubs.
 * No target Apple code is loaded or executed. CoreFoundation is the host SDK's.
 */
#define ZSI_HOST_TEST 1
#include <assert.h>
#include <math.h>
#include "screen_identity.c"

static bool profile=true;
static int reply_mode; /* 0 NULL, 1 known15, 2 number-1, 3 wrong type, 4 known7 */
static int raw_mode;   /* 0 data, 1 NULL, 2 wrong type, 3 short data */
static struct zsi_screen_info info={1080,2400,439,3.0f,0.0f,-1};
bool zsi_test_profile(void) { return profile; }
CFTypeRef MGCopyAnswer(CFStringRef key) {
    if (key && CFEqual(key,CFSTR("oBbtJ8x+s1q0OkaiocPuog"))) {
        if (raw_mode==1) return NULL;
        if (raw_mode==2) return CFRetain(CFSTR("not data"));
        return CFDataCreate(NULL,(const UInt8 *)&info,raw_mode==3?20:24);
    }
    if (target_key(key)) {
        if (reply_mode==0) return NULL;
        if (reply_mode==3) return CFRetain(CFSTR("unexpected"));
        int32_t n=reply_mode==1?15:reply_mode==4?7:-1;
        return CFNumberCreate(NULL,kCFNumberSInt32Type,&n);
    }
    return CFRetain(CFSTR("unmodified unrelated answer"));
}
CFTypeRef MGCopyAnswerWithError(CFStringRef k, CFDictionaryRef options, int *error) {
    (void)options;
    if (error) *error=71;
    return MGCopyAnswer(k);
}
SInt32 MGGetSInt32Answer(CFStringRef k, SInt32 fallback) {
    CFTypeRef v=MGCopyAnswer(k); SInt32 n=fallback;
    if (v && CFGetTypeID(v)==CFNumberGetTypeID()) (void)CFNumberGetValue(v,kCFNumberSInt32Type,&n);
    if (v) CFRelease(v);
    return n;
}
int32_t MobileGestalt_get_mainScreenClass(void *device) {
    assert(device==(void *)(uintptr_t)0x1234); /* forwarded exactly */
    return MGGetSInt32Answer(CFSTR("main-screen-class"),-1);
}
static int cases;
#define CHECK(x) do { assert(x); cases++; } while (0)
static bool number_is(CFTypeRef v, int32_t want) {
    int32_t n=0;
    bool ok=v && CFGetTypeID(v)==CFNumberGetTypeID() && CFNumberGetValue(v,kCFNumberSInt32Type,&n) && n==want;
    if (v) CFRelease(v);
    return ok;
}
int main(void) {
    const char *good="ziyi=1 fbwidth=1080 fbheight=2400 ziyi_screen_identity=1";
    CHECK(zsi_boot_enabled(good));
    CHECK(!zsi_boot_enabled("ziyi=1 fbwidth=1080 fbheight=2400"));
    CHECK(!zsi_boot_enabled("ziyi=1 fbwidth=1080 fbheight=2400 ziyi_screen_identity=10"));
    CHECK(!zsi_boot_enabled("ziyi=1 fbwidth=1080 fbheight=2400 xziyi_screen_identity=1"));
    CHECK(!zsi_boot_enabled("ziyi=1 fbwidth=1080 fbheight=2400 ziyi_screen_identity=1 fbscale=2"));
    CHECK(!zsi_boot_enabled("ziyi=1 fbwidth=1080 fbheight=2400 ziyi_screen_identity=1 ziyi_screen_identity=0"));
    CHECK(!zsi_boot_enabled("ziyi=1 fbwidth=1080 fbheight=2400 ziyi_screen_identity=1 fbwidth=1080"));
    CHECK(zsi_boot_enabled("ziyi=1 fbwidth=1080 fbheight=2400 ziyi_screen_identity=1 fbscale=3"));
    CHECK(!zsi_boot_enabled("ziyi=0 fbwidth=1080 fbheight=2400 ziyi_screen_identity=1"));
    CHECK(!zsi_boot_enabled("ziyi=1 fbwidth=1125 fbheight=2436 ziyi_screen_identity=1"));
    CHECK(!zsi_boot_enabled("ziyi=1 fbwidth=2400 fbheight=1080 ziyi_screen_identity=1"));
    CHECK(!zsi_raw_eligible(NULL,24));
    CHECK(!zsi_raw_eligible(&info,20));
    CHECK(zsi_raw_eligible(&info,24));
    CFStringRef key=CFSTR("main-screen-class");
    CHECK(number_is(corrected_copy(key),15));
    CHECK(number_is(corrected_copy(CFSTR("fdh+s6j3VijuyrK7xLjd7g")),15));
    CHECK(corrected_int(key,-777)==15); /* NULL/default != proof; raw descriptor is the proof */
    CHECK(corrected_modern((void *)(uintptr_t)0x1234)==15);
    int error=-99; CHECK(number_is(corrected_error(key,NULL,&error),15)); CHECK(error==0);
    reply_mode=2; CHECK(number_is(corrected_copy(key),15));
    reply_mode=1; CHECK(number_is(corrected_copy(key),15));
    reply_mode=4; CHECK(number_is(corrected_copy(key),7)); CHECK(corrected_modern((void *)(uintptr_t)0x1234)==7);
    reply_mode=3; CFTypeRef v=corrected_copy(key); CHECK(CFEqual(v,CFSTR("unexpected"))); CFRelease(v);
    reply_mode=0; profile=false; CHECK(corrected_copy(key)==NULL); CHECK(corrected_int(key,-777)==-777);
    v=corrected_error(key,NULL,&error); CHECK(!v && error==71); profile=true;
    for (raw_mode=1;raw_mode<=3;raw_mode++) CHECK(corrected_copy(key)==NULL);
    raw_mode=0;
    struct zsi_screen_info save=info;
    info.width=1125; CHECK(corrected_copy(key)==NULL); info=save;
    info.height=2436; CHECK(corrected_copy(key)==NULL); info=save;
    info.pitch=458; CHECK(corrected_copy(key)==NULL); info=save;
    info.scale=2; CHECK(corrected_copy(key)==NULL); info=save;
    info.scale=NAN; CHECK(corrected_copy(key)==NULL); info=save;
    info.rotation=90; CHECK(corrected_copy(key)==NULL); info=save;
    info.screen_class=15; CHECK(corrected_copy(key)==NULL); info=save;
    for (const char **p=(const char *[]){"main-screen-width","main-screen-height","main-screen-scale",
        "ArtworkDeviceSubType","main-screen-classX",NULL};*p;p++) {
        CFStringRef k=CFStringCreateWithCString(NULL,*p,kCFStringEncodingUTF8);
        v=corrected_copy(k); CHECK(CFEqual(v,CFSTR("unmodified unrelated answer"))); CFRelease(v); CFRelease(k);
    }
    v=corrected_copy(CFSTR("oBbtJ8x+s1q0OkaiocPuog"));
    CHECK(CFGetTypeID(v)==CFDataGetTypeID() && CFDataGetLength(v)==24 && !memcmp(CFDataGetBytePtr(v),&save,24)); CFRelease(v);
    inside=1; CHECK(corrected_copy(key)==NULL); CHECK(corrected_int(key,-777)==-777); inside=0;
    CHECK(!memcmp(&info,&save,24));
    printf("PASS %d host cases, real wrapper code / CF ownership / fail-closed predicates; native UNTESTED\n",cases);
}
