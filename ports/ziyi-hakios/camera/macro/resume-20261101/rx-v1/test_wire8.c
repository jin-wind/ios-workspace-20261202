/* Exact reused bitbang transfer, HOST electrical model only. */
#include "wire_model.inc"
int main(void)
{
    (void)get;uint8_t tx[2]={0xfe,0x10};struct bus bus={.sda=74,.scl=75};
    setup();assert(transfer(&bus,0x37,tx,2,NULL,0));
    const uint8_t expected[]={0x6e,0xfe,0x10};
    assert(m.starts==1&&m.stops==1&&m.bytes==3&&!memcmp(m.wire,expected,3));
    assert(!bus.timed_out&&m.cfg[0]==7&&m.cfg[1]==7&&m.io[0]==2&&m.io[1]==2);
    setup();m.nack=true;assert(!transfer(&bus,0x37,tx,2,NULL,0));
    assert(m.bytes==1&&m.starts==1&&m.stops==1&&!bus.timed_out);
    setup();m.stuck=true;assert(!transfer(&bus,0x37,tx,2,NULL,0)&&bus.timed_out);
    assert(!m.starts&&!m.bytes&&m.cfg[0]==7&&m.cfg[1]==7);
    puts("PASS HOST 3 wire8 cases: 6e fe 10, no truncated16-bit address, restore/NACK/clock timeout");
    return 0;
}
