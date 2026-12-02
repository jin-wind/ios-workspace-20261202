/* Actual PID1 control flow with simulated sysctl/time only, never hardware. */
#include <assert.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#define main diagnostic_main
#include "../battery_init.c"
#undef main
#undef printf
enum mode { NORMAL,REGISTRY_DELAY,REGISTRY_WRONG,NO_NEW_EPOCH,START_COPY_FAIL,
    STOP_FAIL,STOP_FAIL_LATE_CLEAN,FORBIDDEN_UNSTABLE,FORBIDDEN_SYSCTL,NEGATIVE_ZERO };
static struct {
    enum mode mode;uint64_t us,start_us,stop_us,samples;
    unsigned started,running,stopped,start_calls,stop_calls,reboots,exit_pass,hold,waits;
} model;
static jmp_buf done;
int mock_open(const char *p,int flags,...){(void)p;(void)flags;return 3;}
int mock_close(int fd){(void)fd;return 0;}
int mock_dup2(int a,int b){(void)a;return b;}
int mock_getpid(void){return 1;}
int mock_reboot(int flags){assert(flags==8);model.reboots++;longjmp(done,1);}
int mock_gettimeofday(struct timeval *t,void *tz)
{(void)tz;t->tv_sec=(long)(model.us/1000000);t->tv_usec=(int)(model.us%1000000);return 0;}
int mock_usleep(unsigned us)
{model.us+=us;if(model.hold)longjmp(done,2);assert(model.us<60000000ull);return 0;}
int mock_printf(const char *format,...)
{
    char b[1024];va_list ap;va_start(ap,format);int n=vsnprintf(b,sizeof(b),format,ap);va_end(ap);
    assert(n>=0 && (size_t)n<sizeof(b));
    if(getenv("ZBL_TEST_TRACE"))fputs(b,stderr);
    if(strstr(b,"BQ-LIFECYCLE EXIT PASS"))model.exit_pass++;
    if(strstr(b,"BQ-LIFECYCLE HOLD"))model.hold++;
    if(strstr(b,"BQ-LIFECYCLE WAIT"))model.waits++;
    return n;
}
static uint64_t epochs(void)
{
    if(!model.started)return 0;
    return model.mode==NO_NEW_EPOCH?1:(model.us-model.start_us)/5000000+1;
}
static void fill(struct zbl_probe *p,uint32_t action)
{
    memset(p,0,sizeof(*p));p->version=ZBL_VERSION;p->size=sizeof(*p);p->action=action;
    if(model.mode==STOP_FAIL_LATE_CLEAN && model.stopped && model.us-model.stop_us>=1000000)
        model.running=0;
    p->monitor.configured=model.started;p->monitor.running=model.running;
    p->monitor.details_valid=!model.running;
    p->now_ms=model.us/1000;p->stable=1;
    if(model.started){p->service_count=1;p->registry_id=0x1234;}
    if(model.started && model.running && !model.stopped) {
        p->valid_mask=15;p->property_mask=0x7f;
        p->measured_ms=model.start_us/1000+(epochs()-1)*5000;p->after_ms=p->measured_ms;
        p->sample[0]=model.mode==NEGATIVE_ZERO?0:100;p->sample[1]=4445;
        p->sample[2]=model.mode==NEGATIVE_ZERO?-1:0;p->sample[3]=model.mode==NEGATIVE_ZERO?-550:36150;
        p->values[0]=p->sample[0];p->values[1]=100;p->values[2]=p->sample[1];
        p->values[3]=p->values[4]=p->sample[2];p->values[5]=rounded(p->sample[3],10);p->values[6]=p->sample[3];
        if(model.mode==REGISTRY_DELAY && model.us-model.start_us<2000000){p->property_mask=0;p->service_count=0;p->registry_id=0;}
        if(model.mode==REGISTRY_WRONG)p->values[2]++;
        if(model.mode==FORBIDDEN_UNSTABLE){p->unknown_mask=1;p->stable=0;}
    }
    if(!model.running){p->monitor.attempts=model.samples;p->monitor.samples=model.samples;}
    if(action==ZBL_STOP && (model.mode==STOP_FAIL || model.mode==STOP_FAIL_LATE_CLEAN))p->action_rc=60;
}
int mock_sysctl(const char *name,void *out,size_t *bytes,const void *in,size_t n)
{
    if(!strcmp(name,ZBL_OID)) {
        uint32_t action=0;
        if(in){assert(n==4);memcpy(&action,in,4);}
        if(action==ZBL_START) {
            model.start_calls++;model.started=model.running=1;model.start_us=model.us;
            if(model.mode==START_COPY_FAIL){errno=14;return -1;}
        } else if(action==ZBL_STOP) {
            model.stop_calls++;model.samples=epochs();model.stop_us=model.us;model.stopped=1;
            if(model.mode!=STOP_FAIL && model.mode!=STOP_FAIL_LATE_CLEAN)model.running=0;
        }
        assert(out && bytes && *bytes>=sizeof(struct zbl_probe));
        fill(out,action);*bytes=sizeof(struct zbl_probe);return 0;
    }
    assert(!in && !n && out && bytes && *bytes==4);
    unsigned index=PUBLIC_COUNT;
    for(unsigned i=0;i<PUBLIC_COUNT;i++)if(!strcmp(name,public_names[i]))index=i;
    assert(index<PUBLIC_COUNT);
    int value=0;
    if(model.stopped || !model.running) {
        if(index!=PUBLIC_MASK){errno=2;return -1;}
    } else if(index>=PUBLIC_KNOWN) {
        if(model.mode==FORBIDDEN_SYSCTL && index==7)value=1;
        else {errno=2;return -1;}
    } else {
        struct zbl_probe p;fill(&p,0);
        const int values[PUBLIC_KNOWN]={p.sample[0],p.sample[1],p.sample[2],rounded(p.sample[3],1000),p.sample[3],15,0};
        value=values[index];
    }
    memcpy(out,&value,4);*bytes=4;return 0;
}
static unsigned cases;
static void run(enum mode mode,unsigned pass,unsigned reboot)
{
    memset(&model,0,sizeof(model));model.mode=mode;model.us=1000000;
    int finish=setjmp(done);
    if(!finish){(void)diagnostic_main(0,NULL,NULL);assert(!"PID1 returned instead of halt/hold");}
    assert(model.start_calls==1 && model.stop_calls==1);
    if(model.reboots!=reboot || model.exit_pass!=pass)
        fprintf(stderr,"mode=%d expected pass/reboot=%u/%u actual=%u/%u hold=%u\n",mode,pass,reboot,model.exit_pass,model.reboots,model.hold);
    assert(model.reboots==reboot && model.exit_pass==pass);
    assert(finish==(reboot?1:2));
    if(!reboot)assert(model.hold==1);
    if(mode==REGISTRY_DELAY)assert(model.waits>0 && pass);
    if(mode==FORBIDDEN_UNSTABLE)assert(!model.waits && !pass);
    cases++;
}
int main(void)
{
    run(NORMAL,1,1);run(REGISTRY_DELAY,1,1);run(REGISTRY_WRONG,0,1);
    run(NO_NEW_EPOCH,0,1);run(START_COPY_FAIL,0,1);
    run(STOP_FAIL,0,0);run(STOP_FAIL_LATE_CLEAN,0,0);
    run(FORBIDDEN_UNSTABLE,0,1);run(FORBIDDEN_SYSCTL,0,1);run(NEGATIVE_ZERO,1,1);
    printf("PASS %u actual PID1 control-flow cases; uncertain START always STOP; failed STOP never HALT, even if later clean; propagation waits; unknowns fatal; ASan/UBSan\n",cases);
    return 0;
}
