#ifndef ZIYI_SCREEN_IDENTITY_POLICY_H
#define ZIYI_SCREEN_IDENTITY_POLICY_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* Original 20F66 MGIOMFBSupport's 24-byte result, not an invented surface layout. */
struct zsi_screen_info {
    int32_t width, height, pitch;
    float scale, rotation;
    int32_t screen_class;
};
_Static_assert(sizeof(struct zsi_screen_info) == 24, "20F66 screen descriptor ABI");
_Static_assert(offsetof(struct zsi_screen_info, screen_class) == 20, "class offset");

/* -1 absent, -2 duplicate/conflicting; never accept substring or ambiguous arguments. */
static inline int zsi_arg(const char *args, const char *key, const char *value) {
    size_t k = strlen(key), v = strlen(value);
    int found = -1;
    for (const char *p=args; *p;) {
        while (*p==' ') ++p;
        const char *end=p; while (*end && *end!=' ') ++end;
        if ((size_t)(end-p)>k && !memcmp(p,key,k) && p[k]=='=') {
            if (found!=-1) return -2;
            found=(size_t)(end-p)==k+1+v && !memcmp(p+k+1,value,v);
        }
        p=end;
    }
    return found;
}
static inline bool zsi_boot_enabled(const char *args) {
    int scale=zsi_arg(args,"fbscale","3");
    return zsi_arg(args,"ziyi","1")==1 && zsi_arg(args,"ziyi_screen_identity","1")==1 &&
           zsi_arg(args,"fbwidth","1080")==1 && zsi_arg(args,"fbheight","2400")==1 &&
           (scale==-1 || scale==1);
}
static inline bool zsi_raw_eligible(const void *bytes, size_t length) {
    if (!bytes || length!=24) return false;
    struct zsi_screen_info s; memcpy(&s,bytes,sizeof(s));
    /* pitch439 is the current driver's 458*1080/1125 integer reply, NOT a physical DPI claim. */
    return s.width==1080 && s.height==2400 && s.pitch==439 && s.scale==3.0f &&
           s.rotation==0.0f && s.screen_class==-1;
}
#endif
