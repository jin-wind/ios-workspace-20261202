/* Reuse the old register model; execute the actual newly spliced ID runner.
 * The callback is a HOST witness, never compiled into the kernel candidate. */
#include "id_model.inc"
static unsigned enters;
static int callback_rc;
static int zmrx_after_id(struct zmh *h,const struct zmi_result *r)
{
    assert(zmrx_id_matches(r)&&h->sensor_lease&&!h->poison);
    struct model *m=h->io.ctx;
    assert(m->reads==1&&(*reg(m,ZMH_GPIO(78)+4)&2)&&(*reg(m,ZMH_GPIO(61)+4)&2));
    assert(m->pm[0x4546]&0x80);assert(*reg(m,ZMH_CAM(0x17050))&1);
    ++enters;m->now+=610000;return callback_rc;
}
int main(void)
{
    struct model m;struct zmh h;struct zmi_result r;
    setup(&m,&h);assert(!start(&h,&r)&&enters==1&&r.id_match&&r.cleanup_complete);restored(&m,&h);
    const uint16_t bad[]={0,0xffff,0xe002,0x0355};
    for(unsigned i=0;i<4;++i) {
        setup(&m,&h);enters=0;m.id=bad[i];assert(start(&h,&r)==ZMI_ID_MISMATCH&&!enters);restored(&m,&h);
    }
    setup(&m,&h);enters=0;m.read_rc=ZMI_IO;
    assert(start(&h,&r)==ZMI_IO&&!enters&&!r.id_match);restored(&m,&h);
    setup(&m,&h);enters=0;m.read_count=1;
    assert(start(&h,&r)==ZMI_SHORT&&!enters&&!r.id_match);restored(&m,&h);
    setup(&m,&h);enters=0;m.read_rc=ZMI_UNCERTAIN;
    assert(start(&h,&r)==ZMI_UNCERTAIN&&!enters&&h.poison);
    unsigned writes=m.writes;assert(zmb_close(&h)==ZMI_UNCERTAIN&&m.writes==writes);
    setup(&m,&h);enters=0;callback_rc=ZMI_IO;
    assert(start(&h,&r)==ZMI_IO&&enters==1&&r.id_match&&r.failed_phase==ZMI_RECEIVE&&r.cleanup_complete);restored(&m,&h);
    setup(&m,&h);enters=0;callback_rc=ZMI_UNCERTAIN;
    assert(start(&h,&r)==ZMI_UNCERTAIN&&enters==1&&r.id_match&&h.poison);
    writes=m.writes;assert(zmb_close(&h)==ZMI_UNCERTAIN&&m.writes==writes);
    setup(&m,&h);enters=0;callback_rc=ZMI_CLOCK;
    assert(start(&h,&r)==ZMI_CLOCK&&enters==1&&h.poison&&h.clock_fault);
    puts("PASS HOST 11 ID->RX gate cases: only matching ID-result path reaches callback; synthetic model, NOT native ID proof");
    return 0;
}
