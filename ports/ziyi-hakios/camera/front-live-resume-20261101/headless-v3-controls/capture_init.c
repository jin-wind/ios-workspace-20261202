/* Reused FR static PID1; console + sensor2 cdev only. AE/AF commands must be rejected without IO. */
#include "mini.h"
#include "probe_core.h"

/* Apple clang lowers aggregate zero-initialization to bzero even freestanding;
 * libmini has memset but no bzero. Keep the static PID1 self-contained. */
void bzero(void *p,size_t n) { volatile uint8_t *q=p;while(n--)*q++=0; }

static int cam_open(void *ctx) { (void)ctx; return open(HAKIOS_CAMERA_DEVICE,O_RDWR,0); }
static int cam_close(void *ctx,int fd) { (void)ctx; return close(fd); }
static long cam_read(void *ctx,int fd,void *p,size_t n) { (void)ctx; return read(fd,p,n); }
static long cam_write(void *ctx,int fd,const void *p,size_t n) { (void)ctx; return write(fd,p,n); }
static uint64_t wall_ms(void *ctx) {
    struct timeval t={0};(void)ctx;
    if (gettimeofday(&t,NULL)) return UINT64_MAX;
    return (uint64_t)t.tv_sec*1000+(unsigned)t.tv_usec/1000;
}
static bool has_arg(const char *args,const char *word) {
    size_t n=strlen(word);
    for(const char *p=args;*p;) {
        while(*p==' ')p++;
        if(!strncmp(p,word,n) && (p[n]==' ' || p[n]==0))return true;
        while(*p && *p!=' ')p++;
    }
    return false;
}
int main(int argc,char **argv,char **envp) {
    (void)argc;(void)argv;(void)envp;
    int console=open("/dev/console",O_RDWR,0),result=1;
    if(console>=0){dup2(console,1);dup2(console,2);if(console>2)close(console);}
    char args[1024]={0};size_t n=sizeof(args)-1;
    if(sysctlbyname("kern.bootargs",args,&n,NULL,0) ||
       !has_arg(args,"ziyi=1") || !has_arg(args,"rd=md0") ||
       !has_arg(args,"ziyi_camdev=1") || !has_arg(args,"ziyi_front_live=1") || !has_arg(args,"ziyi_front_ctrl=1") ||
       !has_arg(args,"ziyi_cam_uw=0") || !has_arg(args,"ziyi_af=0") ||
       !has_arg(args,"var_store=0") || !has_arg(args,"ziyi_ufs_root=0") ||
       !has_arg(args,"loader_return_after=60") || has_arg(args,"ziyi_camdev_test=1")) {
        puts("FRCTRL FAIL boot contract; no camera opened");goto done;
    }
    uint8_t *arena=mmap(NULL,FR_ARENA,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON,-1,0);
    if(arena==MAP_FAILED){puts("FRCTRL FAIL arena allocation");goto done;}
    struct fr_io io={NULL,cam_open,cam_close,cam_read,cam_write,wall_ms};
    puts("FRCTRL BEGIN manual GD2_STUDY baseline/CIT1024/baseline/gain4/baseline/FLL3308/baseline/reopen; gain+effective timing UNKNOWN; no App/save");
    result=fc_run(&io,arena);
    (void)munmap(arena,FR_ARENA);
done:
    printf("FRCTRL EXIT reader=%s; require native TX/readback/RAW/baseline/cleanup review, not AE or optical PASS\n",result?"FAIL":"PASS");
    if(getpid()==1){
        (void)usleep(250000);
        (void)reboot(0x08); /* same normal RB_HALT -> XNULDRST path as existing static init */
        for(;;)(void)usleep(1000000); /* kernel return timer remains the fallback */
    }
    return result;
}
