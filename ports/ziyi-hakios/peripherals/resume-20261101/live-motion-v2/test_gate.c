/* Compile the actual emitted gate snippet with PE parser/cdev HOST spies. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static uint32_t budget_value,listen_value,last_step;
static bool keep,seen_budget,seen_listen,zssa;
static unsigned accepted,init_calls;static int init_rc;
static bool PE_parse_boot_argn(const char *s,void *p,unsigned n){
 assert(n==4);if(!strcmp(s,"loader_return_after")){if(seen_budget)memcpy(p,&budget_value,4);return seen_budget;}
 assert(!strcmp(s,"adsp_listen"));if(seen_listen)memcpy(p,&listen_value,4);return seen_listen;
}
static bool option(const char *s){
 if(!strcmp(s,"zlive"))return true;if(!strcmp(s,"zssa"))return zssa;
 uint32_t n=0;return PE_parse_boot_argn(s,&n,sizeof(n))&&n!=0;
}
static int zlm_init(void){init_calls++;return init_rc;}
static void old_gate(void){
#include "old_gate.inc"
 accepted=1;
}
static void new_gate(void){
#include "live_gate.inc"
 accepted=1;
}
static void reset(void){budget_value=90;listen_value=1;keep=true;last_step=10;seen_budget=seen_listen=true;zssa=false;init_rc=0;accepted=init_calls=0;}
int main(void){
 reset();old_gate();assert(!accepted&&!init_calls); /* native failure reproduced */
 reset();new_gate();assert(accepted&&init_calls==1);
 for(unsigned i=0;i<4;i++){reset();budget_value=(unsigned[]){59,60,120,121}[i];new_gate();assert(accepted==(i==1||i==2));assert(init_calls==accepted);}
 reset();listen_value=35;new_gate();assert(!accepted&&!init_calls);
 reset();seen_budget=false;new_gate();assert(!accepted&&!init_calls);
 reset();seen_listen=false;new_gate();assert(!accepted&&!init_calls);
 reset();keep=false;new_gate();assert(!accepted&&!init_calls);
 reset();zssa=true;new_gate();assert(!accepted&&!init_calls);
 reset();init_rc=6;new_gate();assert(!accepted&&init_calls==1);
 puts("PASS12 HOST actual-gate cases; real90/1 accepted, bool bug/limits/missing fields/setup error covered");return 0;
}
