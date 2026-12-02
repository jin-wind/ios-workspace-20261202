/* SPDX-License-Identifier: GPL-2.0-only
 * Narrow GC02M1 wire/RX contracts. No MMIO, fake driver or device registration.
 * Register sequences are generated from the saved local module, not this file.
 */
#ifndef ZIYI_MACRO_RX_CONTRACT_H
#define ZIYI_MACRO_RX_CONTRACT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "macro_hw.h"
/* The kernel TU has already included these through its rear RX helper.
 * Standalone host tests supply bsd/dev as an include search path. */
#ifndef ZIYI_LITE570_REGS_H
#include "ziyi_lite570_regs.h"
#endif

struct zmrx_entry {
    uint16_t reg,value;
    uint8_t address_bytes,data_bytes;
    uint32_t delay_us;
};
struct zmrx_table { const char *name;const struct zmrx_entry *entries;unsigned count; };
static inline unsigned zmrx_encode(const struct zmrx_entry *e,uint8_t tx[2])
{
    if(!e||!tx||e->address_bytes!=1||e->data_bytes!=1||e->reg>255||e->value>255)return 0;
    tx[0]=(uint8_t)e->reg;tx[1]=(uint8_t)e->value;return 2;
}
/* Called on the actual one-read result, never on a boot arg/proof flag. */
static inline bool zmrx_id_matches(const struct zmi_result *r)
{
    return r&&r->id_reads==1&&r->received==2&&r->rx[0]==0x02&&r->rx[1]==0xe0&&
        r->observed==0x02e0&&r->id_match&&!r->primary_error&&!r->uncertain&&!r->clock_failed;
}
struct zmrx_stats { uint32_t packets,ecc,crc,irq,header,header1,footer; };
static inline bool zmrx_packets_valid(struct zmrx_stats a,struct zmrx_stats b,struct zmrx_stats c)
{
    const uint32_t errors=ZC_CSID_RX_FATAL_ERR_MASK|ZC_CSID_RX_PART_FATAL_ERR_MASK|
        ZC_CSID_RX_NON_FATAL_ERR_MASK|ZC_CSID_RX_DATA_ERRORS;
    return a.packets==0&&b.packets>0&&c.packets>b.packets&&c.packets!=UINT32_MAX&&
        !a.ecc&&!b.ecc&&!c.ecc&&!a.crc&&!b.crc&&!c.crc&&
        !((a.irq|b.irq|c.irq)&errors)&&
        (b.header&0xffffffu)==0x2b07d0u&&(c.header&0xffffffu)==0x2b07d0u;
}
#endif
