#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <sys/types.h>
#include "ziyi_haptic_abi.h"
static char capture[4096];static size_t used;
static ssize_t capture_write(int fd,const void*p,size_t n){(void)fd;assert(used+n<sizeof(capture));memcpy(capture+used,p,n);used+=n;capture[used]=0;return (ssize_t)n;}
#define write capture_write
struct out {
	int fd;
	int total;
	size_t used;
	char buf[256];
};

static void
out_flush(struct out *o)
{
	size_t done = 0;

	while (done < o->used) {
		ssize_t n = write(o->fd, o->buf + done, o->used - done);

		if (n <= 0) {
			break;
		}
		done += (size_t)n;
	}
	o->used = 0;
}

static void
out_char(struct out *o, char c)
{
	if (o->used == sizeof(o->buf)) {
		out_flush(o);
	}
	o->buf[o->used++] = c;
	o->total++;
}

static void
out_field(struct out *o, const char *s, size_t len, int width, int left, char pad)
{
	int fill = width > (int)len ? width - (int)len : 0;

	while (!left && fill-- > 0) {
		out_char(o, pad);
	}
	while (len--) {
		out_char(o, *s++);
	}
	while (left && fill-- > 0) {
		out_char(o, ' ');
	}
}

int
mini_vdprintf(int fd, const char *format, va_list ap)
{
	struct out o = { .fd = fd };

	for (const char *p = format; *p; p++) {
		char digits[24], pad = ' ';
		int left = 0, width = 0, longs = 0, base = 10, negative = 0, upper = 0;
		unsigned long long value;
		size_t len;

		if (*p != '%') {
			out_char(&o, *p);
			continue;
		}
		for (p++; *p == '-' || *p == '0'; p++) {
			if (*p == '-') {
				left = 1;
			} else {
				pad = '0';
			}
		}
		for (; *p >= '0' && *p <= '9'; p++) {
			width = width * 10 + (*p - '0');
		}
		for (; *p == 'l' || *p == 'z'; p++) {
			longs++;
		}

		switch (*p) {
		case '%':
			out_char(&o, '%');
			continue;
		case 'c':
			digits[0] = (char)va_arg(ap, int);
			out_field(&o, digits, 1, width, left, ' ');
			continue;
		case 's': {
			const char *s = va_arg(ap, const char *);

			if (!s) {
				s = "(null)";
			}
			out_field(&o, s, strlen(s), width, left, ' ');
			continue;
		}
		case 'd':
		case 'i': {
			long long v = longs ? va_arg(ap, long long) : va_arg(ap, int);

			negative = v < 0;
			value = negative ? 0ULL - (unsigned long long)v : (unsigned long long)v;
			break;
		}
		case 'p':
			longs = 1;
			base = 16;
			value = va_arg(ap, unsigned long long);
			break;
		case 'X':
			upper = 1;
			/* fall through */
		case 'x':
			base = 16;
			/* fall through */
		case 'u':
			value = longs ? va_arg(ap, unsigned long long) : va_arg(ap, unsigned int);
			break;
		default:
			/* unknown conversion: show it as written */
			out_char(&o, '%');
			if (*p) {
				out_char(&o, *p);
			} else {
				p--;
			}
			continue;
		}

		len = sizeof(digits);
		do {
			unsigned digit = (unsigned)(value % (unsigned)base);

			digits[--len] = (char)(digit < 10 ? '0' + digit : (upper ? 'A' : 'a') + digit - 10);
			value /= (unsigned)base;
		} while (value);
		if (negative) {
			if (pad == '0' && !left) {
				/* the sign goes before the zero padding */
				out_char(&o, '-');
				width = width > 0 ? width - 1 : 0;
			} else {
				digits[--len] = '-';
			}
		}
		out_field(&o, digits + len, sizeof(digits) - len, width, left, left ? ' ' : pad);
	}
	out_flush(&o);
	return o.total;
}

