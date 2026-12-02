/* HOST only: execute the actual GC02M1 off/packetstop/on helpers. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stddef.h>
#define ZMI_OK 0
#define ZMI_IO (-5)
#define CSID(x) (x)
static struct {bool poison;} zmn_hw;
static struct {uint64_t deadline;int off;bool stopped,stream_attempted;} zmrx;
static bool zmd_source_quiet;
static unsigned off_calls,on_calls,delays,packet_reads;
static bool fail_off,fail_on,moving;
static uint64_t now;
static uint64_t zmn_now(void *p){(void)p;return now;}
static int zmrx_delay(void *p,uint32_t n){(void)p;assert(n==100000||n==10000);now+=n;++delays;return 0;}
static uint32_t rd(unsigned reg)
{
    if(reg==0x160)return 100+((packet_reads++&&moving)?1:0);
    return 0;
}
static void say(const char *fmt,...){(void)fmt;}
enum {off,on};
static int table(unsigned t)
{if(t==off){++off_calls;return fail_off?-5:0;}++on_calls;return fail_on?-5:0;}
#define ZMRX_TABLE(t) table(t)
#include "macro_dma_order.inc"
static void reset(void)
{
    zmn_hw.poison=zmrx.stopped=zmrx.stream_attempted=zmd_source_quiet=fail_off=fail_on=moving=false;
    off_calls=on_calls=delays=packet_reads=0;now=0;zmrx.off=0;
}
int main(void)
{
    reset();assert(!zmd_source_on()&&!on_calls); /* cannot start before qualified standby */
    assert(zmd_source_off()&&off_calls==1&&delays==2&&packet_reads==2&&zmd_source_quiet);
    assert(zmd_source_off()&&off_calls==1); /* final duplicate cleanup is a no-write reuse */
    assert(zmd_source_on()&&on_calls==1&&!zmd_source_quiet&&zmrx.stream_attempted&&!zmrx.stopped);
    assert(!zmd_source_on()&&on_calls==1); /* no retry while source could already be live */
    packet_reads=0;assert(zmd_source_off()&&off_calls==2&&zmd_source_quiet);
    reset();fail_off=true;assert(!zmd_source_off()&&!zmd_source_quiet&&!packet_reads);
    reset();moving=true;assert(!zmd_source_off()&&!zmd_source_quiet&&zmrx.off==ZMI_IO);
    reset();assert(zmd_source_off());fail_on=true;
    assert(!zmd_source_on()&&!zmd_source_quiet&&zmrx.stream_attempted);
    packet_reads=0;assert(zmd_source_off()&&off_calls==2&&zmd_source_quiet);
    reset();zmn_hw.poison=true;assert(!zmd_source_off()&&!off_calls&&!zmd_source_on()&&!on_calls);
    puts("PASS HOST GC02M1 order helpers: real stop delays/stable counter, no early/repeated on, partial-on cleanup, no writes under poison.");
    return 0;
}
