/* Read-only evidence collector. It never opens Photos.sqlite, changes a picture,
 * or drives the camera. Run beside Dazz to inspect completed DCIM files. */
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <fts.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum { SIDE = 32, MAX_SEEN = 32 };
struct pixels { unsigned w, h, black[2], count[2]; unsigned long sum[2][3]; };

static int number(CFDictionaryRef d, CFStringRef key, int fallback)
{
    CFTypeRef n = d ? CFDictionaryGetValue(d, key) : NULL;
    int v = fallback;
    if (n && CFGetTypeID(n) == CFNumberGetTypeID())
        CFNumberGetValue(n, kCFNumberIntType, &v);
    return v;
}

static bool thumbnail(CGImageSourceRef source, bool transform, struct pixels *stats,
                      unsigned char *rgba)
{
    int side = SIDE;
    CFNumberRef size = CFNumberCreate(NULL, kCFNumberIntType, &side);
    const void *keys[] = {kCGImageSourceThumbnailMaxPixelSize,
        kCGImageSourceCreateThumbnailFromImageAlways,
        kCGImageSourceCreateThumbnailWithTransform, kCGImageSourceShouldCache};
    const void *values[] = {size, kCFBooleanTrue,
        transform ? kCFBooleanTrue : kCFBooleanFalse, kCFBooleanFalse};
    CFDictionaryRef options = CFDictionaryCreate(NULL, keys, values, 4,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CGImageRef image = CGImageSourceCreateThumbnailAtIndex(source, 0, options);
    CFRelease(options); CFRelease(size);
    if (!image) return false;
    unsigned w = (unsigned)CGImageGetWidth(image), h = (unsigned)CGImageGetHeight(image);
    if (!w || !h || w > SIDE || h > SIDE) { CGImageRelease(image); return false; }
    memset(rgba, 0, SIDE * SIDE * 4);
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(rgba, w, h, 8, w * 4, cs,
        kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(cs);
    if (!ctx) { CGImageRelease(image); return false; }
    /* Direct ImageIO -> bitmap draw preserves image row order. Do not add a
     * UIKit-style CTM flip: this is a C bitmap context, not a UIView. */
    CGContextDrawImage(ctx, CGRectMake(0, 0, w, h), image);
    CGContextRelease(ctx); CGImageRelease(image);
    memset(stats, 0, sizeof(*stats)); stats->w = w; stats->h = h;
    for (unsigned y = 0; y < h; y++) for (unsigned x = 0; x < w; x++) {
        unsigned half = y < h / 2 ? 0 : 1;
        const unsigned char *p = rgba + (y * w + x) * 4;
        stats->count[half]++;
        stats->black[half] += p[0] < 12 && p[1] < 12 && p[2] < 12;
        for (unsigned c = 0; c < 3; c++) stats->sum[half][c] += p[c];
    }
    return true;
}

static bool inspect(const char *path)
{
    struct stat before, after;
    if (stat(path, &before) || !S_ISREG(before.st_mode)) return false;
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL,
        (const UInt8 *)path, (CFIndex)strlen(path), false);
    CGImageSourceRef source = CGImageSourceCreateWithURL(url, NULL);
    CFRelease(url);
    if (!source) return false;
    if (CGImageSourceGetStatus(source) != kCGImageStatusComplete) {
        CFRelease(source); return false;
    }
    CFDictionaryRef props = CGImageSourceCopyPropertiesAtIndex(source, 0, NULL);
    struct pixels s[2]; unsigned char pixels[2][SIDE * SIDE * 4];
    bool ok = thumbnail(source, false, &s[0], pixels[0]) &&
              thumbnail(source, true, &s[1], pixels[1]);
    if (stat(path, &after) || before.st_size != after.st_size ||
        before.st_mtime != after.st_mtime) ok = false;
    if (ok) {
        printf("PHOTO_PIXELS FILE %s bytes=%lld width=%d height=%d exif_orientation=%d\n",
            path, (long long)before.st_size, number(props, kCGImagePropertyPixelWidth, -1),
            number(props, kCGImagePropertyPixelHeight, -1), number(props, kCGImagePropertyOrientation, 1));
        for (int t = 0; t < 2; t++) {
            printf("PHOTO_PIXELS MODE %s size=%ux%u", t ? "display-oriented" : "stored-pixels", s[t].w, s[t].h);
            for (unsigned half = 0; half < 2; half++) {
                double n = s[t].count[half];
                printf(" %s_black_pct=%.1f %s_rgb=%.1f,%.1f,%.1f", half ? "bottom" : "top",
                    100 * s[t].black[half] / n, half ? "bottom" : "top",
                    s[t].sum[half][0] / n, s[t].sum[half][1] / n, s[t].sum[half][2] / n);
            }
            putchar('\n');
            for (unsigned y = 0; y < s[t].h; y++) {
                printf("PHOTO_PIXELS ROW mode=%d y=%u rgb=", t, y);
                for (unsigned x = 0; x < s[t].w; x++) {
                    const unsigned char *p = pixels[t] + 4 * (y * s[t].w + x);
                    printf("%02x%02x%02x", p[0], p[1], p[2]);
                }
                putchar('\n');
            }
        }
        fflush(stdout);
    }
    if (props) CFRelease(props);
    CFRelease(source);
    return ok;
}

static int selftest(void)
{
    unsigned char rgba[32 * 32 * 4];
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
        unsigned char *p = rgba + 4 * (y * 32 + x);
        p[0] = y < 16 ? 0 : 200; p[1] = y < 16 ? 0 : 120;
        p[2] = y < 16 ? 0 : 40; p[3] = 255;
    }
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(rgba, 32, 32, 8, 128, cs,
        kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(cs);
    if (!ctx) return 1;
    CGImageRef image = CGBitmapContextCreateImage(ctx);
    CFMutableDataRef data = CFDataCreateMutable(NULL, 0);
    CGImageDestinationRef dest = CGImageDestinationCreateWithData(data, CFSTR("public.png"), 1, NULL);
    if (!dest) return 1;
    CGImageDestinationAddImage(dest, image, NULL);
    bool encoded = CGImageDestinationFinalize(dest);
    CFRelease(dest); CGImageRelease(image); CGContextRelease(ctx);
    CGImageSourceRef source = encoded ? CGImageSourceCreateWithData(data, NULL) : NULL;
    struct pixels s; unsigned char result[SIDE * SIDE * 4];
    bool ok = source && thumbnail(source, false, &s, result);
    ok = ok && s.w == 32 && s.h == 32 &&
        s.black[0] == 512 && s.black[1] == 0;
    printf("PHOTO_PIXELS SELFTEST %s top_black=%u bottom_black=%u\n", ok ? "PASS" : "FAIL",
        ok ? s.black[0] : 0, ok ? s.black[1] : 0);
    if (source) CFRelease(source);
    CFRelease(data);
    return ok ? 0 : 1;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc == 2 && !strcmp(argv[1], "--selftest")) return selftest();
    if (argc == 2) return inspect(argv[1]) ? 0 : 1;
    if (argc != 4 || strcmp(argv[1], "--watch")) {
        fprintf(stderr, "usage: photo_pixels IMAGE | --selftest | --watch DIRECTORY SECONDS\n"); return 64;
    }
    int seconds = atoi(argv[3]); if (seconds < 1 || seconds > 600) return 64;
    struct { ino_t ino; off_t size; time_t mtime; } seen[MAX_SEEN]; unsigned count = 0;
    time_t until = time(NULL) + seconds;
    printf("PHOTO_PIXELS BEGIN readonly %s seconds=%d\n", argv[2], seconds);
    while (time(NULL) < until && count < MAX_SEEN) {
        char *paths[] = {argv[2], NULL};
        FTS *tree = fts_open(paths, FTS_PHYSICAL | FTS_NOCHDIR, NULL);
        FTSENT *e;
        while (tree && (e = fts_read(tree)) && count < MAX_SEEN) {
            if (e->fts_info != FTS_F) continue;
            const char *ext = strrchr(e->fts_name, '.');
            if (!ext || (strcasecmp(ext, ".jpg") && strcasecmp(ext, ".jpeg") &&
                strcasecmp(ext, ".heic") && strcasecmp(ext, ".png"))) continue;
            struct stat *st = e->fts_statp;
            if (time(NULL) - st->st_mtime < 2 || !st->st_size) continue;
            bool found = false;
            for (unsigned i = 0; i < count; i++)
                if (seen[i].ino == st->st_ino && seen[i].size == st->st_size && seen[i].mtime == st->st_mtime) found = true;
            if (!found && inspect(e->fts_path)) {
                seen[count].ino = st->st_ino; seen[count].size = st->st_size;
                seen[count++].mtime = st->st_mtime;
            }
        }
        if (tree) fts_close(tree);
        sleep(1);
    }
    printf("PHOTO_PIXELS END inspected=%u\n", count);
    return 0;
}
