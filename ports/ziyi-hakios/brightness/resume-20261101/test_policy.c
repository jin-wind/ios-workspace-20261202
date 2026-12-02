/* Actual frozen v3 admission function, not a reimplementation. HOST only. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ziyi_persist_profile.h"
static void check(const char *p,size_t expected) {
    FILE *f=fopen(p,"rb");assert(f);char s[1024];size_t n=fread(s,1,sizeof(s)-1,f);fclose(f);
    while(n&&(s[n-1]=='\n'||s[n-1]=='\r'))--n;s[n]=0;
    assert(n==expected && ziyi_joint_requested(s));
}
int main(int argc,char **argv){assert(argc==3);check(argv[1],607);check(argv[2],606);puts("PASS 2 actual frozen joint-v3 raw-admission checks (607/606B)");}
