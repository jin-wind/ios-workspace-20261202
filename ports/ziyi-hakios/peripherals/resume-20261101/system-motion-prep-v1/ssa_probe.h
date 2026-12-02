#ifndef ZIYI_SSA_PROBE_H
#define ZIYI_SSA_PROBE_H
#include "ssc_ext.h"
#define SSA_PORT 0x5301u
#define SSA_WORK_MS 10000u
#define SSA_STREAM_MS 3000u
#define SSA_SAMPLES 8u
enum ssa_phase {SSA_OFF,SSA_ATTR,SSA_STREAM_CONFIG,SSA_STREAM,SSA_DISABLING,SSA_CLOSE,SSA_DONE};
struct ssa_probe;
struct ssa_io {
 void *cookie;
 int (*send)(void *,uint32_t kind,uint32_t from,uint32_t node,uint32_t port,const void *,uint32_t);
 void (*log)(void *,const char *,const struct ssa_probe *);
 /* Only validated real samples after CONFIG ACK; NULL until actual HID integration. */
 void (*sample)(void *,const struct ssa_sample *);
};
struct ssa_probe {
 struct ssa_io io;enum ssa_phase phase;ssc_suid uid;
 const char *expected_type; /* NULL = original accel contract */
 uint32_t local_port,max_samples,stream_limit_ms,work_limit_ms;
 uint32_t local,node,port,rate,tx,rx,ignored,samples,reliable,bad_samples,pre_ack,unknown_events;
 uint32_t remote_error,unknown_id;unsigned ack,have_client,have_event_client,have_attrs,live,config_sent,disable_ack,closes;
 uint16_t transaction;uint64_t client,event_client,began,last,request_ms,stream_ms;
 unsigned sent;int send_rc,close_rc;const char *reason;
 struct ssa_attrs attrs;struct ssa_sample latest;
 unsigned continuous; /* explicit future SYSTEM admission only; default0 keeps probe budgets */
 struct zsp_cal3 calibration;uint64_t calibration_ticks;
 unsigned calibration_count,calibration_bad;enum zsp_origin calibration_origin;
 uint32_t calibration_wire_bytes,calibration_wire_stored,calibration_wire_events;
 uint8_t calibration_wire[128]; /* bounded real bytes, even if target schema differs */
};
/* Caller supplies fresh live peer+UID from qualified SUID discovery; no defaults.
 * Enabled=0 is inert; tick/receive serialized on existing GLINK worker. */
int ssa_begin(struct ssa_probe *,const struct ssa_io *,unsigned enabled,uint32_t local,uint32_t node,uint32_t port,ssc_suid uid,uint64_t ms);
int ssa_begin_typed(struct ssa_probe *,const struct ssa_io *,unsigned enabled,uint32_t local,uint32_t node,uint32_t port,
                    ssc_suid uid,uint64_t ms,const char *type,uint32_t local_port);
void ssa_finish(struct ssa_probe *,const char *reason); /* worker-owned graceful disable/close */
int ssa_enable_continuous(struct ssa_probe *,unsigned admitted_system_profile);
void ssa_tick(struct ssa_probe *,uint64_t ms);
void ssa_receive(struct ssa_probe *,uint32_t node,uint32_t port,uint32_t to_node,uint32_t to_port,const uint8_t *,size_t,uint64_t ms);
void ssa_abort(struct ssa_probe *,const char *reason); /* no TX in shutdown path */
#endif
