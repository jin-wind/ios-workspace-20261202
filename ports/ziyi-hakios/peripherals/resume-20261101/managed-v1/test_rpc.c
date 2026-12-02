#include "zrp_rpc.h"
#include <stdio.h>
#include <string.h>
static struct zrp_session s;
static struct zrf_fs fs;
static _Alignas(4096) uint8_t dma[ZRP_DMA_MIN+4096];
static uint8_t packfile[256],sent[40],request[1024];
static unsigned sends,syncs,checks;static int send_error,sync_error;
static void put(uint8_t *p,uint64_t v,unsigned n){for(unsigned i=0;i<n;i++)p[i]=(uint8_t)(v>>(8*i));}
static uint64_t get(const uint8_t *p,unsigned n){uint64_t v=0;for(unsigned i=0;i<n;i++)v|=(uint64_t)p[i]<<(8*i);return v;}
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %d %s\n",__LINE__,#x);return 1;}}while(0)
static int send_mock(void *c,const void *p,uint32_t n){(void)c;if(n!=40)return -1;memcpy(sent,p,n);sends++;return send_error;}
static int sync_mock(void *c,const struct zrp_dma *d,uint32_t used,unsigned device){(void)c;(void)device;if(d->cpu!=dma||used>ZRP_DMA_MIN||used%4096)return -1;syncs++;return sync_error;}
/* Authored mock PA/IOVA values only. Never passed to any hardware API. */
static const struct zrp_dma map={dma,UINT64_C(0x100001000),UINT64_C(0x380010000),ZRP_DMA_MIN,0x1803};
static void setup(unsigned pd) {
    static const char name[]="/vendor/etc/sensors/sns_reg_config",value[]="version=12\n";
    memcpy(packfile,"ZIYIRFS1",8);put(packfile+8,1,4);size_t n=16;
    put(packfile+n,sizeof(name)-1,2);put(packfile+n+2,0,2);put(packfile+n+4,sizeof(value)-1,4);n+=8;
    memcpy(packfile+n,name,sizeof(name)-1);n+=sizeof(name)-1;memcpy(packfile+n,value,sizeof(value)-1);n+=sizeof(value)-1;put(packfile+12,n,4);
    (void)zrf_mount(&fs,packfile,n,0x123);memset(dma,0xa5,sizeof(dma));sends=syncs=0;send_error=sync_error=0;
    const struct zrp_ops ops={NULL,send_mock,sync_mock};zrp_init(&s,&ops,&fs,77,pd,UINT64_C(0x123400000000));
}
static int ack(uint64_t now,int ret) {uint8_t b[12];put(b,s.ctx,8);put(b+8,(uint32_t)ret,4);return zrp_rx(&s,b,12,now);}
static size_t args_pack(unsigned ni,const void *const in[],const size_t lens[],unsigned no,const size_t outs[]) {
    size_t n=0;memset(request,0,sizeof(request));
    for(unsigned i=0;i<ni;i++){put(request+n,lens[i],4);n+=4;if(lens[i])n=(n+7)&~(size_t)7;memcpy(request+n,in[i],lens[i]);n+=lens[i];}
    for(unsigned i=0;i<no;i++){put(request+n,outs[i],4);n+=4;}return n;
}
static int reverse(unsigned h,unsigned scalar,size_t n,uint64_t now) {
    uint8_t *hdr=dma+s.out_off[0];put(hdr,0x100+s.calls,4);put(hdr+4,h,4);put(hdr+8,scalar,4);put(hdr+12,n,4);
    memcpy(dma+s.out_off[1],request,n);return ack(now,0);
}
int main(void) {
    setup(0);CHECK(zrp_start(&s,&map,0,0)==0&&s.phase==ZRP_OFF&&!sends);
    CHECK(zrp_start(&s,NULL,1,0)==ZRP_MAP&&s.phase==ZRP_NEED_DMA&&!sends);
    setup(0);struct zrp_dma bad=map;bad.sid=0x1b23;CHECK(zrp_start(&s,&bad,1,0)==ZRP_BAD&&!sends);
    setup(0);bad=map;bad.dsp_address=0;CHECK(zrp_start(&s,&bad,1,0)==ZRP_MAP&&!sends);
    setup(0);bad=map;bad.cpu=(uint8_t*)&s;CHECK(zrp_start(&s,&bad,1,0)==ZRP_BAD&&!sends);
    setup(0);CHECK(zrp_start(&s,&map,1,100)==0&&s.phase==ZRP_ATTACH&&sends==1);
    CHECK(get(sent,4)==0&&get(sent+4,4)==77&&get(sent+16,4)==1&&get(sent+20,4)==ZRF_SC(0,1,0));
    CHECK(get(sent+24,8)==map.dsp_address&&get(sent+32,8)==4096);
    CHECK(get(dma,8)==(uint64_t)(uintptr_t)dma+640&&get(dma+8,8)==4&&get(dma+640,4)==77);
    uint8_t wrong[12]={0};put(wrong,s.ctx+16,8);CHECK(zrp_rx(&s,wrong,12,101)==0&&s.ignored==1&&sends==1);
    CHECK(ack(102,0)==0&&s.phase==ZRP_OPEN&&sends==2);
    CHECK(!strcmp((char*)dma+(get(dma+16,8)-(uint64_t)(uintptr_t)dma),"adsp_default_listener"));
    put(dma+s.out_off[0],0x7788,4);put(dma+s.out_off[0]+4,0,4);
    CHECK(ack(103,0)==0&&s.phase==ZRP_REGISTER&&get(sent+16,4)==0x7788);
    CHECK(ack(104,0)==0&&s.phase==ZRP_INIT2&&get(sent+16,4)==3&&get(sent+20,4)==ZRF_SC(3,0,0));
    CHECK(ack(105,0)==0&&s.phase==ZRP_SERVE&&get(sent+20,4)==ZRF_SC(4,2,2));
    uint8_t prim[16];const char *module="apps_std";put(prim,9,4);put(prim+4,16,4);
    const void *open_module[]={prim,module};size_t modlen[]={8,9},modout[]={8,16};
    size_t n=args_pack(2,open_module,modlen,2,modout);
    CHECK(reverse(0,ZRF_SC(0,2,2),n,106)==0&&s.previous_result==0&&s.calls==1);
    CHECK(get(s.outbuf+8,4)==0x123&&get(s.outbuf+12,4)==0);
    module="apps_mem";open_module[1]=module;n=args_pack(2,open_module,modlen,2,modout);
    CHECK(reverse(0,ZRF_SC(0,2,2),n,107)==0&&s.previous_result==6&&!s.outbytes);
    const char *file="/vendor/etc/sensors/sns_reg_config",*mode="rb";put(prim,strlen(file)+1,4);put(prim+4,3,4);
    const void *fopen_args[]={prim,file,mode};size_t flen[]={8,strlen(file)+1,3},fout[]={4};n=args_pack(3,fopen_args,flen,1,fout);
    CHECK(reverse(0x123,ZRF_SC(0,3,1),n,108)==0&&s.previous_result==0);
    uint32_t fd=(uint32_t)get(s.outbuf+8,4);CHECK(fd!=0);
    put(prim,fd,4);put(prim+4,64,4);const void *read_args[]={prim};size_t read_len[]={8},read_out[]={8,64};n=args_pack(1,read_args,read_len,2,read_out);
    CHECK(reverse(0x123,ZRF_SC(4,1,2),n,109)==0&&s.previous_result==0&&fs.read_bytes==11);
    CHECK(get(s.outbuf+8,4)==11&&get(s.outbuf+12,4)==1&&!memcmp(s.outbuf+24,"version=12\n",11));
    uint8_t byte=1;put(prim+4,1,4);const void *write_args[]={prim,&byte};size_t wl[]={8,1},wo[]={8};n=args_pack(2,write_args,wl,1,wo);
    CHECK(reverse(0x123,ZRF_SC(5,2,1),n,110)==0&&s.previous_result==ZRF_ROFS&&!s.outbytes&&fs.writes_refused==1);
    for(size_t i=ZRP_DMA_MIN;i<sizeof(dma);i++)CHECK(dma[i]==0xa5);
    unsigned last=sends;zrp_tick(&s,20100);CHECK(s.phase==ZRP_STOPPED&&s.poisoned&&sends==last);
    CHECK(ack(20101,0)==0&&sends==last); /* revoked; late DMA still requires physical stop before free */
    setup(2);CHECK(zrp_start(&s,&map,1,1)==0&&(get(sent+8,8)&3)==2);
    zrp_tick(&s,1501);CHECK(s.phase==ZRP_ERROR&&s.last_error==ZRP_TIMEOUT&&s.poisoned);
    CHECK(ack(1502,0)==0&&sends==1);
    setup(0);send_error=1;CHECK(zrp_start(&s,&map,1,0)==ZRP_SEND&&s.poisoned);
    setup(0);sync_error=1;CHECK(zrp_start(&s,&map,1,0)==ZRP_MAP&&!sends);
    setup(0);CHECK(zrp_start(&s,&map,1,0)==0);CHECK(ack(1,7)==ZRP_REMOTE&&s.remote_result==7);
    setup(0);CHECK(zrp_start(&s,&map,1,100)==0);zrp_tick(&s,99);CHECK(s.phase==ZRP_ERROR);
    setup(0);CHECK(zrp_start(&s,&map,1,0)==0);uint8_t short_reply[8];put(short_reply,s.ctx,8);
    CHECK(zrp_rx(&s,short_reply,8,1)==ZRP_WIRE&&s.poisoned);
    setup(0);CHECK(zrp_start(&s,&map,1,0)==0);
    uint8_t v2[24]={0};put(v2,s.ctx,8);put(v2+12,2,4);put(v2+20,2,4);
    CHECK(zrp_rx(&s,v2,24,1)==0&&s.phase==ZRP_ATTACH&&s.waiting&&sends==1);
    put(v2+12,3,4);CHECK(zrp_rx(&s,v2,24,2)==0&&s.phase==ZRP_OPEN&&sends==2);
    setup(0);CHECK(zrp_start(&s,&map,1,0)==0);put(v2,s.ctx,8);put(v2+20,9,4);
    CHECK(zrp_rx(&s,v2,24,1)==ZRP_WIRE&&s.poisoned);
    printf("PASS %u HOST wire checks: primary-schema attach/listener states -> apps_std file bytes; no MMIO/native claim\n",checks);return 0;
}
