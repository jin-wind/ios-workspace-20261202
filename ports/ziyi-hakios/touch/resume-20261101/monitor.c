/* Static PID1 for an isolated RAM root ONLY. No HID, launchd jobs, or input writer.
 * One child owns the blocking cdev read. PID1 uses a pipe+select deadline so a
 * quiet touchscreen cannot prevent completion. Captured data is not a PASS.
 */
#ifdef TM_HOST_TEST
#include "monitor_host.h"
#else
#include "mini.h"
#endif
#include "hakios.input.h"

#define TM_WINDOW_MS 15000u
#ifdef TM_HOST_TEST
#undef TM_WINDOW_MS
#define TM_WINDOW_MS 300u
#endif
#define TM_CAP 2048u
#define TM_READY 1u
#define TM_EVENT 2u
#define TM_ERROR 3u
struct tm_base { uint32_t numer, denom; };
extern uint64_t tm_now_ticks(void);
extern int tm_timebase(struct tm_base *);
static struct tm_base base;
struct packet { uint32_t tag; int32_t error; struct hakios_touch t; };
struct captured { struct hakios_touch t; uint64_t read_at; };
static struct captured captured[TM_CAP];
_Static_assert(sizeof(struct hakios_touch) == 24, "real queue ABI");
_Static_assert(offsetof(struct hakios_touch, type) == 8, "real type ABI");
_Static_assert(sizeof(struct packet) == 32, "bounded atomic pipe packet");
void bzero(void *p, size_t n) { volatile uint8_t *q = p; while (n--) *q++ = 0; }
static uint64_t micros(uint64_t t) {
    return ((t / base.denom) * base.numer + (t % base.denom) * base.numer / base.denom) / 1000;
}
static int arg_is(const char *s, const char *v) {
    size_t n = strlen(v);
    for (const char *p = s; *p;) {
        while (*p == ' ') p++;
        if (!strncmp(p, v, n) && (!p[n] || p[n] == ' ')) return 1;
        while (*p && *p != ' ') p++;
    }
    return 0;
}
static int pipe_ready(int fd, unsigned us) {
    uint32_t fds[32] = {0};
    if (fd < 0 || fd >= 1024) return -1;
    fds[(unsigned)fd / 32] = 1u << ((unsigned)fd % 32);
    struct timeval tv = {us / 1000000, (int)(us % 1000000)};
    return (int)mini_syscall(SYS_select, fd + 1, (long)fds, 0, 0, (long)&tv, 0);
}
static void child_send(int fd, const struct packet *p) {
    if (write(fd, p, sizeof(*p)) != sizeof(*p)) _exit(71);
}
static void reader(int fd, const char *device) {
    struct packet p = {0};
    int touch = open(device, O_RDONLY, 0);
    if (touch < 0) { p.tag = TM_ERROR; p.error = errno; child_send(fd, &p); _exit(72); }
    p.tag = TM_READY; child_send(fd, &p);
    for (;;) {
        ssize_t n = read(touch, &p.t, sizeof(p.t));
        if (n < 0 && errno == 4) continue; /* EINTR */
        if (n != sizeof(p.t)) {
            p.tag = TM_ERROR; p.error = n < 0 ? errno : -1000 - (int)n;
            child_send(fd, &p); close(touch); _exit(73);
        }
        p.tag = TM_EVENT; p.error = 0; child_send(fd, &p);
    }
}
int main(int argc, char **argv, char **envp) {
    (void)envp;
    unsigned count = 0, overflow = 0, reader_ready = 0, error = 0;
    unsigned down = 0, move = 0, up = 0, malformed = 0, mask = 0, peak = 0, orphan = 0, early = 0;
    uint64_t start = 0, end = 0, last_stamp = 0, began[10] = {0};
    int fds[2] = {-1, -1}, status = 0, reap = 0;
    pid_t child = -1;
    const char *device = HAKIOS_TOUCH_DEVICE;
    char args[1024] = {0}; size_t size = sizeof(args) - 1;
#ifdef TM_HOST_TEST
    if (argc != 2) return 64;
    device = argv[1];
    strcpy(args, "ziyi=1 ziyi_touch=1 ziyi_ufs_root=0 var_store=0 loader_return_after=30");
#else
    (void)argc; (void)argv;
    if (getpid() != 1) return 64; /* do not attach this monitor to a GUI session */
    int console = open("/dev/console", O_RDWR, 0);
    if (console >= 0) { dup2(console, 1); dup2(console, 2); if (console > 2) close(console); }
    if (sysctlbyname("kern.bootargs", args, &size, NULL, 0)) { puts("TM ERROR bootargs"); goto done; }
#endif
    (void)size;
    if (!arg_is(args, "ziyi=1") || !arg_is(args, "ziyi_touch=1") ||
        !arg_is(args, "ziyi_ufs_root=0") || !arg_is(args, "var_store=0") ||
        !arg_is(args, "loader_return_after=30") || arg_is(args, "ziyi_ufs_root=1")) {
        puts("TM ERROR boot-contract; no input opened"); goto done;
    }
    if (tm_timebase(&base) || !base.numer || !base.denom) { puts("TM ERROR timebase"); goto done; }
    start = micros(tm_now_ticks());
    printf("TM BEGIN mono_us=%llu window_ms=%u hold=%s timebase=%u/%u record_bytes=24 cap=%u\n",
        (unsigned long long)start, TM_WINDOW_MS, arg_is(args, "ziyi_touch_hold_ms=0") ? "0" : "default500",
        base.numer, base.denom, TM_CAP);
    if (pipe(fds) || (child = fork()) < 0) { puts("TM ERROR pipe/fork"); goto done; }
    if (child == 0) { close(fds[0]); reader(fds[1], device); _exit(74); }
    close(fds[1]); fds[1] = -1;
    struct packet p; size_t partial = 0;
    while ((end = micros(tm_now_ticks())) - start < (uint64_t)TM_WINDOW_MS * 1000) {
        int ready = pipe_ready(fds[0], 10000);
        if (ready < 0) { if (errno == 4) continue; error = 1; break; }
        if (!ready) continue;
        ssize_t n = read(fds[0], (uint8_t *)&p + partial, sizeof(p) - partial);
        if (n < 0 && errno == 4) continue;
        if (n <= 0) { error = 2; break; }
        partial += (size_t)n;
        if (partial != sizeof(p)) continue;
        partial = 0;
        if (p.tag == TM_READY) {
            reader_ready++;
            printf("TM READY mono_us=%llu owner=hold-one-2s-release-then-two-2s-release-separately cdev-open-not-hardware-PASS\n",
                (unsigned long long)micros(tm_now_ticks()));
        } else if (p.tag == TM_ERROR) {
            printf("TM ERROR reader=%d\n", p.error); error = 3; break;
        } else if (p.tag == TM_EVENT) {
            if (count < TM_CAP) captured[count++] = (struct captured){p.t, tm_now_ticks()};
            else overflow++;
        } else { error = 4; break; }
    }
    end = micros(tm_now_ticks());
    /* Only the reader is killed; PID1 remains alive for the existing 30s timer. */
    (void)mini_syscall(SYS_kill, child, 9, 0, 0, 0, 0);
    for (unsigned i = 0; i < 100; i++) {
        pid_t r = wait4(child, &status, 1, NULL); /* WNOHANG */
        if (r == child) { reap = 1; break; }
        if (r < 0) break;
        usleep(10000);
    }
    close(fds[0]); fds[0] = -1;
    for (unsigned i = 0; i < count; i++) {
        const struct hakios_touch *t = &captured[i].t;
        uint64_t when = micros(t->time), held = 0;
        const char *name = t->type == HAKIOS_TOUCH_DOWN ? "DOWN" : t->type == HAKIOS_TOUCH_MOVE ? "MOVE" :
            t->type == HAKIOS_TOUCH_UP ? "UP" : "OTHER";
        if (when < start) early++;
        if (!t->time || (last_stamp && t->time < last_stamp) || t->finger >= 10 ||
            t->type < HAKIOS_TOUCH_DOWN || t->type > HAKIOS_TOUCH_UP || t->x > 65535 || t->y > 65535) malformed++;
        else {
            unsigned bit = 1u << t->finger;
            if (t->type == HAKIOS_TOUCH_DOWN) {
                if (mask & bit) orphan++;
                mask |= bit; began[t->finger] = when; down++;
            } else {
                if (!(mask & bit)) orphan++;
                else held = when - began[t->finger];
                if (t->type == HAKIOS_TOUCH_MOVE) move++;
                else { mask &= ~bit; up++; }
            }
            unsigned active = 0; for (unsigned j = 0; j < 10; j++) active += (mask >> j) & 1;
            if (active > peak) peak = active;
        }
        last_stamp = t->time;
        printf("TM EVENT n=%u type=%s id=%u mono_us=%llu read_us=%llu held_us=%llu mask=%x\n", i, name, t->finger,
            (unsigned long long)when, (unsigned long long)micros(captured[i].read_at),
            (unsigned long long)held, mask);
    }
    printf("TM RESULT status=%s records=%u down=%u move=%u up=%u peak=%u final_mask=%x malformed=%u orphan=%u prewindow=%u overflow=%u reader_ready=%u reader_error=%u reaped=%d start_us=%llu end_us=%llu\n",
        error || malformed || overflow || !reap || reader_ready != 1 ? "INVALID" : down == 0 ? "NO_TOUCH_INPUT" : "OBSERVED_NOT_QUALIFIED",
        count, down, move, up, peak, mask, malformed, orphan, early, overflow, reader_ready, error, reap,
        (unsigned long long)start, (unsigned long long)end);
done:
#ifdef TM_HOST_TEST
    return 0;
#else
    puts("TM END waiting-existing-loader_return_after=30; no synthetic UP; no device writes");
    for (;;) usleep(1000000);
#endif
}
