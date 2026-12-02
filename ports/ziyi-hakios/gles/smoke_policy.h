/* Diagnostic policy only: all graphics remain the existing HakiOS/Mesa code. */
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int smoke_software;

static int smoke_renderer_ok(const char *vendor, const char *renderer, int software)
{
    if (!vendor || !renderer) return 0;
    if (software) return !strcmp(renderer, "softpipe");
    return !strcmp(vendor, "freedreno") && !strcmp(renderer, "FD644");
}

static int smoke_renderer(const char *vendor, const char *renderer, const char *version)
{
    int ok = smoke_renderer_ok(vendor, renderer, smoke_software);
    printf("GLESSMOKE: mode=%s vendor=%s renderer=%s version=%s identity=%s\n",
           smoke_software ? "software-control-NOT-GPU" : "hardware-required",
           vendor ? vendor : "NULL", renderer ? renderer : "NULL",
           version ? version : "NULL", ok ? "PASS" : "FAIL");
    return ok;
}

static void smoke_deadline(int sig)
{
    (void)sig;
    static const char text[] = "GLESSMOKE: FAIL process deadline\n";
    (void)write(1, text, sizeof(text)-1);
    _exit(124);
}

static void smoke_setup(int *argc, char **argv, unsigned seconds)
{
    int console = open("/dev/console", O_WRONLY);
    if (console >= 0) { dup2(console, 1); dup2(console, 2); close(console); }
    setvbuf(stdout, NULL, _IONBF, 0);
    signal(SIGALRM, smoke_deadline);
    alarm(seconds);
    for (int i = 1; i < *argc; ++i) {
        if (strcmp(argv[i], "--software")) continue;
        smoke_software = 1;
        setenv("OSMESA_SOFTWARE", "1", 1);
        memmove(argv + i, argv + i + 1, (size_t)(*argc - i) * sizeof(*argv));
        --*argc; --i;
    }
}

/* Independent CPU expectations for the DONOR's coloured triangle, not a renderer.
 * Compare pixel centres away from rasterization edges; tolerate UNORM rounding.
 * Returned pixels must come from glReadPixels in the existing gl_test. */
static unsigned smoke_triangle_bad(const uint8_t *rgba, int width, int height)
{
    unsigned bad = 0, inside = 0, outside = 0;
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
        double px = 2.0 * (x + 0.5) / width - 1.0;
        double py = 2.0 * (y + 0.5) / height - 1.0;
        double b = (py + 0.6) / 1.3;
        double g = (1.0 - b + px / 0.8) / 2.0;
        double r = 1.0 - b - g;
        if (r > -0.025 && r < 0.025) continue;
        if (g > -0.025 && g < 0.025) continue;
        if (b > -0.025 && b < 0.025) continue;
        int is_inside = r > 0 && g > 0 && b > 0;
        if (is_inside) ++inside; else ++outside;
        double want[4] = {is_inside ? r * 255 : 25.5,
                          is_inside ? g * 255 : 25.5,
                          is_inside ? b * 255 : 51, 255};
        const uint8_t *p = rgba + 4 * ((size_t)y * width + x);
        for (int c = 0; c < 4; ++c) {
            double delta = (double)p[c] - want[c];
            if (delta < -3 || delta > 3) ++bad;
        }
    }
    return bad + (!inside || !outside);
}
