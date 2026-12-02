/* Host mock of the exact ownership helpers; no Apple or GPU code executes. */
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
struct eagl { void *object,*gl; int refs,fail; };
static __thread struct eagl *current,*actual;
static atomic_int destroyed;
static void say(const char *s,...) { (void)s; }
static int hakios_gl_make_current(void *p) { struct eagl *e=p; if(e&&e->fail)return 0;actual=e;return 1; }
static void retain_obj(struct eagl *e) { assert(e->refs>0);++e->refs; }
static void release_obj(struct eagl *e) {
    assert(e->refs>0);
    if(!--e->refs) { assert(current!=e&&actual!=e); if(current)assert(current->refs>0);atomic_fetch_add(&destroyed,1);free(e); }
}
#define EAGL_BIND_RETAIN(e) retain_obj(e)
#define EAGL_BIND_RELEASE(e) release_obj(e)
#include "eagl_binding.inc"
#include "eagl_scope.inc"
static struct eagl *make(void) { struct eagl *e=calloc(1,sizeof(*e));e->object=e;e->gl=e;e->refs=1;return e; }
#define BORROW(e) struct eagl_binding_scope s __attribute__((cleanup(binding_scope_end)))=binding_scope_begin(e);assert(s.active)
static void early(struct eagl *e) { BORROW(e);assert(current==e);return; }
static void nest(struct eagl *a,struct eagl *b) {
    BORROW(a);assert(current==a);early(b);assert(current==a);early(a);assert(current==a);
}
static void public_change(struct eagl *temporary,struct eagl *next) {
    BORROW(temporary);assert(binding_set(next));assert(current==next);
}
static void *worker(void *ignored) {
    (void)ignored;
    struct eagl *a=make(),*b=make();
    assert(binding_set(a));release_obj(a);
    for(unsigned i=0;i<100;i++) { early(b);assert(binding_current()==a&&current==a&&b->refs==1); }
    release_obj(b);return NULL;
}
int main(void) {
    unsetenv("HAKIOS_GLES_LIFETIME_TRACE");
    struct eagl *a=make(),*b=make(),*bad=make();bad->fail=1;
    assert(binding_set(a));assert(a->refs==2);
    for(unsigned i=0;i<1000;i++) {nest(b,a);assert(a->refs==2&&b->refs==1&&current==a&&binding_current()==a);}
    struct eagl_binding_scope failed=binding_scope_begin(bad);assert(!failed.active);binding_scope_end(&failed);
    assert(current==a&&actual==a&&a->refs==2&&bad->refs==1);
    public_change(b,b);assert(current==b&&binding_current()==b&&a->refs==1&&b->refs==2);
    public_change(a,NULL);assert(!current&&!actual&&!binding_current()&&a->refs==1&&b->refs==1);
    early(a);assert(!current&&!binding_current()&&a->refs==1);
    release_obj(a);release_obj(b);release_obj(bad);assert(atomic_load(&destroyed)==3);
    for(unsigned i=0;i<32;i++) {pthread_t t;assert(!pthread_create(&t,NULL,worker,NULL));assert(!pthread_join(t,NULL));}
    assert(atomic_load(&destroyed)==67);
    puts("HOST scope PASS: nested/same/early-return/failure/public-change/implicit-release and32 real thread destructors; synthetic ownership only");
}
