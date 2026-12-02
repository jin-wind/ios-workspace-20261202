#ifndef ZIYI_MULTI_SENSOR_CODEC_H
#define ZIYI_MULTI_SENSOR_CODEC_H
#include "ssa_codec.h"
enum zsm_kind {ZSM_ACCEL,ZSM_GYRO,ZSM_MAG,ZSM_AMBIENT_LIGHT,ZSM_PROXIMITY,ZSM_KINDS};
extern const char *const zsm_types[ZSM_KINDS];
struct zsm_config {uint32_t message,rate_bits;};
struct zsm_value {uint64_t ticks;uint32_t status,count,bits[3],near,raw_adc;};
/* Actual attributes of the current fresh UID, never inferred from a donor. */
int zsm_choose(enum zsm_kind,const struct ssa_attrs *,struct zsm_config *);
int zsm_request(ssc_suid,struct zsm_config,uint8_t *,size_t,size_t *);
int zsm_decode(enum zsm_kind,uint32_t message,const uint8_t *,size_t,uint64_t,struct zsm_value *);
#endif
