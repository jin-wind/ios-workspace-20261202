#include "ssc_probe.h"
#include <string.h>

const char *const zssc_types[ZSSC_TYPE_COUNT] = {"accel"};
static const char *data_type(const struct zssc_probe *p) {
    return p->single_type ? p->single_type : zssc_types[p->index];
}
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | (uint16_t)p[1] << 8); }
static void put16(uint8_t *p, uint16_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }
static void put32(uint8_t *p, uint32_t v) {
    for (unsigned i=0;i<4;i++) p[i]=(uint8_t)(v>>(8*i));
}
const char *zssc_outcome_name(enum zssc_outcome n) {
    static const char *const names[] = {"not-attempted", "pending", "suid-observed",
        "empty-list-not-hardware-absence", "no-peer", "timeout", "ack-only-timeout",
        "discovery-done-no-list", "qmi-error", "malformed", "unsupported-profile",
        "wrong-client", "send-error", "peer-gone", "cancelled", "clock-error"};
    return (unsigned)n < sizeof(names)/sizeof(names[0]) ? names[n] : "invalid";
}
static void emit(struct zssc_probe *p, const char *event) {
    if (p->io.log) p->io.log(p->io.cookie,event,p->index,
                            p->index<ZSSC_TYPE_COUNT ? &p->result[p->index] : NULL);
}
static void finish_current(struct zssc_probe *p, enum zssc_outcome n) {
    p->result[p->index].outcome=n;
    p->phase=ZSSC_CLOSE;
}
static void begin(struct zssc_probe *p, const struct zssc_io *io, unsigned enabled,
              uint32_t local_node, uint64_t now_ms, const char *type, uint32_t port) {
    memset(p,0,sizeof(*p));
    if (!enabled || !io || !io->send || !local_node || local_node>=ZSSC_QRTR_CONTROL) return;
    p->io=*io; p->local_node=local_node;
    p->single_type=type; p->port_base=port;
    p->began_ms=p->last_ms=now_ms; p->phase=ZSSC_DISCOVER;
    emit(p,"BEGIN");
}
void zssc_begin(struct zssc_probe *p, const struct zssc_io *io, unsigned enabled,
              uint32_t local_node, uint64_t now_ms) {
    begin(p,io,enabled,local_node,now_ms,NULL,ZSSC_PORT_BASE);
}
int zssc_begin_named(struct zssc_probe *p, const struct zssc_io *io, unsigned enabled,
                     uint32_t local_node, uint64_t now_ms, const char *type, uint32_t port) {
    if (!p) return SSC_INVALID;
    if (!enabled) { memset(p,0,sizeof(*p)); return 0; }
    if (!type || (strcmp(type,"accel") && strcmp(type,"gyro") && strcmp(type,"mag")) || !port || port>=ZSSC_QRTR_CONTROL) {
        memset(p,0,sizeof(*p)); return SSC_INVALID;
    }
    begin(p,io,enabled,local_node,now_ms,type,port);
    return p->phase==ZSSC_DISCOVER ? 0 : SSC_INVALID;
}
void zssc_stop(struct zssc_probe *p, enum zssc_outcome reason) {
    if (p->phase==ZSSC_OFF || p->phase==ZSSC_DONE) return;
    for (unsigned i=p->index;i<ZSSC_TYPE_COUNT;i++)
        if (p->result[i].outcome==ZSSC_NOT_ATTEMPTED || p->result[i].outcome==ZSSC_PENDING)
            p->result[i].outcome=reason;
    if (p->index<ZSSC_TYPE_COUNT) p->result[p->index].outcome=reason;
    p->bound=0; p->phase=ZSSC_DONE;
    emit(p,"STOP");
}
void zssc_finish(struct zssc_probe *p, enum zssc_outcome reason) {
    if (p->phase==ZSSC_OFF || p->phase==ZSSC_DONE || p->phase==ZSSC_CLOSE) return;
    if (p->port_live) finish_current(p,reason); else zssc_stop(p,reason);
}
void zssc_service(struct zssc_probe *p, unsigned arrived, uint32_t service,
                uint32_t version, uint32_t instance, uint32_t node, uint32_t port) {
    if (p->phase==ZSSC_OFF || p->phase==ZSSC_DONE || service!=SSC_SCHEMA_SERVICE ||
        version!=SSC_SCHEMA_MAJOR || instance!=0) return;
    if (!arrived) {
        if (p->bound && p->node==node && p->peer_port==port) zssc_stop(p,ZSSC_PEER_GONE);
        return;
    }
    /* Real NEW_SERVER only; historical node5:port13 are never defaults. */
    if (!p->bound && p->phase==ZSSC_DISCOVER && node && node!=p->local_node &&
        node<ZSSC_QRTR_CONTROL && port && port<ZSSC_QRTR_CONTROL) {
        p->bound=1; p->node=node; p->peer_port=port; p->phase=ZSSC_SEND;
        emit(p,"BOUND");
    }
}
static void reconcile(struct zssc_probe *p) {
    struct zssc_result *r=&p->result[p->index];
    if (!r->ack || (!r->event && !r->discovery_done)) return;
    if (r->client_id!=r->event_client_id) finish_current(p,ZSSC_WRONG_CLIENT);
    else if (r->event) {
        r->outcome=r->count ? ZSSC_OBSERVED : ZSSC_EMPTY_LIST; emit(p,"UPDATE");
        if (p->single_type && r->count) finish_current(p,ZSSC_OBSERVED);
    }
    /* DONE without a list is not absence. Wait for a possibly queued list. */
}
void zssc_receive(struct zssc_probe *p, uint32_t node, uint32_t port,
                uint32_t to_node, uint32_t to_port, const uint8_t *b, size_t n, uint64_t now) {
    struct zssc_result *r;
    uint16_t message,transaction;
    if (p->phase!=ZSSC_WAIT || !p->bound || node!=p->node || port!=p->peer_port ||
        to_node!=p->local_node || to_port!=p->port_base+p->index) { p->ignored++; return; }
    if (now<p->last_ms) { zssc_stop(p,ZSSC_CLOCK_ERROR); return; }
    p->last_ms=now;
    if (now-p->began_ms>=ZSSC_WORK_MS || (now-p->query_ms>=ZSSC_QUERY_MS && !p->result[p->index].ack)) {
        r=&p->result[p->index];
        finish_current(p,r->ack ? (r->event ? (r->count ? ZSSC_OBSERVED : ZSSC_EMPTY_LIST) : (r->discovery_done ? ZSSC_DONE_NO_LIST : ZSSC_ACK_ONLY)) : ZSSC_TIMEOUT);
        return;
    }
    if (!b || n<7 || n-7>SSC_MAX_BODY || get16(b+5)!=n-7) {
        finish_current(p,ZSSC_MALFORMED); return;
    }
    r=&p->result[p->index]; message=get16(b+3); transaction=get16(b+1);
    if (b[0]==2) {
        ssc_response response;
        if (message!=SSC_REQUEST || transaction!=p->index+1 || r->ack) { p->ignored++; return; }
        if (ssc_decode_response(message,b+7,n-7,&response)) { finish_current(p,ZSSC_MALFORMED); return; }
        r->qmi_result=response.result; r->qmi_error=response.error;
        r->has_sns_result=response.has_sns_result; r->sns_result=response.sns_result;
        if (response.result || response.error) { finish_current(p,ZSSC_QMI_ERROR); return; }
        /* Retain unknown optional status; no invented success value mapping. */
        if (!response.has_client_id || (response.has_sns_result && response.sns_result)) {
            finish_current(p,ZSSC_UNSUPPORTED); return;
        }
        r->client_id=response.client_id; r->ack=1; p->received++;
        emit(p,"ACK"); reconcile(p); return;
    }
    if (b[0]!=4 || (message!=SSC_REPORT && message!=SSC_JUMBO_REPORT)) { p->ignored++; return; }
    int rc=ssc_decode_report_scratch(message,b+7,n-7,&p->decoded,&p->scratch);
    if (rc) { finish_current(p,rc==SSC_UNSUPPORTED ? ZSSC_UNSUPPORTED : ZSSC_MALFORMED); return; }
    ssc_report *v=&p->decoded;
    /* Validate the whole indication before exposing any UID. */
    for (size_t i=0;i<v->event_count;i++) {
        ssc_event *e=&v->events[i];
        if (e->message_id==SSC_SUID_EVENT &&
            (e->data_type_len!=strlen(data_type(p)) ||
             memcmp(e->data_type,data_type(p),e->data_type_len))) { p->ignored++; return; }
    }
    if ((r->ack && r->client_id!=v->client_id) ||
        ((r->event || r->discovery_done) && r->event_client_id!=v->client_id)) {
        finish_current(p,ZSSC_WRONG_CLIENT); return;
    }
    for (size_t i=0;i<v->event_count;i++) {
        ssc_event *e=&v->events[i];
        r->event_client_id=v->client_id;
        if (e->message_id==SSC_DISCOVERY_DONE) r->discovery_done=1;
        else {
            r->event=1; r->count=e->suid_count;
            memcpy(r->suids,e->suids,e->suid_count*sizeof(e->suids[0]));
        }
    }
    p->received++; emit(p,"EVENT"); reconcile(p);
}
void zssc_tick(struct zssc_probe *p, uint64_t now) {
    if (p->phase==ZSSC_OFF || p->phase==ZSSC_DONE) return;
    if (now<p->last_ms) { zssc_stop(p,ZSSC_CLOCK_ERROR); return; }
    p->last_ms=now;
    if (now-p->began_ms>=ZSSC_WORK_MS && p->phase!=ZSSC_CLOSE) {
        if (p->port_live) {
            struct zssc_result *end=&p->result[p->index];
            finish_current(p,end->ack ? (end->event ? (end->count ? ZSSC_OBSERVED : ZSSC_EMPTY_LIST) : (end->discovery_done ? ZSSC_DONE_NO_LIST : ZSSC_ACK_ONLY)) : ZSSC_TIMEOUT);
        }
        else { zssc_stop(p,p->bound ? ZSSC_TIMEOUT : ZSSC_NO_PEER); return; }
    }
    if (p->phase==ZSSC_DISCOVER) return;
    struct zssc_result *r=&p->result[p->index];
    if (p->phase==ZSSC_SEND) {
        uint8_t packet[116]; size_t written=0;
        int rc=ssc_encode_lookup(data_type(p),strlen(data_type(p)),1,0,
                                 packet+7,sizeof(packet)-7,&written);
        if (rc) { zssc_stop(p,ZSSC_MALFORMED); return; }
        packet[0]=0; put16(packet+1,(uint16_t)(p->index+1));
        put16(packet+3,SSC_REQUEST); put16(packet+5,(uint16_t)written);
        r->outcome=ZSSC_PENDING; p->query_ms=now; p->phase=ZSSC_WAIT;
        p->port_live=1; p->sent++;
        r->send_rc=p->io.send(p->io.cookie,ZSSC_QRTR_DATA,p->port_base+p->index,
                              p->node,p->peer_port,packet,(uint32_t)(written+7));
        if (r->send_rc) finish_current(p,ZSSC_SEND_ERROR);
        emit(p,"TX"); return;
    }
    if (p->phase==ZSSC_WAIT) {
        if (now-p->query_ms>=ZSSC_QUERY_MS && !r->ack)
            finish_current(p,r->ack ? (r->discovery_done ? ZSSC_DONE_NO_LIST : ZSSC_ACK_ONLY) : ZSSC_TIMEOUT);
        else return;
    }
    if (p->phase==ZSSC_CLOSE) {
        if (p->port_live) {
            uint8_t gone[20]={0};
            put32(gone,ZSSC_QRTR_DEL_CLIENT); put32(gone+4,p->local_node);
            put32(gone+8,p->port_base+p->index);
            p->close_attempts++;
            r->close_rc=p->io.send(p->io.cookie,ZSSC_QRTR_DEL_CLIENT,p->port_base+p->index,
                                   p->node,ZSSC_QRTR_CONTROL,gone,sizeof(gone));
            if (!r->close_rc) p->port_live=0; /* failed send is not retirement */
        }
        emit(p,"RESULT");
        if (r->close_rc) { zssc_stop(p,ZSSC_SEND_ERROR); return; }
        p->index++;
        if (p->index==ZSSC_TYPE_COUNT) { p->phase=ZSSC_DONE; emit(p,"END"); }
        else p->phase=ZSSC_SEND; /* next tick checks total budget, including send time */
    }
}
