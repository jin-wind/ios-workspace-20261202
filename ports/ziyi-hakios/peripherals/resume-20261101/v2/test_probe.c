#include "ssc_probe.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static struct zssc_probe p;
static unsigned checks,txs,closes,logs;
static int tx_error,close_error;
static uint8_t last[160]; static size_t last_n;
#define CHECK(x) do { checks++; if (!(x)) {fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);return 1;} } while (0)
static void wr(uint8_t *b,uint64_t v,unsigned n) { for(unsigned i=0;i<n;i++)b[i]=(uint8_t)(v>>(8*i)); }
static int send_mock(void *c,uint32_t kind,uint32_t local,uint32_t node,uint32_t port,const void *b,uint32_t n) {
    (void)c; assert(node==7 && local>=ZSSC_PORT_BASE && local<ZSSC_PORT_BASE+ZSSC_TYPE_COUNT);
    assert(n<=sizeof(last)); memcpy(last,b,n);last_n=n;
    if(kind==ZSSC_QRTR_DATA) {assert(port==44);txs++;return tx_error;}
    assert(kind==ZSSC_QRTR_DEL_CLIENT && port==ZSSC_QRTR_CONTROL && n==20);
    assert(last[0]==6 && last[4]==1 && (last[8]|(unsigned)last[9]<<8)==local);
    closes++;return close_error;
}
static void log_mock(void *c,const char *e,unsigned i,const struct zssc_result *r) {
    (void)c;(void)e;(void)i;(void)r;logs++;
}
static const struct zssc_io io={NULL,send_mock,log_mock};
static void reset(void) {
    txs=closes=logs=0;tx_error=close_error=0;
    zssc_begin(&p,&io,1,1,100);
    zssc_service(&p,1,400,1,0,7,44);
    zssc_tick(&p,101);
}
static size_t packet(uint8_t *out,uint8_t flag,uint16_t txn,uint16_t msg,const uint8_t *body,size_t n) {
    out[0]=flag;wr(out+1,txn,2);wr(out+3,msg,2);wr(out+5,n,2);memcpy(out+7,body,n);return n+7;
}
static size_t response(uint8_t *out,uint16_t txn,uint64_t id,unsigned include_id,unsigned error,unsigned status) {
    uint8_t b[32]={2,4,0,0,0,0,0};size_t n=7;
    if(error) {b[3]=1;b[5]=(uint8_t)error;}
    if(include_id) {b[n++]=16;b[n++]=8;b[n++]=0;wr(b+n,id,8);n+=8;}
    b[n++]=17;b[n++]=4;b[n++]=0;wr(b+n,status,4);n+=4;
    return packet(out,2,txn,SSC_REQUEST,b,n);
}
static size_t report(uint8_t *out,const char *type,uint64_t id,unsigned count,unsigned done) {
    uint8_t pb[128],e[96],data[64],body[160];size_t pn=0,en=0,dn=0,bn=0;
    pb[pn++]=10;pb[pn++]=18;pb[pn++]=9;wr(pb+pn,SSC_LOOKUP_UID,8);pn+=8;
    pb[pn++]=17;wr(pb+pn,SSC_LOOKUP_UID,8);pn+=8;
    if(!done) {
        size_t tn=strlen(type);data[dn++]=10;data[dn++]=(uint8_t)tn;memcpy(data+dn,type,tn);dn+=tn;
        for(unsigned i=0;i<count;i++) {
            data[dn++]=18;data[dn++]=18;data[dn++]=9;wr(data+dn,i+1,8);dn+=8;
            data[dn++]=17;wr(data+dn,i+2,8);dn+=8;
        }
    }
    e[en++]=13;wr(e+en,done?SSC_DISCOVERY_DONE:SSC_SUID_EVENT,4);en+=4;
    e[en++]=17;wr(e+en,12345,8);en+=8;e[en++]=26;e[en++]=(uint8_t)dn;
    memcpy(e+en,data,dn);en+=dn;pb[pn++]=18;pb[pn++]=(uint8_t)en;memcpy(pb+pn,e,en);pn+=en;
    body[bn++]=1;body[bn++]=8;body[bn++]=0;wr(body+bn,id,8);bn+=8;
    body[bn++]=2;wr(body+bn,pn+2,2);bn+=2;wr(body+bn,pn,2);bn+=2;
    memcpy(body+bn,pb,pn);bn+=pn;
    return packet(out,4,0,SSC_REPORT,body,bn);
}
static void rx(const uint8_t *b,size_t n) {zssc_receive(&p,7,44,1,ZSSC_PORT_BASE+p.index,b,n,p.last_ms);}
int main(void) {
    uint8_t b[256],a[256];size_t n,m;
    reset();CHECK(ZSSC_TYPE_COUNT==1 && txs==1 && last[last_n-3]==1 && last[last_n-1]==0);
    n=response(b,1,0,1,0,0);rx(b,n);n=report(b,"accel",0,0,0);rx(b,n);
    CHECK(p.phase==ZSSC_WAIT && p.result[0].outcome==ZSSC_EMPTY_LIST && closes==0);
    zssc_tick(&p,5000);CHECK(p.phase==ZSSC_WAIT && txs==1 && closes==0);
    n=report(b,"accel",0,1,0);zssc_receive(&p,7,44,1,ZSSC_PORT_BASE,b,n,15000);
    CHECK(p.phase==ZSSC_WAIT && p.result[0].outcome==ZSSC_OBSERVED && p.result[0].count==1);
    zssc_tick(&p,20099);CHECK(p.phase==ZSSC_WAIT && closes==0);
    zssc_tick(&p,20100);CHECK(p.phase==ZSSC_DONE && closes==1 && txs==1 && p.result[0].outcome==ZSSC_OBSERVED);
    zssc_tick(&p,99999);CHECK(closes==1 && txs==1);
    reset();n=report(b,"accel",123,0,0);rx(b,n);CHECK(!p.result[0].ack && p.phase==ZSSC_WAIT);
    n=response(b,1,123,1,0,0);rx(b,n);zssc_tick(&p,20100);
    CHECK(p.phase==ZSSC_DONE && p.result[0].outcome==ZSSC_EMPTY_LIST && closes==1);
    reset();n=response(b,1,123,1,0,0);rx(b,n);n=report(b,"accel",123,1,0);rx(b,n);
    n=report(b,"accel",123,0,0);zssc_receive(&p,7,44,1,ZSSC_PORT_BASE,b,n,10000);zssc_tick(&p,20100);
    CHECK(p.result[0].outcome==ZSSC_EMPTY_LIST && p.result[0].count==0); /* no stale UID publication */
    reset();n=response(b,1,123,1,0,0);rx(b,n);n=report(b,"accel",123,0,1);rx(b,n);
    CHECK(p.phase==ZSSC_WAIT);zssc_tick(&p,20100);CHECK(p.result[0].outcome==ZSSC_DONE_NO_LIST);
    reset();n=response(b,1,123,1,0,0);rx(b,n);zssc_tick(&p,20100);CHECK(p.result[0].outcome==ZSSC_ACK_ONLY);
    reset();n=response(b,1,123,1,0,0);rx(b,n);n=report(b,"accel",123,1,0);
    zssc_receive(&p,7,44,1,ZSSC_PORT_BASE,b,n,20100);CHECK(!p.result[0].event && p.result[0].outcome==ZSSC_ACK_ONLY);
    zssc_tick(&p,20101);CHECK(closes==1);
    reset();zssc_tick(&p,3601);CHECK(p.phase==ZSSC_DONE && p.result[0].outcome==ZSSC_TIMEOUT);
    reset();n=response(b,1,123,1,0,0);zssc_receive(&p,7,44,1,ZSSC_PORT_BASE,b,n,3601);
    CHECK(!p.result[0].ack && p.result[0].outcome==ZSSC_TIMEOUT);
    reset();n=response(b,2,123,1,0,0);rx(b,n);CHECK(!p.result[0].ack && p.ignored==1);
    n=response(b,1,123,1,0,0);zssc_receive(&p,7,45,1,ZSSC_PORT_BASE,b,n,102);
    CHECK(!p.result[0].ack);rx(b,n);n=report(b,"accel",124,1,0);rx(b,n);CHECK(p.result[0].outcome==ZSSC_WRONG_CLIENT);
    reset();n=response(b,1,123,1,33,0);rx(b,n);CHECK(p.result[0].outcome==ZSSC_QMI_ERROR);
    reset();n=response(b,1,123,1,0,0);rx(b,n);n=report(b,"gyro",123,1,0);rx(b,n);CHECK(!p.result[0].event);
    reset();zssc_service(&p,0,400,1,0,7,44);CHECK(p.phase==ZSSC_DONE && p.result[0].outcome==ZSSC_PEER_GONE);
    reset();zssc_tick(&p,99);CHECK(p.result[0].outcome==ZSSC_CLOCK_ERROR);
    reset();close_error=5;zssc_tick(&p,20100);CHECK(p.phase==ZSSC_DONE && p.result[0].close_rc==5);
    n=report(b,"accel",123,1,0);
    for(size_t k=0;k<n;k++) {reset();rx(b,k);CHECK(p.result[0].outcome==ZSSC_MALFORMED);}
    m=response(a,1,123,1,0,0);n=report(b,"accel",123,1,0);
    for(unsigned k=0;k<2000;k++) {
        uint8_t bad[256];memcpy(bad,b,n);bad[7+(k%(n-7))]^=(uint8_t)(1u<<(k%8));
        reset();rx(a,m);rx(bad,n);
        CHECK(p.result[0].outcome!=ZSSC_OBSERVED || (p.result[0].ack && p.result[0].event && p.result[0].client_id==p.result[0].event_client_id));
    }
    txs=closes=logs=0;zssc_begin(&p,&io,0,1,100);zssc_tick(&p,99999);CHECK(!txs && !closes && !logs);
    printf("PASS v2 %u checks: early empty held, late UID accepted, strict20s close; HOST mocks only\n",checks);return 0;
}
