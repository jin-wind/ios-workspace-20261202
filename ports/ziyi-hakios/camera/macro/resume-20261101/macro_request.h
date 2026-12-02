/* SPDX-License-Identifier: MIT. No I/O; shared by the boot gate and host tests. */
#ifndef ZIYI_MACRO_REQUEST_H
#define ZIYI_MACRO_REQUEST_H
#include <stdbool.h>
#include <stdint.h>
struct zmb_request {
    uint32_t stage,ziyi,hello,seconds,pin_trial,keep_votes,conflicts;
    bool ram_root,started;
};
static const char *const zmb_conflicts[]={
    "ziyi_front_stage","ziyi_front_bb_id","ziyi_front_rx","ziyi_front_dma",
    "ziyi_camera_id","ziyi_camdev","ziyi_camdev_test","ziyi_cam_uw","cam",
    "ziyi_af","ziyi_eeprom_af","ziyi_ufs_root","var_store","ziyi_var_store",
    "ziyi_var_test","ziyi_root_write","ziyi_touch","ziyi_keys","gpu","metal","wifi",
    "ziyi_wifi","ziyi_wifi_connect","adsp","adsp_step","modem","mpss","ziyi_fg_geni",
    "ziyi_haptic"
};
static inline bool zmb_request_allowed(const struct zmb_request *q)
{
    /* stage2 is deliberately CLOSED until MAIN supplies actual ID/cleanup evidence. */
    return q && q->stage==1 && q->ziyi==1 && q->hello==1 && q->ram_root &&
        q->seconds>=10 && q->seconds<=60 && q->pin_trial==7475 &&
        q->keep_votes==1 && !q->conflicts && !q->started;
}
#endif
