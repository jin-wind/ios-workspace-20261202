#include "metallib.h"
#include <stdio.h>
#include <string.h>
static uint16_t u16(const uint8_t *p){return (uint16_t)p[0]|(uint16_t)p[1]<<8;}
static uint32_t u32(const uint8_t *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static uint64_t u64(const uint8_t *p){return u32(p)|(uint64_t)u32(p+4)<<32;}
static int span(uint64_t o,uint64_t n,size_t size){return o<=size && n<=size-o;}
#define FAIL(msg) do{if(error&&error_size)snprintf(error,error_size,"%s",msg);return 0;}while(0)
int dazz_mtlb_entry(const void *data,size_t size,const char *name,uint8_t *kind,uint8_t *type,char *error,size_t error_size){
    const uint8_t *b=data;
    if(!b||!name||size<88||memcmp(b,"MTLB",4))FAIL("not a complete MTLB header");
    if(u64(b+16)!=size)FAIL("MTLB declared length mismatch");
    uint64_t fl=u64(b+24),fs=u64(b+32),bc=u64(b+72),bs=u64(b+80);
    if(!span(fl,4,size)||!span(fl+4,fs,size)||!span(bc,bs,size))FAIL("MTLB section outside data");
    for(unsigned at=40;at<=56;at+=16)if(!span(u64(b+at),u64(b+at+8),size))FAIL("metadata section outside data");
    uint32_t count=u32(b+fl);if(count>4096)FAIL("unreasonable function count");
    uint64_t pos=fl+4,endlist=fl+4+fs;int found=0;
    for(uint32_t i=0;i<count;++i){
        if(!span(pos,4,(size_t)endlist))FAIL("truncated function size");
        uint32_t length=u32(b+pos);if(length<8||!span(pos,length,(size_t)endlist))FAIL("invalid function record");
        uint64_t end=pos+length,q=pos+4,air_off=0,air_size=0;const uint8_t *nm=NULL;size_t nm_size=0;
        unsigned seen=0;uint8_t ty=0;int ended=0;
        while(q<end){
            if(!span(q,4,(size_t)end))FAIL("truncated tag");
            const uint8_t *tag=b+q;q+=4;
            if(!memcmp(tag,"ENDT",4)){ended=1;break;}
            if(!span(q,2,(size_t)end))FAIL("truncated tag size");
            uint16_t n=u16(b+q);q+=2;if(!span(q,n,(size_t)end))FAIL("tag outside record");
            unsigned bit=0;
            if(!memcmp(tag,"NAME",4)){bit=1;if(!n||b[q+n-1]!=0||memchr(b+q,0,n-1))FAIL("invalid NAME");nm=b+q;nm_size=n-1;}
            else if(!memcmp(tag,"TYPE",4)){bit=2;if(n!=1)FAIL("invalid TYPE");ty=b[q];}
            else if(!memcmp(tag,"OFFT",4)){bit=4;if(n!=24)FAIL("invalid OFFT");air_off=u64(b+q+16);}
            else if(!memcmp(tag,"MDSZ",4)){bit=8;if(n!=8)FAIL("invalid MDSZ");air_size=u64(b+q);}
            if(bit&&(seen&bit))FAIL("duplicate required tag");seen|=bit;q+=n;
        }
        if(!ended||q!=end||seen!=15)FAIL("incomplete function tags");
        if(air_off>bs||air_size>bs-air_off)FAIL("AIR range outside section");
        if(nm_size==strlen(name)&&!memcmp(nm,name,nm_size)){
            if(found)FAIL("duplicate entry name");found=1;if(type)*type=ty;
        }
        pos=end;
    }
    if(pos!=endlist)FAIL("function-list length mismatch");
    if(!found)FAIL("entry absent from actual MTLB");
    if(kind)*kind=b[10];if(error&&error_size)*error=0;return 1;
}
