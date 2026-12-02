#ifndef ZIYI_LM3_PROBE_H
#define ZIYI_LM3_PROBE_H
#include "ssc_probe.h"
#include "ssa_probe.h"
#define LM3_COUNT 3u
#define LM3_PORT_BASE 0x5800u
#define LM3_GENERATIONS 128u
struct lm3_probe;
struct lm3_slot {
 struct lm3_probe *owner;
 unsigned index,attempted,reported,peer_gone;
 int begin_rc;
 const char *reason;
 struct zssc_probe lookup;
 struct ssa_probe sample;
};
struct lm3_io {
 void *cookie;
 int (*send)(void *,uint32_t,uint32_t,uint32_t,uint32_t,const void *,uint32_t);
 void (*lookup_log)(void *,const struct lm3_slot *,const char *,const struct zssc_result *);
 void (*sample_log)(void *,const struct lm3_slot *,const char *,const struct ssa_probe *);
 void (*channel_end)(void *,const struct lm3_slot *);
 void (*all_end)(void *,const struct lm3_probe *);
};
struct lm3_probe {
 struct lm3_io io;
 unsigned enabled,done,stopping;
 uint32_t generation;
 struct lm3_slot slot[LM3_COUNT]; /* static/heap; worker-owned */
};
extern const char *const lm3_types[LM3_COUNT];
int lm3_begin(struct lm3_probe *,const struct lm3_io *,uint32_t generation,uint32_t local,uint64_t ms);
void lm3_service(struct lm3_probe *,unsigned arrived,uint32_t service,uint32_t version,uint32_t instance,uint32_t node,uint32_t port);
void lm3_bye(struct lm3_probe *,uint32_t node);
void lm3_tick(struct lm3_probe *,uint64_t ms,unsigned want);
unsigned lm3_receive(struct lm3_probe *,uint32_t node,uint32_t port,uint32_t to_node,uint32_t to_port,const uint8_t *,size_t,uint64_t ms);
void lm3_abort(struct lm3_probe *,const char *reason); /* fatal/worker shutdown: no TX */
#endif
