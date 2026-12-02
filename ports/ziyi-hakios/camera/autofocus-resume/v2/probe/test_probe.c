/* A handful of host fixtures; NEVER hardware, no per-device calibration here. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#ifndef __unused
#define __unused __attribute__((unused))
#endif
typedef int wait_result_t;
typedef int thread_t;
typedef int kern_return_t;
#define KERN_SUCCESS 0
static struct bus { unsigned sda,scl; } sensor;
static struct { bool initialized;struct { bool valid; } reset; } cam_p;
static int cam_r;
static uint8_t module_bytes[37], af_bytes[29];
static unsigned requested, conflict, powers, reads, finishes, resets, starts;
static bool fail_pmic,fail_vio,fail_restore;
static unsigned fail_read;
static char logbuf[4096];static size_t loglen;
static void say(const char *fmt,...)
{
    va_list ap;va_start(ap,fmt);
    int n=vsnprintf(logbuf+loglen,sizeof(logbuf)-loglen,fmt,ap);va_end(ap);
    assert(n>=0 && (size_t)n<sizeof(logbuf)-loglen);loglen+=(size_t)n;
}
static bool cam_pmic_ready(bool write,const char **stage)
{ assert(write);(void)stage;cam_p.initialized=true;cam_p.reset.valid=true;return !fail_pmic; }
static bool vio_on(void) { powers++;return !fail_vio; }
static bool vio_restore(void) { finishes++;return !fail_restore; }
static int zcp_pm8008_reset_restore(void *p,void *r)
{ assert(p==&cam_p && r==&cam_r);resets++;return 0; }
static bool transfer(void *b,uint8_t a,const uint8_t *out,unsigned no,uint8_t *in,unsigned ni)
{
    assert(b==&sensor && a==0x51 && no==2 && in);
    assert(reads<2 && out[0]==0);
    if(!reads) { assert(out[1]==0 && ni==37);memcpy(in,module_bytes,ni); }
    else { assert(out[1]==0x27 && ni==29);memcpy(in,af_bytes,ni); }
    reads++;return reads!=fail_read;
}
/* The build script extracts the unchanged real get(): its tx is only the
 * two-byte EEPROM pointer, repeated START then read; no EEPROM data byte. */
#include "real_get.inc"
static bool PE_parse_boot_argn(const char *key,void *out,unsigned n)
{
    assert(n==4);
    if(!strcmp(key,"ziyi_eeprom_af")) { *(uint32_t *)out=requested;return requested!=0; }
    if(!strcmp(key,"ziyi_camdev")) { *(uint32_t *)out=conflict;return conflict!=0; }
    return false;
}
static kern_return_t kernel_thread_start(void (*fn)(void *,wait_result_t),void *arg,thread_t *t)
{ starts++;*t=1;fn(arg,0);return 0; }
static void thread_deallocate(thread_t t) { assert(t==1); }
static thread_t current_thread(void) { return 1; }
static void thread_terminate(thread_t t) { assert(t==1); }
#include "ziyi_eeprom_af_probe.inc"
static void reset(void)
{
    sensor.sda=72;sensor.scl=73;cam_p.initialized=cam_p.reset.valid=false;
    requested=1;conflict=powers=reads=finishes=resets=starts=fail_read=0;
    fail_pmic=fail_vio=fail_restore=zeep_started=false;
    loglen=0;logbuf[0]=0;
    memset(module_bytes,0,sizeof(module_bytes));memset(af_bytes,0,sizeof(af_bytes));
    module_bytes[0]=module_bytes[1]=1;module_bytes[8]=0xed;
    module_bytes[0x24]=(uint8_t)(zeep_sum(module_bytes,1,0x23)%255+1);
    af_bytes[0]=1;af_bytes[6]=2;af_bytes[7]=0xbc; /* macro700, inf340: SYNTHETIC */
    af_bytes[10]=1;af_bytes[11]=0x54;
    af_bytes[28]=(uint8_t)(zeep_sum(af_bytes,1,27)%255+1);
}
int main(int argc,char **argv)
{
    assert(argc==2);
    reset();requested=0;assert(!zeep_dispatch() && !starts && !powers && !reads);
    reset();requested=2;assert(zeep_dispatch() && !starts && !powers && !reads);
    reset();conflict=1;assert(zeep_dispatch() && !starts && !powers && !reads);
    reset();assert(zeep_dispatch() && starts==1 && powers==1 && reads==2 && finishes==1 && resets==1);
    assert(strstr(logbuf,"confirmed_bytes=66") && strstr(logbuf,"inf=340 macro=700 delta=360") && strstr(logbuf,"af_ok=1"));
    FILE *f=fopen(argv[1],"w");assert(f);
    fputs("SYNTHETIC HOST FIXTURE — NOT A NATIVE EEPROM READ\n",f);fputs(logbuf,f);assert(!fclose(f));
    assert(zeep_dispatch() && starts==1 && reads==2); /* one-shot */
    reset();fail_pmic=true;assert(zeep_dispatch() && !powers && !reads && resets==1);
    reset();fail_vio=true;assert(zeep_dispatch() && !reads && finishes==1 && resets==1);
    reset();fail_read=1;assert(zeep_dispatch() && reads==1 && !strstr(logbuf,"AF27") && strstr(logbuf,"read_ok=0"));
    reset();fail_read=2;assert(zeep_dispatch() && reads==2 && !strstr(logbuf,"AF27") && strstr(logbuf,"confirmed_bytes=37"));
    reset();af_bytes[28]^=1;assert(zeep_dispatch() && reads==2 && strstr(logbuf,"af_ok=0") && strstr(logbuf,"read_ok=1"));
    reset();fail_restore=true;assert(zeep_dispatch() && reads==2 && !resets && strstr(logbuf,"reset_rc=-1"));
    reset();sensor.sda=73;assert(zeep_dispatch() && !reads && finishes==1);
    puts("PASS 11 targeted host cases: default-off/conflict/one-shot/fixed read ranges/failures/cleanup; no device access");
}
