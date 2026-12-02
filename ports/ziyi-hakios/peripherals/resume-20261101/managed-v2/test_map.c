#include "zfm_map.h"
#include <stdio.h>
#include <string.h>
static uint32_t g[2048],cb[1024],original[2048];static uint64_t table[2048];
static struct zfm_state state;static unsigned calls,failwrite,timeout,checks,tbi_readback,tcr2_xor,ttbr_xor;
#define C(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);return 1;}}while(0)
static uint32_t *reg(uint64_t p){if(p>=ZFM_G&&p<ZFM_G+sizeof(g))return &g[(p-ZFM_G)/4];if(p>=ZFM_C&&p<ZFM_C+sizeof(cb))return &cb[(p-ZFM_C)/4];return NULL;}
static int readm(void *u,uint64_t p,uint32_t *v){(void)u;uint32_t *q=reg(p);if(!q)return -1;*v=p==ZFM_C+0x7f4?timeout:*q;
 if(p==ZFM_C+0x10&&*q==0x38001)*v=(*v|tbi_readback)^tcr2_xor;
 if(p==ZFM_C+0x20&&state.cb_touched)*v^=ttbr_xor;
 return 0;}
static int allow(uint64_t p) {
 if(p==ZFM_G+0x1018||p==ZFM_G+0x1818)return 1;
 for(unsigned n=121;n<=123;n++)if(p==ZFM_G+0x800+4*n||p==ZFM_G+0xc00+4*n)return 1;
 const unsigned o[]={0,0x10,0x20,0x24,0x28,0x2c,0x30,0x34,0x38,0x3c,0x618,0x7f0};
 for(unsigned i=0;i<sizeof(o)/sizeof(o[0]);i++)if(p==ZFM_C+o[i])return 1;return 0;
}
static int writem(void *u,uint64_t p,uint32_t v){(void)u;calls++;if(!allow(p)){fprintf(stderr,"FORBIDDEN WRITE %llx\n",(unsigned long long)p);return -1;}if(failwrite==calls)return -1;*reg(p)=v;return 0;}
static void waitm(void *u,unsigned us){(void)u;(void)us;}
static const struct zfm_io io={NULL,readm,writem,waitm};
static void setup(void){memset(g,0,sizeof(g));memset(cb,0,sizeof(cb));calls=failwrite=timeout=tbi_readback=tcr2_xor=ttbr_xor=0;
 g[0]=0x210406;g[0x20/4]=0x4c017e7d;g[0x24/4]=0x6000004e;g[0x28/4]=0x5111;
 for(unsigned i=0;i<125;i++)g[(0xc00+4*i)/4]=0x20000;
 g[0x800/4]=0x80000020;g[0xc00/4]=0;
 g[(0x800+4*120)/4]=0x80011c00;g[(0xc00+4*120)/4]=5;
 g[(0x800+4*124)/4]=0x84400800;g[(0xc00+4*124)/4]=77;
 cb[0]=0x12ec611c;cb[0x20/4]=0x3cbe2289;cb[0x24/4]=0xc5f86a70;
 cb[0x30/4]=0x21a2406;cb[0x10/4]=0x40020065;memcpy(original,g,sizeof(g));}
