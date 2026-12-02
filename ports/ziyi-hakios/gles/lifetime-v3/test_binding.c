/* Host-only test of the production TLS-owner helper, with explicit mock GL and
 * object refcounts. It does not execute Apple binaries, Mesa or a phone driver. */
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
struct eagl { void *object, *gl; int refs, fail; };
static __thread struct eagl *current, *actual;
static atomic_int destroyed;
static void say(const char *s, ...) { (void)s; }
static int hakios_gl_make_current(void *v) {
    struct eagl *e=v;
    if (e && e->fail) return 0;
    actual=e; return 1;
}
static void retain_obj(struct eagl *e) { assert(e->refs>0); ++e->refs; }
static void release_obj(struct eagl *e) {
    assert(e->refs>0);
    if (!--e->refs) {
        assert(current!=e && actual!=e); /* no stale current when dealloc runs */
        if (current) assert(current->refs>0); /* saved/restored next is owned */
        atomic_fetch_add(&destroyed,1); free(e);
    }
}
#define EAGL_BIND_RETAIN(e) retain_obj(e)
#define EAGL_BIND_RELEASE(e) release_obj(e)
#include "eagl_binding.inc"
static struct eagl *make(void) {
    struct eagl *e=calloc(1,sizeof(*e));e->object=e;e->gl=e;e->refs=1;return e;
}
static void *worker(void *unused) {
    (void)unused;
    struct eagl *e=make();assert(binding_set(e));release_obj(e);
    assert(e->refs==1 && binding_current()==e);
    return NULL;
}
int main(void) {
    unsetenv("HAKIOS_GLES_LIFETIME_TRACE");
    struct eagl *a=make(),*b=make();assert(binding_set(a));release_obj(a);
    for(int i=0;i<100;++i)assert(binding_set(a));
    assert(a->refs==1 && binding_current()==a);
    struct eagl *bad=make();bad->fail=1;
    assert(!binding_set(bad));assert(bad->refs==1 && a->refs==1 && current==a && actual==a);
    release_obj(bad);assert(atomic_load(&destroyed)==1);
    assert(binding_set(b));assert(atomic_load(&destroyed)==2);
    release_obj(b);assert(b->refs==1);assert(binding_set(NULL));
    assert(atomic_load(&destroyed)==3 && !binding_current() && !actual);
    for(int i=0;i<32;++i) {pthread_t t;assert(!pthread_create(&t,NULL,worker,NULL));assert(!pthread_join(t,NULL));}
    assert(atomic_load(&destroyed)==35);
    puts("HOST EAGL binding PASS: retain, same-bind balance, failure rollback, publish-before-release, nil release, 32 pthread-exit destructors; ASan/UBSan");
}
