/* Small read-only RAW10 oracle and bounded cdev sequence. No driver/MMIO code. */
#ifndef UW_PROBE_CORE_H
#define UW_PROBE_CORE_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "hakios.camera.h"

enum { UW_GUARD = 64, UW_ARENA = 4 * 1024 * 1024 };
#ifndef UW_FRAMES
#define UW_FRAMES 8
#endif
struct uw_stats {
    uint64_t pixels, sum, top_sum, bottom_sum, zero_bytes, a5_bytes, fill_bytes;
    uint32_t min, max, fnv, top_fnv, bottom_fnv, bad_rows;
};
struct uw_io {
    void *ctx;
    int (*open)(void *);
    int (*close)(void *, int);
    long (*read)(void *, int, void *, size_t);
    long (*write)(void *, int, const void *, size_t);
    uint64_t (*millis)(void *);
};
_Static_assert(sizeof(struct hakios_camera_frame) == 120, "frame ABI");
_Static_assert(sizeof(struct hakios_camera_command) == 24, "command ABI");

static bool uw_header_ok(const struct hakios_camera_frame *h, unsigned sensor)
{
    unsigned w = sensor == 3 ? 1600 : 2048, height = sensor == 3 ? 928 : 1536;
    if (sensor != 1 && sensor != 3) return false;
    if (memcmp(h->magic, HAKIOS_CAMERA_MAGIC, 8) || h->header_bytes != sizeof(*h) ||
        h->sensor != sensor || h->format != 1 || h->width != w || h->height != height ||
        h->stride != w / 4 * 5 || h->bayer != (sensor == 3 ? 0u : 3u) || h->black != 64 ||
        h->focus != HAKIOS_CAMERA_NO_FOCUS || !h->sequence || !h->time ||
        h->line_ns != (sensor == 3 ? 6375u : 4921u) || !h->gain_unity ||
        h->gain < h->gain_unity || h->gain > h->gain_max ||
        h->frame_lines_min <= h->margin || h->frame_lines < h->frame_lines_min ||
        h->frame_lines > h->frame_lines_max || !h->exposure_lines ||
        h->exposure_lines > h->frame_lines - h->margin) return false;
    for (unsigned i = 0; i < 5; i++) if (h->reserved[i]) return false;
    return true;
}

static bool uw_pixels(const struct hakios_camera_frame *h, const uint8_t *raw,
                      size_t bytes, unsigned fill, struct uw_stats *s)
{
    memset(s, 0, sizeof(*s));
    if (h->width % 4 || h->stride != h->width / 4 * 5 ||
        !h->height || bytes != (size_t)h->stride * h->height) return false;
    s->min = 1023;
    s->fnv = s->top_fnv = s->bottom_fnv = 2166136261u;
    for (unsigned y = 0; y < h->height; y++) {
        const uint8_t *row = raw + (size_t)y * h->stride;
        unsigned nz = 0, na5 = 0, nfill = 0;
        uint32_t *half_hash = y < h->height / 2 ? &s->top_fnv : &s->bottom_fnv;
        uint64_t *half_sum = y < h->height / 2 ? &s->top_sum : &s->bottom_sum;
        for (unsigned b = 0; b < h->stride; b++) {
            nz += row[b] != 0; na5 += row[b] != 0xa5; nfill += row[b] != fill;
            s->zero_bytes += row[b] == 0; s->a5_bytes += row[b] == 0xa5;
            s->fill_bytes += row[b] == fill;
            s->fnv = (s->fnv ^ row[b]) * 16777619u;
            *half_hash = (*half_hash ^ row[b]) * 16777619u;
        }
        s->bad_rows += !nz || !na5 || !nfill;
        for (unsigned x = 0; x < h->width; x += 4) {
            const uint8_t *g = row + x / 4 * 5;
            for (unsigned k = 0; k < 4; k++) {
                uint32_t v = ((uint32_t)g[k] << 2) | ((g[4] >> (k * 2)) & 3u);
                if (v < s->min) s->min = v;
                if (v > s->max) s->max = v;
                s->pixels++; s->sum += v; *half_sum += v;
            }
        }
    }
    /* Flat/saturated frames are inconclusive, not optical or DMA evidence. */
    return !s->bad_rows && s->min < s->max && s->sum &&
           s->pixels == (uint64_t)h->width * h->height;
}