static int protected_equal(void){for(unsigned i=0;i<125;i++)if(i<121||i>123)if(g[(0x800+i*4)/4]!=original[(0x800+i*4)/4]||g[(0xc00+i*4)/4]!=original[(0xc00+i*4)/4])return 0;return 1;}
int main(void){
 const uint64_t tp=UINT64_C(0x100100000),rp=UINT64_C(0x100200000),sp=UINT64_C(0x100300000); /* authored mocks, not board PAs */
 C(zfm_tables(table,sizeof(table),tp,rp,sp)==0);unsigned entries=0;
 for(unsigned i=0;i<2048;i++)entries+=table[i]!=0;C(entries==130);C(table[2]==((tp+4096)|3));C(table[512]==((tp+8192)|3));
 for(unsigned i=0;i<128;i++)C((table[1024+i]&UINT64_C(0x0000fffffffff000))==(i<64?rp:sp)+(uint64_t)(i&63)*4096);
 C(zfm_tables(table,sizeof(table),tp,rp,rp)==ZFM_ADDRESS);C(zfm_tables(table,sizeof(table),0,rp,sp)==ZFM_ADDRESS);
 C(zfm_tables(table,sizeof(table),tp,UINT64_C(1)<<36,sp)==ZFM_ADDRESS);
 setup();C(zfm_program(&state,&io,tp)==0&&state.published==7&&calls>0&&protected_equal());unsigned written=calls;
 for(unsigned i=0;i<3;i++){C(g[(0x800+4*(121+i))/4]==0x80001803+i);C(g[(0xc00+4*(121+i))/4]==6);}
 C(zfm_release(&state,&io,0,1,1)==ZFM_RETAIN&&calls==written);C(zfm_release(&state,&io,1,0,1)==ZFM_RETAIN&&calls==written);C(zfm_release(&state,&io,1,1,0)==ZFM_RETAIN&&calls==written);
 C(zfm_release(&state,&io,1,1,1)==0&&state.smr_restored==7&&state.disabled&&protected_equal());C(cb[0]==0&&cb[0x24/4]!=(uint32_t)0xc5f86a70);
 for(unsigned i=121;i<=123;i++){C(g[(0x800+4*i)/4]==0);C(g[(0xc00+4*i)/4]==0x20000);}
 setup();g[0x20/4]=124;C(zfm_program(&state,&io,tp)==ZFM_GEOMETRY&&calls==0);
 setup();g[(0x800+7*4)/4]=0x80071800;C(zfm_program(&state,&io,tp)==ZFM_BUSY&&calls==0); /* masked targets in protected old slot */
 setup();g[(0x800+7*4)/4]=0x80000080;g[(0xc00+7*4)/4]=6;C(zfm_program(&state,&io,tp)==ZFM_BUSY&&calls==0);
 setup();cb[0]|=1;C(zfm_program(&state,&io,tp)==ZFM_BUSY&&calls==0);
 setup();cb[0x58/4]=2;C(zfm_program(&state,&io,tp)==ZFM_BUSY&&calls==0);
 setup();timeout=1;C(zfm_program(&state,&io,tp)==ZFM_TIMEOUT&&state.published==0&&protected_equal());timeout=0;C(zfm_release(&state,&io,1,1,1)==0&&state.disabled);
 for(unsigned k=1;k<=written;k++){setup();failwrite=k;C(zfm_program(&state,&io,tp)!=0);failwrite=0;C(zfm_release(&state,&io,1,1,1)==0);C(protected_equal()&&cb[0]==0);}
 setup();C(zfm_program(&state,&io,tp)==0);g[(0x800+4*121)/4]=0x80009999;written=calls;C(zfm_release(&state,&io,1,1,1)==ZFM_CONFLICT&&calls==written);
 setup();C(zfm_program(&state,&io,tp)==0);g[0x800/4]^=1;written=calls;C(zfm_release(&state,&io,1,1,1)==ZFM_CONFLICT&&calls==written);
 /* Native positive and real-control negative cases; no generic gate relaxation. */
 setup();tbi_readback=0x60;C(zfm_program(&state,&io,tp)==0&&state.published==7);
 C(cb[0x10/4]==0x38001);uint32_t actual;C(readm(NULL,ZFM_C+0x10,&actual)==0&&actual==0x38061);
 const unsigned wrong_controls[]={0x8000,0x10,0x1}; /* SEP, AS, PASize */
 for(unsigned i=0;i<3;i++){setup();tbi_readback=0x60;tcr2_xor=wrong_controls[i];C(zfm_program(&state,&io,tp)==ZFM_IO&&state.published==0);}
 setup();tbi_readback=0x60;ttbr_xor=0x1000;C(zfm_program(&state,&io,tp)==ZFM_IO&&state.published==0);
 printf("PASS %u managed-map HOST checks: exact512KiB, protected writes0, stop-gated retirement, no junk CB replay\n",checks);return 0;}
