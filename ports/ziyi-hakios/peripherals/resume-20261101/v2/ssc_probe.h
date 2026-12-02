#ifndef ZIYI_SSC_PROBE_H
#define ZIYI_SSC_PROBE_H
#include "ssc_codec.h"

/* Discovery only. No sample subscription, registry write, HID or battery API. */
#define ZSSC_TYPE_COUNT 1u
#define ZSSC_WORK_MS 20000u
#define ZSSC_QUERY_MS 3500u
#define ZSSC_PORT_BASE 0x5300u
#define ZSSC_QRTR_DATA 1u
#define ZSSC_QRTR_DEL_CLIENT 6u
#define ZSSC_QRTR_CONTROL UINT32_C(0xfffffffe)

enum zssc_phase { ZSSC_OFF, ZSSC_DISCOVER, ZSSC_SEND, ZSSC_WAIT, ZSSC_CLOSE, ZSSC_DONE };
enum zssc_outcome {
    ZSSC_NOT_ATTEMPTED, ZSSC_PENDING, ZSSC_OBSERVED, ZSSC_EMPTY_LIST,
    ZSSC_NO_PEER, ZSSC_TIMEOUT, ZSSC_ACK_ONLY, ZSSC_DONE_NO_LIST,
    ZSSC_QMI_ERROR, ZSSC_MALFORMED, ZSSC_UNSUPPORTED, ZSSC_WRONG_CLIENT,
    ZSSC_SEND_ERROR, ZSSC_PEER_GONE, ZSSC_CANCELLED, ZSSC_CLOCK_ERROR
};
struct zssc_result {
    enum zssc_outcome outcome;
    unsigned ack, event, discovery_done, has_sns_result;
    uint16_t qmi_result, qmi_error;
    uint32_t sns_result;
    uint64_t client_id, event_client_id;
    size_t count;
    ssc_suid suids[SSC_MAX_SUIDS];
    int send_rc, close_rc;
};
struct zssc_io {
    void *cookie;
    /* Existing transport's QRTR envelope, no QMUX. 0 = accepted, else error.
     * Calls are serialized on the ADSP link worker; no callback may re-enter.
     * Existing glink_send can wait ~5s; integration drains before ADSP stop. */
    int (*send)(void *, uint32_t kind, uint32_t local_port, uint32_t node,
                uint32_t port, const void *payload, uint32_t length);
    void (*log)(void *, const char *event, unsigned index,
                const struct zssc_result *result);
};
struct zssc_probe {
    struct zssc_io io;
    enum zssc_phase phase;
    unsigned index, bound, port_live, sent, received, ignored, close_attempts;
    uint32_t local_node, node, peer_port;
    uint64_t began_ms, last_ms, query_ms;
    struct zssc_result result[ZSSC_TYPE_COUNT];
    /* Caller-owned static/heap storage: never place this on kernel stack. */
    ssc_report decoded, scratch;
};
extern const char *const zssc_types[ZSSC_TYPE_COUNT];
const char *zssc_outcome_name(enum zssc_outcome);
void zssc_begin(struct zssc_probe *, const struct zssc_io *, unsigned enabled,
              uint32_t local_node, uint64_t now_ms);
void zssc_service(struct zssc_probe *, unsigned arrived, uint32_t service,
                uint32_t version, uint32_t instance, uint32_t node, uint32_t port);
void zssc_receive(struct zssc_probe *, uint32_t node, uint32_t port,
                uint32_t to_node, uint32_t to_port, const uint8_t *, size_t, uint64_t now_ms);
void zssc_tick(struct zssc_probe *, uint64_t now_ms);
/* No TX from shutdown/error callback. Normal completion sends DEL_CLIENT first. */
void zssc_stop(struct zssc_probe *, enum zssc_outcome reason);
#endif