#undef write
static int captured_printf(const char*f,...){va_list a;va_start(a,f);int n=mini_vdprintf(1,f,a);va_end(a);return n;}
#define printf captured_printf
static bool hp_valid(const struct ziyi_haptic_status *s) {
 return s->version==1 && s->size==128 && s->capabilities==ZH_CAP_PCM_TO_STOCK_TAP &&
  s->max_ms==100 && s->gain_cap==0x20 && s->queue_capacity==4 &&
  (s->flags&(ZH_STATUS_READY|ZH_STATUS_OPEN))==(ZH_STATUS_READY|ZH_STATUS_OPEN) &&
  !(s->flags&ZH_STATUS_FAULT) && !(s->flags&~15u);
}
static bool hp_done(const struct ziyi_haptic_status *s) {
 return hp_valid(s) && !(s->flags&ZH_STATUS_ACTIVE) && !s->queued && s->accepted==1 && s->started==1 &&
  s->go_attempts==1 && s->completed==1 && !s->coalesced && !s->dropped && !s->cancelled && s->pcm_bytes==4 &&
  s->last_seq==1 && s->completed_seq==1 && !s->last_error && s->last_duration_us>0 && s->last_duration_us<=100000 &&
  (s->last_states&1u) && (s->last_states&~((1u<<10)|1u)); /* actual active state AND standby */
}
static void old_print(const char *phase,const struct ziyi_haptic_status *s) {
 printf("HAP1 %s flags=%#x queued=%u accepted=%llu coalesced=%llu dropped=%llu started=%llu GO=%llu completed=%llu cancelled=%llu bytes=%llu seq=%llu completed_seq=%llu states=%#x error=%u controller_us=%llu\n",phase,s->flags,s->queued,
  (unsigned long long)s->accepted,(unsigned long long)s->coalesced,(unsigned long long)s->dropped,
  (unsigned long long)s->started,(unsigned long long)s->go_attempts,(unsigned long long)s->completed,
  (unsigned long long)s->cancelled,(unsigned long long)s->pcm_bytes,(unsigned long long)s->last_seq,
  (unsigned long long)s->completed_seq,s->last_states,s->last_error,(unsigned long long)s->last_duration_us);
}
static void fixed_print(const char *phase,const struct ziyi_haptic_status *s) {
 printf("HAP1 %s flags=0x%x queued=%u accepted=%llu coalesced=%llu dropped=%llu started=%llu GO=%llu completed=%llu cancelled=%llu bytes=%llu seq=%llu completed_seq=%llu states=0x%x error=%u controller_us=%llu\n",phase,s->flags,s->queued,
  (unsigned long long)s->accepted,(unsigned long long)s->coalesced,(unsigned long long)s->dropped,
  (unsigned long long)s->started,(unsigned long long)s->go_attempts,(unsigned long long)s->completed,
  (unsigned long long)s->cancelled,(unsigned long long)s->pcm_bytes,(unsigned long long)s->last_seq,
  (unsigned long long)s->completed_seq,s->last_states,s->last_error,(unsigned long long)s->last_duration_us);
}
#undef printf
int main(void){
 struct ziyi_haptic_status s={.version=1,.size=128,.capabilities=1,.flags=9,.max_ms=100,.gain_cap=32,.queue_capacity=4,.accepted=1,.started=1,.go_attempts=1,.completed=1,.pcm_bytes=4,.last_seq=1,.completed_seq=1,.last_duration_us=70084,.last_states=0x881};
 struct ziyi_haptic_status saved=s;assert(hp_done(&s));old_print("ONE_CONTROLLER_COMPLETED",&s);
 const char*expected="HAP1 ONE_CONTROLLER_COMPLETED flags=%#x queued=9 accepted=0 coalesced=1 dropped=0 started=0 GO=1 completed=1 cancelled=1 bytes=0 seq=4 completed_seq=1 states=%#x error=1 controller_us=2177\n";
 assert(!strcmp(capture,expected)&&!memcmp(&s,&saved,sizeof(s))&&hp_done(&s));puts("HOST reproduced frozen libmini native malformed line exactly; hp_done remains true independently of printing.");
 used=0;capture[0]=0;fixed_print("ONE_CONTROLLER_COMPLETED",&s);
 assert(strstr(capture,"flags=0x9 queued=0 accepted=1 coalesced=0 dropped=0 started=1 GO=1 completed=1 cancelled=0 bytes=4 seq=1 completed_seq=1 states=0x881 error=0 controller_us=70084"));
 s.cancelled=1;assert(!hp_done(&s));s.cancelled=0;s.last_error=1;assert(!hp_done(&s));s.last_error=0;s.go_attempts=2;assert(!hp_done(&s));
 puts("HOST format-only replacement prints correct values; altered completion/error/multiple-GO cannot pass actual predicate. Synthetic fixture, NOT recovered raw native status.");return 0;}
