/* HOST regression audit: execute exact FROZEN core through its existing mock.
 * No patch, no physical MMIO, no phone and no mutation of frozen source. */
#define main original_frozen_host_harness_main
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type"
#include "../test_backlight.cpp"
#pragma clang diagnostic pop
#undef main
int main(){
    hw=Hardware{};hw.tx_error=true;zbl_state early{};auto io=core_io();
    CHECK(zbl_send(&early,&io,256)==ZBL_TX_ERROR);CHECK(early.poisoned&&!early.applied_known);
    for(bool after_restore:{false,true}){
        hw=Hardware{};zbl_state late{};auto x=core_io();
        if(!after_restore)x.write=[](void *p,uint32_t r,uint32_t v){
            ((Hardware*)p)->write(r,v);
            if(r==ZBL_FIFO_RESET&&v==0)((Hardware*)p)->regs[ZBL_FIFO/4]|=1u<<10;
        };
        else x.write=[](void *p,uint32_t r,uint32_t v){
            auto h=(Hardware*)p;h->write(r,v);
            if(r==ZBL_DMA_CTRL&&h->trigger_count)h->regs[ZBL_STATUS/4]|=1u<<31;
        };
#ifdef EXPECT_POST_CLEANUP_GATE
        CHECK(zbl_send(&late,&x,256)==ZBL_TX_ERROR);CHECK(!late.applied_known&&late.restored&&late.poisoned&&!late.completed);
#else
        CHECK(zbl_send(&late,&x,256)==ZBL_OK);CHECK(late.applied_known&&late.restored&&!late.poisoned&&late.completed==1);
#endif
        CHECK(zbl_errors(&x)!=0);
#ifdef EXPECT_POST_CLEANUP_GATE
        std::printf("REVIEW_PATCH_CHECK after_%s error_nonzero=1 returned_TX_ERROR=1 published_completed=0 kernel_not_rebuilt\n",
#else
        std::printf("FROZEN_GAP_REPRO after_%s error_nonzero=1 returned_OK=1 published_completed=1 not_a_native_fault\n",
#endif
            after_restore?"DMA_CTRL_restore":"FIFO_reset");
    }
    std::printf("PASS %u assertions reproducing exact frozen error-sampling boundary; no kernel change\n",checks);
}
