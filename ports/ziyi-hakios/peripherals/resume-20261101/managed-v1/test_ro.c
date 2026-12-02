#include "zrf_ro.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static struct zrf_fs fs;
static uint8_t request[ZRF_PACKET],reply[2*ZRF_PACKET],asset[ZRF_PACK],fixture[2048];
static unsigned checks;
#define C(x) do {checks++;if(!(x)){fprintf(stderr,"FAIL %d %s\n",__LINE__,#x);return 1;}}while(0)
static void w(uint8_t *p,uint64_t v,unsigned n){for(unsigned i=0;i<n;i++)p[i]=(uint8_t)(v>>(8*i));}
static uint64_t r(const uint8_t *p,unsigned n){uint64_t v=0;for(unsigned i=0;i<n;i++)v|=(uint64_t)p[i]<<(8*i);return v;}
static size_t pack(unsigned ni,const void *const in[],const size_t len[],unsigned no,const size_t outs[]) {
    size_t at=0;memset(request,0,sizeof(request));
    for(unsigned i=0;i<ni;i++){w(request+at,len[i],4);at+=4;if(len[i])at=(at+7)&~(size_t)7;memcpy(request+at,in[i],len[i]);at+=len[i];}
    for(unsigned i=0;i<no;i++){w(request+at,outs[i],4);at+=4;}return at;
}
static int call(unsigned mid,unsigned ni,const void *const in[],const size_t len[],unsigned no,const size_t outs[],size_t *written) {
    size_t n=pack(ni,in,len,no,outs);memset(reply,0xa5,sizeof(reply));
    return zrf_serve(&fs,0x123,ZRF_SC(mid,ni,no),request,n,reply,sizeof(reply),written);
}
static uint8_t *output(unsigned i) {
    size_t at=0;for(unsigned k=0;;k++){size_t n=(size_t)r(reply+at,4);at+=4;if(n)at=(at+7)&~(size_t)7;if(k==i)return reply+at;at+=n;}
}
static int open_file(const char *name,const char *mode,uint32_t *handle) {
    uint8_t prim[8];w(prim,strlen(name)+1,4);w(prim+4,strlen(mode)+1,4);
    const void *a[]={prim,name,mode};size_t l[]={8,strlen(name)+1,strlen(mode)+1},o[]={4},written;
    int rc=call(0,3,a,l,1,o,&written);if(!rc)*handle=(uint32_t)r(output(0),4);return rc;
}
static int scalar(unsigned method,uint32_t handle,size_t outlen) {
    uint8_t b[4];w(b,handle,4);const void *a[]={b};size_t l[]={4},o[]={outlen},written;
    return call(method,1,a,l,outlen?1:0,o,&written);
}
static int read_file(uint32_t h,uint32_t count,unsigned method) {
    uint8_t b[8];w(b,h,4);w(b+4,count,4);const void *a[]={b};size_t l[]={8},o[]={method==4?8:4,count},written;
    return call(method,1,a,l,2,o,&written);
}
static size_t fixture_pack(void) {
    const char *names[]={"/mnt/vendor/persist/sensors/registry/registry/test","/vendor/etc/sensors/config/a.json",
                         "/vendor/etc/sensors/config/b.json","/vendor/etc/sensors/sns_reg_config"};
    const char *contents[]={"persist-source\n","{\"a\":1}\n","{}\n","version=12\nline2\n"};
    size_t at=16;memcpy(fixture,"ZIYIRFS1",8);w(fixture+8,4,4);
    for(unsigned i=0;i<4;i++){size_t n=strlen(names[i]),size=strlen(contents[i]);w(fixture+at,n,2);w(fixture+at+2,0,2);w(fixture+at+4,size,4);at+=8;memcpy(fixture+at,names[i],n);at+=n;memcpy(fixture+at,contents[i],size);at+=size;}
    w(fixture+12,at,4);return at;
}
int main(int argc,char **argv) {
    size_t fn=fixture_pack(),written;uint32_t h,h2;
    C(zrf_mount(&fs,fixture,fn,0x123)==0);
    C(open_file("/vendor/etc/sensors/sns_reg_config","rb",&h)==0);
    C(read_file(h,100,4)==0);C(r(output(0),4)==17 && r(output(0)+4,4)==1);
    C(!memcmp(output(1),"version=12\nline2\n",17));
    C(scalar(10,h,8)==0&&r(output(0),8)==17);
    C(scalar(8,h,4)==0&&r(output(0),4)==17);
    C(scalar(11,h,0)==0);C(read_file(h,20,20)==0&&!strcmp((char*)output(1),"version=12\n"));
    C(scalar(3,h,0)==0);C(read_file(h,1,4)==ZRF_BADF);
    C(open_file("/vendor/etc/sensors/sns_reg_config","r",&h2)==0 && h2!=h);
    C(read_file(h,1,4)==ZRF_BADF);zrf_reset(&fs);C(read_file(h2,1,4)==ZRF_BADF);
    C(open_file("/persist/sensors/registry/registry/test","r",&h)==0);C(read_file(h,30,4)==0);
    C(!memcmp(output(1),"persist-source\n",15));
    C(open_file("/vendor/etc/sensors/../../secret","r",&h)==ZRF_ACCESS);
    C(open_file("/../../vendor/etc/sensors/sns_reg_config","r",&h)==ZRF_ACCESS);
    C(open_file("/vendor/etc/sensors/./config/../sns_reg_config","r",&h)==0);
    C(open_file("/vendor/etc/sensors/missing","r",&h)==ZRF_NOENT);
    C(open_file("/mnt/vendor/persist/sensors/registry/registry/test","wb",&h)==ZRF_ROFS);
    C(open_file("/vendor/etc/sensors/sns_reg_config","r+",&h)==ZRF_ROFS);
    uint8_t b[16]={0};const void *one[]={b};size_t one_n[]={4},none[]={0};
    unsigned mutations[]={1,5,17,18,24,29,30};
    for(unsigned i=0;i<sizeof(mutations)/sizeof(mutations[0]);i++)C(call(mutations[i],1,one,one_n,0,none,&written)==ZRF_ROFS && written==0);
    for(unsigned mid=32;mid<=33;mid++){w(b,mid,4);C(call(31,1,one,one_n,0,none,&written)==ZRF_ROFS);}
    /* Actual extended-method prefix for stat, per Qualcomm generated skeleton. */
    const char *path="/vendor/etc/sensors/sns_reg_config";w(b,31,4);w(b+4,strlen(path)+1,4);
    const void *two[]={b,path};size_t two_n[]={8,strlen(path)+1},statout[]={96};
    C(call(31,2,two,two_n,1,statout,&written)==0);C(r(output(0),8)==96 && r(output(0)+40,8)==17);
    /* Directory methods use a uint64 handle and a 264-byte QAIC output. */
    path="/vendor/etc/sensors/config";two[1]=path;w(b,strlen(path)+1,4);two_n[0]=4;two_n[1]=strlen(path)+1;size_t dirout[]={8};
    C(call(26,2,two,two_n,1,dirout,&written)==0);uint64_t dir=r(output(0),8);w(b,dir,8);one_n[0]=8;size_t dirent[]={264};
    C(call(28,1,one,one_n,1,dirent,&written)==0&&!strcmp((char*)output(0)+4,"a.json"));
    C(call(28,1,one,one_n,1,dirent,&written)==0&&!strcmp((char*)output(0)+4,"b.json"));
    C(call(28,1,one,one_n,1,dirent,&written)==0&&r(output(0)+260,4)==1);
    C(call(27,1,one,one_n,0,none,&written)==0);C(call(28,1,one,one_n,1,dirent,&written)==ZRF_BADF);
    /* fileExists, qualified explicit virtual search path, and fopen_with_env. */
    path="/vendor/etc/sensors/sns_reg_config";two[1]=path;two_n[0]=4;two_n[1]=strlen(path)+1;w(b,strlen(path)+1,4);size_t exists[]={1};
    C(call(22,2,two,two_n,1,exists,&written)==0 && output(0)[0]==1);
    path="/vendor/etc/sensors/missing";two[1]=path;two_n[1]=strlen(path)+1;w(b,strlen(path)+1,4);
    C(call(22,2,two,two_n,1,exists,&written)==0 && output(0)[0]==0);
    const char *envname="ADSP_LIBRARY_PATH",*delim=";",*relname="sns_reg_config",*readmode="rb";
    uint8_t ev[16];w(ev,strlen(envname)+1,4);w(ev+4,256,4);
    const void *ea[]={ev,envname};size_t el[]={8,strlen(envname)+1},eo[]={4,256};
    C(call(16,2,ea,el,2,eo,&written)==ZRF_NOENT);
    C(zrf_set_search_path(&fs,"/vendor/etc/sensors")==0);
    C(call(16,2,ea,el,2,eo,&written)==0&&!strcmp((char*)output(1),"/vendor/etc/sensors"));
    w(ev+4,2,4);w(ev+8,strlen(relname)+1,4);w(ev+12,3,4);
    const void *wa[]={ev,envname,delim,relname,readmode};size_t wl[]={16,strlen(envname)+1,2,strlen(relname)+1,3},wo[]={4};
    C(call(19,5,wa,wl,1,wo,&written)==0);h=(uint32_t)r(output(0),4);
    w(ev,h,4);w(ev+4,2,4);w(ev+8,0,4);const void *seek[]={ev};size_t sl[]={12};
    C(call(9,1,seek,sl,0,none,&written)==0);C(read_file(h,2,4)==0&&!memcmp(output(1),"rs",2));
    w(ev+4,UINT32_C(0x80000000),4);C(call(9,1,seek,sl,0,none,&written)==ZRF_INVAL);
    C(scalar(8,h,4)==0 && r(output(0),4)==4);C(scalar(3,h,0)==0);
    C(zrf_set_search_path(&fs,"")==0);
    /* All packet truncations fail without an allocated handle or cursor side effect. */
    path="/vendor/etc/sensors/sns_reg_config";const char *mode="rb";w(b,strlen(path)+1,4);w(b+4,3,4);
    const void *oa[]={b,path,mode};size_t ol[]={8,strlen(path)+1,3},oo[]={4};size_t nn=pack(3,oa,ol,1,oo);
    for(size_t cut=0;cut<nn;cut++){zrf_reset(&fs);C(zrf_serve(&fs,0x123,ZRF_SC(0,3,1),request,cut,reply,sizeof(reply),&written)!=0 && written==0);C(!fs.fd[0].used);}
    C(zrf_serve(&fs,0x124,ZRF_SC(0,3,1),request,nn,reply,sizeof(reply),&written)!=0);
    C(zrf_serve(&fs,0x123,ZRF_SC(0,3,1)|1,request,nn,reply,sizeof(reply),&written)!=0);
    C(zrf_serve(&fs,0x123,ZRF_SC(0,3,1),request,nn,reply,8,&written)!=0);
    uint8_t original[2048];memcpy(original,fixture,fn);
    for(size_t cut=0;cut<fn;cut++)C(zrf_mount(&fs,fixture,cut,0x123)!=0&&!fs.valid);
    fixture[16]=255;fixture[17]=255;C(zrf_mount(&fs,fixture,fn,0x123)!=0);memcpy(fixture,original,fn);
    C(zrf_mount(&fs,fixture,fn,0x123)==0);
    for(unsigned i=0;i<ZRF_FDS;i++)C(open_file("/vendor/etc/sensors/sns_reg_config","r",&h)==0);
    C(open_file("/vendor/etc/sensors/sns_reg_config","r",&h)==ZRF_MFILE);zrf_reset(&fs);
    /* Real immutable corpus: every staged byte is delivered through real next2 packing. */
    if(argc==2) {
        FILE *f=fopen(argv[1],"rb");C(f!=NULL);size_t bytes=fread(asset,1,sizeof(asset),f);C(!ferror(f)&&feof(f));fclose(f);
        C(zrf_mount(&fs,asset,bytes,0x123)==0);unsigned files=fs.count;uint64_t total=0;
        for(unsigned i=0;i<files;i++) {
            char name[256];memcpy(name,fs.files[i].path,fs.files[i].pathlen);name[fs.files[i].pathlen]=0;
            C(open_file(name,"rb",&h)==0);C(scalar(10,h,8)==0&&r(output(0),8)==fs.files[i].size);
            size_t at=0;
            do {C(read_file(h,1024,4)==0);size_t got=(size_t)r(output(0),4);C(got<=1024&&got<=fs.files[i].size-at);
                C(!memcmp(output(1),fs.files[i].data+at,got));at+=got;if(r(output(0)+4,4))break;
            }while(1);
            C(at==fs.files[i].size);total+=at;C(scalar(3,h,0)==0);
        }
        C(total==fs.read_bytes);printf("REAL-CORPUS PASS files=%u bytes=%llu; immutable exact copies, no phone\n",files,(unsigned long long)total);
    }
    printf("PASS %u checks; read-only apps_std/next2 HOST only\n",checks);return 0;
}
