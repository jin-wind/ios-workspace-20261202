#ifndef ZIYI_GMS_PROBE_H
#define ZIYI_GMS_PROBE_H
#include "ssc_probe.h"
#include "ssa_probe.h"
#define GMS_KINDS 2u
#define GMS_PORT_BASE 0x5600u
struct gms_probe;
struct gms_slot {
 struct gms_probe *owner;
 unsigned index,attempted,peer_gone;
 int begin_rc;
 const char *reason;
 struct zssc_probe lookup;
 struct ssa_probe sample;
};
struct gms_io {
 void *cookie;
 int (*send)(void *,uint32_t,uint32_t,uint32_t,uint32_t,const void *,uint32_t);
 void (*lookup_log)(void *,const struct gms_slot *,const char *,const struct zssc_result *);
 void (*sample_log)(void *,const struct gms_slot *,const char *,const struct ssa_probe *);
 void (*end_log)(void *,const struct gms_slot *);
};
struct gms_probe {
 struct gms_io io;
 unsigned enabled,done;
 struct gms_slot slot[GMS_KINDS]; /* static/heap only, not kernel stack */
};
extern const char *const gms_types[GMS_KINDS];
void gms_begin(struct gms_probe *,const struct gms_io *,unsigned enabled,uint32_t local,uint64_t ms);
void gms_service(struct gms_probe *,unsigned arrived,uint32_t service,uint32_t version,uint32_t instance,uint32_t node,uint32_t port);
void gms_bye(struct gms_probe *,uint32_t node);
void gms_tick(struct gms_probe *,uint64_t ms);
unsigned gms_receive(struct gms_probe *,uint32_t node,uint32_t port,uint32_t to_node,uint32_t to_port,const uint8_t *,size_t,uint64_t ms);
void gms_stop(struct gms_probe *,const char *reason); /* no TX; retains unclosed state */
#endif
