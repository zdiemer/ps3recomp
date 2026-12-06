/* PPU thread lifetimes against the real sys_ppu_thread.c.
 *
 * A thread created without SYS_PPU_THREAD_CREATE_JOINABLE is freed by lv2 when
 * it exits. The runtime used to treat every thread as joinable, so each
 * finished non-joinable thread kept its slot and a title that never joins its
 * workers ran out of the 64 slots (Haze, after lingering in its menus: #120).
 * This checks, on Windows and POSIX:
 *   - hundreds of sequential non-joinable lifetimes, by return and by
 *     sys_ppu_thread_exit, without exhausting slots, guest stack space or
 *     host handles;
 *   - joinable threads keep their exit status until joined, then free;
 *   - join/detach rules: joining or detaching a non-joinable thread is
 *     EINVAL; detach before and after exit both free the slot;
 *   - reused guest stacks start zeroed;
 *   - 63 live threads (slot 0 is main) fill the table and the next create is
 *     EAGAIN without disturbing them;
 *   - creates racing exits never hand a new thread a slot an old thread still
 *     writes to. */
#include "../sys_ppu_thread.c"
#include <assert.h>
#ifndef _WIN32
#include <sched.h>
#include <time.h>
#endif

/* Symbols sys_ppu_thread.c references that this test provides. */
uint8_t* vm_base;
uint32_t ppu_vm_size;
uint32_t vm_read32(uint64_t ea) { (void)ea; return 0; }   /* PS1 yield diagnostics only */
void ppu_resv_register(ppu_context* c) { (void)c; }
int ps3_intr_is_handler(unsigned long long tid) { (void)tid; return 0; }
int ps3_intr_wait(unsigned long long tid) { (void)tid; return 0; }

#define LV2_ERR(e) ((int64_t)(int32_t)(e))   /* as the handlers return them */
#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); exit(1); } } while (0)

/* Thread behaviours, chosen by the low byte of the thread's argument. */
enum { MODE_RETURN = 1, MODE_EXIT = 2, MODE_GATE_RETURN = 3, MODE_GATE_EXIT = 4,
       MODE_STACK_WRITE = 5, MODE_STACK_CHECK = 6, MODE_SELF_CHECK = 7 };
#define STATUS_OF(arg) ((arg) >> 8)

static volatile long s_gate;          /* gated threads wait for this to be nonzero */
static volatile long s_ran;           /* thread bodies entered */
static volatile long s_bad;           /* self-checks that failed */
static volatile uint64_t s_stack_sp;  /* MODE_STACK_*: the stack pointer seen */
static volatile long s_stack_dirty;   /* MODE_STACK_CHECK found a nonzero byte */

static void relax(void)
{
#ifdef _WIN32
    Sleep(0);
#else
    sched_yield();
#endif
}

static double now_s(void)
{
#ifdef _WIN32
    return GetTickCount64() / 1000.0;
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
#endif
}

static void thread_body(ppu_context* ctx)
{
    const uint64_t arg = ctx->gpr[3];
    const int mode = (int)(arg & 0xFF);
    const uint64_t tid = ctx->thread_id;
    __atomic_fetch_add(&s_ran, 1, __ATOMIC_SEQ_CST);
    if (mode == MODE_GATE_RETURN || mode == MODE_GATE_EXIT)
        while (!__atomic_load_n(&s_gate, __ATOMIC_ACQUIRE)) relax();
    if (mode == MODE_STACK_WRITE || mode == MODE_STACK_CHECK) {
        s_stack_sp = ctx->gpr[1];
        uint8_t* low = (uint8_t*)vm_to_host((uint32_t)ctx->gpr[1] - 0x2000);
        if (mode == MODE_STACK_WRITE) memset(low, 0xA5, 0x1000);
        else for (int i = 0; i < 0x1000; i++) if (low[i]) { s_stack_dirty = 1; break; }
    }
    if (mode == MODE_SELF_CHECK) {
        /* Our slot must still be ours: its descriptor names this thread. */
        for (int i = 0; i < 200; i++) {
            if (g_ppu_threads[tid - 1].ctx.thread_id != tid || &g_ppu_threads[tid - 1].ctx != ctx)
                __atomic_fetch_add(&s_bad, 1, __ATOMIC_SEQ_CST);
            if ((i & 31) == 0) relax();
        }
    }
    ctx->gpr[3] = STATUS_OF(arg);
    if (mode == MODE_EXIT || mode == MODE_GATE_EXIT || (mode == MODE_SELF_CHECK && (tid & 1)))
        sys_ppu_thread_exit(ctx);   /* unwinds; does not return */
}

#define TID_OUT 0x00020000u
#define STATUS_OUT 0x00020010u

static uint64_t read_be64(uint32_t ea)
{
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v = (v << 8) | vm_base[ea + i];
    return v;
}

