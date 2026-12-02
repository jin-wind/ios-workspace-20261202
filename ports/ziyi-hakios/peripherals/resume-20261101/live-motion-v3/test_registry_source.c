/* HOST exercise of exact production loader on the original real pack bytes.
 * Only in-memory source-copy mutation tests; original files/persist untouched. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef size_t vm_size_t;
#define Z_WAITOK 1
static unsigned live,root_calls,image_calls,alloc_calls,missing,oom;
static uint64_t image_bytes;static uint8_t *real_pack;
static unsigned flag(const char *s){assert(!strcmp(s,"zlive"));return live;}
static const uint8_t *hakios_adsp_fw_file(const char *name,uint64_t *n){assert(!strcmp(name,"ziyi-sensors-ro.pack"));root_calls++;*n=228398;return real_pack;}
const uint8_t *hakios_image_file(const char *dir,const char *name,uint64_t *n,int *disk){
 assert(!strcmp(dir,"fw")&&!strcmp(name,"ziyi-sensors-ro.pack"));image_calls++;*n=image_bytes;*disk=1;return missing?NULL:real_pack;
}
static void *kalloc_data(vm_size_t n,int flags){assert(n==228398&&flags==Z_WAITOK);alloc_calls++;return oom?NULL:malloc(n);}
#include "registry_load.inc"
static void reset(void){live=1;root_calls=image_calls=alloc_calls=missing=oom=0;image_bytes=228398;}
int main(int argc,char **argv){
 assert(argc==2);FILE *f=fopen(argv[1],"rb");assert(f);real_pack=malloc(228398);assert(real_pack);assert(fread(real_pack,1,228398,f)==228398&&fgetc(f)==EOF);fclose(f);
 uint64_t n;reset();const uint8_t *p=zfm_registry_pack(&n);assert(p&&p!=real_pack&&n==228398&&image_calls==1&&!root_calls&&alloc_calls==1&&!memcmp(p,real_pack,n));
 uint8_t original=real_pack[0];real_pack[0]^=0xff;assert(p[0]==original);real_pack[0]=original;free((void*)p);
 reset();missing=1;assert(!zfm_registry_pack(&n)&&!n&&!root_calls&&!alloc_calls);
 reset();image_bytes=228397;assert(!zfm_registry_pack(&n)&&!n&&!root_calls&&!alloc_calls);
 reset();oom=1;assert(!zfm_registry_pack(&n)&&!n&&!root_calls&&alloc_calls==1);
 reset();live=0;p=zfm_registry_pack(&n);assert(p==real_pack&&n==228398&&root_calls==1&&!image_calls&&!alloc_calls);
 free(real_pack);puts("PASS HOST: real228398B RAM pack copied with owned lifetime; absent/size/OOM zero-map; old keep0 source exact");return 0;
}
