#include "metallib.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct test_case {const char *path,*name;unsigned kind,type;};
#include "parser_cases.inc"
int main(void){
    unsigned mutations=0;
    for(unsigned i=0;i<sizeof(cases)/sizeof(cases[0]);++i){
        FILE*f=fopen(cases[i].path,"rb");assert(f);assert(!fseek(f,0,SEEK_END));long n=ftell(f);assert(n>0&&n<1024*1024);rewind(f);
        unsigned char*b=malloc(n),*copy=malloc(n);assert(b&&copy);assert(fread(b,1,n,f)==(size_t)n);fclose(f);
        uint8_t kind=0,type=0;char error[200];
        assert(dazz_mtlb_entry(b,n,cases[i].name,&kind,&type,error,sizeof(error)));
        assert(kind==cases[i].kind&&type==cases[i].type);
        size_t trunc[]={0,4,16,87,(size_t)n-1};
        for(unsigned j=0;j<5;++j)assert(!dazz_mtlb_entry(b,trunc[j],cases[i].name,&kind,&type,error,sizeof(error)));
        assert(!dazz_mtlb_entry(b,n,"not_present",&kind,&type,error,sizeof(error)));
        for(unsigned j=0;j<256;++j){memcpy(copy,b,n);unsigned at=(j*65537u+i*1741u)%(unsigned)n;copy[at]^=(unsigned char)(1+(j%255));
            (void)dazz_mtlb_entry(copy,n,cases[i].name,&kind,&type,error,sizeof(error));++mutations;}
        free(copy);free(b);
    }
    printf("HOST actual MTLB parser PASS: %zu original entry cases, %u bounded mutations, truncation/missing-entry negatives; ASan/UBSan\n",sizeof(cases)/sizeof(cases[0]),mutations);
}