static bool uw_phase(struct uw_io *io, int fd, unsigned phase, unsigned sensor,
                     uint8_t *arena, uint64_t *last_eof, uint64_t deadline)
{
    struct hakios_camera_command c = { .command = HAKIOS_CAMERA_SENSOR, .a = sensor, .b = ~0u };
    struct hakios_camera_frame first;
    if (io->millis(io->ctx) >= deadline ||
        io->write(io->ctx, fd, &c, sizeof(c)) != (long)sizeof(c)) {
        printf("UWCD FAIL phase=%u sensor=%u select/deadline errno=%d\n", phase, sensor, errno); return false;
    }
    memset(&first, 0xa5, sizeof(first));
    long n = io->read(io->ctx, fd, &first, sizeof(first));
    if (n != (long)sizeof(first) || !uw_header_ok(&first, sensor) || first.time <= *last_eof) {
        printf("UWCD FAIL phase=%u header n=%ld sensor=%u seq=%llu eof=%llu errno=%d\n",
               phase, n, first.sensor, (unsigned long long)first.sequence,
               (unsigned long long)first.time, errno); return false;
    }
    size_t bytes = sizeof(first) + (size_t)first.stride * first.height;
    if (bytes + 2 * UW_GUARD > UW_ARENA) return false;
    uint64_t seq = first.sequence, eof = first.time, gaps = 0;
    printf("UWCD HEADER phase=%u sensor=%u geometry=%ux%u stride=%u bytes=%zu focus=%u (header-only consumes a frame)\n",
           phase, sensor, first.width, first.height, first.stride, bytes, first.focus);
    for (unsigned i = 0; i < UW_FRAMES; i++) {
        unsigned fill = i & 1 ? 0x5a : 0xa5;
        if (io->millis(io->ctx) >= deadline) { puts("UWCD FAIL deadline; no next session"); return false; }
        memset(arena, 0xd3, UW_GUARD);
        memset(arena + UW_GUARD, fill, bytes);
        memset(arena + UW_GUARD + bytes, 0xd3, UW_GUARD);
        n = io->read(io->ctx, fd, arena + UW_GUARD, bytes);
        bool guard = true;
        for (unsigned k = 0; k < UW_GUARD; k++)
            guard &= arena[k] == 0xd3 && arena[UW_GUARD + bytes + k] == 0xd3;
        const struct hakios_camera_frame *h = (const void *)(arena + UW_GUARD);
        if (n != (long)bytes || !guard || !uw_header_ok(h, sensor) || h->sequence <= seq || h->time <= eof) {
            printf("UWCD FAIL phase=%u n=%u full_read=%ld expected=%zu guard=%u seq=%llu prev=%llu errno=%d\n",
                   phase, i+1, n, bytes, guard, (unsigned long long)h->sequence, (unsigned long long)seq, errno);
            return false;
        }
        struct uw_stats s;
        bool pixels = uw_pixels(h, arena + UW_GUARD + sizeof(*h), bytes-sizeof(*h), fill, &s);
        printf("UWCD FRAME phase=%u sensor=%u n=%u %s seq=%llu eof=%llu payload=%zu pixels=%llu fnv=%08x min=%u max=%u top_sum=%llu bottom_sum=%llu top_fnv=%08x bottom_fnv=%08x zero_bytes=%llu a5_bytes=%llu fill_bytes=%llu bad_rows=%u guard=%u pixel_check=%s\n",
               phase,sensor,i+1,i==0?"FIRST_FULL":"CONTINUOUS",(unsigned long long)h->sequence,
               (unsigned long long)h->time,bytes-sizeof(*h),(unsigned long long)s.pixels,s.fnv,s.min,s.max,
               (unsigned long long)s.top_sum,(unsigned long long)s.bottom_sum,s.top_fnv,s.bottom_fnv,
               (unsigned long long)s.zero_bytes,(unsigned long long)s.a5_bytes,(unsigned long long)s.fill_bytes,
               s.bad_rows,guard,pixels?"PASS":"FAIL_OR_FLAT");
        if (!pixels) return false;
        gaps += h->sequence - seq - 1; seq = h->sequence; eof = h->time; *last_eof = eof;
    }
    printf("UWCD PHASE_PASS phase=%u sensor=%u fullframes=%u sequence_gaps=%llu; user-copy/pixels, require kernel DMA+stop evidence\n",
           phase,sensor,UW_FRAMES,(unsigned long long)gaps);
    return true;
}

static int uw_run(struct uw_io *io, uint8_t *arena)
{
    uint64_t last = 0, began = io->millis(io->ctx);
    if (!began || began > UINT64_MAX-30000) return 1;
    uint64_t deadline = began + 30000;
    unsigned phase = 0;
#ifdef UW_SINGLE
    const unsigned sessions = 1;
#else
    const unsigned sessions = 2;
#endif
    for (unsigned session = 1; session <= sessions; session++) {
        if (io->millis(io->ctx) >= deadline) return 1;
        int fd = io->open(io->ctx);
        if (fd < 0) { printf("UWCD FAIL open session=%u errno=%d\n",session,errno); return 1; }
        printf("UWCD OPEN session=%u\n",session);
        bool ok = uw_phase(io,fd,++phase,3,arena,&last,deadline);
        if (ok && session==2) ok = uw_phase(io,fd,++phase,1,arena,&last,deadline);
        if (ok && session==2) ok = uw_phase(io,fd,++phase,3,arena,&last,deadline);
        int rc = io->close(io->ctx,fd);
        printf("UWCD CLOSE session=%u rc=%d (syscall only; require kernel dma_quiet=1)\n",session,rc);
        if (!ok || rc) return 1; /* never reopen/retry after a failure */
    }
    printf("UWCD READER_PASS opens=%u closes=%u phases=%u fullframes=%u wall_ms=%llu; NOT final native DMA/optical PASS\n",
           sessions,sessions,phase,phase*UW_FRAMES,(unsigned long long)(io->millis(io->ctx)-began));
    return 0;
}
#endif
