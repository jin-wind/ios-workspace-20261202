#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "gd2_transaction.h"
struct mock {struct gd2_readback actual,staged,old;unsigned writes,reads,fail_write,fail_read,delayed;bool mismatch;};
static struct gd2_readback rb(const struct gd2_plan*p){return(struct gd2_readback){.valid_mask=GD2_READ_ALL,.cit_lines=p->cit_lines,.frame_lines=p->frame_lines,.analog_code=p->analog.code};}
static int write_reg(void*v,const struct gd2_write*w){
 struct mock*m=v;m->writes++;assert(w->address_bytes==2);
 if(m->writes==m->fail_write)return EIO;
 if(w->address==0x0104){assert(w->data_bytes==1);if(w->value){m->staged=m->actual;m->actual.group_hold=1;}else{m->actual=m->staged;m->actual.group_hold=0;}return 0;}
 assert(w->data_bytes==2&&m->actual.group_hold==1);
 if(w->address==0x0340)m->staged.frame_lines=w->value;
 else if(w->address==0x0202)m->staged.cit_lines=w->value;
 else {assert(w->address==0x0204);m->staged.analog_code=w->value;}
 return 0;
}
static int read_regs(void*v,struct gd2_readback*r){
 struct mock*m=v;m->reads++;*r=m->actual;
 if(m->reads==m->fail_read){r->valid_mask=0;r->io_error=EIO;return EIO;}
 if(m->reads>1&&m->delayed){m->delayed--;*r=m->old;}
 if(m->reads>1&&m->mismatch)r->cit_lines++;
 return 0;
}
int main(void){
 struct gd2_request a={256,1024,1654},b={1024,4096,3308};struct gd2_plan old,next;
 assert(!zgc_plan_exact(&a,&old)&&!zgc_plan_exact(&b,&next));assert(next.analog.code==128);
 struct gd2_request bad={256,1025,1654};assert(zgc_plan_exact(&bad,&next)==ERANGE);
 bad=(struct gd2_request){1,1024,1654};assert(zgc_plan_exact(&bad,&next)==ERANGE);
 bad=(struct gd2_request){256,16385,1654};assert(zgc_plan_exact(&bad,&next)==ERANGE);
 bad=(struct gd2_request){256,1024,3309};assert(zgc_plan_exact(&bad,&next)==ERANGE);
 assert(!zgc_plan_exact(&b,&next));
 for(unsigned f=0;f<=5;f++){
  struct mock m={.actual=rb(&old),.staged=rb(&old),.old=rb(&old),.fail_write=f};struct zgc_io io={&m,write_reg,read_regs};struct zgc_transaction t;
  int rc=zgc_execute(&io,&old,&next,&t);assert((rc==0)==(f==0));assert(t.release_attempted);
  if(!f){assert(m.writes==5&&t.acknowledged_writes==5&&t.readback_polls==1);m.writes=m.reads=0;assert(!zgc_execute(&io,&next,&old,&t));}
  else if(f<5)assert(t.primary_error==EIO&&!t.release_error);
  else assert(t.release_error==EIO&&t.after.group_hold==1);
 }
 struct mock m={.actual=rb(&old),.staged=rb(&old),.old=rb(&old),.delayed=3};struct zgc_io io={&m,write_reg,read_regs};struct zgc_transaction t;
 assert(!zgc_execute(&io,&old,&next,&t)&&t.readback_polls==4&&m.writes==5);
 m=(struct mock){.actual=rb(&old),.staged=rb(&old),.old=rb(&old),.mismatch=true};assert(zgc_execute(&io,&old,&next,&t)==EIO&&t.readback_polls==8&&m.writes==5);
 m=(struct mock){.actual=rb(&old),.staged=rb(&old),.old=rb(&old),.fail_read=2};assert(zgc_execute(&io,&old,&next,&t)==EIO&&t.readback_error==EIO&&t.readback_polls==1);
 m=(struct mock){.actual=rb(&old)};m.actual.cit_shift=1;assert(zgc_execute(&io,&old,&next,&t)==ENOTSUP&&m.writes==0&&!t.hold_attempted);
 m=(struct mock){.actual=rb(&old)};m.actual.group_hold=1;assert(zgc_execute(&io,&old,&next,&t)==EIO&&m.writes==0);
 puts("HOST PASS real executor recipe/quantum/bounds/write failure each slot/release/read failures/delayed REGISTER readback/baseline restore; NOT native");return 0;
}
