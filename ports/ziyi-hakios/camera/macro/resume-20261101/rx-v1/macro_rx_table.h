/* SPDX-License-Identifier: GPL-2.0-only
 * Exact ordered table writer shared by production and the small host test.
 * No coalescing, page deduplication, reg-width guessing, gain or retries.
 */
#ifndef ZIYI_MACRO_RX_TABLE_H
#define ZIYI_MACRO_RX_TABLE_H
#include "macro_rx_contract.h"
struct zmrx_table_io {
    void *ctx;
    uint64_t (*now)(void *);
    int (*write2)(void *,const uint8_t tx[2]);
    int (*delay)(void *,uint32_t);
};
struct zmrx_table_result { unsigned attempted,acked;int rc; };
static inline int zmrx_write_table(const struct zmrx_table_io *io,const struct zmrx_table *t,
                                  uint64_t deadline,struct zmrx_table_result *r)
{
    if(!io||!io->now||!io->write2||!io->delay||!t||!t->entries||!t->count||!r)return ZMI_ARGUMENT;
    *r=(struct zmrx_table_result){0};
    /* Detect an invalid/truncated entry before the first write, not midway. */
    for(unsigned i=0;i<t->count;++i) {
        uint8_t tx[2];if(!zmrx_encode(&t->entries[i],tx))return r->rc=ZMI_ARGUMENT;
    }
    for(unsigned i=0;i<t->count;++i) {
        uint8_t tx[2];(void)zmrx_encode(&t->entries[i],tx);
        uint64_t before=io->now(io->ctx);if(before>=deadline)return r->rc=ZMI_TIMEOUT;
        ++r->attempted;r->rc=io->write2(io->ctx,tx);if(r->rc)return r->rc;++r->acked;
        uint64_t now=io->now(io->ctx);
        if(now<before)return r->rc=ZMI_CLOCK;
        if(now>deadline||t->entries[i].delay_us>deadline-now)return r->rc=ZMI_TIMEOUT;
        if(t->entries[i].delay_us) {
            r->rc=io->delay(io->ctx,t->entries[i].delay_us);if(r->rc)return r->rc;
            uint64_t after=io->now(io->ctx);
            if(after<now||after-now<t->entries[i].delay_us)return r->rc=ZMI_CLOCK;
            if(after>deadline)return r->rc=ZMI_TIMEOUT;
        }
    }
    return ZMI_OK;
}
#endif
