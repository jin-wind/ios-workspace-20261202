/* Host-only ownership test for the exact manager guard included in osmesa.c.
 * Not a GPU, GL, or CoreImage execution result. */
#include <assert.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#define FREE free
struct fake_screen { void (*destroy)(struct fake_screen *); };
struct pipe_frontend_screen { struct fake_screen *screen; };
static struct pipe_frontend_screen *global_fscreen;
static unsigned destroyed;
static void fake_destroy(struct fake_screen *s) { ++destroyed; free(s); }
#include "manager_lifetime.inc"

static void reset_manager(void)
{
    assert(!global_fscreen);
    global_fscreen = calloc(1, sizeof(*global_fscreen));
    global_fscreen->screen = calloc(1, sizeof(*global_fscreen->screen));
    global_fscreen->screen->destroy = fake_destroy;
    manager_live_contexts = 0; manager_exiting = false; destroyed = 0;
}
static void *worker(void *ignored)
{
    (void)ignored;
    for (unsigned i = 0; i < 1000; ++i) {
        struct pipe_frontend_screen *f = manager_acquire();
        if (!f) break;
        assert(f->screen->destroy == fake_destroy);
        manager_release();
    }
    return NULL;
}
int main(void)
{
    unsetenv("HAKIOS_GLES_LIFETIME_TRACE");
    reset_manager();
    assert(manager_acquire()); assert(manager_acquire());
    manager_release();
    destroy_st_manager();
    assert(destroyed == 0 && manager_live_contexts == 1);
    assert(!manager_acquire());
    manager_release();
    assert(destroyed == 1 && !global_fscreen);
    destroy_st_manager(); assert(destroyed == 1);
    reset_manager();
    assert(manager_acquire()); manager_release(); assert(!destroyed);
    destroy_st_manager(); assert(destroyed == 1);
    for (unsigned round = 0; round < 32; ++round) {
        reset_manager();
        assert(manager_acquire()); /* the final screen owner while workers race exit */
        pthread_t threads[4];
        for (unsigned i = 0; i < 4; ++i) assert(!pthread_create(&threads[i], NULL, worker, NULL));
        destroy_st_manager();
        assert(!destroyed);
        for (unsigned i = 0; i < 4; ++i) pthread_join(threads[i], NULL);
        manager_release(); assert(destroyed == 1 && !global_fscreen);
    }
    puts("HOST manager lifetime PASS: deferred exit, final release, duplicate exit, reject post-exit acquire, 32 concurrent rounds");
    return 0;
}
