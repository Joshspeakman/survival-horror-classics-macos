/* WaitForMultipleObjects waiting for any of several objects wakes when one is signalled, whatever signals it (an event, a
 * semaphore, a mutex, a thread's end), and a short timeout is kept. The helpers are the wait-all test's. */
#define WAIT_HELPERS_ONLY
#include "wait_all_test.c"
void imp_kernel32_ReleaseSemaphore(Ctx *),imp_kernel32_ReleaseMutex(Ctx *);
static double now_us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1e6+t.tv_nsec/1e3;}
enum { EVENT, SEMAPHORE, MUTEX };
static struct { int kind; uint32_t h; Ctx c; volatile double at; } shot;
static void *signal_later(void *arg)
{
    (void)arg; usleep(3000 + (unsigned)(rand() % 1000));                       /* (out of step with any polling) */
    shot.at = now_us();
    if (shot.kind == EVENT) call(&shot.c, sp2, imp_kernel32_SetEvent, shot.h, 0, 0, 0);
    else if (shot.kind == SEMAPHORE) call(&shot.c, sp2, imp_kernel32_ReleaseSemaphore, shot.h, 1, 0, 0);
    else call(&shot.c, sp2, imp_kernel32_ReleaseMutex, shot.h, 0, 0, 0);
    return 0;
}
static int cmp(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
enum { ROUNDS = 41 };
static double median_wake(Ctx *c, int kind, uint32_t quiet, uint32_t h)         /* from the signal to the wait's return */
{
    double took[ROUNDS];
    for (int k = 0; k < ROUNDS; k++) {
        if (kind == MUTEX) { obj(h)->owner = w32_tid(&shot.c); obj(h)->count = 1; }   /* held by the other thread */
        shot.kind = kind; shot.h = h; pthread_t t; assert(!pthread_create(&t, 0, signal_later, 0));
        uint32_t two[2] = {quiet, h}; assert(wmo(c, two, 2, 0, 5000) == 1); took[k] = now_us() - shot.at;
        pthread_join(t, 0); assert(wmo(c, two, 2, 0, 0) == (kind == MUTEX ? 1u : 0x102u));   /* taken once (a mutex: ours, again) */
        if (kind == MUTEX) obj(h)->count = 0, obj(h)->owner = 0;
    }
    qsort(took, ROUNDS, sizeof *took, cmp); return took[ROUNDS / 2];
}
int main(void)
{
    G_MEM = mmap(0, 1ull << 32, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0); assert(G_MEM != MAP_FAILED);
    w32_process_heap = heap_create(0, 0); sp = vm_alloc(0, 1 << 20, 0x3000, 4); sp2 = vm_alloc(0, 1 << 20, 0x3000, 4); list = vm_alloc(0, 4096, 0x3000, 4);
    Ctx c = {.fs_base = w32_new_thread_teb(sp, sp + (1 << 20))}; shot.c.fs_base = w32_new_thread_teb(sp2, sp2 + (1 << 20)); thr_teb = shot.c.fs_base;
    assert(w32_tid(&c) != w32_tid(&shot.c));
    uint32_t quiet = ev(&c, 0, 0), e = ev(&c, 0, 0), s = sem(0), m = mtx(&c); obj(s)->owner = 10;   /* (a semaphore's owner: its maximum) */
    /* each kind of signal wakes the wait: the median of 41 well under the millisecond a polling wait takes (any of eight
     * tries, for a busy machine) */
    static const char *name[] = {"SetEvent", "ReleaseSemaphore", "ReleaseMutex"}; uint32_t h[] = {e, s, m};
    for (int kind = EVENT; kind <= MUTEX; kind++) {
        double best = 1e9; for (int k = 0; k < 8 && best > 250; k++) { double v = median_wake(&c, kind, quiet, h[kind]); if (v < best) best = v; }
        fprintf(stderr, "wait_any: %s wakes the wait in %.0f us (median)\n", name[kind], best); assert(best <= 250);
    }
    uint32_t fixture = vm_alloc(0, 4096, 0x3000, 4); assert(fixture);           /* (what the thread test's rt_call looks for) */
    w32_tls_index_addr = fixture; rt_w32(G_MEM, fixture, 2); w32_tls_template = fixture + 4; rt_w32(G_MEM, fixture + 4, 0x12345678); w32_tls_size = 4; w32_tls_zero = 12;
    uint32_t th = create(&c, 1, 7, 0), pair[2] = {quiet, th}; assert(wmo(&c, pair, 2, 0, 5000) == 1); assert(h_close(th));   /* a thread's end */
    /* a wait of 1 ms with nothing signalled is over after about that */
    double best = 1e9; uint32_t none[2] = {quiet, e};
    for (int k = 0; k < 50; k++) { double t0 = now_us(); assert(wmo(&c, none, 2, 0, 1) == 0x102); double v = now_us() - t0; assert(v >= 990); if (v < best) best = v; }
    fprintf(stderr, "wait_any: a wait of 1 ms took %.2f ms\n", best / 1000); assert(best < 3000);
    puts("wait_any: woken by every kind of signal, short timeouts kept");
    return 0;
}
