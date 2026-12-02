/* HOST read-only single-file check using the SAME APFS C as frozen live-v2.
 * Equivalent lookup/in-place branch used by hakios_image_file(md1,"fw",name).
 * This does not start a driver, open a device, or write either input file. */
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include "apfs_lib.h"
struct memory {const uint8_t *p;uint64_t n;};
static int read_mem(void *ctx,uint64_t off,void *buf,size_t n){
 struct memory *m=ctx;if(off>m->n||n>m->n-off)return EIO;memcpy(buf,m->p+off,n);return 0;
}
int main(int argc,char **argv){
 assert(argc==3);int fd=open(argv[1],O_RDONLY);assert(fd>=0);struct stat st;assert(!fstat(fd,&st)&&st.st_size>0);
 struct memory mem={.n=(uint64_t)st.st_size};mem.p=mmap(NULL,(size_t)mem.n,PROT_READ,MAP_PRIVATE,fd,0);assert(mem.p!=MAP_FAILED);
 struct apfs_dev dev={.ctx=&mem,.size=mem.n,.read=read_mem,.read_data=read_mem};
 struct apfs_nx *nx=calloc(1,sizeof(*nx));struct apfs_vol *vol=calloc(1,sizeof(*vol));assert(nx&&vol);
 assert(!apfs_nx_open(nx,&dev));uint64_t id=0,size=0,block=0;uint8_t kind=0;int found=0;
 for(unsigned i=0;i<APFS_NX_MAX_FILE_SYSTEMS;i++)if(nx->fs_oid[i]&&!apfs_vol_open(nx,i,vol)&&!apfs_path_lookup(vol,"/fw/ziyi-sensors-ro.pack",&id,&kind)){found=1;break;}
 assert(found);struct apfs_inode inode;assert(!apfs_inode_get(vol,id,&inode));assert(!apfs_inode_size(vol,&inode,&size)&&size==228398);
 assert(!apfs_file_in_place(vol,&inode,&block));assert(block<=mem.n/nx->block_size&&size<=mem.n-block*nx->block_size);
 FILE *fp=fopen(argv[2],"rb");assert(fp);uint8_t *original=malloc((size_t)size);assert(original);
 assert(fread(original,1,(size_t)size,fp)==size&&fgetc(fp)==EOF);fclose(fp);
 assert(!memcmp(original,mem.p+block*nx->block_size,(size_t)size));
 printf("PASS frozen APFS C: /fw/ziyi-sensors-ro.pack inode=%llu block=%llu blocksize=%u bytes=%llu in_place=1 exact-original=1\n",
  (unsigned long long)id,(unsigned long long)block,nx->block_size,(unsigned long long)size);
 free(original);apfs_nx_close(nx);free(vol);free(nx);munmap((void*)mem.p,(size_t)mem.n);close(fd);return 0;
}
