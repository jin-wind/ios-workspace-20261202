/* Only used by host FIFO process tests; never linked into the static phone binary. */
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <mach/mach_time.h>
#define SYS_select 93
#define SYS_kill 37
static long mini_syscall(long n, long a, long b, long c, long d, long e, long f) {
    (void)c; (void)d; (void)f;
    if (n == SYS_select) return select((int)a, (fd_set *)b, NULL, NULL, (struct timeval *)e);
    if (n == SYS_kill) return kill((pid_t)a, (int)b);
    errno = EINVAL; return -1;
}
uint64_t tm_now_ticks(void) { return mach_absolute_time(); }
struct tm_base;
int tm_timebase(struct tm_base *b) { return mach_timebase_info((mach_timebase_info_t)b); }
