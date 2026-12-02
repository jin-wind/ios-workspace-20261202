/* SPDX-License-Identifier: GPL-2.0-only
 * ID-only types for the reused rear/front journal. No CCI/CSI/DMA backend.
 * Stock power steps and board profile are generated LOCAL-ONLY, not in Git.
 */
#ifndef ZIYI_MACRO_HW_H
#define ZIYI_MACRO_HW_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum zmi_kind { ZMI_MCLK=0, ZMI_VANA=1, ZMI_VIO=3, ZMI_RESET=8 };
enum zmi_status {
    ZMI_OK=0, ZMI_ARGUMENT=-1, ZMI_USED=-2, ZMI_BUSY=-3,
    ZMI_UNQUALIFIED=-4, ZMI_IO=-5, ZMI_TIMEOUT=-6, ZMI_CLOCK=-7,
    ZMI_SHORT=-8, ZMI_ID_MISMATCH=-9, ZMI_RESTORE=-10, ZMI_UNCERTAIN=-11
};
enum zmi_phase { ZMI_NONE, ZMI_PREPARE, ZMI_POWER_UP, ZMI_READ_ID,
                 ZMI_POWER_DOWN, ZMI_FINISH };
#define ZMI_RUN_BUDGET_US 250000u
#define ZMI_CLEANUP_BUDGET_US 150000u
#define ZMI_CALL_LIMIT_US 20000u
#define ZMI_FINISH_LIMIT_US 100000u
#define ZMB_SDA 74u
#define ZMB_SCL 75u
#define ZMB_PIN_ORDER_TRIAL 7475u
#define ZMB_READ_CAP_US 40000u
/* This pair is from saved DT; order is NOT native-qualified. No auto-swap. */
struct zmi_step { uint32_t kind,value,delay_us; };
struct zmi_rail { uint32_t kind,pm_base,microvolts; };
struct zmi_read_contract {
    uint8_t address_7bit,tx[2],tx_count,rx_count;
    uint16_t expected,mask;
};
struct zmi_profile {
    uint32_t reset_gpio,vana_gpio,vana_ramp_us,mclk_gpio,mclk_cmd,mclk_branch;
    struct zmi_read_contract id;
    const struct zmi_step *up,*down;
    unsigned up_count,down_count;
    const struct zmi_rail *rails;
    unsigned rail_count;
};
struct zmi_result {
    enum zmi_phase failed_phase,cleanup_failed_phase;
    unsigned failed_step,cleanup_failed_step,attempted_kinds,up_completed,down_completed,id_reads;
    int primary_error,cleanup_error,status;
    uint8_t rx[2];size_t received;uint16_t observed;
    bool id_match,cleanup_complete,uncertain,clock_failed;
};
struct zmh_io {
    void *ctx;
    bool (*read32)(void *,uint64_t,uint32_t *);
    bool (*write32)(void *,uint64_t,uint32_t);
    uint64_t (*now_us)(void *);
    void (*delay_us)(void *,uint32_t);
    bool (*pm_read)(void *,uint8_t,uint16_t,uint8_t *,unsigned,uint32_t);
    bool (*pm_write)(void *,uint8_t,uint16_t,const uint8_t *,unsigned,uint32_t);
    void (*log)(void *,const char *,uint64_t,uint64_t);
};
#define ZMH_MAX_RW 48u
struct zmh_rw { uint64_t pa;uint32_t mask,before,last;bool touched; };
struct zmh_rcg { uint32_t cmd,before[4],last[4];bool saved,touched; };
struct zmh_ldo { uint16_t base;uint8_t before[4],last[4];bool saved,touched; };
struct zmh {
    struct zmh_io io;const struct zmi_profile *p;
    struct zmh_rw rw[ZMH_MAX_RW];unsigned nrw;
    struct zmh_rcg rcg[3]; /* Index2 = selected MCLK, as in reused journal. */
    struct zmh_ldo ldo[1]; /* Only macro L6, never front L1/L4 or rear L5. */
    uint8_t chip_before,chip_last;
    bool initialized,opened,sensor_ready,sensor_lease,poison,clock_fault;
    bool chip_saved,chip_touched,clocks_restored,sensor_restored;
    uint64_t last_time,pm_deadline;
    int error;
};
typedef int (*zmb_read_once_fn)(struct zmh *,uint8_t rx[2],size_t *received);
#endif
