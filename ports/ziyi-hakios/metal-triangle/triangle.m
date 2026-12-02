/* Authored AIR -> public Metal -> offscreen RGBA8 -> GPU blit -> CPU comparison.
 * No UIKit, compositor, private registration, source compiler, or shader fallback.
 */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <CommonCrypto/CommonDigest.h>
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <objc/runtime.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "oracle.h"
#include "fixture.h" /* generated hash of our two-entry synthetic MTLB */

#define TAG "ziyi-triangle: "
static FILE *results;
static volatile sig_atomic_t result_fd = -1;
static const char *output_dir;

static double now_ms(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) _exit(70);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1000000.0;
}
static void say(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *format, ...)
{
    va_list args;
    va_start(args, format); fputs(TAG, stdout); vfprintf(stdout, format, args); fputc('\n', stdout); va_end(args);
    if (results) {
        va_start(args, format); fputs(TAG, results); vfprintf(results, format, args); fputc('\n', results); va_end(args);
    }
}
static void phase(const char *name)
{
    say("STEP %s pid=%d mono_ms=%.3f", name, getpid(), now_ms());
}
static int fail(const char *reason)
{
    say("RESULT TRIANGLE FAIL reason=%s", reason);
    return 1;
}
static const char *str(NSString *s) { return s ? s.UTF8String : "(nil)"; }
static void error(const char *stage, NSError *e)
{
    say("ERROR stage=%s domain=%s code=%ld description=%.600s", stage, str(e.domain), (long)e.code, str(e.localizedDescription));
}
static void expired(int sig)
{
    (void)sig;
    static const char line[] = TAG "RESULT TRIANGLE TIMEOUT deadline_s=60\n";
    (void)write(STDOUT_FILENO, line, sizeof(line) - 1);
    if (result_fd >= 0) (void)write((int)result_fd, line, sizeof(line) - 1);
    _exit(124);
}
static int save(const char *name, const void *bytes, size_t length)
{
    char path[PATH_MAX];
    if (snprintf(path, sizeof(path), "%s/%s", output_dir, name) >= (int)sizeof(path)) return 0;
    FILE *f = fopen(path, "wbx");
    if (!f) { say("FILE FAIL path=%s errno=%d", path, errno); return 0; }
    int ok = fwrite(bytes, 1, length, f) == length;
    if (fclose(f)) ok = 0;
    say("FILE %s path=%s bytes=%zu fnv=%08x", ok ? "OK" : "FAIL", path, length, tri_fnv(bytes, length));
    return ok;
}

