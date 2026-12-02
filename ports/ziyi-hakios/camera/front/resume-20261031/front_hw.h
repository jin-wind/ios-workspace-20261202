/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ZIYI_FRONT_HW_H
#define ZIYI_FRONT_HW_H
#include "front_id.h"

/* Actual register backend. Callbacks are only ordered physical MMIO and fixed
 * PM8008 register transport, not opaque "power sensor" mocks in production.
 * Caller owns ALL camera paths and has acknowledged the exact parent votes.
 * PMIC reset/command-db/RPMh are reused outside this module by front_probe.inc.
 * None of these functions touches CSI, SMMU, frame DMA, UFS or an actuator. */
struct zfh_io {
    void *ctx;
    bool (*read32)(void *,uint64_t,uint32_t *);
    bool (*write32)(void *,uint64_t,uint32_t);
    uint64_t (*now_us)(void *);
    void (*delay_us)(void *,uint32_t);
    bool (*pm_read)(void *,uint8_t,uint16_t,uint8_t *,unsigned,uint32_t timeout_us);
    bool (*pm_write)(void *,uint8_t,uint16_t,const uint8_t *,unsigned,uint32_t timeout_us);
    void (*log)(void *,const char *,uint64_t,uint64_t);
};
#define ZFH_MAX_RW 48u
struct zfh_rw { uint64_t pa; uint32_t mask,before,last; bool touched; };
struct zfh_rcg { uint32_t cmd,before[4],last[4]; bool saved,touched; };
struct zfh_ldo { uint16_t base; uint8_t before[4],last[4]; bool saved,touched; };
struct zfh {
    struct zfh_io io;
    const struct zfi_profile *p;
    struct zfh_rw rw[ZFH_MAX_RW]; unsigned nrw;
    struct zfh_rcg rcg[3]; /* slow AHB, selected CCI, selected MCLK */
    struct zfh_ldo ldo[3];
    uint32_t cci_version,expected_cci_version,cci_irq,cci_fifo,cci_sid;
    uint32_t timing_before[5],timing_last[5],mask_before[2];
    uint8_t chip_before,chip_last;
    bool initialized,opened,sensor_ready,sensor_lease,poison,clock_fault;
    bool cci_saved,cci_touched,cci_active,chip_saved,chip_touched;
    bool clocks_restored,sensor_restored;
    uint64_t last_time,pm_deadline;
    int error;
};

int zfh_init(struct zfh *,const struct zfh_io *,enum zfi_role);
/* Stage1: MMIO reads ONLY; never touches gated CAMCC/CCI. Outputs exact skips.
 * PM8008 register reads are staged separately after the existing reset report. */
int zfh_survey(struct zfh *);
/* Before any PM8008 reset or parent vote, reject live camera GPIOs. */
int zfh_preflight(struct zfh *);
/* Read-only PMIC transactions after reset qualification, BEFORE parent votes. */
int zfh_pm_qualify(struct zfh *);
/* Stage2: parent votes must already be ACKed. Reversible clocks/pinctrl, CCI
 * selected-master reset, PM8008 READS only. No LDO/chip-enable sensor writes.
 * expected_version=0 => version discovery, cannot run ID; MAIN pins observed
 * value for a later stage3 image. No guessed revision allowlist/scan. */
int zfh_open(struct zfh *,uint32_t expected_version);
/* Valid only after open with a matching nonzero expected version. */
struct zfi_ops zfh_sensor_ops(struct zfh *);
/* Restores clocks/pins/CCI selected master's saved RW config after sensor off.
 * Does not withdraw unknown RPMh votes. Never ungate/restore with uncertain CCI.
 * A poisoned instance must remain quarantined until MAIN's platform recovery. */
int zfh_close(struct zfh *);
#endif
