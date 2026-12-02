#include "child_runner.h"
#include "numeric_check.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc,char **argv) {
    if(argc==2){
        if(!strcmp(argv[1],"ok"))return 0;
        if(!strcmp(argv[1],"fail"))return 7;
        if(!strcmp(argv[1],"signal")){raise(SIGKILL);return 99;}
        if(!strcmp(argv[1],"timeout")){sleep(10);return 0;}
        return 64;
    }
    struct pixel_readback p;readback_init(&p);
    double want[4]={-.25,1.5,.375,1};
    assert(readback_guards(&p)&&readback_untouched(&p)&&isinf(readback_error(&p,want)));
    for(int i=0;i<4;++i)p.rgba[i]=(float)want[i];
    assert(!readback_untouched(&p)&&readback_error(&p,want)==0);
    p.rgba[0]=0;assert(readback_error(&p,want)>.003); /* no negative/HDR clamping */
    p.rgba[0]=-.25f;p.rgba[1]=1;assert(readback_error(&p,want)>.003);
    p.rgba[1]=1.5f;p.rgba[2]=NAN;assert(isinf(readback_error(&p,want)));
    p.rgba[2]=INFINITY;assert(isinf(readback_error(&p,want)));
    p.rgba[2]=.375f;p.after^=1;assert(!readback_guards(&p)&&isinf(readback_error(&p,want)));
    p.after=pixel_guard;p.before^=1;assert(!readback_guards(&p)&&isinf(readback_error(&p,want)));
    p.before=pixel_guard;want[0]=NAN;assert(isinf(readback_error(&p,want)));
    want[0]=-.25;p.rgba[2]+=.002f;assert(readback_error(&p,want)<.003);
    p.rgba[2]+=.002f;assert(readback_error(&p,want)>.003);
    const char *cases[]={"ok","fail","signal","timeout","ok"};
    for(unsigned i=0;i<5;++i){
        char *args[]={argv[0],(char *)cases[i],NULL};
        struct child_result r=run_child(args,i==3?.2:5.0);
        assert(!r.error);
        if(i==0||i==4)assert(r.ok);
        else assert(!r.ok);
        if(i==1)assert(WIFEXITED(r.status)&&WEXITSTATUS(r.status)==7);
        if(i==2)assert(WIFSIGNALED(r.status)&&WTERMSIG(r.status)==SIGKILL);
        if(i==3)assert(r.timed_out&&WIFSIGNALED(r.status));
    }
    char *missing[]={"/does-not-exist/dazz-v2-test",NULL};
    struct child_result r=run_child(missing,1);
    assert(!r.ok&&r.error==ENOENT);
    puts("HOST readback guards/NaN/HDR/tolerances PASS; child exit/signal/timeout/spawn failure + next-child continuation PASS (ASan/UBSan)");
    return 0;
}
