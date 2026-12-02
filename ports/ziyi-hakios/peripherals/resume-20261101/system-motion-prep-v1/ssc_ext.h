#ifndef ZIYI_SSC_SYSTEM_EXT_H
#define ZIYI_SSC_SYSTEM_EXT_H
#include "../live-motion-v5/ssa_codec.h"
#define ZSP_CAL_EVENT 1022u
#define ZSP_ORIENT_EVENT 776u
#define ZSP_ON_CHANGE 514u
/* Coefficients are raw IEEE754 bits. Counts/presence are explicit; absent
 * values are NOT invented identity/zero calibration. No kernel FP. */
struct zsp_cal3 {
 uint32_t bias[3],scale[3],matrix[9];
 uint32_t nbias,nscale,nmatrix,status,has_cal_id,cal_id;
};
enum zsp_origin {ZSP_UNKNOWN=0,ZSP_FACTORY_ALREADY_APPLIED,ZSP_DYNAMIC_CORRECTION};
enum zsp_kind {ZSP_GYRO_CAL,ZSP_MAG_CAL,ZSP_DEVICE_ORIENT,ZSP_KINDS};
extern const char *const zsp_types[ZSP_KINDS];
int zsp_cal3_decode(const uint8_t *,size_t,struct zsp_cal3 *);
enum zsp_origin zsp_cal_origin(const struct ssa_attrs *);
int zsp_orient_decode(const uint8_t *,size_t,int32_t *);
/* Exact enum conversion, no accelerometer heuristic, no fabricated face-up or
 * north. -1 maps UNKNOWN. Actual DSP SUID/event/pose still need native proof. */
unsigned zsp_orient_uidevice(int32_t see_state);
int zsp_lookup(enum zsp_kind,uint8_t *,size_t,size_t *);
int zsp_onchange_request(enum zsp_kind,const struct ssa_attrs *,ssc_suid,uint8_t *,size_t,size_t *);
#endif