static int render(id<MTLDevice> device, id<MTLCommandQueue> queue, id<MTLRenderPipelineState> pipeline, unsigned pass)
{
    phase(pass ? "draw-prepare" : "clear-control-prepare");
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                               width:TRI_W height:TRI_H mipmapped:NO];
    td.storageMode = MTLStorageModePrivate; td.usage = MTLTextureUsageRenderTarget;
    id<MTLTexture> texture = [device newTextureWithDescriptor:td];
    id<MTLBuffer> readback = [device newBufferWithLength:TRI_BUFFER_BYTES options:MTLResourceStorageModeShared];
    if (!texture || !readback || !readback.contents) return fail("target/readback-allocation");
    memset(readback.contents, 0xcd, TRI_BUFFER_BYTES); /* poison + two 256-byte guards, never expected pixels */
    TriVertex input[3]; tri_vertices(pass, input);
    id<MTLBuffer> vertices = pass ? [device newBufferWithBytes:input length:sizeof(input) options:MTLResourceStorageModeShared] : nil;
    if (pass && (!vertices || !vertices.contents)) return fail("vertex-buffer-allocation");
    if (pass) {
        char name[64]; snprintf(name, sizeof(name), "pass%u.vertices.bin", pass);
        if (!save(name, input, sizeof(input))) return fail("save-authored-vertices");
    }
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = texture;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    id<MTLCommandBuffer> cb = [queue commandBuffer];
    if (!cb) return fail("command-buffer");
    id<MTLRenderCommandEncoder> encoder = [cb renderCommandEncoderWithDescriptor:rp];
    if (!encoder) return fail("render-encoder");
    if (pass) {
        [encoder setRenderPipelineState:pipeline];
        [encoder setViewport:(MTLViewport){0, 0, TRI_W, TRI_H, 0, 1}];
        [encoder setScissorRect:(MTLScissorRect){0, 0, TRI_W, TRI_H}];
        [encoder setCullMode:MTLCullModeNone];
        [encoder setVertexBuffer:vertices offset:0 atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }
    [encoder endEncoding];
    id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
    if (!blit) return fail("blit-encoder");
    [blit copyFromTexture:texture sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
              sourceSize:MTLSizeMake(TRI_W, TRI_H, 1) toBuffer:readback destinationOffset:TRI_GUARD
              destinationBytesPerRow:TRI_ROW destinationBytesPerImage:TRI_BYTES];
    [blit endEncoding];
    say("SUBMIT pass=%u draw=%u vertices=%u pid=%d mono_ms=%.3f", pass, pass != 0, pass ? 3 : 0, getpid(), now_ms());
    double start = now_ms();
    [cb commit];
    [cb waitUntilCompleted]; /* entire process, including synchronous commit, has a 60s alarm */
    say("COMPLETE pass=%u status=%lu mono_ms=%.3f wall_ms=%.3f", pass, (unsigned long)cb.status, now_ms(), now_ms() - start);
    if (cb.status != MTLCommandBufferStatusCompleted || cb.error) { error("command", cb.error); return fail("command-failed"); }
    const uint8_t *image = (const uint8_t *)readback.contents + TRI_GUARD;
    TriResult check = tri_check(readback.contents, pass);
    int input_bad = pass && memcmp(vertices.contents, input, sizeof(input));
    say("CHECK pass=%u size=64x64 format=RGBA8Unorm inside=%u outside=%u wrong=%u guard_bad=%u input_bad=%d fnv=%08x blue_tolerance=1",
        pass, check.inside, check.outside, check.wrong, check.guards, input_bad != 0, check.fnv);
    const unsigned points[][2] = {{0,0}, {32,4}, {32,12}, {32,32}, {10,54}, {63,63}};
    for (unsigned i = 0; i < sizeof(points) / sizeof(points[0]); ++i) {
        unsigned x = points[i][0], y = points[i][1];
        const uint8_t *p = image + y * TRI_ROW + x * 4;
        uint8_t w[4]; tri_expected(pass, x, y, w);
        say("PIXEL pass=%u x=%u y=%u got=%u,%u,%u,%u expected=%u,%u,%u,%u", pass, x, y,
            p[0], p[1], p[2], p[3], w[0], w[1], w[2], w[3]);
    }
    char name[64]; snprintf(name, sizeof(name), "pass%u.rgba", pass);
    if (!save(name, image, TRI_BYTES)) return fail("save-readback");
    return check.wrong || check.guards || input_bad ? fail("numerical-mismatch") : 0;
}

