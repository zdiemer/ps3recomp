#include <assert.h>
#include "../cellGcmSys.c"
uint8_t* vm_base;
uint32_t ppu_vm_size;
u32 rsx_live_draw_get_frames(void) { return 0; }
void rsx_live_draw_fifo_begin(void) {}
void rsx_live_draw_fifo_end(void) {}
void rsx_live_draw_set_fifo_source(rsx_live_draw_fifo_put_fn p, rsx_live_draw_fifo_lookahead_fn l)
{ (void)p; (void)l; }
int g_resv_store_active = 0;
uint32_t g_ww_lo = 0, g_ww_hi = 0;
void spu_lockline_lock(void) { }
void spu_lockline_unlock(void) { }
void ppu_resv_break_store(uint64_t ea) { (void)ea; }
int spu_coh_is_reserved(uint32_t ea) { (void)ea; return 0; }
void spu_coh_notify_write(uint32_t ea) { (void)ea; }
void ps3_ww_report_inline(uint32_t ea, uint64_t v, int w) { (void)ea; (void)v; (void)w; }
static DWORD WINAPI recycle(void* unused) { (void)unused; cellGcm_fifo_recycle(0x100); return 0; }
static DWORD WINAPI wait_ack(void* value) {
    gcm_fifo_wait_for_ea((u32)(uintptr_t)value, NULL); return 0;
}
static u32 reserve_words;
static DWORD WINAPI reserve(void* unused) {
    (void)unused; cellGcm_fifo_reserve(0x100, reserve_words); return 0;
}
static HANDLE start_reserve(u32 words) {
    reserve_words = words;
    HANDLE t = CreateThread(NULL, 0, reserve, NULL, 0, NULL); assert(t); return t;
}
static void finish(HANDLE t) {
    assert(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0); CloseHandle(t);
    assert(!atomic_load(&s_fifo_recycle_active));
}
static void wait_put(u32 value) {
    ULONGLONG deadline = GetTickCount64() + 5000;
    while (vm_read32(GCM_CONTROL_GUEST_ADDR) != value && GetTickCount64() < deadline) Sleep(1);
    assert(vm_read32(GCM_CONTROL_GUEST_ADDR) == value);
}
int main(int argc, char** argv) {
    const char* mode = argc == 2 ? argv[1] : "0";
    assert(argc <= 2 && (mode[0] == '0' || mode[0] == '1'));
    _putenv_s("GCM_FIFO_WAIT_NATIVE", mode);
    const u32 begin = 0x100000, tail = 0x101000;
    vm_base = calloc(1, GCM_CONTROL_GUEST_ADDR + 4096);
    ppu_vm_size = GCM_CONTROL_GUEST_ADDR + 4096;
    assert(vm_base);
    HANDLE kick=(HANDLE)cellGcm_fifo_kick_event(); assert(kick);
    assert(WaitForSingleObject(kick,0)==WAIT_TIMEOUT);
    cellGcm_notify_guest_write(GCM_CONTROL_GUEST_ADDR,4);
    assert(WaitForSingleObject(kick,0)==WAIT_OBJECT_0);
    cellGcm_notify_guest_write(GCM_CONTROL_GUEST_ADDR+4,4); // consumer GET is not a submission
    assert(WaitForSingleObject(kick,0)==WAIT_TIMEOUT);
    cellGcm_notify_guest_write(GCM_LABEL_GUEST_BASE-8,16); // overlapping DMA label release
    assert(WaitForSingleObject(kick,0)==WAIT_OBJECT_0);
    cellGcm_notify_guest_write(GCM_LABEL_GUEST_BASE-8,8);
    assert(WaitForSingleObject(kick,0)==WAIT_TIMEOUT);
    gcm_note_spu_put(GCM_LABEL_GUEST_BASE+0x100,4);
    assert(WaitForSingleObject(kick,0)==WAIT_OBJECT_0);
    memset(s_io_address_table, 0xFF, sizeof s_io_address_table);
    s_io_address_table[1] = 0; s_ea_address_table[0] = 1;
    s_gcm_context_ea = 0x100; s_gcm_ctx_out_ea = 0x80; vm_write32(0x80, 0x100);
    vm_write32(0x100, begin); vm_write32(0x104, tail); vm_write32(0x108, tail);
    /* An old GET at begin must not acknowledge a new unconsumed ring. */
    g_gcm_fifo_drained_ea = begin;
    HANDLE t = CreateThread(NULL, 0, recycle, NULL, 0, NULL); assert(t);
    wait_put(0x1000);
    assert(vm_read32(tail) == 0x20000000);
    /* A slow shader compiler must not release storage after the old 2s timeout. */
    Sleep(2300);
    assert(WaitForSingleObject(t, 0) == WAIT_TIMEOUT);
    assert(vm_read32(0x108) == tail);
    /* The actual drain must not invoke its fallback recycler under the callback. */
    cellGcm_rsx_process_fifo();
    wait_put(0);
    assert(WaitForSingleObject(t, 0) == WAIT_TIMEOUT);
    assert(vm_read32(0x108) == tail);
    cellGcm_rsx_process_fifo();
    assert(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0);
    assert(vm_read32(0x108) == begin);
    CloseHandle(t);
    assert(!atomic_load(&s_fifo_recycle_active));
    /* The producer may have filled the ring and be ABOUT to enter its
     * synchronized callback. The consumer must not rewind its context in
     * that window either; an inactive callback is not an absent callback. */
    vm_write32(0x10C, 0x200);
    vm_write32(0x200, GCM_FIFO_CALLBACK_SENTINEL_EA);
    vm_write32(0x108, tail);
    vm_write32(GCM_CONTROL_GUEST_ADDR, 0x1000);
    s_fifo_getoff = 0x1000;
    cellGcm_rsx_process_fifo();
    assert(vm_read32(0x108) == tail);
    assert(vm_read32(GCM_CONTROL_GUEST_ADDR) == 0x1000);
    assert(s_fifo_getoff == 0x1000);
    /* Flip insertion must retain the write head until the reserve callback. */
    vm_write32(0x104, 0x142000); vm_write32(0x108, 0x140000);
    vm_write32(0x10C, 0x200); vm_write32(0x200, GCM_FIFO_CALLBACK_SENTINEL_EA);
    s_display_buffer_set[0] = 1; s_fifo_getoff = GCM_RECYCLE_MARGIN;
    assert(gcm_flip_into_fifo(0x100, 0));
    assert(vm_read32(0x108) == 0x140004);
    assert(vm_read32(0x140000) == GCM_FLIP_MARKER);
    /* A hardware acquire can span many ticker passes without being dropped
     * by the stuck-GET watchdog or the fallback ring recycler. */
    _putenv_s("GCM_SEMA_ACQUIRE", "1");
    s_fifo_getoff = 0;
    vm_write32(begin, 0x00080064); /* OFFSET + ACQUIRE in one method packet. */
    vm_write32(begin + 4, 0x100); vm_write32(begin + 8, 0xABC);
    vm_write32(GCM_CONTROL_GUEST_ADDR, 12);
    for (unsigned i = 0; i < 12; ++i) {
        cellGcm_rsx_process_fifo();
        assert(s_fifo_getoff == 0);
        assert(vm_read32(GCM_CONTROL_GUEST_ADDR + 4) == 0);
    }
    vm_write32(GCM_LABEL_GUEST_BASE + 0x100, 0xABC);
    cellGcm_rsx_process_fifo();
    assert(s_fifo_getoff == 12);
    _putenv_s("GCM_SEMA_ACQUIRE", "0");
    /* Wakes and unrelated progress cannot acknowledge the requested tail. */
    gcm_fifo_publish_drained_ea(0x1111);
    HANDLE waiter = CreateThread(NULL, 0, wait_ack, (void*)(uintptr_t)0x3333, 0, NULL);
    assert(waiter);
    Sleep(10);
    WakeByAddressAll((void*)&g_gcm_fifo_drained_ea);
    gcm_fifo_publish_drained_ea(0x2222);
    assert(WaitForSingleObject(waiter, 20) == WAIT_TIMEOUT);
    gcm_fifo_publish_drained_ea(0x3333);
    assert(WaitForSingleObject(waiter, 5000) == WAIT_OBJECT_0);
    CloseHandle(waiter);
    /* Publication before entering the wait must return without another wake. */
    waiter = CreateThread(NULL, 0, wait_ack, (void*)(uintptr_t)0x3333, 0, NULL);
    assert(waiter && WaitForSingleObject(waiter, 5000) == WAIT_OBJECT_0);
    CloseHandle(waiter);
    /* Segmented reserve. The first wrap grants one segment only after the
     * previous lap's drain has left it; a position at begin is a whole lap. */
    const u32 seg = GCM_FIFO_SEGMENT_BYTES, ring_end = begin + 8 * seg;
    s_gcm_ring_begin = begin; s_gcm_ring_end = ring_end;
    vm_write32(0x100, begin); vm_write32(0x104, ring_end); vm_write32(0x108, ring_end - 8);
    gcm_fifo_publish_drained_ea(begin);
    t = start_reserve(4);
    wait_put(ring_end - 8 - begin);
    assert(vm_read32(ring_end - 8) == 0x20000000u);
    Sleep(20); assert(WaitForSingleObject(t, 0) == WAIT_TIMEOUT);
    gcm_fifo_publish_drained_ea(begin + seg);       /* its last word is still pending */
    Sleep(20); assert(WaitForSingleObject(t, 0) == WAIT_TIMEOUT);
    gcm_fifo_publish_drained_ea(begin + seg + 4);
    finish(t);
    assert(vm_read32(0x108) == begin && vm_read32(0x104) == begin + seg);
    assert(vm_read32(GCM_CONTROL_GUEST_ADDR) == 0);
    /* Advance in place: flush, then wait while the previous lap is inside. */
    vm_write32(0x108, begin + seg - 4);
    gcm_fifo_publish_drained_ea(begin + seg + 0x100);
    t = start_reserve(4);
    wait_put(seg - 4);
    Sleep(20); assert(WaitForSingleObject(t, 0) == WAIT_TIMEOUT);
    gcm_fifo_publish_drained_ea(begin + 0x40);      /* wrapped: this lap, behind */
    finish(t);
    assert(vm_read32(0x104) == begin + 2 * seg - 4 && vm_read32(0x108) == begin + seg - 4);
    /* A walker caught up at current owns nothing ahead of it. */
    vm_write32(0x108, begin + 2 * seg - 4);
    gcm_fifo_publish_drained_ea(begin + 2 * seg - 4);
    t = start_reserve(4); finish(t);
    assert(vm_read32(0x104) == begin + 3 * seg - 4);
    /* A drain position outside the ring (a CALL target) is not progress. */
    vm_write32(0x108, begin + 3 * seg - 4);
    gcm_fifo_publish_drained_ea(0x1F0000);
    t = start_reserve(4);
    Sleep(20); assert(WaitForSingleObject(t, 0) == WAIT_TIMEOUT);
    gcm_fifo_publish_drained_ea(begin + 3 * seg - 4);
    finish(t);
    /* Large requests get a large grant; grants stop at the ring end. */
    vm_write32(0x108, begin + 4 * seg - 4);
    gcm_fifo_publish_drained_ea(begin + 4 * seg - 4);
    t = start_reserve(seg / 4 + 16); finish(t);
    assert(vm_read32(0x104) >= begin + 5 * seg + 60);
    vm_write32(0x108, ring_end - 0x100);
    gcm_fifo_publish_drained_ea(ring_end - 0x100);
    t = start_reserve(4); finish(t);
    assert(vm_read32(0x104) == ring_end);
    /* A flip near a segment limit reserves room instead of flipping early. */
    vm_write32(0x104, begin + 0x2000); vm_write32(0x108, begin + 0x1800);
    gcm_fifo_publish_drained_ea(begin + 0x1800);
    assert(gcm_flip_into_fifo(0x100, 0));
    assert(vm_read32(begin + 0x1800) == GCM_FLIP_MARKER);
    assert(vm_read32(0x104) == begin + 0x1800 + seg && vm_read32(0x108) == begin + 0x1804);
    free(vm_base);
    puts("PASS: FIFO tail/wrap acknowledgments, delayed consumer, flip insertion, semaphore, native wake predicates and segmented reserve");
    return 0;
}
void (*g_spu_put_hook)(u32,u32);
ps3_guest_caller_fn g_ps3_guest_caller;
PPU_THREAD_LOCAL ppu_context* g_active_ctx;
u32 g_rsx_last_reference;
void rsx_state_init(rsx_state* s) { memset(s, 0, sizeof *s); }
void rsx_raise_user_cmd(u32 a) { (void)a; abort(); }
int rsx_live_draw_enabled(void) { abort(); }
void rsx_live_draw_method(u32 m,u32 a) { (void)m;(void)a;abort(); }
int rsx_draw_engine_enabled(void) { abort(); }
void rsx_draw_engine_method(u32 m,u32 a) { (void)m;(void)a;abort(); }
int rsx_process_method(rsx_state* s,u32 m,u32 a) { (void)s;(void)m;(void)a;abort(); }
void rsx_live_draw_set_display_buffer(u32 a,u32 b,u32 c,u32 d,u32 e,u32 f) { abort(); }
void rsx_draw_engine_set_display_buffer(u32 a,u32 b,u32 c,u32 d,u32 e,u32 f) { abort(); }
void ppu_dump_guest_stack(ppu_context* c,const char* s) { abort(); }
void ppu_dump_bctrl_ring(uint32_t t,const char* s) { abort(); }
int rsx_live_draw_blit(u32 a,u32 b,u32 c,u32 d,u32 e,u32 f,u32 g,u32 h) { abort(); }
int rsx_live_draw_resolve_blit(u32 a,u32 b,u32 c,u32 d,u32 e,u32 f,u32 g,u32 h,u32 i,u32 j,u32 k,u32 l) { abort(); }
void rsx_live_draw_note_resolve(u32 a,u32 b,u32 c,u32 d) { abort(); }
