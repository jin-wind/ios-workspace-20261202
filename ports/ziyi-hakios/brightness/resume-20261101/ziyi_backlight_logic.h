/* L9s 42_02_0c DCS backlight, HOST-testable transaction core.
 * Register/protocol provenance: MiCode 24856283d183, msm/dsi/dsi_ctrl_hw_cmn.c,
 * dsi_ctrl_reg.h, dsi_ctrl.c, dsi_panel.c; saved THIS-phone DT phandle 0x561.
 * No framebuffer pixel scaling, DMA buffers, clock, PHY, panel mode or HBM writes.
 */
#ifndef ZIYI_BACKLIGHT_LOGIC_H
#define ZIYI_BACKLIGHT_LOGIC_H
#include <stdint.h>

enum { ZBL_MIN = 8, ZBL_MAX = 2047, ZBL_DT_INIT = 307 };
enum {
    ZBL_CTRL = 0x004, ZBL_STATUS = 0x008, ZBL_FIFO = 0x00c,
    ZBL_DMA_CTRL = 0x03c, ZBL_DMA_LEN = 0x04c, ZBL_ACK = 0x068,
    ZBL_TRIG_CTRL = 0x084, ZBL_TRIGGER = 0x090, ZBL_PHY_ERR = 0x0b4,
    ZBL_TIMEOUT = 0x0c0, ZBL_INT = 0x110, ZBL_CLK_STATUS = 0x120,
    ZBL_TPG = 0x15c, ZBL_FIFO_DATA = 0x17c, ZBL_FIFO_RESET = 0x1ec
};
enum zbl_result {
    ZBL_OK = 0, ZBL_RANGE, ZBL_POISONED, ZBL_NOT_READY, ZBL_BUSY,
    ZBL_PRE_ERROR, ZBL_STALE_DONE, ZBL_TIMEOUT_ERROR, ZBL_TX_ERROR,
    ZBL_RESTORE_ERROR
};
/* These are status/W1C bits, NOT enables. Preserve every enable and do NOT
 * acknowledge unrelated MDP frame, BTA, dynamic-refresh or error status. */
#define ZBL_W1C_STATUS ((1u<<0)|(1u<<8)|(1u<<10)|(1u<<12)|(1u<<14)| \
    (1u<<16)|(1u<<20)|(1u<<24)|(1u<<28)|(1u<<30))
#define ZBL_FIFO_ERRORS ((1u<<7)|(1u<<10)|(3u<<18)|(3u<<22)|(3u<<26)|(3u<<30))
#define ZBL_ACK_ERRORS ((1u<<15)|(3u<<16)|(1u<<20)|(1u<<23)|(1u<<24))

