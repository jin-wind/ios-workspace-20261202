/* HOST ELECTRICAL MODEL ONLY: actual unchanged rear transfer(), NOT two-byte rear get() code.
 * This does not establish the phone's physical SDA/SCL orientation. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define GPIO_CFG(p) (0x0f100000ULL+0x1000u*(p))
#define GPIO_IO(p) (GPIO_CFG(p)+4)
struct model {
    uint32_t cfg[2],io[2];unsigned starts,stops,bit,next,bytes;
    uint8_t wire[8],acc;uint16_t id;
    uint64_t us;bool active,nack,stuck;
} m;
static unsigned pin(uint64_t a)
{assert(a==GPIO_CFG(74)||a==GPIO_IO(74)||a==GPIO_CFG(75)||a==GPIO_IO(75));return a>=GPIO_CFG(75);}
static bool level(unsigned p)
{if(p==1&&m.stuck)return false;return !(m.cfg[p]&512u)||(m.io[p]&2u);}
static void edge(bool sda0,bool scl0)
{
    bool sda=level(0),scl=level(1);
    if(scl&&scl0&&sda0&&!sda){m.active=true;++m.starts;m.next=0;m.acc=0;}
    if(scl&&scl0&&!sda0&&sda){m.active=false;++m.stops;}
    if(!scl0&&scl&&m.active) {
        m.bit=m.next++;
        if(m.starts==1 || (m.starts==2&&m.bit<9)) {
            if(m.bit%9<8)m.acc=(uint8_t)((m.acc<<1)|sda);
            if(m.bit%9==7){assert(m.bytes<8);m.wire[m.bytes++]=m.acc;m.acc=0;}
        } else if(m.starts==2&&m.bit==17)assert(!sda); /* ACK first byte */
        else if(m.starts==2&&m.bit==26)assert(sda);  /* NACK last byte */
    }
}
static uint32_t rd(uint64_t a)
{
    unsigned p=pin(a);if(a==GPIO_CFG(74+p))return m.cfg[p];
    bool high=level(p);
    if(p==0&&m.active&&level(1)) {
        if((m.starts==1&&m.bit%9==8)||(m.starts==2&&m.bit==8))high=m.nack;
        else if(m.starts==2&&m.bit>=9&&m.bit<=16)high=(m.id>>(24-m.bit))&1u;
        else if(m.starts==2&&m.bit>=18&&m.bit<=25)high=(m.id>>(25-m.bit))&1u;
    }
    return (m.io[p]&2u)|(unsigned)high;
}
static void wr(uint64_t a,uint32_t v)
{
    unsigned p=pin(a);bool sda=level(0),scl=level(1);
    if(a==GPIO_CFG(74+p))m.cfg[p]=v;else m.io[p]=v;
    assert(!(m.cfg[p]&512u)||!(m.io[p]&2u)); /* no push-pull high */
    edge(sda,scl);
}
static void us(unsigned n){m.us+=n;}
#include "rear_transfer_host.inc"
static void setup(void)
{m=(struct model){.cfg={7,7},.io={2,2},.id=0x02e0};}
int main(void)
{
    const uint8_t tx[]={0xf0};(void)get;
    uint8_t bytes[2]={0};struct bus b={.sda=74,.scl=75};
    setup();assert(transfer(&b,0x37,tx,1,bytes,2));
    static const uint8_t expected[]={0x6e,0xf0,0x6f};
    assert(m.starts==2&&m.stops==1&&m.bytes==3&&memcmp(m.wire,expected,3)==0);
    assert(bytes[0]==2&&bytes[1]==0xe0&&!b.timed_out&&m.us<40000);
    assert(m.cfg[0]==7&&m.cfg[1]==7&&m.io[0]==2&&m.io[1]==2);
    setup();m.nack=true;assert(!transfer(&b,0x37,tx,1,bytes,2));
    assert(m.starts==1&&m.stops==1&&m.bytes==1&&m.wire[0]==0x6e&&!b.timed_out);
    assert(m.cfg[0]==7&&m.cfg[1]==7&&m.io[0]==2&&m.io[1]==2);
    setup();m.stuck=true;assert(!transfer(&b,0x37,tx,1,bytes,2)&&b.timed_out&&m.us<=1000);
    assert(!m.starts&&!m.bytes&&m.cfg[0]==7&&m.cfg[1]==7);
    puts("PASS HOST WIRE MODEL ONLY: 3 cases;6e f0 / repeated START /6f /02 e0; mux+latches restored");
    return 0;
}
