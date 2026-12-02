// Small deterministic hardware schedule, not a DPU emulator. Runtime bodies are copied verbatim by check_host.py.
static uint8_t buffers[2][64];
static uint64_t now, latchAt;
static uint32_t flushReg, requested, active, violations, writes, copies, nextDelay;
static std::string exitLine;
static void tick() {
    if (flushReg && latchAt && now >= latchAt) {
        active = requested;
        flushReg = 0;
        latchAt = 0;
    }
}
static uint64_t mach_absolute_time() { ++now; tick(); return now; }
static uint64_t zdMicros(uint64_t since) { return mach_absolute_time() - since; }
static void delay(unsigned us) { now += us; tick(); }
static uint32_t zdRead(vm_offset_t addr) {
    mach_absolute_time();
    assert(addr == zd.ctl + CTL_FLUSH_R);
    return flushReg;
}
static void zdWrite(vm_offset_t addr, uint32_t value) {
    ++writes;
    if (addr == zd.sspp + SSPP_SRC0_ADDR_R) {
        assert(value == zd.pa[0] || value == zd.pa[1]);
        requested = value == zd.pa[1];
    } else {
        assert(addr == zd.ctl + CTL_FLUSH_R);
        flushReg = value;
        latchAt = nextDelay ? now + nextDelay : 0;
    }
}
static void IOLog(const char *, ...) {}
extern "C" void loader_log_line(const char *s) { exitLine = s; }
static void store(uint8_t *p, uint8_t value) {
    mach_absolute_time(); // Hardware may switch in the middle of the CPU copy, regardless of CPU locks.
    uintptr_t a = (uintptr_t)p, front = (uintptr_t)buffers[active];
    if (a >= front && a < front + sizeof(buffers[0])) ++violations;
    *p = value;
}
static void *checkedCopy(void *to, const void *from, size_t n) {
    ++copies;
    for (size_t i = 0; i < n; ++i) store((uint8_t *)to + i, ((const uint8_t *)from)[i]);
    return to;
}
#define memcpy checkedCopy
// RUNTIME_SOURCE
#undef memcpy