/* Returns the thread id, or 0 with *rc set on failure. */
static uint64_t create(uint64_t arg, uint64_t flags, uint32_t stack, int64_t* rc)
{
    ppu_context ctx; memset(&ctx, 0, sizeof ctx);
    ctx.thread_id = 1;
    ctx.gpr[3] = TID_OUT; ctx.gpr[4] = 0x10000; ctx.gpr[5] = arg;
    ctx.gpr[6] = 1000; ctx.gpr[7] = stack; ctx.gpr[8] = flags; ctx.gpr[9] = 0;
    const int64_t r = sys_ppu_thread_create(&ctx);
    if (rc) *rc = r;
    return r == CELL_OK ? read_be64(TID_OUT) : 0;
}

static int64_t join(uint64_t tid, int64_t* status)
{
    ppu_context ctx; memset(&ctx, 0, sizeof ctx);
    ctx.thread_id = 1; ctx.gpr[3] = tid; ctx.gpr[4] = STATUS_OUT;
    const int64_t r = sys_ppu_thread_join(&ctx);
    if (r == CELL_OK && status) *status = (int64_t)read_be64(STATUS_OUT);
    return r;
}

static int64_t detach(uint64_t tid)
{
    ppu_context ctx; memset(&ctx, 0, sizeof ctx);
    ctx.thread_id = 1; ctx.gpr[3] = tid;
    return sys_ppu_thread_detach(&ctx);
}

static int slot_state(uint64_t tid)
{
    table_lock();
    const int s = g_ppu_threads[tid - 1].state;
    table_unlock();
    return s;
}

static void wait_state(uint64_t tid, int state)
{
    const double until = now_s() + 20;
    while (slot_state(tid) != state) { CHECK(now_s() < until); relax(); }
}

static int live_slots(void)
{
    int n = 0;
    table_lock();
    for (int i = 0; i < PPU_THREAD_MAX; i++) n += g_ppu_threads[i].state != PPU_THREAD_STATE_FREE;
    table_unlock();
    return n;
}

#ifdef _WIN32
static DWORD handles(void) { DWORD n = 0; GetProcessHandleCount(GetCurrentProcess(), &n); return n; }
#endif

