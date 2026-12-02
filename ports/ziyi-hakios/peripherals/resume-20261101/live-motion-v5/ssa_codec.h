#ifndef ZIYI_SSA_CODEC_H
#define ZIYI_SSA_CODEC_H
#include "ssc_codec.h"
#define SSA_ATTR_REQ 1u
#define SSA_DISABLE 10u
#define SSA_ATTR_EVENT 128u
#define SSA_ERROR_EVENT 130u
#define SSA_CONFIG 513u
#define SSA_PHYSICAL_EVENT 768u
#define SSA_SAMPLE_EVENT 1025u
#define SSA_RATES 32u
/* IEEE754 bits, not kernel floating point. No conversion/axis transform here. */
struct ssa_attrs {
    uint32_t seen, count, integer_wire_mask, rate[SSA_RATES], nrates;
    char name[96], vendor[96], type[64];
    unsigned available, physical;
    uint64_t stream_type, version;
};
struct ssa_sample { uint32_t xyz[3], status; uint64_t timestamp; };
struct ssa_event { uint32_t message_id; uint64_t timestamp; const uint8_t *payload; size_t bytes; };
struct ssa_report { uint64_t client; ssc_suid source; unsigned count; struct ssa_event event[SSC_MAX_EVENTS]; };
/* QMI body, same qualified framing; optional IDL TLV0x10 requests jumbo reports. */
int ssa_request(ssc_suid target,uint32_t msg,uint32_t rate_bits,uint8_t *,size_t,size_t *);
/* All decoders transactional. Report payload pointers borrow input only. */
int ssa_report_decode(uint16_t msg,const uint8_t *,size_t,struct ssa_report *);
int ssa_attrs_decode(const uint8_t *,size_t,struct ssa_attrs *);
int ssa_sample_decode(const uint8_t *,size_t,uint64_t timestamp,struct ssa_sample *);
int ssa_error_decode(const uint8_t *,size_t,uint32_t *);
/* Lowest explicitly advertised finite positive rate in [1,400]Hz; no default.
 * Requires actual type=accel, available=true, streaming=0. */
uint32_t ssa_pick_rate(const struct ssa_attrs *);
/* Typed physical gyro/mag path: minimum positive finite board-advertised
 * float, no guessed/default/capped rate. Original accel entry stays unchanged. */
uint32_t ssa_pick_rate_typed(const struct ssa_attrs *,const char *expected_type);
int ssa_request_typed(ssc_suid,uint32_t msg,uint32_t rate_bits,uint8_t *,size_t,size_t *);
#endif