static void reset() {
    std::memset(&zd, 0, sizeof(zd));
    std::memset(buffers[0], 0x11, 64); std::memset(buffers[1], 0x22, 64);
    now = 1; latchAt = 0; flushReg = requested = active = violations = writes = copies = nextDelay = 0;
    exitLine.clear();
    zd.ctl = 0x10000; zd.sspp = 0x20000; zd.flushBits = 0x20001;
    zd.buf[0] = buffers[0]; zd.buf[1] = buffers[1]; zd.pa[0] = 0x1000; zd.pa[1] = 0x2000;
    zd.bytes = 64; zd.rowBytes = 16; zd.height = 4; zd.ready = true;
}
static void paint(uint8_t *p) {
    if (p) { for (unsigned i = 0; i < 64; ++i) store(p + i, 0x33); ziyiFlipEnd(); }
}
static void submit() {
    auto p = ziyiFlipBegin(buffers[0], true);
    assert(p == buffers[1]); paint(p); assert(zd.pending && requested == 1);
}
int main() {
#if BASELINE
    reset(); submit(); ziyiFlipPrepare();
    auto p = ziyiFlipBegin(buffers[0], true);
    assert(zd.pending && p == buffers[1]);
    latchAt = now + 10; paint(p);
    assert(violations > 0);
    printf("EXPECTED v4 race reproduced: pending buffer latched mid-copy (%u conflicting byte writes)\n", violations);
    reset(); paint(ziyiFlipBegin(buffers[0], false));
    assert(violations == 64);
    printf("EXPECTED v4 partial-frame scanout overwrite reproduced\n");
#else
    reset(); zd.ready = false;
    assert(ziyiFlipBegin(buffers[0], true) == buffers[0]); // Default off intentionally retains original path.
    ziyiFlipEnd(); ziyiFlipPrepare(); hakios_display_quiesce(); assert(writes == 0);
    reset(); submit(); ziyiFlipPrepare();
    unsigned w = writes;
    assert(ziyiFlipBegin(buffers[0], true) == nullptr && writes == w);
    assert(zd.pending && zd.skipped == 1 && zd.begun == zd.ended + zd.skipped);
    latchAt = now + 1; delay(2); // Can latch after the rejected lease without any CPU writes.
    assert(ziyiFlipBegin(buffers[0], true) == buffers[0]); paint(buffers[0]);
    assert(violations == 0 && zd.observed == 1 && zd.submitted == 2);
    reset(); submit(); delay(300000); ziyiFlipPrepare();
    assert(zd.ready && zd.pending && zd.stalled && zd.timeouts == 1 && writes == 2);
    assert(ziyiFlipBegin(buffers[0], true) == nullptr);
    ziyiFlipPrepare(); assert(zd.timeouts == 1 && writes == 2);
    latchAt = now + 1; delay(2); ziyiFlipPrepare();
    assert(!zd.pending && !zd.stalled); paint(ziyiFlipBegin(buffers[0], true)); assert(!violations);
    // Partial updates preserve the previous frame and only write the idle buffer.
    reset(); auto p = ziyiFlipBegin(buffers[0], false);
    assert(p == buffers[1] && copies == 1 && !std::memcmp(p, buffers[0], 64));
    store(p + 7, 0x44); ziyiFlipEnd();
    assert(buffers[0][7] == 0x11 && buffers[1][7] == 0x44 && violations == 0);
    // Sparse frames must not turn inter-frame time into a measured latch time.
    reset(); nextDelay = 8000; submit(); delay(1000000); ziyiFlipPrepare();
    assert(zd.already == 1 && zd.latches == 0 && zd.waits == 0 && zd.observed == 1);
    reset(); nextDelay = 12000; submit(); ziyiFlipPrepare();
    assert(zd.latches == 1 && zd.latchMax >= 12000 && zd.latchMax < 12200);
    // Hardware latch at many boundary positions; timeout never authorizes pending writes.
    unsigned schedules = 0;
    for (unsigned delayUs = 1; delayUs <= 40000; delayUs += 137) {
        reset(); nextDelay = delayUs; submit(); ziyiFlipPrepare();
        paint(ziyiFlipBegin(buffers[0], (delayUs & 1) != 0));
        assert(!violations && zd.begun == zd.ended + zd.skipped);
        ++schedules;
    }
    for (unsigned delayUs : {19999u, 20000u, 20001u, 250000u}) {
        reset(); nextDelay = delayUs; submit(); ziyiFlipPrepare();
        paint(ziyiFlipBegin(buffers[0], false)); assert(!violations); ++schedules;
    }
    reset(); submit(); flushReg = CTL_FLUSH_CTL_BIT; // One of the required flush bits still pending.
    assert(ziyiFlipBegin(buffers[0], true) == nullptr);
    reset(); submit(); hakios_display_quiesce();
    assert(copies == 0 && writes == 2 && exitLine.find("ownership uncertain") != std::string::npos);
    reset(); submit(); latchAt = now + 1; delay(2); zdPoll(); nextDelay = 50;
    hakios_display_quiesce(); assert(active == 0 && !violations && copies == 4);
    assert(exitLine.find("submitted 1, latch observations 1") != std::string::npos);
    reset(); submit(); zd.phase = 3; latchAt = now + 1; delay(2);
    hakios_display_quiesce(); assert(copies == 0 && writes == 2);
    reset(); zd.everFlipped = true; zd.ready = false;
    assert(ziyiFlipBegin(buffers[0], true) == nullptr);
    reset();
    std::vector<std::thread> threads;
    for (unsigned t = 0; t < 8; ++t) threads.emplace_back([] {
        for (unsigned i = 0; i < 10000; ++i) { ziyiFlipNoteSwap(false); if (i & 1) ziyiFlipNoteSwap(true); }
    });
    for (auto &t : threads) t.join();
    assert(zd.swapsIn == 80000 && zd.swapsLost == 40000);
    printf("PASS: pending/late latch, 250ms hold+recovery, partial carry, sparse stats, %u boundary schedules, quiesce, atomic counters (80000/40000)\n", schedules);
#endif
}