static int test(const char *path)
{
    NSError *e = nil;
    phase("read-authored-metallib");
    NSData *bytes = [NSData dataWithContentsOfFile:[NSString stringWithUTF8String:path] options:0 error:&e];
    if (!bytes || bytes.length != TRI_METALLIB_BYTES) { error("file", e); return fail("metallib-size"); }
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(bytes.bytes, (CC_LONG)bytes.length, digest);
    char hex[65]; for (unsigned i = 0; i < sizeof(digest); ++i) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    say("LIBRARY path=%s bytes=%lu sha256=%s synthetic_authored=1", path, (unsigned long)bytes.length, hex);
    if (strcmp(hex, TRI_METALLIB_SHA256)) return fail("metallib-hash");
    phase("MTLCreateSystemDefaultDevice");
    id<MTLDevice> d = MTLCreateSystemDefaultDevice();
    if (!d) return fail("nil-MTLDevice");
    Dl_info origin = {0}; dladdr((const void *)(uintptr_t)&MTLCreateSystemDefaultDevice, &origin);
    say("DEVICE name=%s class=%s factory=%s", str(d.name), object_getClassName(d), origin.dli_fname ? origin.dli_fname : "unknown");
    if (![d.name containsString:@"Adreno"] || ![d.name containsString:@"644"]) return fail("not-target-Adreno644");
    phase("newLibraryWithData");
    dispatch_data_t data = dispatch_data_create(bytes.bytes, bytes.length, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
    id<MTLLibrary> lib = [d newLibraryWithData:data error:&e];
    if (!lib) { error("library", e); return fail("nil-library"); }
    say("FUNCTIONS %s", str([lib.functionNames componentsJoinedByString:@","]));
    if (lib.functionNames.count != 2) return fail("function-count");
    id<MTLFunction> vs = [lib newFunctionWithName:@"vertex_varying_triangle"];
    id<MTLFunction> fs = [lib newFunctionWithName:@"fragment_varying_color"];
    if (!vs || !fs || vs.functionType != MTLFunctionTypeVertex || fs.functionType != MTLFunctionTypeFragment)
        return fail("function-name/type");
    MTLVertexDescriptor *vd = [MTLVertexDescriptor vertexDescriptor];
    vd.attributes[0].format = MTLVertexFormatFloat2; vd.attributes[0].offset = 0; vd.attributes[0].bufferIndex = 0;
    vd.attributes[1].format = MTLVertexFormatFloat2; vd.attributes[1].offset = 8; vd.attributes[1].bufferIndex = 0;
    vd.layouts[0].stride = sizeof(TriVertex); vd.layouts[0].stepFunction = MTLVertexStepFunctionPerVertex; vd.layouts[0].stepRate = 1;
    MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = vs; pd.fragmentFunction = fs; pd.vertexDescriptor = vd;
    pd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
    pd.colorAttachments[0].blendingEnabled = NO; pd.rasterSampleCount = 1;
    phase("newRenderPipelineStateWithDescriptor");
    id<MTLRenderPipelineState> pipeline = [d newRenderPipelineStateWithDescriptor:pd error:&e];
    if (!pipeline) { error("pipeline", e); return fail("nil-render-pipeline"); }
    id<MTLCommandQueue> queue = [d newCommandQueue];
    if (!queue) return fail("nil-queue");
    for (unsigned pass = 0; pass < 3; ++pass) {
        int result = render(d, queue, pipeline, pass);
        if (result) return result;
    }
    say("RESULT TRIANGLE NUMERIC_PASS passes=3 pixels=12288 draws=2 expected_inside=0,1152,512 hardware=REQUIRES_GPU_LOG_CORRELATION");
    return 0;
}

int main(int argc, char **argv)
{
    int con = open("/dev/console", O_WRONLY);
    if (con >= 0) { dup2(con, STDOUT_FILENO); dup2(con, STDERR_FILENO); close(con); }
    setvbuf(stdout, NULL, _IONBF, 0); setvbuf(stderr, NULL, _IONBF, 0);
    struct sigaction sa = {0}; sa.sa_handler = expired; sigemptyset(&sa.sa_mask);
    if (sigaction(SIGALRM, &sa, NULL)) return 70;
    alarm(60);
    if (argc != 3) { fprintf(stderr, "usage: ziyi_metal_smoke TRIANGLE.metallib NEW-RESULT-DIR\n"); return 64; }
    output_dir = argv[2];
    if (mkdir(output_dir, 0700)) { perror("new result directory (must not exist)"); return 73; }
    char path[PATH_MAX];
    if (snprintf(path, sizeof(path), "%s/results.log", output_dir) >= (int)sizeof(path)) return 73;
    results = fopen(path, "wx");
    if (!results) { perror("results.log"); return 73; }
    setvbuf(results, NULL, _IONBF, 0); result_fd = fileno(results);
    say("BEGIN pid=%d mono_ms=%.3f timeout_s=60 target=ios16.5-arm64 no_fallback=1 offscreen_only=1", getpid(), now_ms());
    int result;
    @autoreleasepool {
        @try { result = test(argv[1]); }
        @catch (NSException *exception) {
            say("EXCEPTION name=%s reason=%.600s", str(exception.name), str(exception.reason));
            result = fail("Objective-C-exception");
        }
    }
    say("END pid=%d mono_ms=%.3f exit=%d", getpid(), now_ms(), result);
    result_fd = -1;
    if (fclose(results) && !result) result = 74;
    alarm(0);
    return result;
}
