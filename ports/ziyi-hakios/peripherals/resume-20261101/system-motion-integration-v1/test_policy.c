#include "ziyi_persist_profile.h"
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
int main(int argc,char **argv){assert(argc==2);FILE *f=fopen(argv[1],"r");assert(f);char s[1024]={0};size_t n=fread(s,1,sizeof(s)-1,f);fclose(f);while(n&&(s[n-1]=='\n'||s[n-1]=='\r'))s[--n]=0;assert(n==607);assert(ziyi_joint_requested(s)&&!ziyi_production_requested(s));char *p=strstr(s,"ziyi_profile=1");assert(p);p[13]='2';assert(ziyi_joint_requested(s)&&ziyi_production_requested(s));char t[1024];strcpy(t,s);char *z=strstr(t,"loader_return_after=0 ");assert(z);memmove(z,z+22,strlen(z+22)+1);assert(!ziyi_production_requested(t));strcpy(t,s);strcat(t," x");assert(!ziyi_production_requested(t));strcpy(t,s);strstr(t,"loader_return_after=0")[20]='1';assert(!ziyi_production_requested(t));puts("PASS portable P1 unchanged/P2 full literal admission607B; missing/manualtimer mismatch/overbudget rejected");return 0;}