struct zbl_io {
    void *context;
    uint32_t (*read)(void *, uint32_t);
    void (*write)(void *, uint32_t, uint32_t);
    void (*delay)(void *, uint32_t);
    uint64_t (*now)(void *); /* monotonic microseconds */
};
struct zbl_state {
    uint32_t poisoned, applied_known, applied, attempts, completed;
    uint32_t writes, last_result, last_done, last_busy, restored;
};
static inline uint32_t zbl_ack_word(uint32_t value) {
    return (value & ~ZBL_W1C_STATUS) | 1u;
}
static inline uint32_t zbl_payload(uint32_t dbv) {
    /* Linux swaps DBV for bl-inverted-dbv, then MIPI emits LSB first:
     * wire bytes are 51, DBV high, DBV low. Fourth byte is FIFO padding. */
    return 0xff000051u | ((dbv >> 8) << 8) | ((dbv & 255u) << 16);
}
static inline void zbl_write(struct zbl_state *s, const struct zbl_io *io,
                            uint32_t reg, uint32_t value) {
    io->write(io->context, reg, value); ++s->writes;
}
static inline uint32_t zbl_errors(const struct zbl_io *io) {
    void *c = io->context;
    return (io->read(c, ZBL_STATUS) & (1u<<31)) |
        (io->read(c, ZBL_FIFO) & ZBL_FIFO_ERRORS) |
        (io->read(c, ZBL_ACK) & ZBL_ACK_ERRORS) |
        (io->read(c, ZBL_PHY_ERR) & 0x11111u) |
        (io->read(c, ZBL_TIMEOUT) & 0x111u) |
        (io->read(c, ZBL_CLK_STATUS) & (1u<<16)) |
        (io->read(c, ZBL_INT) & (1u<<24));
}
static inline int zbl_finish(struct zbl_state *s, enum zbl_result r) {
    s->last_result = (uint32_t)r; return (int)r;
}
static inline int zbl_send(struct zbl_state *s, const struct zbl_io *io, uint64_t level) {
    void *c = io->context;
    uint32_t dma, length, irq = 0, status = 0, err;
    uint64_t start;
    unsigned i;
    if (level < ZBL_MIN || level > ZBL_MAX) return zbl_finish(s, ZBL_RANGE);
    if (s->poisoned) return zbl_finish(s, ZBL_POISONED);
    s->last_done = s->last_busy = s->restored = 0;
    /* Reuse the live ABL command-mode engine. Never enable/reconfigure it.
     * trigger_sw = 4 (MiCode trigger_map); no broadcast, mux or foreign TPG. */
    if ((io->read(c, ZBL_CTRL) & 7u) != 5u ||
        (io->read(c, ZBL_TRIG_CTRL) & 0x1000fu) != 4u ||
        io->read(c, ZBL_TPG) != 0 || io->read(c, ZBL_FIFO_RESET) != 0)
        return zbl_finish(s, ZBL_NOT_READY);
    dma = io->read(c, ZBL_DMA_CTRL);
    length = io->read(c, ZBL_DMA_LEN);
    if (dma & (3u<<30)) return zbl_finish(s, ZBL_NOT_READY);
    if (zbl_errors(io)) return zbl_finish(s, ZBL_PRE_ERROR);
    /* MiCode waits at most 200 ms for MDP idle. Also require command DMA idle;
     * pixel autorefresh remains ON. The DSI arbiter, not a DPU rewrite, handles it. */
    start = io->now(c);
    for (i = 0; i < 2000; ++i) {
        status = io->read(c, ZBL_STATUS);
        if (!(status & 6u)) break;
        if (io->now(c) - start >= 200000u) break;
        io->delay(c, 100);
    }
    if (io->read(c, ZBL_STATUS) & 6u) return zbl_finish(s, ZBL_BUSY);
    if (zbl_errors(io)) return zbl_finish(s, ZBL_PRE_ERROR);
    /* A stale ABL completion is not evidence for this transaction. */
    irq = io->read(c, ZBL_INT);
    zbl_write(s, io, ZBL_INT, zbl_ack_word(irq));
    if (io->read(c, ZBL_INT) & 1u) {
        s->poisoned = 1; return zbl_finish(s, ZBL_STALE_DONE);
    }
    ++s->attempts;
    zbl_write(s, io, ZBL_TPG, 0x30006u);
    zbl_write(s, io, ZBL_FIFO_DATA, 0xc0390003u); /* last, long, VC0 DCS write, 3 bytes */
    zbl_write(s, io, ZBL_FIFO_DATA, zbl_payload((uint32_t)level));
    zbl_write(s, io, ZBL_DMA_CTRL, (dma & ~((3u<<30)|(1u<<26))) | (1u<<28));
    zbl_write(s, io, ZBL_DMA_LEN, 8);
    zbl_write(s, io, ZBL_TRIGGER, 1);
    /* Same finite 5ms poll as dsi_ctrl_hw_cmn_poll_dma_status; no interrupt enable. */
    start = io->now(c);
    for (i = 0; i <= 500; ++i) {
        irq = io->read(c, ZBL_INT);
        status = io->read(c, ZBL_STATUS);
        if ((irq & 1u) && !(status & 2u)) break;
        if (io->now(c) - start >= 5000u || i == 500) break;
        io->delay(c, 10);
    }
    s->last_done = !!(irq & 1u); s->last_busy = !!(status & 2u);
    err = zbl_errors(io);
    if (s->last_busy) {
        /* There is no board-proven cancellation primitive. Do NOT reset the PHY,
         * engine or live command inputs. Retain ownership and refuse every retry. */
        s->poisoned = 1; return zbl_finish(s, ZBL_TIMEOUT_ERROR);
    }
    zbl_write(s, io, ZBL_TPG, 0);
    zbl_write(s, io, ZBL_FIFO_RESET, 1); io->delay(c, 1);
    zbl_write(s, io, ZBL_FIFO_RESET, 0);
    if (s->last_done) zbl_write(s, io, ZBL_INT, zbl_ack_word(io->read(c, ZBL_INT)));
    zbl_write(s, io, ZBL_DMA_LEN, length);
    zbl_write(s, io, ZBL_DMA_CTRL, dma);
    s->restored = io->read(c, ZBL_TPG) == 0 && io->read(c, ZBL_FIFO_RESET) == 0 &&
        io->read(c, ZBL_DMA_LEN) == length && io->read(c, ZBL_DMA_CTRL) == dma;
    if (!s->restored || !s->last_done || err) {
        s->poisoned = 1;
        return zbl_finish(s, !s->restored ? ZBL_RESTORE_ERROR :
                          (!s->last_done ? ZBL_TIMEOUT_ERROR : ZBL_TX_ERROR));
    }
    s->applied = (uint32_t)level; s->applied_known = 1; ++s->completed;
    return zbl_finish(s, ZBL_OK);
}
#endif