int main(void)
{
    setvbuf(stderr, NULL, _IOFBF, 1 << 22);   /* the runtime logs every create/exit */
    CHECK(vm_init() == CELL_OK);
    lv2_syscall_table table; memset(&table, 0, sizeof table);
    sys_ppu_thread_init(&table);
    g_ppu_thread_entry_trampoline = thread_body;
    CHECK(ppu_thread_register_main() == 1);
    CHECK(live_slots() == 1);

    /* Warm-up so per-process lazily created handles do not count below. */
    { uint64_t t = create(MODE_RETURN, 0, 0x4000, NULL); CHECK(t); wait_state(t, PPU_THREAD_STATE_FREE); }
#ifdef _WIN32
    const DWORD handles_before = handles();
#endif
    const uint32_t stack_mark = g_vm_stack_alloc.next_addr;

    /* 1. Sequential non-joinable lifetimes, by return and by exit, mixed sizes. */
    for (int i = 0; i < 600; i++) {
        int64_t rc;
        const uint32_t sizes[] = { 0x4000, 0x8000, 0x10000, 0x60400 };
        uint64_t t = create((i & 1) ? MODE_EXIT : MODE_RETURN, 0, sizes[i & 3], &rc);
        CHECK(rc == CELL_OK && t >= 2 && t <= PPU_THREAD_MAX);
        wait_state(t, PPU_THREAD_STATE_FREE);
    }
    CHECK(live_slots() == 1);
    /* Stacks were reused: at most one of each size was ever carved. */
    CHECK(g_vm_stack_alloc.next_addr - stack_mark <= 0x4000 + 0x8000 + 0x10000 + 0x61000 + 4 * 0x10000);
#ifdef _WIN32
    CHECK(handles() <= handles_before + 2);
#endif
    printf("600 sequential non-joinable lifetimes: slots, stacks and handles reclaimed\n");

    /* 2. Joinable threads keep their status until joined, by return and by exit. */
    for (int i = 0; i < 200; i++) {
        const int mode = (i & 1) ? MODE_EXIT : MODE_RETURN;
        uint64_t t = create(mode | ((uint64_t)(1000 + i) << 8), SYS_PPU_THREAD_CREATE_JOINABLE, 0x4000, NULL);
        CHECK(t);
        if (i % 3 == 0) wait_state(t, PPU_THREAD_STATE_FINISHED);   /* join after it finished */
        int64_t status = -1;
        CHECK(join(t, &status) == CELL_OK);
        CHECK(status == 1000 + i);
        CHECK(slot_state(t) == PPU_THREAD_STATE_FREE);
    }
    CHECK(live_slots() == 1);
#ifdef _WIN32
    CHECK(handles() <= handles_before + 2);
#endif
    printf("200 joinable lifetimes: exit status kept until join, then freed\n");

    /* 3. Join/detach rules. */
    {
        s_gate = 0;
        uint64_t t = create(MODE_GATE_RETURN, 0, 0x4000, NULL);
        CHECK(t && slot_state(t) == PPU_THREAD_STATE_DETACHED);
        CHECK(join(t, NULL) == LV2_ERR(CELL_EINVAL));
        CHECK(detach(t) == LV2_ERR(CELL_EINVAL));
        s_gate = 1;
        wait_state(t, PPU_THREAD_STATE_FREE);

        s_gate = 0;   /* detach before exit: the thread frees itself */
        t = create(MODE_GATE_EXIT, SYS_PPU_THREAD_CREATE_JOINABLE, 0x4000, NULL);
        CHECK(t && slot_state(t) == PPU_THREAD_STATE_RUNNING);
        CHECK(detach(t) == CELL_OK);
        CHECK(slot_state(t) == PPU_THREAD_STATE_DETACHED);
        CHECK(join(t, NULL) == LV2_ERR(CELL_EINVAL));
        s_gate = 1;
        wait_state(t, PPU_THREAD_STATE_FREE);

        t = create(MODE_EXIT, SYS_PPU_THREAD_CREATE_JOINABLE, 0x4000, NULL);   /* detach after exit */
        CHECK(t);
        wait_state(t, PPU_THREAD_STATE_FINISHED);
        CHECK(detach(t) == CELL_OK);
        CHECK(slot_state(t) == PPU_THREAD_STATE_FREE);
        CHECK(join(t, NULL) == LV2_ERR(CELL_ESRCH));

        t = create(MODE_RETURN, SYS_PPU_THREAD_CREATE_JOINABLE | SYS_PPU_THREAD_CREATE_INTERRUPT, 0x4000, NULL);
        CHECK(t);   /* interrupt threads are never joinable */
        wait_state(t, PPU_THREAD_STATE_FREE);
    }
    CHECK(live_slots() == 1);
    printf("join/detach: EINVAL on non-joinable, detach before and after exit frees the slot\n");

    /* 4. A reused stack starts zeroed. */
    {
        uint64_t t = create(MODE_STACK_WRITE, 0, 0x20000, NULL);
        CHECK(t); wait_state(t, PPU_THREAD_STATE_FREE);
        const uint64_t sp = s_stack_sp;
        t = create(MODE_STACK_CHECK, 0, 0x20000, NULL);
        CHECK(t); wait_state(t, PPU_THREAD_STATE_FREE);
        CHECK(s_stack_sp == sp);   /* same stack */
        CHECK(!s_stack_dirty);
    }
    printf("reused guest stack is the same region and starts zeroed\n");

    /* 5. Capacity: 63 live threads fill the table; the next create is EAGAIN. */
    {
        s_gate = 0;
        uint64_t tids[PPU_THREAD_MAX];
        int n = 0;
        for (; n < PPU_THREAD_MAX - 1; n++) {
            const uint64_t flags = (n & 1) ? SYS_PPU_THREAD_CREATE_JOINABLE : 0;
            tids[n] = create(MODE_GATE_RETURN | ((uint64_t)(n + 7) << 8), flags, 0x4000, NULL);
            CHECK(tids[n]);
        }
        int64_t rc = 0;
        CHECK(create(MODE_RETURN, 0, 0x4000, &rc) == 0 && rc == LV2_ERR(CELL_EAGAIN));
        CHECK(live_slots() == PPU_THREAD_MAX);
        s_gate = 1;
        for (int i = 0; i < n; i++) {
            if (i & 1) { int64_t status = 0; CHECK(join(tids[i], &status) == CELL_OK && status == i + 7); }
            else wait_state(tids[i], PPU_THREAD_STATE_FREE);
        }
        CHECK(live_slots() == 1);
    }
    printf("63 live threads fill the table, the 64th create is EAGAIN, all reclaimed after\n");

    /* 6. Creates racing exits: every new thread finds its own descriptor. */
    {
        const long before = s_ran;
        int created = 0;
        const double until = now_s() + 60;
        while (created < 3000) {
            int64_t rc;
            uint64_t t = create(MODE_SELF_CHECK, 0, (created & 1) ? 0x4000 : 0x8000, &rc);
            if (t) { created++; continue; }
            CHECK(rc == LV2_ERR(CELL_EAGAIN));
            CHECK(now_s() < until);
            relax();
        }
        const double drain = now_s() + 20;
        while (live_slots() != 1) { CHECK(now_s() < drain); relax(); }
        CHECK(s_ran - before == created);
        CHECK(s_bad == 0);
    }
#ifdef _WIN32
    CHECK(handles() <= handles_before + 2);
#endif
    printf("3000 creates racing exits: no slot reused under a live thread\n");

    puts("PASS");
    return 0;
}
