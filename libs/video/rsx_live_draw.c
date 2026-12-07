/*
 * ps3recomp - Track B live NV4097 draw path (implementation)
 *
 * See rsx_live_draw.h. This is the validated capture-replay D3D12 engine
 * (libs/video/tests/replay_main.c) lifted into a runtime module and driven by
 * the live FIFO consumer instead of an .rxs file:
 *   - rsx_dispatch register-file model (shared, unchanged)
 *   - NV40 VP/FP -> HLSL decompilers (shared, unchanged)
 *   - B1 render/sampler state -> D3D12 PSO + dynamic samplers + mip chains
 *
 * Differences from the harness:
 *   - guest memory comes from an injected resolver (the runtime's vm_base map),
 *     not a private arena;
 *   - present goes to a swap chain bound to the runtime's window, not a PPM
 *     readback;
 *   - the whole engine is gated behind RSX_DRAW (default ON; "0" = off).
 *
 * Clean-room: NV40 ISA/register facts from envytools rnndb + Mesa nv30 +
 * psdevwiki; RPCS3 as a read-only fact oracle only.
 */

#include "rsx_live_draw.h"
#include <math.h>
#include "ps3emu/yz_runtime_config.h"
#include "ps3emu/yz_frontier_trace.h"

static rsx_live_texture_revision_fn g_texture_revision;
static rsx_live_texture_pixels_fn g_texture_pixels;
static void* g_texture_override_user;
void rsx_live_draw_set_texture_override(rsx_live_texture_revision_fn revision,
    rsx_live_texture_pixels_fn pixels, void* user)
{
    g_texture_revision=revision;
    g_texture_pixels=pixels;
    g_texture_override_user=user;
}

#if !defined(_WIN32)

/* Non-Windows: the whole path is a no-op (D3D12 is Windows-only). */
int  rsx_live_draw_enabled(void) { return 0; }
void rsx_live_draw_set_render_reference(u32 w, u32 h) { (void)w; (void)h; }
void rsx_live_draw_set_shadow_reference(u32 size) { (void)size; }
void rsx_live_draw_set_aspect_stretch(int stretch) { (void)stretch; }
void rsx_live_draw_content_rect(u32 out_w, u32 out_h, u32 rect[4])
{ rect[0]=rect[1]=0; rect[2]=out_w; rect[3]=out_h; }
int rsx_live_draw_set_cpu_work(u32 flags) { return flags <= 16383u; }
int rsx_live_draw_set_texture_write_watch(void* base, size_t bytes)
{ (void)base; (void)bytes; return 0; }
int  rsx_live_draw_init(void* hwnd, u32 w, u32 h, rsx_live_guest_ptr_fn f, void* u)
{ (void)hwnd; (void)w; (void)h; (void)f; (void)u; return 0; }
void rsx_live_draw_seed_registers(const u32* r, u32 n) { (void)r; (void)n; }
void rsx_live_draw_seed_transform_program(const u32* w, u32 n) { (void)w; (void)n; }
void rsx_live_draw_seed_transform_constants(const u32* w, u32 n) { (void)w; (void)n; }
void rsx_live_draw_set_display_buffer(
    u32 b, u32 l, u32 o, u32 p, u32 w, u32 h)
{ (void)b; (void)l; (void)o; (void)p; (void)w; (void)h; }
void rsx_live_draw_method(u32 m, u32 a) { (void)m; (void)a; }
void rsx_live_draw_vp_burst_32(const u32 words[32]) { (void)words; }
void rsx_live_draw_fifo_begin(void) {}
void rsx_live_draw_fifo_end(void) {}
void rsx_live_draw_set_fifo_source(rsx_live_draw_fifo_put_fn p, rsx_live_draw_fifo_lookahead_fn l)
{ (void)p; (void)l; }
unsigned rsx_live_draw_gpu_count(void) { return 0; }
const char* rsx_live_draw_gpu_label(unsigned i) { (void)i; return NULL; }
const char* rsx_live_draw_gpu_selected(void) { return NULL; }
int rsx_live_draw_gpu_fallback(void) { return 0; }
int rsx_live_draw_probe_gpu(unsigned long long* b, char* l, size_t n)
{ if (b) *b = 0; if (l && n) l[0] = 0; return 0; }
int rsx_live_draw_gpu_memory(unsigned long long* u, unsigned long long* p, unsigned long long* b)
{ if (u) *u = 0; if (p) *p = 0; if (b) *b = 0; return 0; }
void rsx_live_draw_set_fifo_position(u32 g, u32 p) { (void)g; (void)p; }
void rsx_live_draw_note_inline_transfer(u32 d, u32 o, u32 v)
{ (void)d; (void)o; (void)v; }
int  rsx_live_draw_blit(u32 sl, u32 sa, u32 sp, u32 dl, u32 da, u32 dp, u32 w, u32 h)
{ (void)sl; (void)sa; (void)sp; (void)dl; (void)da; (void)dp; (void)w; (void)h; return 0; }
int  rsx_live_draw_resolve_blit(u32 sl, u32 sa, u32 sp, u32 ds, u32 dt, u32 dl, u32 da,
                                u32 dp, u32 x, u32 y, u32 w, u32 h)
{ (void)sl; (void)sa; (void)sp; (void)ds; (void)dt; (void)dl; (void)da; (void)dp;
  (void)x; (void)y; (void)w; (void)h; return 0; }
void rsx_live_draw_note_resolve(u32 sl, u32 sa, u32 dl, u32 da)
{ (void)sl; (void)sa; (void)dl; (void)da; }
void rsx_live_draw_flush(void) {}
void rsx_live_draw_present(u32 b) { (void)b; }
void rsx_live_draw_set_movie_mode(int on) { (void)on; }
void rsx_live_draw_present_rgba(const uint8_t* r, u32 w, u32 h) { (void)r; (void)w; (void)h; }
u32  rsx_live_draw_get_frames(void) { return 0; }
void* rsx_live_draw_get_present_thread_handle(void) { return NULL; }
u32  rsx_live_draw_get_last_draws(void) { return 0; }
double rsx_live_draw_get_present_fps(void) { return 0.0; }
void rsx_live_draw_dump_present_samples(void) {}
void rsx_live_draw_dump_shader_cache(void) {}
int rsx_live_draw_finish_shader_bundle(unsigned timeout_ms) { (void)timeout_ms; return 1; }
int rsx_live_draw_finish_pipeline_recipes(unsigned timeout_ms) { (void)timeout_ms; return 1; }
void rsx_live_draw_a010_probe_begin(void) {}
int  rsx_live_draw_a010_probe_active(void) { return 0; }
int  rsx_live_draw_a010_world_ready(void) { return 1; }
int  rsx_live_draw_debug_dump_surface(u32 l, u32 o, const char* p)
{ (void)l; (void)o; (void)p; return -1; }
void rsx_live_draw_set_a010_camera_matrix(const float* m) { (void)m; }
void rsx_live_draw_shutdown(void) {}

#else /* _WIN32 */

#define _CRT_SECURE_NO_WARNINGS

#include "rsx_dispatch.h"
#include "rsx_vp_burst.h"
#include "rsx_fp_decompiler.h"
#include "rsx_fp_program_plan.h"
#include "rsx_pipeline_recipes.h"
#ifndef RSX_NATIVE_FP_PLAN_ENABLED
#define RSX_NATIVE_FP_PLAN_ENABLED 1
#endif
static rsx_fp_program_cache* g_ld_fp_program_cache;
static unsigned long long g_ld_bind_white = 0, g_ld_bind_real = 0, g_ld_bind_surf = 0;
/* Set once PS1 VRAM actually holds a drawn frame (see the PS1_PC heartbeat).
 * Every surface dump before this is an early-boot snapshot of a framebuffer the
 * PS1 has not drawn into yet -- which is what made nonblack=0 look like a broken
 * pipeline when it was the correct reading of an empty source. */
static volatile long g_ld_ps1_vram_ready = 0;
#include "rsx_restart_cuts.h"
#include "rsx_vertex_compact.h"
#include "rsx_vertex_refs.h"
#include "rsx_vertex_pull.h"
#include "rsx_vp_decompiler.h"
#include "rsx_vp_program_cache.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include "rsx_profile_buffer.h"
#if defined(YZ_PERF_PROFILE)
static rsx_profile_buffer g_ld_profile_csv, g_ld_geometry_csv, g_ld_texture_misses_csv;
static rsx_profile_buffer g_ld_texture_content_csv;
static void ld_profile_buffers_dump(void)
{
    rsx_profile_buffer* buffers[] = {
        &g_ld_profile_csv, &g_ld_geometry_csv, &g_ld_texture_misses_csv,
        &g_ld_texture_content_csv };
    const char* names[] = { "renderer", "geometry", "texture-misses", "texture-content" };
    for (unsigned i=0; i<4; ++i) {
        const rsx_profile_buffer* b=buffers[i];
        if (!b->rows) continue;
        const int ok=rsx_profile_buffer_dump(b);
        fprintf(stderr,"[profile-buffer] stream=%s saved=%d recorded=%llu retained=%llu rejected=%llu\n",
            names[i],ok,(unsigned long long)b->recorded,
            (unsigned long long)(b->recorded>b->capacity ? b->capacity : b->recorded),
            (unsigned long long)b->rejected);
    }
}
#endif
#include "rsx_texture_write_watch.h"

/* Bulk references, dense remapping, specialized vertex decoding and triangle
 * copies. Registering a native write tracker also enables regional reuse. */
static unsigned g_ld_cpu_work=1283;
int rsx_live_draw_set_cpu_work(u32 flags)
{
    if (flags > 16383u) return 0;
    g_ld_cpu_work = flags;
    return 1;
}
static rsx_texture_write_watch g_texture_watch;
static u64 g_texture_watch_queries, g_texture_watch_dirty_pages;
static u64 g_texture_watch_skips, g_texture_watch_skip_bytes;
static u64 g_texture_watch_audits, g_texture_watch_races, g_texture_watch_failures;
int rsx_live_draw_set_texture_write_watch(void* base, size_t bytes)
{
    if (g_texture_watch.base) return 0;
    const int registered = rsx_texture_write_watch_init(&g_texture_watch, base, bytes);
    if (registered) g_ld_cpu_work |= 4096u;
    return registered;
}
static void ld_texture_watch_summary(void)
{
    if (!g_texture_watch.base) return;
    fprintf(stderr,"[texture-write-watch-summary] healthy=%d queries=%llu dirty_pages=%llu skips=%llu skip_bytes=%llu audits=%llu races=%llu failures=%llu\n",
        g_texture_watch.healthy,(unsigned long long)g_texture_watch_queries,
        (unsigned long long)g_texture_watch_dirty_pages,(unsigned long long)g_texture_watch_skips,
        (unsigned long long)g_texture_watch_skip_bytes,(unsigned long long)g_texture_watch_audits,
        (unsigned long long)g_texture_watch_races,(unsigned long long)g_texture_watch_failures);
}

static rsx_vertex_payload_cache g_ld_vertex_cache;
static int g_ld_vertex_workers=-1, g_vertex_worker_failed, g_vertex_worker_validate=-1;
static u32 g_vertex_worker_min;
typedef struct ld_vertex_worker_stats {
    u64 draws, vertices, large_draws, large_vertices, parallel_draws, parallel_vertices;
    u64 jobs, bypasses, audits, races, failures;
} ld_vertex_worker_stats;
static ld_vertex_worker_stats g_vertex_worker_stats;
static u64 g_vertex_worker_wait_ticks;
static int ld_vertex_worker_count(void)
{
    if (g_ld_vertex_workers<0) {
        const char* option=getenv("RSX_VERTEX_WORKERS");
        const int count=option?atoi(option):0;
        g_ld_vertex_workers=count>=0 && count<=3?count:0;
    }
    return g_ld_vertex_workers;
}
static u32 ld_vertex_worker_minimum(void)
{
    if (!g_vertex_worker_min) {
        const char* option=getenv("RSX_VERTEX_WORKER_MIN");
        const int count=option?atoi(option):4096;
        g_vertex_worker_min=count>=64?(u32)count:4096;
    }
    return g_vertex_worker_min;
}
static int ld_vertex_worker_audit_enabled(void)
{
    if (g_vertex_worker_validate<0) {
        const char* option=getenv("RSX_VERTEX_WORKER_VALIDATE");
        g_vertex_worker_validate=option && *option=='1';
    }
    return g_vertex_worker_validate;
}
static void ld_vertex_worker_summary(void)
{
    fprintf(stderr,"[vertex-worker-summary] requested=%d failed=%d draws=%llu vertices=%llu large_draws=%llu large_vertices=%llu parallel_draws=%llu parallel_vertices=%llu jobs=%llu bypasses=%llu audits=%llu races=%llu failures=%llu\n",
        ld_vertex_worker_count(),g_vertex_worker_failed,g_vertex_worker_stats.draws,
        g_vertex_worker_stats.vertices,g_vertex_worker_stats.large_draws,g_vertex_worker_stats.large_vertices,
        g_vertex_worker_stats.parallel_draws,g_vertex_worker_stats.parallel_vertices,g_vertex_worker_stats.jobs,
        g_vertex_worker_stats.bypasses,g_vertex_worker_stats.audits,g_vertex_worker_stats.races,g_vertex_worker_stats.failures);
}
static struct {
    u64 hits, misses, bypasses, queries, dirty_pages, bytes, audits, races, failures, hit_vertices, hit_refs;
} g_geom_stats;
static u64 g_geom_query_ticks, g_geom_begin_ticks, g_geom_store_ticks, g_geom_copy_ticks;
static int g_ld_geometry_cache_enabled=-1, g_geom_cache_failed, g_geom_validate=-1;
static int ld_geometry_cache_enabled(void)
{
    if (g_ld_geometry_cache_enabled<0) {
        const char* option=getenv("RSX_GEOMETRY_CACHE");
        g_ld_geometry_cache_enabled=option && *option=='1';
    }
    return g_ld_geometry_cache_enabled;
}
static int ld_geometry_cache_validate(void)
{
    if (g_geom_validate<0) { const char* option=getenv("RSX_GEOMETRY_CACHE_VALIDATE"); g_geom_validate=option && *option=='1'; }
    return g_geom_validate;
}
static void ld_geometry_cache_summary(void)
{
    if (!g_geom_stats.queries && !g_geom_stats.bypasses) return;
    fprintf(stderr,"[geometry-cache-summary] enabled=%d failed=%d hits=%llu misses=%llu bypass=%llu queries=%llu dirty_pages=%llu bytes=%llu audits=%llu races=%llu failures=%llu\n",
        ld_geometry_cache_enabled(),g_geom_cache_failed,g_geom_stats.hits,g_geom_stats.misses,
        g_geom_stats.bypasses,g_geom_stats.queries,g_geom_stats.dirty_pages,g_geom_stats.bytes,
        g_geom_stats.audits,g_geom_stats.races,g_geom_stats.failures);
}
static int g_ld_apply_polygon_bias=1;
/* -1 follows the guest state; 0/1 are explicit diagnostic overrides. */
static int g_ld_depth_clip_probe=-1;
static unsigned g_ld_shadow_compare;
/* Full-screen depth transfers and soft particles require the guest export. */
static unsigned g_ld_depth_export = 1;
/* Honor RSX XY by default. Probe: 0=legacy, 1=RSX XY, 2=XY+reciprocal W. */
static unsigned g_ld_window_position = 1;
/* Correct Z16 clear packing; the file control permits native A/B validation. */
static unsigned g_ld_depth_clear = 1;
static rsx_vp_program_cache g_ld_vp_program_cache;
static int g_ld_vertex_cache_enabled=-1;
static int ld_vertex_cache_enabled(void)
{
    if (g_ld_vertex_cache_enabled<0) {
        const char* option=getenv("RSX_VERTEX_CACHE");
        g_ld_vertex_cache_enabled=option && *option=='1';
    }
    return g_ld_vertex_cache_enabled;
}

#if defined(YZ_PERF_CLEAN)
#define LD_DIAG_ENABLED(name) 0
#else
/* Cached per call site: several of these sit on per-draw paths. */
#define LD_DIAG_ENABLED(name) ({ static int _ld_diag = -1; \
    if (_ld_diag < 0) _ld_diag = getenv(name) != NULL; _ld_diag; })
#endif
#include <string.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <initguid.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include "rsx_shader_compile_pool.h"
#include "rsx_color_clear.h"
#include "rsx_render_resolution.h"
#include "rsx_graphics_settings.h"
#include "rsx_postprocess.h"
#include "rsx_present_scale.h"
#include "rsx_near_layer.h"
#include "rsx_adapter_select.h"
static rsx_render_resolution g_ld_resolution;
static u32 g_ld_reference_w, g_ld_reference_h;
static u32 g_ld_shadow_reference;
static unsigned g_ld_anisotropy=1, g_ld_aa;
static float g_ld_mip_bias, g_ld_sharpening, g_ld_exposure;
static int g_ld_vsync=-1;
/* Tearing presentation (RSX_TEARING): -1 auto, 0 off, 1 on. It is used only
 * where DXGI allows it: a supporting system, a windowed or borderless swap
 * chain, and sync interval 0. auto allows it only when VSync is explicitly
 * off; on also allows it when automatic VSync presents at interval 0 under a
 * frame limit. On a variable-refresh display these frames show as soon as
 * they are ready without tearing; on a fixed-refresh display they can tear. */
static int g_ld_tearing=-1, g_ld_tearing_supported;
static rsx_postprocess g_ld_postprocess;
/* Scanout: swap-chain buffers follow the window's client area, independent of
 * the raster size in g_ld_resolution. The final image is copied directly when
 * the two match, otherwise scaled into g_ld_present_scale at an aspect-fit (or
 * stretched) rectangle. Movie frames scale through g_ld_present_stage. */
static rsx_present_scale g_ld_present_scale;
static ID3D12Resource* g_ld_present_stage;
static u32 g_ld_present_stage_w, g_ld_present_stage_h;
static u32 g_ld_swap_w, g_ld_swap_h;
static volatile LONG g_ld_aspect_stretch;
/* Clip x/y multiplier for near-layer draws (rsx_near_layer.h), as float bits;
 * 1.0 leaves them alone. */
static volatile LONG g_ld_near_layer_scale = 0x3F800000;
static BOOL g_ld_fullscreen_state;
static int g_ld_fullscreen_requested;
static HWND g_ld_display_hwnd;
static int g_ld_display_focused;
void rsx_live_draw_set_shadow_reference(u32 size) { g_ld_shadow_reference=size; }
void rsx_live_draw_set_aspect_stretch(int stretch) { InterlockedExchange(&g_ld_aspect_stretch,stretch ? 1 : 0); }
void rsx_live_draw_set_near_layer_scale(float scale)
{
    LONG bits; if (!(scale > 0.0f) || !isfinite(scale)) scale = 1.0f;
    memcpy(&bits, &scale, sizeof bits); InterlockedExchange(&g_ld_near_layer_scale, bits);
}
void rsx_live_draw_content_rect(u32 out_w, u32 out_h, u32 rect[4])
{
    const u32 content_w=g_ld_resolution.guest_w ? g_ld_resolution.guest_w : 1280u;
    const u32 content_h=g_ld_resolution.guest_h ? g_ld_resolution.guest_h : 720u;
    rsx_present_rect(out_w,out_h,content_w,content_h,InterlockedCompareExchange(&g_ld_aspect_stretch,0,0)!=0,rect);
}
void rsx_live_draw_set_render_reference(u32 width, u32 height)
{
    g_ld_reference_w = width; g_ld_reference_h = height;
}
#include "rsx_vertex_formats.h"
#include <sys/stat.h>

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "user32.lib")

/* Armed by the a010 AUTH repair only after its animation palette is resident. */
extern volatile LONG g_yz_a010_reference_camera_active;
/* Published when the Sunshine Orphanage AUTH root becomes live. */
extern volatile LONG g_yz_a010_root_active;
/* Opt-in headless gameplay-proof handshake, owned jointly with cellPad.c. */
extern volatile LONG g_yz_movement_proof_phase;
extern volatile unsigned long long g_yz_auto_start_tick;

/* ---------------------------------------------------------------------------
 * Engine state (module-static; single live RSX)
 * -----------------------------------------------------------------------*/

#define LD_SWAP_BUFFERS  2
#define MAX_SURFACES     64
#define MAX_TEXTURES     4096
#define TEXTURE_BUCKETS 8192
#define MAX_RETIRED_TEXTURES 4096
#define MAX_VTEX         64
#define MAX_SAMPLERS     128
/*
 * A full live boot carries shader pairs from startup movies, menus, and AUTH
 * into the orphanage.  The old 256-entry cap was already exhausted there,
 * causing 155/328 sampled a010 groups to return NULL from get_pso().  The
 * one-frame reference alone uses 197 pairs.  A full visible boot through
 * orphanage and into Akiyama measured 2,296 distinct requested PSO keys before
 * the first presentation stall, so use the next power of two with headroom.
 */
#define MAX_PSOS         8192
#define FORMER_MAX_SHADER_BLOBS 2048
#define MAX_SHADER_BLOBS 8192
#define MAX_REJECTED_PSO_KEYS 8192
#define UPLOAD_SIZE      (64u * 1024 * 1024)
#define SHADER_DISK_CACHE_MAGIC   0x43535A59u /* "YZSC" */
/* v2: OP_KIL now emits discard (was a dropped TODO) â€” cached v1 pixel
 * shaders would silently keep the old no-discard codegen. */
#define SHADER_DISK_CACHE_VERSION 2u
#define SHADER_DISK_CACHE_MAX_BLOB (4u * 1024u * 1024u)

#define SRV_WHITE        0
#define SRV_SURFACE_BASE 1
#define SRV_ZDEPTH_BASE  (SRV_SURFACE_BASE + MAX_SURFACES)
#define SRV_TEXTURE_BASE (SRV_ZDEPTH_BASE + MAX_SURFACES)
#define SRV_VTEX_BASE    (SRV_TEXTURE_BASE + MAX_TEXTURES)
#define SRV_HEAP_SLOTS   (SRV_VTEX_BASE + MAX_VTEX)
#define SRV_DEPTH_SOURCE_BASE SRV_HEAP_SLOTS
#define UAV_ZDEPTH_BASE   (SRV_DEPTH_SOURCE_BASE + MAX_SURFACES)
/* Per-surface copy a draw samples when it reads its own render target. */
#define SRV_FEEDBACK_BASE (UAV_ZDEPTH_BASE + MAX_SURFACES)
#define SRV_STENCIL_SOURCE_BASE (SRV_FEEDBACK_BASE + MAX_SURFACES)
#define SRV_PACKED_DEPTH_BASE (SRV_STENCIL_SOURCE_BASE + MAX_SURFACES)
#define UAV_PACKED_DEPTH_BASE (SRV_PACKED_DEPTH_BASE + MAX_SURFACES)
#define SRV_CPU_HEAP_SLOTS (UAV_PACKED_DEPTH_BASE + MAX_SURFACES)
#define SRV_TABLE_SIZE   16
#define SRV_RING_TABLES  4096

#define SMP_DEFAULT      0
#define SMP_CACHE_SLOTS  MAX_SAMPLERS
#define SMP_TABLE_SIZE   16
/* A shader-visible SAMPLER heap is hard-capped at 2048 descriptors by D3D12
 * (D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE). SMP_RING_TABLES*SMP_TABLE_SIZE
 * must stay <= 2048, else CreateDescriptorHeap fails. Identical sampler
 * tables share entries, so this is 128 unique tables between GPU flushes. */
#define SMP_RING_TABLES  128
/* Bounded storage, not more descriptors in one hardware heap. A one-page
 * diagnostic build retains synchronous rollover for matched comparisons. */
#ifndef LD_SAMPLER_HEAP_PAGES
#define LD_SAMPLER_HEAP_PAGES 4
#endif
#if LD_SAMPLER_HEAP_PAGES < 1 || LD_SAMPLER_HEAP_PAGES > 4
#error LD_SAMPLER_HEAP_PAGES must be between one and four
#endif

#define CB_BLOCK_BYTES   ((512 + 2) * 16)
#define CB_BLOCK_ALIGNED ((CB_BLOCK_BYTES + 255) & ~255u)
#define CB_RING_BYTES    (CB_BLOCK_ALIGNED * SRV_RING_TABLES)
#define PS_CB_RING_BYTES CB_RING_BYTES
#define LD_VARIANT_SET_CAPACITY (MAX_SHADER_BLOBS * 2u)

#define VERT_STRIDE      (16 * 4 * 4)   /* 16 attrs * float4                  */
#define VERT_BUFFER_SIZE (256u * 1024u * 1024u)
#define INDEX_BUFFER_SIZE (64u * 1024u * 1024u)
#define LD_INVALID_SURFACE 0xFFFFFFFFu

/* gcm texture format bytes (mirror rsx_dispatch.h) */
#define TEX_FMT_B8         0x81
#define TEX_FMT_A1R5G5B5   0x82
#define TEX_FMT_A4R4G4B4   0x83
#define TEX_FMT_R5G6B5     0x84
#define TEX_FMT_A8R8G8B8   0x85
#define TEX_FMT_D8R8G8B8   0x9E
#define TEX_FMT_DXT1       0x86
#define TEX_FMT_DXT23      0x87
#define TEX_FMT_DXT45      0x88
#define TEX_FMT_G8B8       0x8B
#define TEX_FMT_DEPTH24_D8 0x90
#define TEX_FMT_DEPTH24_D8_FLOAT 0x91
#define TEX_FMT_DEPTH16 0x92
#define TEX_FMT_DEPTH16_FLOAT 0x93
#define TEX_FMT_LINEAR     0x20
#define TEX_FMT_UNNORM     0x40
#define TEX_FMT_BASE_MASK  0x9F

typedef struct {
    u32 location, offset;
    ID3D12Resource* tex;
    u32 w, h; /* host resource dimensions */
    u32 guest_w, guest_h; /* identity and guest address arithmetic */
    DXGI_FORMAT fmt;
    ID3D12Resource* fb_tex;   /* feedback copy, see surface_feedback_srv */
#if !defined(YZ_PERF_CLEAN)
    u32 resource_serial;
    u32 last_write_generation;
    u32 last_write_kind;
    u32 last_create_generation;
    u32 last_draw_generation;
    u32 last_clear_generation;
    u32 last_copy_generation;
    u32 last_blit_generation;
    u32 last_resolve_generation;
    u32 last_other_generation;
    u32 last_guest_blit_generation;
    u32 last_present_copy_generation;
#endif
} surface_t;
typedef struct {
    u32 location, offset, pitch, width, height;
    int valid;
    int resolve_src;   /* surface slot + 1 a scaled blit resolves into this buffer; 0 = none */
} display_buffer_t;
typedef struct {
    u32 location, offset;
    ID3D12Resource* tex;
    ID3D12Resource* snapshot;
    u32 w, h;
    u32 snapshot_w, snapshot_h;
    D3D12_RESOURCE_STATES snapshot_state;
    int cleared;
    int had_write;
    int snapshot_valid;
    u64 draws;
    u64 depth_test_draws;
    u64 depth_write_draws;
    u64 depth_both_draws;
    int reject_logged;
    u32 guest_w, guest_h, pitch, format, antialias;
    ID3D12Resource* packed;
    u32 packed_w, packed_h, packed_guest_w, packed_guest_h;
    u64 generation, packed_generation;
} zdepth_t;
typedef struct {
    u32 location, offset, format, width, height, pitch, remap;
    u32 cubemap, mipmaps, dimension, hash_next, hash_bucket;
    ID3D12Resource* tex;
    u64 content_hash;
    unsigned content_hash_kind;
    u64 write_watch_stamp;
    int write_watch_valid;
    u64 override_revision;
    int override_rgba;
    u32 last_hash_frame;
    u64 last_use_serial;
} texcache_t;
typedef struct {
    u32 location, offset, format, width, height, pitch;
    ID3D12Resource* tex;
    u64 content_hash;
    u32 last_hash_frame;
} vtexcache_t;
typedef struct { u64 key; ID3D12PipelineState* pso; } psocache_t;
typedef struct {
    u64 hash;
    u32 source_length;
    char* source;
    ID3DBlob* blob;
} shader_blob_t;
typedef struct {
    shader_blob_t entries[MAX_SHADER_BLOBS];
    u32 count;
    u64 retained_source_bytes;
    u64 retained_blob_bytes;
} shader_blob_cache_t;
typedef struct {
    u32 magic;
    u32 version;
    u32 stage;
    u32 source_length;
    u32 blob_length;
    u32 reserved;
    u64 source_hash;
} shader_disk_cache_header;

typedef struct {
    int              enabled;    /* RSX_DRAW resolved                     */
    int              ready;      /* device + resources up                    */

    ID3D12Device*              dev;
    ID3D12CommandQueue*        queue;
    ID3D12CommandAllocator*    alloc;
    ID3D12GraphicsCommandList* list;
    ID3D12Fence*               fence;
    HANDLE                     fence_event;
    u64                        fence_value;

    IDXGISwapChain3*           swap;
    ID3D12Resource*            backbuf[LD_SWAP_BUFFERS];
    ID3D12DescriptorHeap*      rtv_heap;
    u32                        rtv_step;

    surface_t                  surfaces[MAX_SURFACES];
    u32                        n_surfaces;
    display_buffer_t           display_buffers[8];

    ID3D12DescriptorHeap*      dsv_heap;
    u32                        dsv_step;
    ID3D12Resource*            depth;
    int                        depth_cleared;
    zdepth_t                   zdepths[MAX_SURFACES];
    u32                        n_zdepths;
    rsx_color_clear             color_clear;

    ID3D12DescriptorHeap*      srv_cpu_heap;
    ID3D12DescriptorHeap*      srv_heap;
    u32                        srv_step, srv_ring_used;
    ID3D12Resource*            white_tex;
    texcache_t                 textures[MAX_TEXTURES];
    u32                        texture_buckets[TEXTURE_BUCKETS];
    u32                        n_textures;
    vtexcache_t                vtex[MAX_VTEX];
    u32                        n_vtex;
    ID3D12Resource*            retired_textures[MAX_RETIRED_TEXTURES];
    u32                        n_retired_textures;
    ID3D12Resource*            upload;
    u8*                        upload_mapped;
    u32                        upload_used;

    /* Optional host-movie UI compositor. The guest keeps rendering captions
     * into its ordinary offscreen surface. Each guest flip reads back the
     * latest sparse overlay for blending over each 30 Hz host movie frame. */
    ID3D12Resource*            movie_upload;
    u8*                        movie_upload_mapped;
    ID3D12Resource*            movie_overlay_readback;
    u8*                        movie_overlay_rgba;
    u8*                        movie_overlay_mask;
    u32                        movie_overlay_pitch;
    int                        movie_overlay_valid;
    u64                        movie_overlay_frames;

    ID3D12DescriptorHeap*      smp_cpu_heap;
    ID3D12DescriptorHeap*      smp_heap;
    ID3D12DescriptorHeap*      smp_pages[LD_SAMPLER_HEAP_PAGES];
    u32                        smp_page, smp_page_count;
    int                        smp_upload_reclaim_pending;
    u32                        smp_step, smp_ring_used;
    u32                        smp_ring_slots[SMP_RING_TABLES][SMP_TABLE_SIZE];
    u64                        smp_keys[SMP_CACHE_SLOTS];
    u64                        smp_used[SMP_CACHE_SLOTS], smp_clock;
    u32                        n_samplers;

    ID3D12RootSignature*       rootsig_x;
    ID3D12RootSignature*       depth_snapshot_rootsig;
    ID3D12PipelineState*       depth_snapshot_pso;
    ID3D12RootSignature*       depth_pack_rootsig;
    ID3D12PipelineState*       depth_pack_pso;
    psocache_t                 psos[MAX_PSOS];
    u32                        n_psos;
    shader_blob_cache_t        vs_blobs;
    shader_blob_cache_t        ps_blobs;

    ID3D12Resource*            cb;
    u8*                        cb_mapped;
    u32                        cb_used;

    /* Separate transient b1 arena for buffered fragment constants. It uses
     * the existing constant-buffer ring budget rather than changing any
     * texture or vertex upload-ring capacity. */
    ID3D12Resource*            ps_cb;
    u8*                        ps_cb_mapped;
    u32                        ps_cb_used;
    rsx_fp_constant_block      fp_constants;
    float                      fp_alpha_ref;
    char                       fp_constant_mode;

    ID3D12Resource*            vb;
    u8*                        vb_mapped;
    u32                        vb_used;
    ID3D12Resource*            ib;
    u32*                       ib_mapped;
    u32                        ib_used;

    u32                        width, height;
    rsx_live_guest_ptr_fn      guest_ptr;
    void*                      guest_user;

    rsx_dispatch               rsx;
    /*
     * Startup-selected Stage-1 isolation mode.  The hot draw path only reads
     * these bits; environment parsing is completed once in init.
     *
     * L = legacy
     * H = hoisted descriptor/base fetch
     * M = H + masked shader signature/input layout
     * C = M + compact payload/stride
     */
    u32                        vertex_features;
    char                       vertex_mode;
    char                       vertex_diag_dir[MAX_PATH];
} ld_state;

static ld_state g;

#define LD_VERTEX_HOIST_FETCH       (1u << 0)
#define LD_VERTEX_MASK_SIGNATURE    (1u << 1)
#define LD_VERTEX_COMPACT_PAYLOAD   (1u << 2)

static int ld_vertex_hoist_fetch(void)
{
    return (g.vertex_features & LD_VERTEX_HOIST_FETCH) != 0;
}

static int ld_vertex_mask_signature(void)
{
    return (g.vertex_features & LD_VERTEX_MASK_SIGNATURE) != 0;
}

static int ld_vertex_compact_payload(void)
{
    return (g.vertex_features & LD_VERTEX_COMPACT_PAYLOAD) != 0;
}

static const char* ld_vertex_mode_name(void)
{
    switch (g.vertex_mode) {
    case 'H': return "H-hoist";
    case 'M': return "M-mask";
    case 'C': return "C-compact";
    default:  return "L-legacy";
    }
}

static int ld_fp_constants_buffered(void)
{
    return g.fp_constant_mode == 'B';
}

static const char* ld_fp_constant_mode_name(void)
{
    return ld_fp_constants_buffered() ? "buffered" : "literal";
}

static int g_ld_dred_dumped = 0;
static u32 g_ld_frames = 0;
static ID3D12InfoQueue* g_ld_info_queue = NULL;
static int g_ld_debug_layer_enabled = 0;

typedef struct {
    int valid;
    u64 key;
    u64 vp_hash;
    u32 vp_start, vp_instrs;
    u32 fp_location, fp_offset, fp_size, fp_control;
    u32 cube_mask, vtex_mask, txl_mask;
    u32 input_mask, input_stride;
    u32 packed_offsets;
} ld_pso_metadata;

static ld_pso_metadata g_ld_current_pso;
static u64 g_ld_flip_requested = 0;
static u64 g_ld_flip_consumed = 0;
static u32 g_ld_last_requested_buffer = UINT32_MAX;
static u32 g_ld_last_consumed_buffer = UINT32_MAX;
static u32 g_ld_last_present_target = UINT32_MAX;
static u64 g_ld_last_dump_fingerprint = 0;
#if !defined(YZ_PERF_CLEAN)
static u32 g_ld_surface_generation = 0;
static u32 g_ld_surface_resource_serial = 0;
static u32 g_ld_guest_blit_generation = 0;
static u32 g_ld_present_copy_generation = 0;
static u64 g_ld_vertex_constant_ring_recycles = 0;
static u32 g_ld_frame_vertex_constant_ring_recycles = 0;
static u32 g_ld_fifo_get = 0;
static u32 g_ld_fifo_put = 0;
static volatile LONG g_ld_diag_post_movie_pending = 0;
static volatile LONG g_ld_diag_post_movie_presents = 0;

enum {
    LD_SURFACE_WRITE_NONE = 0,
    LD_SURFACE_WRITE_CREATE = 1,
    LD_SURFACE_WRITE_DRAW = 2,
    LD_SURFACE_WRITE_CLEAR = 3,
    LD_SURFACE_WRITE_COPY = 4,
    LD_SURFACE_WRITE_BLIT = 5,
    LD_SURFACE_WRITE_RESOLVE = 6,
    LD_SURFACE_WRITE_OTHER = 7
};

static void ld_surface_note_write(u32 target, u32 kind)
{
    if (target >= MAX_SURFACES)
        return;
    surface_t* surface = &g.surfaces[target];
    const u32 generation = ++g_ld_surface_generation;
    surface->last_write_generation = generation;
    surface->last_write_kind = kind;
    switch (kind) {
    case LD_SURFACE_WRITE_CREATE:
        surface->last_create_generation = generation;
        break;
    case LD_SURFACE_WRITE_DRAW:
        surface->last_draw_generation = generation;
        break;
    case LD_SURFACE_WRITE_CLEAR:
        surface->last_clear_generation = generation;
        break;
    case LD_SURFACE_WRITE_COPY:
        surface->last_copy_generation = generation;
        break;
    case LD_SURFACE_WRITE_BLIT:
        surface->last_blit_generation = generation;
        break;
    case LD_SURFACE_WRITE_RESOLVE:
        surface->last_resolve_generation = generation;
        break;
    default:
        surface->last_other_generation = generation;
        break;
    }
}
#else
#define ld_surface_note_write(target, kind) ((void)0)
#endif

#define LD_LAYOUT_CACHE_CAP 256u
typedef struct {
    int valid;
    rsx_vertex_layout_plan plan;
} ld_layout_cache_entry;

static ld_layout_cache_entry g_ld_layout_cache[LD_LAYOUT_CACHE_CAP];
static u32 g_ld_layout_cache_count = 0;

static void ld_layout_plan_get(u32 mask, rsx_vertex_layout_plan* out)
{
    mask &= 0xFFFFu;
    for (u32 i = 0; i < g_ld_layout_cache_count; i++) {
        if (g_ld_layout_cache[i].valid &&
            g_ld_layout_cache[i].plan.mask == mask) {
            *out = g_ld_layout_cache[i].plan;
            return;
        }
    }
    rsx_vertex_layout_plan_init(out, mask);
    if (g_ld_layout_cache_count < LD_LAYOUT_CACHE_CAP) {
        ld_layout_cache_entry* entry =
            &g_ld_layout_cache[g_ld_layout_cache_count++];
        entry->valid = 1;
        entry->plan = *out;
    }
}

#define LD_RECENT_DRAW_CAP 128u
typedef struct {
    u64 serial;
    u64 pso_key;
    u64 descriptor_signature;
    u32 frame;
    u32 vp_start, vp_instrs;
    u32 fp_location, fp_offset, fp_size, fp_control;
    u32 cube_mask, vtex_mask, txl_mask, texture_mask;
    u32 primitive, vertices, target, zslot;
    u32 clip_x, clip_y, clip_w, clip_h;
    u32 srv_ring_used, sampler_ring_used, cb_used, vb_used;
} ld_recent_draw;

static ld_recent_draw g_ld_recent_draws[LD_RECENT_DRAW_CAP];
static u64 g_ld_recent_draw_total = 0;

/*
 * Isolated pre-cleanup benchmark measurement. Record only successful
 * swap-chain presents: one QPC call and fixed-ring stores, with no allocation,
 * configuration lookup, sorting, or logging in the presentation path.
 */
#define LD_PRESENT_RING_CAP 16384u
typedef struct {
    u64 present_id;
    u32 guest_frame;
    u32 cpu_work;
    u32 shadow_compare;
    u32 depth_export;
    u32 window_position;
    u32 depth_clear;
    u32 vertex_cache;
    u32 geometry_cache;
    u32 vertex_workers;
    LONGLONG qpc;
    u64 process_kernel_100ns;
    u64 process_user_100ns;
    u64 present_thread_kernel_100ns;
    u64 present_thread_user_100ns;
    u32 present_thread_id;
} ld_present_sample;
static ld_present_sample g_ld_present_ring[LD_PRESENT_RING_CAP];
static ID3D12GraphicsCommandList9* g_ld_bias_list;
static u64 g_ld_present_total = 0;
static LONGLONG g_ld_qpc_frequency = 0;
static int g_ld_present_dumped = 0;
static int g_ld_schedule_diag = 0;
#if defined(YZ_PPU_SAMPLE)
static HANDLE g_ld_present_thread_handle = NULL;
#endif

#include "rsx_frame_limiter.h"
static rsx_frame_limiter g_ld_frame_limiter;
static UINT ld_present_sync_interval(void) {
    return g_ld_vsync<0 ? (g_ld_frame_limiter.period ? 0u : 1u) : (UINT)g_ld_vsync;
}
static UINT ld_present_flags(UINT interval) {
    UINT flags=0;
    if (!interval && g_ld_tearing_supported && !g_ld_fullscreen_state &&
        (g_ld_tearing==1 || (g_ld_tearing<0 && g_ld_vsync==0)))
        flags=DXGI_PRESENT_ALLOW_TEARING;
    static UINT reported=~0u;
    if (flags!=reported) {
        fprintf(stderr,"[display] presenting %s (sync interval %u)\n",
                flags ? "with tearing" : "without tearing",interval);
        reported=flags;
    }
    return flags;
}
static UINT ld_swap_chain_flags(void) {
    return g_ld_tearing_supported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
}
static u64 g_ld_frame_limit_wait_ticks;
static void ld_present_measure_dump(void);
#if defined(YZ_PERF_PROFILE) && defined(YZ_SPU_PROFILE)
extern void spu_perf_window_begin(u32 guest_frame);
extern void spu_perf_window_dump(u32 guest_frame);
extern void spu_perf_frame_sample_record(u32 guest_frame);
extern void spu_perf_frame_sample_dump(u32 guest_start, u32 guest_end);
#endif
#if defined(YZ_PPU_SAMPLE)
extern void yz_ppu_perf_window_begin(u32 guest_frame);
extern void yz_ppu_perf_window_dump(u32 guest_frame);
#endif

static void ld_present_measure_init(void)
{
    LARGE_INTEGER frequency;
    memset(g_ld_present_ring, 0, sizeof(g_ld_present_ring));
    g_ld_present_total = 0;
    g_ld_present_dumped = 0;
    g_ld_schedule_diag = getenv("RSX_SCHEDULE_DIAG") != NULL;
    if (QueryPerformanceFrequency(&frequency))
        g_ld_qpc_frequency = frequency.QuadPart;
    else
        g_ld_qpc_frequency = 0;
    unsigned max_fps = 0;
    const char* limit_text = getenv("RSX_MAX_FPS");
    if (limit_text && *limit_text) {
        char* end;
        const unsigned long parsed = strtoul(limit_text, &end, 10);
        if (!*end && parsed <= 240) max_fps = (unsigned)parsed;
        else fprintf(stderr,"[frame-limit] invalid RSX_MAX_FPS; limiter disabled\n");
    }
    rsx_frame_limiter_init(&g_ld_frame_limiter, g_ld_qpc_frequency, max_fps);
    g_ld_frame_limit_wait_ticks = 0;
    fprintf(stderr,"[frame-limit] max_fps=%u timer=%s present_sync=%u\n", max_fps,
        g_ld_frame_limiter.high_resolution ? "high-resolution" : "fallback",
        ld_present_sync_interval());
}

static void ld_present_measure_record(u32 guest_frame)
{
#if defined(YZ_PPU_SAMPLE)
    if (!g_ld_present_thread_handle) {
        HANDLE duplicate = NULL;
        if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(),
                            GetCurrentProcess(), &duplicate, 0, FALSE,
                            DUPLICATE_SAME_ACCESS)) {
            HANDLE previous = (HANDLE)InterlockedCompareExchangePointer(
                (PVOID volatile*)&g_ld_present_thread_handle, duplicate, NULL);
            if (previous)
                CloseHandle(duplicate);
        }
    }
#endif
    LARGE_INTEGER now;
    if (!QueryPerformanceCounter(&now))
        return;
    const u64 present_id = g_ld_present_total + 1u;
    ld_present_sample* sample =
        &g_ld_present_ring[(present_id - 1u) & (LD_PRESENT_RING_CAP - 1u)];
    sample->present_id = present_id;
    sample->guest_frame = guest_frame;
    sample->cpu_work = g_ld_cpu_work;
    sample->shadow_compare = g_ld_shadow_compare;
    sample->depth_export = g_ld_depth_export;
    sample->window_position = g_ld_window_position;
    sample->depth_clear = g_ld_depth_clear;
    sample->vertex_cache = (u32)ld_vertex_cache_enabled();
    sample->geometry_cache = (u32)ld_geometry_cache_enabled();
    sample->vertex_workers = (u32)ld_vertex_worker_count();
    sample->qpc = now.QuadPart;
    g_ld_frame_limiter.last_present = now.QuadPart;
    if (g_ld_schedule_diag) {
        FILETIME creation = {0}, exit = {0}, kernel = {0}, user = {0};
        ULARGE_INTEGER value;
        if (GetProcessTimes(GetCurrentProcess(), &creation, &exit,
                            &kernel, &user)) {
            value.LowPart = kernel.dwLowDateTime;
            value.HighPart = kernel.dwHighDateTime;
            sample->process_kernel_100ns = value.QuadPart;
            value.LowPart = user.dwLowDateTime;
            value.HighPart = user.dwHighDateTime;
            sample->process_user_100ns = value.QuadPart;
        }
        if (GetThreadTimes(GetCurrentThread(), &creation, &exit,
                           &kernel, &user)) {
            value.LowPart = kernel.dwLowDateTime;
            value.HighPart = kernel.dwHighDateTime;
            sample->present_thread_kernel_100ns = value.QuadPart;
            value.LowPart = user.dwLowDateTime;
            value.HighPart = user.dwHighDateTime;
            sample->present_thread_user_100ns = value.QuadPart;
        }
        sample->present_thread_id = GetCurrentThreadId();
    }
    g_ld_present_total = present_id;
#if defined(YZ_PPU_SAMPLE)
    {
        static int sample_present = -1;
        static u32 sample_start = 1578u;
        static u32 sample_end = 2178u;
        if (sample_present < 0) {
            sample_present =
                getenv("PPU_SAMPLE_RUN") != NULL &&
                getenv("PPU_SAMPLE_PRESENT") != NULL;
            const char* start_text = getenv("PPU_SAMPLE_START");
            const char* frames_text = getenv("PPU_SAMPLE_FRAMES");
            if (start_text) {
                const unsigned long parsed = strtoul(start_text, NULL, 0);
                if (parsed <= UINT32_MAX)
                    sample_start = (u32)parsed;
            }
            if (frames_text) {
                unsigned long parsed = strtoul(frames_text, NULL, 0);
                if (parsed < 4u) parsed = 4u;
                if (parsed > 600u) parsed = 600u;
                sample_end = sample_start + (u32)parsed;
            }
        }
        const int game_present = guest_frame == g_ld_frames + 1u;
#if defined(YZ_PERF_PROFILE) && defined(YZ_SPU_PROFILE)
        if (sample_present && game_present &&
            guest_frame >= sample_start && guest_frame <= sample_end)
            spu_perf_frame_sample_record(guest_frame);
#endif
        if (sample_present && game_present && guest_frame == sample_start)
            yz_ppu_perf_window_begin(guest_frame);
        else if (sample_present && game_present && guest_frame == sample_end) {
            yz_ppu_perf_window_dump(guest_frame);
#if defined(YZ_PERF_PROFILE) && defined(YZ_SPU_PROFILE)
            spu_perf_frame_sample_dump(sample_start, sample_end);
#endif
        }
    }
#endif
#if defined(YZ_PERF_PROFILE) && defined(YZ_SPU_PROFILE)
    if (guest_frame == 1578u)
        spu_perf_window_begin(guest_frame);
    else if (guest_frame == 1582u)
        spu_perf_window_dump(guest_frame);
#endif
    /*
     * The controlled A010 benchmark ends at guest frame 2293.  Flush the
     * already-recorded fixed ring exactly at that endpoint so an unrelated
     * host-window teardown cannot truncate the authoritative raw samples.
     * This is outside the measured timestamp operation and runs once.
     */
    if (guest_frame == 2293u && !getenv("RSX_PRESENT_CSV"))
        ld_present_measure_dump();
}

static void ld_present_measure_dump(void)
{
    if (g_ld_present_dumped || g_ld_present_total == 0 ||
        g_ld_qpc_frequency <= 0)
        return;
    g_ld_present_dumped = 1;

    char path[256];
    snprintf(path, sizeof(path), "scratch\\present_qpc_%lu.csv",
             (unsigned long)GetCurrentProcessId());
    const char* output = getenv("RSX_PRESENT_CSV");
    FILE* f = fopen(output && *output ? output : path, "wb");
    if (!f)
        return;

    fprintf(f, "# qpc_frequency=%lld\n", g_ld_qpc_frequency);
    if (g_ld_schedule_diag) {
        fprintf(f, "present_id,guest_frame,qpc,process_kernel_100ns,"
                   "process_user_100ns,present_thread_kernel_100ns,"
                   "present_thread_user_100ns,present_thread_id,cpu_work,shadow_compare,depth_export,window_position,depth_clear,vertex_cache,geometry_cache,vertex_workers\n");
    } else {
        fprintf(f, "present_id,guest_frame,qpc,cpu_work,shadow_compare,depth_export,window_position,depth_clear,vertex_cache,geometry_cache,vertex_workers\n");
    }
    const u64 first =
        g_ld_present_total > LD_PRESENT_RING_CAP
            ? g_ld_present_total - LD_PRESENT_RING_CAP + 1u : 1u;
    for (u64 present_id = first; present_id <= g_ld_present_total;
         ++present_id) {
        const ld_present_sample* sample =
            &g_ld_present_ring[(present_id - 1u) &
                               (LD_PRESENT_RING_CAP - 1u)];
        if (sample->present_id == present_id) {
            if (g_ld_schedule_diag) {
                fprintf(f, "%llu,%u,%lld,%llu,%llu,%llu,%llu,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
                        (unsigned long long)sample->present_id,
                        sample->guest_frame, sample->qpc,
                        (unsigned long long)sample->process_kernel_100ns,
                        (unsigned long long)sample->process_user_100ns,
                        (unsigned long long)sample->present_thread_kernel_100ns,
                        (unsigned long long)sample->present_thread_user_100ns,
                        sample->present_thread_id, sample->cpu_work, sample->shadow_compare, sample->depth_export, sample->window_position, sample->depth_clear, sample->vertex_cache, sample->geometry_cache, sample->vertex_workers);
            } else {
                fprintf(f, "%llu,%u,%lld,%u,%u,%u,%u,%u,%u,%u,%u\n",
                        (unsigned long long)sample->present_id,
                        sample->guest_frame, sample->qpc, sample->cpu_work, sample->shadow_compare, sample->depth_export, sample->window_position, sample->depth_clear, sample->vertex_cache, sample->geometry_cache, sample->vertex_workers);
            }
        }
    }
    fclose(f);
    fprintf(stderr,
            "[present-qpc] preserved %llu successful presents at %lld Hz in %s\n",
            (unsigned long long)(g_ld_present_total - first + 1u),
            g_ld_qpc_frequency, output && *output ? output : path);
}

static u64 g_ld_texture_cache_full = 0;
static u64 g_ld_texture_use_serial = 0;

static const char* ld_d3d_severity_name(D3D12_MESSAGE_SEVERITY severity)
{
    switch (severity) {
        case D3D12_MESSAGE_SEVERITY_CORRUPTION: return "corruption";
        case D3D12_MESSAGE_SEVERITY_ERROR: return "error";
        case D3D12_MESSAGE_SEVERITY_WARNING: return "warning";
        case D3D12_MESSAGE_SEVERITY_INFO: return "info";
        default: return "message";
    }
}

static void ld_drain_info_queue(const char* where)
{
    if (!g_ld_info_queue) return;
    const u64 count =
        g_ld_info_queue->lpVtbl->GetNumStoredMessages(g_ld_info_queue);
    for (u64 i = 0; i < count; i++) {
        SIZE_T bytes = 0;
        if (FAILED(g_ld_info_queue->lpVtbl->GetMessage(
                g_ld_info_queue, i, NULL, &bytes)) ||
            !bytes || bytes > 1024u * 1024u)
            continue;
        D3D12_MESSAGE* message = (D3D12_MESSAGE*)malloc(bytes);
        if (!message) break;
        if (SUCCEEDED(g_ld_info_queue->lpVtbl->GetMessage(
                g_ld_info_queue, i, message, &bytes))) {
            fprintf(stderr,
                    "[d3d-debug] where=%s frame=%u severity=%s id=%u %s\n",
                    where, g_ld_frames,
                    ld_d3d_severity_name(message->Severity),
                    (unsigned)message->ID,
                    message->pDescription
                        ? message->pDescription : "<no description>");
        }
        free(message);
    }
    if (count)
        g_ld_info_queue->lpVtbl->ClearStoredMessages(g_ld_info_queue);
}

static void ld_dump_recent_draws(void)
{
    const u64 first =
        g_ld_recent_draw_total > LD_RECENT_DRAW_CAP
            ? g_ld_recent_draw_total - LD_RECENT_DRAW_CAP + 1u : 1u;
    fprintf(stderr,
            "[draw-history] total=%llu retained=%llu..%llu\n",
            (unsigned long long)g_ld_recent_draw_total,
            (unsigned long long)first,
            (unsigned long long)g_ld_recent_draw_total);
    for (u64 serial = first; serial <= g_ld_recent_draw_total; serial++) {
        const ld_recent_draw* draw =
            &g_ld_recent_draws[(serial - 1u) & (LD_RECENT_DRAW_CAP - 1u)];
        if (draw->serial != serial) continue;
        fprintf(stderr,
                "[draw-history] serial=%llu frame=%u key=%016llX "
                "vp=%u+%u fp=%u:0x%X+%u ctrl=0x%X "
                "mask{tex=%04X cube=%04X vtex=%04X txl=%04X} "
                "prim=%u verts=%u target=%u z=%u "
                "clip=%u,%u %ux%u desc=%016llX "
                "ring{srv=%u smp=%u cb=%u vb=%u}\n",
                (unsigned long long)draw->serial, draw->frame,
                (unsigned long long)draw->pso_key,
                draw->vp_start, draw->vp_instrs,
                draw->fp_location, draw->fp_offset, draw->fp_size,
                draw->fp_control, draw->texture_mask, draw->cube_mask,
                draw->vtex_mask, draw->txl_mask, draw->primitive,
                draw->vertices, draw->target, draw->zslot,
                draw->clip_x, draw->clip_y, draw->clip_w, draw->clip_h,
                (unsigned long long)draw->descriptor_signature,
                draw->srv_ring_used, draw->sampler_ring_used,
                draw->cb_used, draw->vb_used);
    }
}

static const char* ld_dred_op_name(D3D12_AUTO_BREADCRUMB_OP op)
{
    switch (op) {
        case D3D12_AUTO_BREADCRUMB_OP_DRAWINSTANCED: return "DrawInstanced";
        case D3D12_AUTO_BREADCRUMB_OP_COPYBUFFERREGION: return "CopyBufferRegion";
        case D3D12_AUTO_BREADCRUMB_OP_COPYTEXTUREREGION: return "CopyTextureRegion";
        case D3D12_AUTO_BREADCRUMB_OP_COPYRESOURCE: return "CopyResource";
        case D3D12_AUTO_BREADCRUMB_OP_CLEARRENDERTARGETVIEW: return "ClearRTV";
        case D3D12_AUTO_BREADCRUMB_OP_CLEARDEPTHSTENCILVIEW: return "ClearDSV";
        case D3D12_AUTO_BREADCRUMB_OP_RESOURCEBARRIER: return "ResourceBarrier";
        case D3D12_AUTO_BREADCRUMB_OP_PRESENT: return "Present";
        case D3D12_AUTO_BREADCRUMB_OP_BEGINSUBMISSION: return "BeginSubmission";
        case D3D12_AUTO_BREADCRUMB_OP_ENDSUBMISSION: return "EndSubmission";
        default: return "other";
    }
}

static void ld_enable_dred(void)
{
    ID3D12DeviceRemovedExtendedDataSettings* settings = NULL;
    const HRESULT hr = D3D12GetDebugInterface(
        &IID_ID3D12DeviceRemovedExtendedDataSettings, (void**)&settings);
    if (FAILED(hr) || !settings) {
        fprintf(stderr, "[dred] settings unavailable hr=0x%08lX\n",
                (unsigned long)hr);
        return;
    }
    settings->lpVtbl->SetAutoBreadcrumbsEnablement(
        settings, D3D12_DRED_ENABLEMENT_FORCED_ON);
    settings->lpVtbl->SetPageFaultEnablement(
        settings, D3D12_DRED_ENABLEMENT_FORCED_ON);
    settings->lpVtbl->Release(settings);
    fprintf(stderr, "[dred] auto-breadcrumbs and page-fault tracking enabled\n");
}

static void ld_enable_debug_layer(void)
{
    if (!getenv("RSX_D3D_DEBUG")) return;
    ID3D12Debug* debug = NULL;
    const HRESULT hr = D3D12GetDebugInterface(
        &IID_ID3D12Debug, (void**)&debug);
    if (FAILED(hr) || !debug) {
        fprintf(stderr,
                "[d3d-debug] validation layer unavailable hr=0x%08lX\n",
                (unsigned long)hr);
        return;
    }
    debug->lpVtbl->EnableDebugLayer(debug);
    debug->lpVtbl->Release(debug);
    g_ld_debug_layer_enabled = 1;
    fprintf(stderr, "[d3d-debug] validation layer enabled\n");
}

static void ld_open_info_queue(void)
{
    if (!g_ld_debug_layer_enabled || !g.dev) return;
    const HRESULT hr = g.dev->lpVtbl->QueryInterface(
        g.dev, &IID_ID3D12InfoQueue, (void**)&g_ld_info_queue);
    if (FAILED(hr) || !g_ld_info_queue) {
        fprintf(stderr,
                "[d3d-debug] info queue unavailable hr=0x%08lX\n",
                (unsigned long)hr);
        return;
    }
    D3D12_MESSAGE_SEVERITY severities[] = {
        D3D12_MESSAGE_SEVERITY_CORRUPTION,
        D3D12_MESSAGE_SEVERITY_ERROR,
        D3D12_MESSAGE_SEVERITY_WARNING
    };
    D3D12_INFO_QUEUE_FILTER filter = {0};
    filter.AllowList.NumSeverities =
        (UINT)(sizeof(severities) / sizeof(severities[0]));
    filter.AllowList.pSeverityList = severities;
    g_ld_info_queue->lpVtbl->AddStorageFilterEntries(
        g_ld_info_queue, &filter);
    g_ld_info_queue->lpVtbl->SetMessageCountLimit(
        g_ld_info_queue, 65536u);
    fprintf(stderr,
            "[d3d-debug] info queue attached (warning/error/corruption)\n");
}

static void ld_dump_dred(const char* where, HRESULT trigger_hr)
{
    if (g_ld_dred_dumped++ || !g.dev) return;
    ld_drain_info_queue(where);
    ld_dump_recent_draws();
    const HRESULT removed = g.dev->lpVtbl->GetDeviceRemovedReason(g.dev);
    fprintf(stderr,
            "[dred] trigger=%s hr=0x%08lX removed=0x%08lX frame=%u "
            "surfaces=%u zetas=%u textures=%u psos=%u\n",
            where, (unsigned long)trigger_hr, (unsigned long)removed,
            g_ld_frames, g.n_surfaces, g.n_zdepths, g.n_textures, g.n_psos);

    ID3D12DeviceRemovedExtendedData1* dred = NULL;
    HRESULT hr = g.dev->lpVtbl->QueryInterface(
        g.dev, &IID_ID3D12DeviceRemovedExtendedData1, (void**)&dred);
    if (FAILED(hr) || !dred) {
        fprintf(stderr, "[dred] query failed hr=0x%08lX\n",
                (unsigned long)hr);
        return;
    }

    D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT1 breadcrumbs = {0};
    hr = dred->lpVtbl->GetAutoBreadcrumbsOutput1(dred, &breadcrumbs);
    fprintf(stderr, "[dred] breadcrumbs hr=0x%08lX\n", (unsigned long)hr);
    if (SUCCEEDED(hr)) {
        const D3D12_AUTO_BREADCRUMB_NODE1* node =
            breadcrumbs.pHeadAutoBreadcrumbNode;
        for (u32 node_index = 0; node && node_index < 16;
             node = node->pNext, node_index++) {
            const u32 last = node->pLastBreadcrumbValue
                ? *node->pLastBreadcrumbValue : 0;
            fprintf(stderr,
                    "[dred] node=%u list=%s queue=%s count=%u last=%u\n",
                    node_index,
                    node->pCommandListDebugNameA
                        ? node->pCommandListDebugNameA : "<unnamed>",
                    node->pCommandQueueDebugNameA
                        ? node->pCommandQueueDebugNameA : "<unnamed>",
                    node->BreadcrumbCount, last);
            if (!node->pCommandHistory || !node->BreadcrumbCount) continue;
            const u32 first = last > 8 ? last - 8 : 0;
            u32 end = last + 8;
            if (end >= node->BreadcrumbCount)
                end = node->BreadcrumbCount - 1;
            for (u32 i = first; i <= end; i++) {
                const D3D12_AUTO_BREADCRUMB_OP op = node->pCommandHistory[i];
                fprintf(stderr,
                        "[dred]   op[%u]%s=%u(%s)\n",
                        i, i == last ? "*" : "",
                        (unsigned)op, ld_dred_op_name(op));
            }
        }
    }

    D3D12_DRED_PAGE_FAULT_OUTPUT1 fault = {0};
    hr = dred->lpVtbl->GetPageFaultAllocationOutput1(dred, &fault);
    fprintf(stderr,
            "[dred] page-fault hr=0x%08lX va=0x%016llX\n",
            (unsigned long)hr,
            (unsigned long long)fault.PageFaultVA);
    if (SUCCEEDED(hr)) {
        const D3D12_DRED_ALLOCATION_NODE1* lists[2] = {
            fault.pHeadExistingAllocationNode,
            fault.pHeadRecentFreedAllocationNode
        };
        const char* labels[2] = {"existing", "recent-freed"};
        for (u32 list = 0; list < 2; list++) {
            const D3D12_DRED_ALLOCATION_NODE1* allocation = lists[list];
            for (u32 i = 0; allocation && i < 16;
                 allocation = allocation->pNext, i++) {
                fprintf(stderr,
                        "[dred] %s[%u] type=%u name=%s object=%p\n",
                        labels[list], i, (unsigned)allocation->AllocationType,
                        allocation->ObjectNameA
                            ? allocation->ObjectNameA : "<unnamed>",
                        (const void*)allocation->pObject);
            }
        }
    }
    dred->lpVtbl->Release(dred);
    fflush(stderr);
}
static u64 g_ld_texture_cache_evictions = 0;
static u64 g_ld_texture_decode_fail = 0;
static u64 g_ld_zdepth_srv_binds = 0;
static u64 g_ld_zdepth_srv_reject_no_write = 0;
static u64 g_ld_vtex_binds = 0;
static u64 g_ld_vtex_uploads = 0;
static u64 g_ld_vtex_refreshes = 0;
static u64 g_ld_vtex_unsupported = 0;
static u64 g_ld_vtex_enabled = 0;
static u64 g_ld_vtex_missing_for_txl = 0;
static u64 g_ld_divider_fetches = 0;
static char g_ld_shader_disk_dir[MAX_PATH];
static int g_ld_shader_disk_ready = -1;
static rsx_pipeline_recipes* g_ld_pipeline_recipes;
static u64 g_ld_shader_disk_hits[2] = {0, 0};
static u64 g_ld_shader_disk_misses[2] = {0, 0};
static u64 g_ld_shader_disk_writes[2] = {0, 0};
static u64 g_ld_shader_disk_rejects = 0;

typedef enum {
    LD_TEXTURE_DECODE_MISS = 1,
    LD_TEXTURE_DECODE_REFRESH = 2,
    LD_TEXTURE_DECODE_RETRY = 3
} ld_texture_decode_kind;

/* BEGIN RSX_SLOW_DRAW_DIAGNOSTIC */
/* Opt-in bounded per-draw phase timing. This remains available in ordinary
 * builds, but the absent-environment path does not query either clock. */
#define LD_SLOW_DRAW_CAP 1024u
#define LD_SLOW_DRAW_STAGE_COUNT 4u
/* Nested, disjoint call buckets inside the resource-resolution draw phase. */
#define LD_SLOW_DRAW_RESOURCE_KIND_COUNT 4u
typedef enum {
    LD_SLOW_RESOURCE_SURFACE = 0,
    LD_SLOW_RESOURCE_DEPTH,
    LD_SLOW_RESOURCE_TEXTURE,
    LD_SLOW_RESOURCE_VERTEX_TEXTURE
} ld_slow_draw_resource_kind;

typedef enum {
    LD_SLOW_TEXTURE_UNCLASSIFIED = 0,
    LD_SLOW_TEXTURE_HIT = 1,
    LD_SLOW_TEXTURE_NEGATIVE_HIT = 2,
    LD_SLOW_TEXTURE_RETRY = 3,
    LD_SLOW_TEXTURE_REFRESH = 4,
    LD_SLOW_TEXTURE_MISS = 5
} ld_slow_texture_outcome;

typedef struct {
    u64 lookup_ticks, watch_ticks, hash_ticks, decode_ticks;
    u64 srv_ticks, retire_ticks, log_ticks, residual_ticks;
    /* Nested inside decode_ticks; not part of the disjoint slot partition. */
    u64 resource_create_ticks;
    u32 resource_create_calls;
    u32 outcome, decode_attempted, decode_succeeded, watch_skipped, cache_full;
    /* Predicate inputs are sampled before optional validation can reject a skip. */
    u32 skip_evaluated, skip_override_changed, skip_watch_valid;
    u32 skip_entry_valid, skip_stamp_match, skip_hash_kind_match;
    /* rejection bits: override=1, watch=2, baseline=4, stamp=8, hash kind=16 */
    u32 skip_validation, skip_rejection_mask;
    /* 0=parallel FNV, 1=XXH3, 2=legacy serial FNV. */
    u32 source_span, mipmaps, hash_kind;
    /* QueryThreadCycleTime counts are raw and intentionally not converted. */
    u64 hash_cycle_delta;
    u32 hash_cycle_attempts, hash_cycle_successes, hash_cycle_failures;
} ld_slow_texture_detail;

typedef struct {
    u64 total_ticks, max_ticks;
    u32 calls;
    u32 max_location, max_offset, max_format, max_width, max_height, max_slot;
    ld_slow_texture_detail texture_detail;
} ld_slow_draw_resource_stat;

typedef enum {
    LD_SLOW_DRAW_GEOMETRY_PREP = 0,
    LD_SLOW_DRAW_PIPELINE_CONSTANTS,
    LD_SLOW_DRAW_RESOURCE_RESOLUTION,
    LD_SLOW_DRAW_COMMAND_RECORDING
} ld_slow_draw_stage_id;

typedef struct {
    u64 callback_id;
    u64 qpc_begin, qpc_end;
    u64 cycle_begin, cycle_end;
    u64 stage_ticks[LD_SLOW_DRAW_STAGE_COUNT];
    ld_slow_draw_resource_stat resource[LD_SLOW_DRAW_RESOURCE_KIND_COUNT];
    u64 get_pso_ticks;
    u64 build_pso_ticks, shader_disk_load_ticks, d3d_compile_ticks;
    u64 create_graphics_pso_ticks;
    u32 frame, host_tid;
    u32 primitive, packets, source_refs, vertices, topology_count;
    u32 target, zslot, texture_mask, vertex_texture_mask;
    u32 stage, cycle_valid, pso_lookup;
} ld_slow_draw_event;

enum {
    LD_SLOW_DRAW_PSO_UNCALLED = 0,
    LD_SLOW_DRAW_PSO_HIT = 1,
    LD_SLOW_DRAW_PSO_MISS = 2
};

typedef struct {
    int enabled, configured, dumped;
    const char* path;
    u64 qpc_frequency, threshold_ticks;
    u32 threshold_us;
    u64 callbacks, recorded, overwritten;
    u32 next;
    ld_slow_draw_event* events;
} ld_slow_draw_profile;

typedef struct {
    int active;
    ld_slow_draw_event event;
    u64 stage_begin;
} ld_slow_draw_scope;

static ld_slow_draw_profile g_ld_slow_draw;
static SRWLOCK g_ld_slow_draw_lock = SRWLOCK_INIT;

static u64 ld_slow_draw_qpc(void)
{
    LARGE_INTEGER value;
    QueryPerformanceCounter(&value);
    return (u64)value.QuadPart;
}

static void ld_slow_draw_configure(void)
{
    if (g_ld_slow_draw.configured) return;
    g_ld_slow_draw.configured = 1;
    const char* path = getenv("RSX_SLOW_DRAW_CSV");
    if (!path || !*path) return;
    const char* threshold = getenv("RSX_SLOW_DRAW_THRESHOLD_US");
    unsigned long threshold_us = threshold ? strtoul(threshold, NULL, 10) : 250ul;
    if (!threshold_us || threshold_us > 1000000ul) threshold_us = 250ul;
    LARGE_INTEGER frequency;
    if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0)
        return;
    g_ld_slow_draw.path = path;
    g_ld_slow_draw.qpc_frequency = (u64)frequency.QuadPart;
    g_ld_slow_draw.threshold_us = (u32)threshold_us;
    g_ld_slow_draw.threshold_ticks =
        g_ld_slow_draw.qpc_frequency * threshold_us / 1000000ull;
    g_ld_slow_draw.events = (ld_slow_draw_event*)calloc(
        LD_SLOW_DRAW_CAP, sizeof(ld_slow_draw_event));
    if (!g_ld_slow_draw.events) {
        g_ld_slow_draw.path = NULL;
        return;
    }
    g_ld_slow_draw.enabled = 1;
}

static void ld_slow_draw_begin(ld_slow_draw_scope* scope)
{
    memset(scope, 0, sizeof(*scope));
    if (!g_ld_slow_draw.enabled) return;
    scope->active = 1;
    scope->event.callback_id = (u64)InterlockedIncrement64(
        (volatile LONG64*)&g_ld_slow_draw.callbacks);
    scope->event.frame = g_ld_frames;
    scope->event.host_tid = GetCurrentThreadId();
    scope->event.target = UINT32_MAX;
    scope->event.zslot = UINT32_MAX;
    for (u32 i = 0; i < LD_SLOW_DRAW_RESOURCE_KIND_COUNT; ++i)
        scope->event.resource[i].max_slot = UINT32_MAX;
    scope->event.qpc_begin = ld_slow_draw_qpc();
    scope->stage_begin = scope->event.qpc_begin;
    scope->event.cycle_valid = (u32)QueryThreadCycleTime(
        GetCurrentThread(), &scope->event.cycle_begin);
}

static u64 ld_slow_resource_begin(ld_slow_draw_scope* scope)
{
    return scope && scope->active ? ld_slow_draw_qpc() : 0;
}

static u64 ld_slow_texture_phase_begin(ld_slow_draw_scope* scope,
    ld_slow_texture_detail* detail)
{
    return scope && scope->active && detail ? ld_slow_draw_qpc() : 0;
}

static void ld_slow_texture_phase_end(ld_slow_draw_scope* scope,
    ld_slow_texture_detail* detail, u64* ticks, u64 begin)
{
    if (!scope || !scope->active || !detail || !ticks) return;
    const u64 end = ld_slow_draw_qpc();
    if (end >= begin) *ticks += end - begin;
}

static int ld_slow_texture_hash_cycles_begin(ld_slow_texture_detail* detail,
    u64* begin)
{
    if (!detail) return 0;
    ++detail->hash_cycle_attempts;
    if (!QueryThreadCycleTime(GetCurrentThread(), begin)) {
        ++detail->hash_cycle_failures;
        return 0;
    }
    return 1;
}

static void ld_slow_texture_hash_cycles_end(ld_slow_texture_detail* detail,
    u64 begin, int begin_valid)
{
    if (!detail || !begin_valid) return;
    u64 end = 0;
    if (!QueryThreadCycleTime(GetCurrentThread(), &end) || end < begin) {
        ++detail->hash_cycle_failures;
        return;
    }
    detail->hash_cycle_delta += end - begin;
    ++detail->hash_cycle_successes;
}

static void ld_slow_texture_resource_create(ld_slow_texture_detail* detail,
    u64 begin)
{
    if (!detail) return;
    const u64 end = ld_slow_draw_qpc();
    if (end >= begin) detail->resource_create_ticks += end - begin;
    ++detail->resource_create_calls;
}

static void ld_slow_resource_finish_at(ld_slow_draw_scope* scope,
    ld_slow_draw_resource_kind kind, u64 begin, u32 location, u32 offset,
    u32 format, u32 width, u32 height, u32 slot, u64 end)
{
    if (!scope || !scope->active) return;
    if (end < begin) return;
    const u64 elapsed = end - begin;
    ld_slow_draw_resource_stat* stat = &scope->event.resource[kind];
    ++stat->calls;
    stat->total_ticks += elapsed;
    if (stat->calls == 1 || elapsed > stat->max_ticks) {
        stat->max_ticks = elapsed;
        stat->max_location = location;
        stat->max_offset = offset;
        stat->max_format = format;
        stat->max_width = width;
        stat->max_height = height;
        stat->max_slot = slot;
    }
}

static void ld_slow_resource_finish(ld_slow_draw_scope* scope,
    ld_slow_draw_resource_kind kind, u64 begin, u32 location, u32 offset,
    u32 format, u32 width, u32 height, u32 slot)
{
    if (!scope || !scope->active) return;
    ld_slow_resource_finish_at(scope, kind, begin, location, offset, format,
        width, height, slot, ld_slow_draw_qpc());
}

static void ld_slow_texture_resource_finish(ld_slow_draw_scope* scope,
    u64 begin, const rsx_dsp_texture* texture, u32 slot,
    ld_slow_texture_detail* detail)
{
    if (!scope || !scope->active) return;
    const u64 end = ld_slow_draw_qpc();
    if (end < begin) return;
    ld_slow_draw_resource_stat* stat =
        &scope->event.resource[LD_SLOW_RESOURCE_TEXTURE];
    const u64 elapsed = end - begin;
    ++stat->calls;
    stat->total_ticks += elapsed;
    if (stat->calls == 1 || elapsed > stat->max_ticks) {
        stat->max_ticks = elapsed;
        stat->max_location = texture->location;
        stat->max_offset = texture->offset;
        stat->max_format = texture->format;
        stat->max_width = texture->width;
        stat->max_height = texture->height;
        stat->max_slot = slot;
        if (detail) {
            const u64 measured = detail->lookup_ticks + detail->watch_ticks +
                detail->hash_ticks + detail->decode_ticks + detail->srv_ticks +
                detail->retire_ticks + detail->log_ticks;
            detail->residual_ticks = elapsed > measured ? elapsed - measured : 0;
            stat->texture_detail = *detail;
        }
    }
}

static void ld_slow_draw_advance(ld_slow_draw_scope* scope,
                                ld_slow_draw_stage_id next_stage)
{
    if (!scope || !scope->active) return;
    const u64 now = ld_slow_draw_qpc();
    if (scope->event.stage < LD_SLOW_DRAW_STAGE_COUNT && now >= scope->stage_begin)
        scope->event.stage_ticks[scope->event.stage] += now - scope->stage_begin;
    scope->event.stage = (u32)next_stage;
    scope->stage_begin = now;
}

static void ld_slow_draw_finish(ld_slow_draw_scope* scope)
{
    if (!scope || !scope->active) return;
    scope->event.cycle_valid = scope->event.cycle_valid &&
        QueryThreadCycleTime(GetCurrentThread(), &scope->event.cycle_end);
    if (scope->event.cycle_end < scope->event.cycle_begin)
        scope->event.cycle_valid = 0;
    scope->event.qpc_end = ld_slow_draw_qpc();
    if (scope->event.stage < LD_SLOW_DRAW_STAGE_COUNT &&
        scope->event.qpc_end >= scope->stage_begin)
        scope->event.stage_ticks[scope->event.stage] +=
            scope->event.qpc_end - scope->stage_begin;
    if (scope->event.qpc_end < scope->event.qpc_begin ||
        scope->event.qpc_end - scope->event.qpc_begin <
            g_ld_slow_draw.threshold_ticks)
        return;
    AcquireSRWLockExclusive(&g_ld_slow_draw_lock);
    g_ld_slow_draw.events[g_ld_slow_draw.next] = scope->event;
    g_ld_slow_draw.next = (g_ld_slow_draw.next + 1u) % LD_SLOW_DRAW_CAP;
    if (g_ld_slow_draw.recorded < LD_SLOW_DRAW_CAP)
        ++g_ld_slow_draw.recorded;
    else
        ++g_ld_slow_draw.overwritten;
    ReleaseSRWLockExclusive(&g_ld_slow_draw_lock);
}

static void ld_slow_draw_dump(void)
{
    if (!g_ld_slow_draw.enabled || g_ld_slow_draw.dumped) return;
    FILE* csv = fopen(g_ld_slow_draw.path, "wb");
    if (!csv) {
        fprintf(stderr, "[slow-draw] cannot open %s\n", g_ld_slow_draw.path);
        return;
    }
    AcquireSRWLockExclusive(&g_ld_slow_draw_lock);
    g_ld_slow_draw.dumped = 1;
    fprintf(csv,
        "qpc_frequency,threshold_us,callback_id,frame,host_tid,qpc_begin,qpc_end,wall_ms,"
        "thread_cycles_valid,thread_cycles_begin,thread_cycles_end,thread_cycles_delta_not_ms,"
        "primitive,packets,source_refs,vertices,topology_count,"
        "target,zslot,texture_mask,vertex_texture_mask,geometry_preparation_ms,pipeline_constants_ms,"
        "resource_resolution_ms,command_recording_ms,get_pso_ms,pso_lookup,"
        "build_pso_ms,shader_disk_load_ms,d3d_compile_ms,create_graphics_pso_ms,"
        "surface_calls,surface_total_ms,surface_max_ms,surface_max_location,surface_max_offset,surface_max_format,surface_max_width,surface_max_height,surface_max_slot,"
        "depth_calls,depth_total_ms,depth_max_ms,depth_max_location,depth_max_offset,depth_max_format,depth_max_width,depth_max_height,depth_max_slot,"
        "texture_calls,texture_total_ms,texture_max_ms,texture_max_location,texture_max_offset,texture_max_format,texture_max_width,texture_max_height,texture_max_slot,"
        "vertex_texture_calls,vertex_texture_total_ms,vertex_texture_max_ms,vertex_texture_max_location,vertex_texture_max_offset,vertex_texture_max_format,vertex_texture_max_width,vertex_texture_max_height,vertex_texture_max_slot,"
        "texture_outcome,texture_decode_attempted,texture_decode_succeeded,texture_watch_skipped,texture_cache_full,"
        "texture_slot_lookup_ms,texture_slot_watch_ms,texture_slot_hash_ms,texture_slot_decode_ms,"
        "texture_slot_srv_ms,texture_slot_retire_ms,texture_slot_log_ms,texture_slot_residual_ms,"
        "texture_resource_create_ms,texture_resource_create_calls,"
        "resource_residual_ms,texture_skip_evaluated,texture_skip_override_changed,"
        "texture_skip_watch_valid,texture_skip_entry_valid,texture_skip_stamp_match,"
        "texture_skip_hash_kind_match,texture_skip_validation,texture_skip_rejection_mask,"
        "texture_source_span,texture_mipmaps,texture_hash_kind,texture_hash_cycle_attempts,"
        "texture_hash_cycle_successes,texture_hash_cycle_failures,"
        "texture_hash_cycle_valid,texture_hash_cycle_delta_not_ms\n");
    const u64 first = (g_ld_slow_draw.next + LD_SLOW_DRAW_CAP -
        g_ld_slow_draw.recorded) % LD_SLOW_DRAW_CAP;
    const double scale = g_ld_slow_draw.qpc_frequency
        ? 1000.0 / (double)g_ld_slow_draw.qpc_frequency : 0.0;
    const unsigned long threshold_us = g_ld_slow_draw.threshold_us;
    for (u64 i = 0; i < g_ld_slow_draw.recorded; ++i) {
        const ld_slow_draw_event* e =
            &g_ld_slow_draw.events[(first + i) % LD_SLOW_DRAW_CAP];
        const u64 cycles = e->cycle_valid && e->cycle_end >= e->cycle_begin
            ? e->cycle_end - e->cycle_begin : 0;
        fprintf(csv,
            "%llu,%lu,%llu,%u,%u,%llu,%llu,%.6f,%u,%llu,%llu,%llu,%u,%u,%u,%u,%u,"
            "%u,%u,0x%08X,0x%08X,%.6f,%.6f,%.6f,%.6f,%.6f,%u,"
            "%.6f,%.6f,%.6f,%.6f",
            (unsigned long long)g_ld_slow_draw.qpc_frequency, threshold_us,
            (unsigned long long)e->callback_id, e->frame, e->host_tid,
            (unsigned long long)e->qpc_begin,
            (unsigned long long)e->qpc_end,
            (e->qpc_end - e->qpc_begin) * scale, e->cycle_valid,
            (unsigned long long)e->cycle_begin,
            (unsigned long long)e->cycle_end,
            (unsigned long long)cycles, e->primitive, e->packets,
            e->source_refs, e->vertices, e->topology_count, e->target, e->zslot,
            e->texture_mask, e->vertex_texture_mask,
            e->stage_ticks[LD_SLOW_DRAW_GEOMETRY_PREP] * scale,
            e->stage_ticks[LD_SLOW_DRAW_PIPELINE_CONSTANTS] * scale,
            e->stage_ticks[LD_SLOW_DRAW_RESOURCE_RESOLUTION] * scale,
            e->stage_ticks[LD_SLOW_DRAW_COMMAND_RECORDING] * scale,
            e->get_pso_ticks * scale, e->pso_lookup,
            e->build_pso_ticks * scale, e->shader_disk_load_ticks * scale,
            e->d3d_compile_ticks * scale, e->create_graphics_pso_ticks * scale);
        u64 nested_resource_ticks = 0;
        for (u32 k = 0; k < LD_SLOW_DRAW_RESOURCE_KIND_COUNT; ++k) {
            const ld_slow_draw_resource_stat* stat = &e->resource[k];
            nested_resource_ticks += stat->total_ticks;
            fprintf(csv, ",%u,%.6f,%.6f,%u,%u,%u,%u,%u,%u",
                stat->calls, stat->total_ticks * scale, stat->max_ticks * scale,
                stat->max_location, stat->max_offset, stat->max_format,
                stat->max_width, stat->max_height, stat->max_slot);
        }
        const u64 resource_ticks = e->stage_ticks[LD_SLOW_DRAW_RESOURCE_RESOLUTION];
        const u64 residual_ticks = resource_ticks > nested_resource_ticks
            ? resource_ticks - nested_resource_ticks : 0;
        const ld_slow_texture_detail* td =
            &e->resource[LD_SLOW_RESOURCE_TEXTURE].texture_detail;
        fprintf(csv, ",%u,%u,%u,%u,%u,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%u,%.6f"
                     ",%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%llu\n",
            td->outcome, td->decode_attempted, td->decode_succeeded,
            td->watch_skipped, td->cache_full,
            td->lookup_ticks * scale, td->watch_ticks * scale,
            td->hash_ticks * scale, td->decode_ticks * scale,
            td->srv_ticks * scale, td->retire_ticks * scale,
            td->log_ticks * scale, td->residual_ticks * scale,
            td->resource_create_ticks * scale, td->resource_create_calls,
            residual_ticks * scale,
            td->skip_evaluated, td->skip_override_changed, td->skip_watch_valid,
            td->skip_entry_valid, td->skip_stamp_match, td->skip_hash_kind_match,
            td->skip_validation, td->skip_rejection_mask, td->source_span,
            td->mipmaps, td->hash_kind, td->hash_cycle_attempts,
            td->hash_cycle_successes, td->hash_cycle_failures,
            td->hash_cycle_attempts != 0 && td->hash_cycle_failures == 0,
            (unsigned long long)td->hash_cycle_delta);
    }
    fclose(csv);
    ReleaseSRWLockExclusive(&g_ld_slow_draw_lock);
    fprintf(stderr,
        "[slow-draw] saved=%llu overwritten=%llu callbacks=%llu threshold_us=%lu "
        "thread_cycles_are_raw_counts_not_ms path=%s\n",
        (unsigned long long)g_ld_slow_draw.recorded,
        (unsigned long long)g_ld_slow_draw.overwritten,
        (unsigned long long)g_ld_slow_draw.callbacks, threshold_us,
        g_ld_slow_draw.path);
}
/* END RSX_SLOW_DRAW_DIAGNOSTIC */

/*
 * Profile-lane-only renderer accounting.  These counters deliberately live
 * outside ld_state so the clean benchmark lane keeps the exact same state
 * layout and hot path.  Emit only slow/interesting frames plus a sparse
 * heartbeat; the orphanage window is therefore visible without turning the
 * log itself into a benchmark cost.
 */
typedef enum {
    LD_FLUSH_PRESENT = 0,
    LD_FLUSH_GUEST_REFERENCE,
    LD_FLUSH_VERTEX_RING,
    LD_FLUSH_VERTEX_CONSTANT_RING,
    LD_FLUSH_RETIRE_QUEUE,
    LD_FLUSH_MOVIE,
    LD_FLUSH_MOVIE_PRESENT,
    LD_FLUSH_READBACK,
    LD_FLUSH_PIXEL_CONSTANT_RING,
    LD_FLUSH_DESCRIPTOR_RING,
    LD_FLUSH_SHUTDOWN,
    LD_FLUSH_SAMPLER_PAGE_BUDGET,
    LD_FLUSH_SAMPLER_UPLOAD,
    LD_FLUSH_REASON_COUNT
} ld_flush_reason;

#if defined(YZ_PERF_PROFILE)
typedef enum {
    LD_REJECT_WORLD = 0,
    LD_REJECT_CHARACTER,
    LD_REJECT_UI,
    LD_REJECT_OTHER,
    LD_REJECT_CLASS_COUNT
} ld_reject_class;

typedef struct {
    u64 pso_lookups;
    u64 pso_hits;
    u64 pso_misses;
    u64 pso_probes;
    u64 pso_full;
    u64 vs_blob_lookups;
    u64 vs_blob_hits;
    u64 vs_blob_misses;
    u64 vs_blob_inserts;
    u64 vs_blob_full_rejects;
    u64 ps_blob_lookups;
    u64 ps_blob_hits;
    u64 ps_blob_misses;
    u64 ps_blob_inserts;
    u64 ps_blob_full_rejects;
    u64 vs_compile_calls;
    u64 ps_compile_calls;
    u64 vs_unique;
    u64 ps_unique;
    u64 vs_post_boundary_distinct;
    u64 vs_post_boundary_repeats;
    u64 ps_post_boundary_distinct;
    u64 ps_post_boundary_repeats;
    u64 create_pso_calls;
    u64 decompile_qpc;
    u64 vs_blob_lookup_qpc;
    u64 ps_blob_lookup_qpc;
    u64 vs_compile_qpc;
    u64 ps_compile_qpc;
    u64 create_pso_qpc;
    u64 pso_prepare_qpc;
    u64 vp_prepare_qpc, fp_prepare_qpc;
    u64 vp_cache_hits, vp_cache_misses;
    u64 pso_lookup_qpc;
    u64 shader_disk_load_qpc, shader_disk_store_qpc, shader_blob_create_qpc;
    u64 shader_disk_load_calls, shader_disk_store_calls;
    u64 shader_disk_load_open_qpc, shader_disk_load_read_qpc;
    u64 shader_disk_load_close_qpc, shader_disk_load_progress_qpc;
    u64 shader_disk_load_open_calls, shader_disk_load_read_calls;
    u64 shader_disk_load_close_calls, shader_disk_load_progress_writes;
    u64 vertex_refs_qpc;
    u64 vertex_remap_qpc;
    u64 vertex_plan_qpc;
    u64 vertex_decode_qpc;
    u64 topology_index_qpc;
    u64 flush_qpc;
    u64 fence_wait_qpc;
    u64 flush_reason[LD_FLUSH_REASON_COUNT];
    u64 flush_reason_qpc[LD_FLUSH_REASON_COUNT];
    u64 fence_reason_qpc[LD_FLUSH_REASON_COUNT];
    u64 input_vertices;
    u64 expanded_vertices;
    u64 used_attribute_draws;
    u64 used_attribute_sum;
    u64 legacy_vertex_upload_bytes;
    u64 vertex_upload_bytes;
    u64 vertex_fetch_pack_qpc;
    u64 sink_end_qpc;
    u64 texture_upload_bytes;
    u64 texture_decode_calls;
    u64 texture_decode_qpc;
    u64 texture_decode_miss_calls, texture_decode_refresh_calls;
    u64 texture_decode_retry_calls;
    u64 texture_decode_create_qpc, texture_decode_create_calls;
    u64 texture_decode_upload_memcpy_qpc, texture_decode_upload_rows;
    u64 texture_decode_copy_record_qpc, texture_decode_copy_regions;
    u64 texture_decode_barrier_record_qpc, texture_decode_barriers;
    u64 texture_hash_qpc;
    u64 texture_hash_bytes;
    u64 texture_watch_qpc;
    u64 gpu_ticks;
    u64 ps_constant_allocations;
    u64 ps_constant_upload_bytes;
    u64 ps_constant_upload_qpc;
    u64 ps_constant_capacity_failures;
} ld_profile_counts;

typedef struct {
    ld_profile_counts total;
    ld_profile_counts previous;
    u64 vs_hashes[MAX_SHADER_BLOBS];
    u64 ps_hashes[MAX_SHADER_BLOBS];
    u64 ps_raw_exact_hashes[LD_VARIANT_SET_CAPACITY];
    u64 ps_raw_constant_hashes[LD_VARIANT_SET_CAPACITY];
    u64 ps_exact_source_hashes[LD_VARIANT_SET_CAPACITY];
    u64 ps_constant_specialized_hashes[LD_VARIANT_SET_CAPACITY];
    u64 ps_canonical_hashes[LD_VARIANT_SET_CAPACITY];
    u32 n_ps_raw_exact_hashes;
    u32 n_ps_raw_constant_hashes;
    u32 n_vs_hashes;
    u32 n_ps_hashes;
    u32 n_ps_exact_source_hashes;
    u32 n_ps_constant_specialized_hashes;
    u32 n_ps_canonical_hashes;
    u64 ps_variant_tracking_overflow;
    u32 frame_upload_high;
    u32 frame_vb_high;
    u32 frame_retired_high;
    u64 frame_texture_create_max_qpc;
    u32 frame_texture_create_max_width, frame_texture_create_max_height;
    u32 frame_texture_create_max_format, frame_texture_create_max_mips;
    u32 frame_texture_create_max_array_size, frame_texture_create_max_kind;
    int texture_decode_active;
    u32 texture_decode_kind;
    u32 total_upload_high;
    u32 total_vb_high;
    u32 total_retired_high;
    u32 frame_used_attribute_max;
    u32 total_used_attribute_max;
    u64 measured_frames;
    u64 compile_free_frames;
    double total_frame_ms;
    double compile_free_frame_ms;
    u64 previous_packets;
    u64 previous_groups;
    u64 previous_executed;
    u64 previous_evictions;
    u64 previous_refreshes;
    LONGLONG previous_present_qpc;
    LONGLONG first_draw_qpc, last_draw_qpc;
    LONGLONG qpc_frequency;
    IDXGIAdapter3* adapter;
    u64 rejected_pso_keys[MAX_REJECTED_PSO_KEYS];
    u8 rejected_pso_class_masks[MAX_REJECTED_PSO_KEYS];
    u32 n_rejected_pso_keys;
    u64 rejected_pso_requests[LD_REJECT_CLASS_COUNT];
    u32 rejected_pso_unique[LD_REJECT_CLASS_COUNT];
    u32 first_pso_full_frame;
} ld_profile_state;

static ld_profile_state g_ld_profile;
static ID3D12QueryHeap* g_ld_gpu_queries;
static ID3D12Resource* g_ld_gpu_readback;
static u64* g_ld_gpu_results;
static u64 g_ld_gpu_frequency;
static int g_ld_gpu_armed;

static LONGLONG ld_profile_qpc(void)
{
    LARGE_INTEGER value;
    QueryPerformanceCounter(&value);
    return value.QuadPart;
}

static void ld_profile_note_texture_create(
    LONGLONG begin, const D3D12_RESOURCE_DESC* desc)
{
    if (!g_ld_profile.texture_decode_active) return;
    const u64 ticks = (u64)(ld_profile_qpc() - begin);
    g_ld_profile.total.texture_decode_create_qpc += ticks;
    ++g_ld_profile.total.texture_decode_create_calls;
    if (ticks > g_ld_profile.frame_texture_create_max_qpc) {
        g_ld_profile.frame_texture_create_max_qpc = ticks;
        g_ld_profile.frame_texture_create_max_width = (u32)desc->Width;
        g_ld_profile.frame_texture_create_max_height = desc->Height;
        g_ld_profile.frame_texture_create_max_format = (u32)desc->Format;
        g_ld_profile.frame_texture_create_max_mips = desc->MipLevels;
        g_ld_profile.frame_texture_create_max_array_size = desc->DepthOrArraySize;
        g_ld_profile.frame_texture_create_max_kind = g_ld_profile.texture_decode_kind;
    }
}

static void ld_profile_note_ring_highwater(void)
{
    if (g.upload_used > g_ld_profile.frame_upload_high)
        g_ld_profile.frame_upload_high = g.upload_used;
    if (g.upload_used > g_ld_profile.total_upload_high)
        g_ld_profile.total_upload_high = g.upload_used;
    if (g.vb_used > g_ld_profile.frame_vb_high)
        g_ld_profile.frame_vb_high = g.vb_used;
    if (g.vb_used > g_ld_profile.total_vb_high)
        g_ld_profile.total_vb_high = g.vb_used;
    if (g.n_retired_textures > g_ld_profile.frame_retired_high)
        g_ld_profile.frame_retired_high = g.n_retired_textures;
    if (g.n_retired_textures > g_ld_profile.total_retired_high)
        g_ld_profile.total_retired_high = g.n_retired_textures;
}
#else
static void ld_profile_note_ring_highwater(void) {}
#endif

static volatile LONG g_ld_a010_probe_active = 0;
static u32 g_ld_a010_probe_start_frame = 0;
static u32 g_ld_a010_probe_sample = 0;
static u64 g_ld_a010_probe_touched = 0;
static volatile LONG g_ld_a010_camera_ready = 0;
static volatile LONG g_ld_a010_world_ready = 0;
static u32 g_ld_a010_camera_bits[16];

static void ld_movement_camera_snapshot(LONG phase)
{
    fprintf(stderr,
            "[movement-frontier-rsx] phase=%ld frame=%u root=%ld "
            "reference_active=%ld camera_ready=%ld\n",
            phase, g_ld_frames,
            InterlockedCompareExchange(&g_yz_a010_root_active, 0, 0),
            InterlockedCompareExchange(
                &g_yz_a010_reference_camera_active, 0, 0),
            InterlockedCompareExchange(&g_ld_a010_camera_ready, 0, 0));
    for (u32 row = 0; row < 4u; ++row) {
        fprintf(stderr,
                "[movement-frontier-rsx-camera] phase=%ld row=%u "
                "constant=%08X/%08X/%08X/%08X "
                "fallback=%08X/%08X/%08X/%08X\n",
                phase, row,
                g.rsx.constants[108u + row][0],
                g.rsx.constants[108u + row][1],
                g.rsx.constants[108u + row][2],
                g.rsx.constants[108u + row][3],
                g_ld_a010_camera_bits[row * 4u + 0u],
                g_ld_a010_camera_bits[row * 4u + 1u],
                g_ld_a010_camera_bits[row * 4u + 2u],
                g_ld_a010_camera_bits[row * 4u + 3u]);
    }
    fflush(stderr);
}
/* Host movie presentation and the FIFO consumer live on different threads but
 * share one D3D12 command list. Normal gameplay remains single-producer and
 * bypasses this lock; the active-reader handshake closes the movie-mode
 * transition race without putting every ordinary RSX method behind an SRW
 * lock. Host-frame priority prevents a flood of guest caption commands from
 * starving Present when the window is backgrounded. */
static SRWLOCK g_ld_access_lock = SRWLOCK_INIT;
static volatile LONG g_ld_guest_active = 0;
static volatile LONG g_ld_host_waiting = 0;
/* Within one FIFO drain the consumer keeps its guest-active count between
 * methods instead of paying two locked operations per method. A host that
 * raises host_waiting still waits for the count to reach zero; the consumer
 * sees the flag at its next method and releases, and every drain releases
 * before it returns, so the host never waits on an idle consumer. */
static __declspec(thread) int t_ld_fifo_drain, t_ld_guest_held;

static const u8* guest_ptr(u32 location, u32 offset, u32 min_bytes)
{
    if (!g.guest_ptr) return NULL;
    return g.guest_ptr(g.guest_user, location, offset, min_bytes);
}
static u64 fnv1a(const void* data, u32 n, u64 h);
/* For keys that live only in memory for this process (hash buckets, crash
 * breadcrumbs), never for anything persisted or compared with an fnv1a
 * value: eight bytes per multiply where fnv1a takes one. */
static u64 ld_key_hash(const void* data, u32 n, u64 h)
{
    const u8* p = (const u8*)data;
    for (; n >= 8; p += 8, n -= 8) {
        u64 w; memcpy(&w, p, 8);
        h = (h ^ w) * 0x9E3779B97F4A7C15ull; h ^= h >> 32;
    }
    if (n) {
        u64 w = 0; memcpy(&w, p, n);
        h = (h ^ w ^ (u64)n << 56) * 0x9E3779B97F4A7C15ull; h ^= h >> 32;
    }
    return h;
}
static u64 ld_dump_surface_ppm(const char* path, const surface_t* surface);
static u64 live_legacy_pso_key(void);
static void ld_vertex_diag_emit(const char* reason, int dump_surface);

/* ---------------------------------------------------------------------------
 * enable gate
 * -----------------------------------------------------------------------*/
int rsx_live_draw_enabled(void)
{
    static int cached = -1;
    if (cached < 0) {
        /* Opt-in in this tree. Upstream (caner's Yakuza fork) defaults this ON
         * because that runner has no other renderer; here rsx_d3d12_backend.c
         * is still the default for every other title, so the live engine has
         * to be asked for. (The YZ_RSX_DRAW alias his scripts used went with
         * the title-hack drain; RSX_LIVE_DRAW is the one spelling.) */
        const char* e = getenv("RSX_LIVE_DRAW");
        cached = (e && e[0] != '0') ? 1 : 0;
    }
    return cached;
}

/* ---------------------------------------------------------------------------
 * B1 render/sampler state decode (identical facts to replay_main.c)
 * -----------------------------------------------------------------------*/
#define M_BLEND_ENABLE       0x0310
#define M_ALPHA_TEST_ENABLE  0x0304
#define M_ALPHA_FUNC         0x0308
#define M_ALPHA_REF          0x030C
#define M_BLEND_SFACTOR      0x0314
#define M_BLEND_DFACTOR      0x0318
#define M_BLEND_EQUATION     0x0320
#define M_DEPTH_FUNC         0x0A6C
#define M_DEPTH_WRITE        0x0A70
#define M_DEPTH_TEST_ENABLE  0x0A74
#define M_CULL_FACE          0x1830
#define M_FRONT_FACE         0x1834
#define M_CULL_FACE_ENABLE   0x183C
#define M_COLOR_MASK         0x0324
/* Stencil + scissor (raw NV4097 offsets, same convention as above; RPCS3
 * gcm_enums.h consulted as a read-only numbering oracle). */
#define M_STENCIL_TEST_ENABLE 0x0328
#define M_STENCIL_MASK        0x032C
#define M_STENCIL_FUNC        0x0330
#define M_STENCIL_FUNC_REF    0x0334
#define M_STENCIL_FUNC_MASK   0x0338
#define M_STENCIL_OP_FAIL     0x033C
#define M_STENCIL_OP_ZFAIL    0x0340
#define M_STENCIL_OP_ZPASS    0x0344
#define M_TWO_SIDED_STENCIL   0x0348
#define M_BACK_STENCIL_FUNC   0x0350
#define M_BACK_STENCIL_OP_FAIL  0x035C
#define M_BACK_STENCIL_OP_ZFAIL 0x0360
#define M_BACK_STENCIL_OP_ZPASS 0x0364
#define M_SCISSOR_HORIZONTAL  0x08C0
#define M_SCISSOR_VERTICAL    0x08C4
#define M_ZSTENCIL_CLEAR      0x1D8C

static D3D12_COMPARISON_FUNC gcm_cmp(u32 f)
{
    switch (f) {
    case 0x0200: return D3D12_COMPARISON_FUNC_NEVER;
    case 0x0201: return D3D12_COMPARISON_FUNC_LESS;
    case 0x0202: return D3D12_COMPARISON_FUNC_EQUAL;
    case 0x0203: return D3D12_COMPARISON_FUNC_LESS_EQUAL;
    case 0x0204: return D3D12_COMPARISON_FUNC_GREATER;
    case 0x0205: return D3D12_COMPARISON_FUNC_NOT_EQUAL;
    case 0x0206: return D3D12_COMPARISON_FUNC_GREATER_EQUAL;
    default:     return D3D12_COMPARISON_FUNC_ALWAYS;
    }
}
static D3D12_BLEND gcm_blend_factor(u32 f, int alpha)
{
    switch (f) {
    case 0x0000: return D3D12_BLEND_ZERO;
    case 0x0001: return D3D12_BLEND_ONE;
    case 0x0300: return alpha ? D3D12_BLEND_SRC_ALPHA : D3D12_BLEND_SRC_COLOR;
    case 0x0301: return alpha ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_INV_SRC_COLOR;
    case 0x0302: return D3D12_BLEND_SRC_ALPHA;
    case 0x0303: return D3D12_BLEND_INV_SRC_ALPHA;
    case 0x0304: return D3D12_BLEND_DEST_ALPHA;
    case 0x0305: return D3D12_BLEND_INV_DEST_ALPHA;
    case 0x0306: return alpha ? D3D12_BLEND_DEST_ALPHA : D3D12_BLEND_DEST_COLOR;
    case 0x0307: return alpha ? D3D12_BLEND_INV_DEST_ALPHA : D3D12_BLEND_INV_DEST_COLOR;
    case 0x0308: return D3D12_BLEND_SRC_ALPHA_SAT;
    case 0x8001: return D3D12_BLEND_BLEND_FACTOR;
    case 0x8002: return D3D12_BLEND_INV_BLEND_FACTOR;
    case 0x8003: return D3D12_BLEND_BLEND_FACTOR;
    case 0x8004: return D3D12_BLEND_INV_BLEND_FACTOR;
    default:     return D3D12_BLEND_ONE;
    }
}
static D3D12_BLEND_OP gcm_blend_op(u32 e)
{
    switch (e) {
    case 0x8007: return D3D12_BLEND_OP_MIN;
    case 0x8008: return D3D12_BLEND_OP_MAX;
    case 0x800A: return D3D12_BLEND_OP_SUBTRACT;
    case 0x800B: return D3D12_BLEND_OP_REV_SUBTRACT;
    default:     return D3D12_BLEND_OP_ADD;
    }
}

/* SURFACE_COLOR_TARGET selector -> number of colour targets written, A first.
 * 0x02 (B alone) and anything unknown draw to A only, as before. */
static u32 ld_rt_count(u32 sel)
{
    switch (sel) {
    case 0x13: return 2;
    case 0x17: return 3;
    case 0x1F: return 4;
    default:   return 1;
    }
}

typedef struct {
    u32 alpha_test_enable, alpha_func, alpha_ref_raw, alpha_ref_format;
    u32 blend_enable, sf_rgb, df_rgb, sf_a, df_a, eq_rgb, eq_a;
    u32 depth_test, depth_write, depth_func, depth_clip;
    u32 bias_factor, bias_units;
    u32 cull_enable, cull_face, front_face;
    u32 color_mask;
    /* TM: this title renders HDR into FP16 (SURFACE_FORMAT 0xB) targets;
     * the RTV format is PSO state, so it belongs in the key. */
    u32 rt_fp16;
    /* Colour targets the draw writes (SURFACE_COLOR_TARGET: A, AB, ABC,
     * ABCD). GH3's venue pass writes A and B; the post pass then samples B.
     * With only A bound, B stayed empty and that pass painted the scene
     * black. NumRenderTargets is PSO state, so it is keyed too. */
    u32 rt_count;
    /* Stencil is PSO state in D3D12, so it lives here and feeds the PSO key
     * like every other field. The reference value is dynamic
     * (OMSetStencilRef) and deliberately NOT part of this struct. */
    u32 stencil_enable, stencil_two_sided;
    u32 s_func, s_func_mask, s_write_mask, s_fail, s_zfail, s_zpass;
    u32 bs_func, bs_fail, bs_zfail, bs_zpass;
} render_state_t;

static void decode_render_state(render_state_t* rs)
{
    memset(rs, 0, sizeof(*rs));
    rs->alpha_test_enable = rsx_dsp_reg(&g.rsx, M_ALPHA_TEST_ENABLE) & 1;
    rs->alpha_func = rsx_dsp_reg(&g.rsx, M_ALPHA_FUNC);
    rs->alpha_ref_raw = rsx_dsp_reg(&g.rsx, M_ALPHA_REF);
    rsx_dsp_surface alpha_surface;
    rsx_dsp_get_surface(&g.rsx, &alpha_surface);
    rs->alpha_ref_format = alpha_surface.color_format;
    rs->rt_fp16 = alpha_surface.color_format == RSX_SURFACE_FMT_F_W16Z16Y16X16;
    rs->rt_count = ld_rt_count(alpha_surface.color_target);
    rs->blend_enable = rsx_dsp_reg(&g.rsx, M_BLEND_ENABLE) & 1;
    const u32 sf = rsx_dsp_reg(&g.rsx, M_BLEND_SFACTOR);
    const u32 df = rsx_dsp_reg(&g.rsx, M_BLEND_DFACTOR);
    const u32 eq = rsx_dsp_reg(&g.rsx, M_BLEND_EQUATION);
    rs->sf_rgb = sf & 0xFFFF; rs->sf_a = sf >> 16;
    rs->df_rgb = df & 0xFFFF; rs->df_a = df >> 16;
    rs->eq_rgb = eq & 0xFFFF; rs->eq_a = eq >> 16;
    rs->depth_test  = rsx_dsp_reg(&g.rsx, M_DEPTH_TEST_ENABLE) & 1;
    /* LD_NO_DEPTH=1: disable the depth test on every draw. A probe for draws
     * that vanish -- Tornado Outbreak's UI text fails its depth test here (not
     * yet understood), and this is how its menus are readable meanwhile. */
    { static int nd = -1; if (nd < 0) nd = getenv("LD_NO_DEPTH") ? 1 : 0; if (nd) rs->depth_test = 0; }
    rs->depth_write = rsx_dsp_reg(&g.rsx, M_DEPTH_WRITE) & 1;
    rs->depth_func  = rsx_dsp_reg(&g.rsx, M_DEPTH_FUNC);
    rs->depth_clip = g_ld_depth_clip_probe >= 0 ?
        (u32)g_ld_depth_clip_probe : ((rsx_dsp_reg(&g.rsx, 0x1D78) & 0xFu) != 0);
    {
        static int trace = -1;
        static u32 seen[64][9], count;
        if (trace < 0) trace = getenv("RSX_DEPTH_TRACE") != NULL;
        if (trace && count < 64u) {
            const u32 state[9] = {
                rsx_dsp_reg(&g.rsx, 0x1D78), rsx_dsp_reg(&g.rsx, 0x0394),
                rsx_dsp_reg(&g.rsx, 0x0398), rsx_dsp_reg(&g.rsx, 0x0A38),
                rsx_dsp_reg(&g.rsx, 0x0A28), rs->depth_test, rs->depth_write,
                rs->depth_func, rsx_dsp_reg(&g.rsx, M_COLOR_MASK)
            };
            u32 index;
            for (index = 0; index < count; ++index)
                if (!memcmp(state, seen[index], sizeof(state))) break;
            if (index == count) {
                memcpy(seen[count++], state, sizeof(state));
                fprintf(stderr, "[depth-state] frame=%u control=%08X clip=%08X/%08X "
                    "scaleZ=%08X translateZ=%08X test=%u write=%u func=%X "
                    "host_clip=%u zeta=%08X control_written=%u\n", g_ld_frames, state[0], state[1],
                    state[2], state[3], state[4], state[5], state[6], state[7],
                    rs->depth_clip, rsx_dsp_reg(&g.rsx, 0x0214), g.rsx.seen[0x1D78 >> 2]);
            }
        }
    }
    if (g_ld_apply_polygon_bias && (rsx_dsp_reg(&g.rsx, 0x0A68) & 1)) {
        rs->bias_factor = rsx_dsp_reg(&g.rsx, 0x0A78);
        rs->bias_units = rsx_dsp_reg(&g.rsx, 0x0A7C);
    }
    { static int trace = -1; static u32 seen[32][3], n;
      if (trace < 0) trace = getenv("RSX_BIAS_TRACE") != NULL;
      if (trace && (rsx_dsp_reg(&g.rsx, 0x0A68) & 1)) {
          const u32 factor = rsx_dsp_reg(&g.rsx, 0x0A78);
          const u32 units = rsx_dsp_reg(&g.rsx, 0x0A7C);
          u32 i; for (i=0; i<n; ++i) if (seen[i][0]==factor &&
              seen[i][1]==units && seen[i][2]==rs->depth_write) break;
          if (i==n && n<32) {
              seen[n][0]=factor; seen[n][1]=units; seen[n++][2]=rs->depth_write;
              float f,u; memcpy(&f,&factor,4); memcpy(&u,&units,4);
              fprintf(stderr,"[rsx-bias] frame=%u fill=1 factor=%g units=%g depth_write=%u\n",
                  g_ld_frames, f,u,rs->depth_write);
          }
      } }
    rs->cull_enable = rsx_dsp_reg(&g.rsx, M_CULL_FACE_ENABLE) & 1;
    { static int nc = -1; if (nc < 0) nc = getenv("LD_NO_CULL") ? 1 : 0;
      if (nc) rs->cull_enable = 0; }
    rs->cull_face   = rsx_dsp_reg(&g.rsx, M_CULL_FACE);
    rs->front_face  = rsx_dsp_reg(&g.rsx, M_FRONT_FACE);
    /* s31 (scratch/s31_blue_emitter.md): honor the RAW register â€” 0 is a
     * legitimate game-written "write no color channels" (the character
     * shadow-mask depth-prime pass). rsx_dispatch_init seeds the nv40
     * reset default (0x01010101), so never-written reads as all-on. */
    rs->color_mask  = rsx_dsp_reg(&g.rsx, M_COLOR_MASK);
    rs->stencil_enable    = rsx_dsp_reg(&g.rsx, M_STENCIL_TEST_ENABLE) & 1;
    { static int ns = -1; if (ns < 0) ns = getenv("LD_NO_STENCIL") != NULL;
      if (ns) rs->stencil_enable = 0; }
    { static int na = -1; if (na < 0) na = getenv("LD_NO_ALPHA") != NULL;
      if (na) rs->alpha_test_enable = 0; }
    rs->stencil_two_sided = rsx_dsp_reg(&g.rsx, M_TWO_SIDED_STENCIL) & 1;
    rs->s_func       = rsx_dsp_reg(&g.rsx, M_STENCIL_FUNC);
    rs->s_func_mask  = rsx_dsp_reg(&g.rsx, M_STENCIL_FUNC_MASK) & 0xFF;
    rs->s_write_mask = rsx_dsp_reg(&g.rsx, M_STENCIL_MASK) & 0xFF;
    rs->s_fail       = rsx_dsp_reg(&g.rsx, M_STENCIL_OP_FAIL);
    rs->s_zfail      = rsx_dsp_reg(&g.rsx, M_STENCIL_OP_ZFAIL);
    rs->s_zpass      = rsx_dsp_reg(&g.rsx, M_STENCIL_OP_ZPASS);
    rs->bs_func      = rsx_dsp_reg(&g.rsx, M_BACK_STENCIL_FUNC);
    rs->bs_fail      = rsx_dsp_reg(&g.rsx, M_BACK_STENCIL_OP_FAIL);
    rs->bs_zfail     = rsx_dsp_reg(&g.rsx, M_BACK_STENCIL_OP_ZFAIL);
    rs->bs_zpass     = rsx_dsp_reg(&g.rsx, M_BACK_STENCIL_OP_ZPASS);
}

/* GL stencil-op enums (the NV4097 payload) -> D3D12. Zero (never seeded by
 * the game before first use) and GL_KEEP both map to KEEP. */
static D3D12_STENCIL_OP gcm_stencil_op(u32 op)
{
    switch (op) {
    case 0x0000: return D3D12_STENCIL_OP_ZERO;      /* GL_ZERO */
    case 0x1E01: return D3D12_STENCIL_OP_REPLACE;
    case 0x1E02: return D3D12_STENCIL_OP_INCR_SAT;  /* GL_INCR (clamped) */
    case 0x1E03: return D3D12_STENCIL_OP_DECR_SAT;  /* GL_DECR (clamped) */
    case 0x150A: return D3D12_STENCIL_OP_INVERT;
    case 0x8507: return D3D12_STENCIL_OP_INCR;      /* GL_INCR_WRAP */
    case 0x8508: return D3D12_STENCIL_OP_DECR;      /* GL_DECR_WRAP */
    case 0x1E00: default: return D3D12_STENCIL_OP_KEEP;
    }
}

static void apply_render_state(D3D12_GRAPHICS_PIPELINE_STATE_DESC* pd,
                               const render_state_t* rs)
{
    D3D12_RENDER_TARGET_BLEND_DESC* b = &pd->BlendState.RenderTarget[0];
    /* nv40_3d COLOR_MASK byte layout (Mesa/nouveau nv40_3d.xml.h, MIT/X11):
     * B=[0:7] G=[8:15] R=[16:23] A=[24:31]; any nonzero byte = channel on.
     * (s31: was hardcoded ENABLE_ALL â€” the blue-character class' live twin.) */
    b->RenderTargetWriteMask =
        (((rs->color_mask       ) & 0xFF) ? D3D12_COLOR_WRITE_ENABLE_BLUE  : 0) |
        (((rs->color_mask >>  8 ) & 0xFF) ? D3D12_COLOR_WRITE_ENABLE_GREEN : 0) |
        (((rs->color_mask >> 16 ) & 0xFF) ? D3D12_COLOR_WRITE_ENABLE_RED   : 0) |
        (((rs->color_mask >> 24 ) & 0xFF) ? D3D12_COLOR_WRITE_ENABLE_ALPHA : 0);
    if (rs->blend_enable) {
        b->BlendEnable   = TRUE;
        b->SrcBlend      = gcm_blend_factor(rs->sf_rgb, 0);
        b->DestBlend     = gcm_blend_factor(rs->df_rgb, 0);
        b->BlendOp       = gcm_blend_op(rs->eq_rgb);
        b->SrcBlendAlpha = gcm_blend_factor(rs->sf_a, 1);
        b->DestBlendAlpha= gcm_blend_factor(rs->df_a, 1);
        b->BlendOpAlpha  = gcm_blend_op(rs->eq_a);
    }
    pd->RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    if (rs->cull_enable && rs->cull_face) {
        const u32 f = rs->cull_face;
        pd->RasterizerState.CullMode = (f == 0x0404) ? D3D12_CULL_MODE_FRONT
                                     : (f == 0x0405) ? D3D12_CULL_MODE_BACK
                                                     : D3D12_CULL_MODE_NONE;
    } else {
        pd->RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    }
    /* Y-negating viewport epilogue mirrors winding; take the front sense
     * straight from the guest value (validated in B1). */
    pd->RasterizerState.FrontCounterClockwise = (rs->front_face == 0x0901);
    pd->RasterizerState.DepthClipEnable = rs->depth_clip ? TRUE : FALSE;
    if (g_ld_bias_list) pd->Flags |= D3D12_PIPELINE_STATE_FLAG_DYNAMIC_DEPTH_BIAS;
    else {
        float factor, units;
        memcpy(&factor,&rs->bias_factor,4); memcpy(&units,&rs->bias_units,4);
        pd->RasterizerState.SlopeScaledDepthBias = isfinite(factor) ? factor : 0;
        pd->RasterizerState.DepthBias = isfinite(units)
            ? (INT)fmax(-2147483648.0,fmin(2147483647.0,(double)units)) : 0;
    }
    if (g.depth) {
        pd->DSVFormat = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
        pd->DepthStencilState.DepthEnable = rs->depth_test ? TRUE : FALSE;
        pd->DepthStencilState.DepthWriteMask =
            rs->depth_write ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
        pd->DepthStencilState.DepthFunc = gcm_cmp(rs->depth_func);
        if (rs->stencil_enable) {
            pd->DepthStencilState.StencilEnable    = TRUE;
            pd->DepthStencilState.StencilReadMask  = (UINT8)rs->s_func_mask;
            pd->DepthStencilState.StencilWriteMask = (UINT8)rs->s_write_mask;
            pd->DepthStencilState.FrontFace.StencilFunc = gcm_cmp(rs->s_func);
            pd->DepthStencilState.FrontFace.StencilFailOp = gcm_stencil_op(rs->s_fail);
            pd->DepthStencilState.FrontFace.StencilDepthFailOp = gcm_stencil_op(rs->s_zfail);
            pd->DepthStencilState.FrontFace.StencilPassOp = gcm_stencil_op(rs->s_zpass);
            /* Two-sided off: nv40 applies the front state to both faces. */
            if (rs->stencil_two_sided) {
                pd->DepthStencilState.BackFace.StencilFunc = gcm_cmp(rs->bs_func);
                pd->DepthStencilState.BackFace.StencilFailOp = gcm_stencil_op(rs->bs_fail);
                pd->DepthStencilState.BackFace.StencilDepthFailOp = gcm_stencil_op(rs->bs_zfail);
                pd->DepthStencilState.BackFace.StencilPassOp = gcm_stencil_op(rs->bs_zpass);
            } else {
                pd->DepthStencilState.BackFace = pd->DepthStencilState.FrontFace;
            }
        } else {
            pd->DepthStencilState.StencilEnable = FALSE;
        }
    }
}

static D3D12_TEXTURE_ADDRESS_MODE gcm_wrap(u32 w)
{
    switch (w & 0xF) {
    case 1: return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    case 2: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
    case 3: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    case 4: return D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    case 5: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    case 6:
    case 7:
    case 8: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE;
    default: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    }
}

static int ld_texture_shadow(const rsx_dsp_texture* t)
{
    const u32 format=t->format & TEX_FMT_BASE_MASK & ~(u32)TEX_FMT_UNNORM;
    const u32 compare=(t->wrap >> 28) & 0xFu;
    return g_ld_shadow_compare && !t->cubemap && t->dimension==2u &&
        !(t->control0 & 4u) && /* Alpha-kill uses the comparator for alpha. */
        compare>0u && compare<7u &&
        (format==TEX_FMT_DEPTH24_D8 || format==TEX_FMT_DEPTH24_D8_FLOAT ||
         format==TEX_FMT_DEPTH16 || format==TEX_FMT_DEPTH16_FLOAT);
}

static int ld_texture_quality_override(const rsx_dsp_texture* t)
{
    if (g_ld_anisotropy<=1 && !g_ld_mip_bias) return 0;
    const u32 format=t->format & TEX_FMT_BASE_MASK & ~(u32)TEX_FMT_UNNORM;
    const u32 minf=(t->filter>>16)&7u,magf=(t->filter>>24)&7u;
    return t->dimension==2 && t->mipmaps>1 && (minf==4 || minf==6) && magf==2 &&
        !(t->format&(TEX_FMT_UNNORM|TEX_FMT_LINEAR)) &&
        format!=TEX_FMT_DEPTH16 && format!=TEX_FMT_DEPTH16_FLOAT &&
        format!=TEX_FMT_DEPTH24_D8 && format!=TEX_FMT_DEPTH24_D8_FLOAT;
}
static D3D12_SAMPLER_DESC decode_sampler(const rsx_dsp_texture* t)
{
    D3D12_SAMPLER_DESC sd = {0};
    const u32 minf = (t->filter >> 16) & 0x7;
    const u32 magf = (t->filter >> 24) & 0x7;
    const int min_linear = (minf == 2 || minf == 4 || minf == 6);
    const int mag_linear = (magf == 2);
    const int mip_linear = (minf == 5 || minf == 6);
    const int mip_present = (minf >= 3);
    D3D12_FILTER_TYPE mnf = min_linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
    D3D12_FILTER_TYPE mgf = mag_linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
    D3D12_FILTER_TYPE mpf = mip_linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
    const int shadow=ld_texture_shadow(t);
    sd.Filter = D3D12_ENCODE_BASIC_FILTER(mnf, mgf, mpf,
        shadow ? D3D12_FILTER_REDUCTION_TYPE_COMPARISON : D3D12_FILTER_REDUCTION_TYPE_STANDARD);
    if (shadow) {
        /* RSX comparison numbering is the low bits of the GL depth enum.
         * Older PC NV30/40 RCOMP tables reverse LESS/GREATER; do not use them. */
        static const D3D12_COMPARISON_FUNC compare[8]={
            D3D12_COMPARISON_FUNC_NEVER,D3D12_COMPARISON_FUNC_LESS,
            D3D12_COMPARISON_FUNC_EQUAL,D3D12_COMPARISON_FUNC_LESS_EQUAL,
            D3D12_COMPARISON_FUNC_GREATER,D3D12_COMPARISON_FUNC_NOT_EQUAL,
            D3D12_COMPARISON_FUNC_GREATER_EQUAL,D3D12_COMPARISON_FUNC_ALWAYS};
        sd.ComparisonFunc=compare[(t->wrap >> 28) & 7u];
    }
    sd.AddressU = gcm_wrap(t->wrap);
    sd.AddressV = gcm_wrap(t->wrap >> 8);
    sd.AddressW = gcm_wrap(t->wrap >> 16);
    const u32 max_lod_fx = (t->control0 >> 7)  & 0xFFF;
    const u32 min_lod_fx = (t->control0 >> 19) & 0xFFF;
    sd.MinLOD = (float)min_lod_fx / 256.0f;
    sd.MaxLOD = mip_present ? (float)max_lod_fx / 256.0f : 0.0f;
    if (sd.MaxLOD < sd.MinLOD) sd.MaxLOD = sd.MinLOD;
    sd.MaxAnisotropy = 1;
    /* Preserve point-sampled UI, render-target reads and depth comparisons.
     * A forced anisotropic filter would otherwise change their semantics. */
    if (ld_texture_quality_override(t)) {
        if (g_ld_anisotropy>1) {
            sd.Filter=D3D12_FILTER_ANISOTROPIC;
            sd.MaxAnisotropy=g_ld_anisotropy;
        }
        sd.MipLODBias=g_ld_mip_bias;
    }
    return sd;
}
static u64 sampler_key(const rsx_dsp_texture* t)
{
    const u32 minf = (t->filter >> 16) & 0x7;
    const u32 magf = (t->filter >> 24) & 0x7;
    /* Exact packed identity: preserve R addressing and both 12-bit LOD fields
     * instead of overflowing the previous 32-bit key. Include comparison state
     * so a raw depth sampler cannot be reused by the shadow shader. Bit 46
     * separates quality-overridden color samplers from excluded UI/depth
     * textures even when their guest filter/wrap/LOD registers are identical.
     * The override values themselves are immutable until shutdown. */
    const u64 wrap=(t->wrap & 0xFu) | (((t->wrap >> 8)&0xFu)<<4) |
        (((t->wrap >> 16)&0xFu)<<8);
    const u64 lod=(t->control0 >> 7)&0xFFFFFFu;
    const u64 shadow=ld_texture_shadow(t);
    return minf | ((u64)magf<<3) | (wrap<<6) | (lod<<18) |
        (shadow<<42) | (shadow ? ((u64)((t->wrap>>28)&7u)<<43) : 0) |
        ((u64)ld_texture_quality_override(t)<<46);
}

/* ---------------------------------------------------------------------------
 * descriptor heap helpers
 * -----------------------------------------------------------------------*/
static D3D12_CPU_DESCRIPTOR_HANDLE rtv_handle(u32 idx)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h;
    g.rtv_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g.rtv_heap, &h);
    h.ptr += (size_t)idx * g.rtv_step;
    return h;
}
static D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu(u32 slot)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h;
    g.srv_cpu_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g.srv_cpu_heap, &h);
    h.ptr += (size_t)slot * g.srv_step;
    return h;
}
static void srv_write(u32 slot, ID3D12Resource* tex)
{
    g.dev->lpVtbl->CreateShaderResourceView(g.dev, tex, NULL, srv_cpu(slot));
}
static void srv_write_zdepth(u32 slot, ID3D12Resource* tex)
{
    D3D12_SHADER_RESOURCE_VIEW_DESC sd = {0};
    sd.Format = DXGI_FORMAT_R32_FLOAT;
    sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    /* The replay-proven depth snapshot broadcasts depth to RGB. Mirror that
     * mapping directly in the native SRV and force alpha to one. */
    sd.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(
        D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
        D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
        D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
        D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1);
    sd.Texture2D.MipLevels = 1;
    g.dev->lpVtbl->CreateShaderResourceView(
        g.dev, tex, &sd, srv_cpu(slot));
}
static void srv_write_depth_source(u32 slot, ID3D12Resource* tex)
{
    D3D12_SHADER_RESOURCE_VIEW_DESC sd = {0};
    sd.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sd.Texture2D.MipLevels = 1;
    g.dev->lpVtbl->CreateShaderResourceView(
        g.dev, tex, &sd, srv_cpu(slot));
}
static void uav_write_zdepth(u32 slot, ID3D12Resource* tex)
{
    D3D12_UNORDERED_ACCESS_VIEW_DESC ud = {0};
    ud.Format = DXGI_FORMAT_R32_FLOAT;
    ud.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    g.dev->lpVtbl->CreateUnorderedAccessView(
        g.dev, tex, NULL, &ud, srv_cpu(slot));
}
static D3D12_GPU_DESCRIPTOR_HANDLE srv_table(const u32 slots[SRV_TABLE_SIZE])
{
    if (g.srv_ring_used >= SRV_RING_TABLES) {
        D3D12_GPU_DESCRIPTOR_HANDLE invalid = {0};
        return invalid;
    }
    const u32 base = g.srv_ring_used++ * SRV_TABLE_SIZE;
    D3D12_CPU_DESCRIPTOR_HANDLE dst;
    D3D12_CPU_DESCRIPTOR_HANDLE src[SRV_TABLE_SIZE];
    const UINT dst_size = SRV_TABLE_SIZE;
    g.srv_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g.srv_heap, &dst);
    dst.ptr += (size_t)base * g.srv_step;
    for (u32 i = 0; i < SRV_TABLE_SIZE; i++)
        src[i] = srv_cpu(slots[i]);
    g.dev->lpVtbl->CopyDescriptors(
        g.dev, 1, &dst, &dst_size, SRV_TABLE_SIZE, src, NULL,
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_GPU_DESCRIPTOR_HANDLE h;
    g.srv_heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(g.srv_heap, &h);
    h.ptr += (u64)base * g.srv_step;
    return h;
}
static int depth_snapshot_descriptors(
    u32 zindex, D3D12_GPU_DESCRIPTOR_HANDLE* out_source,
    D3D12_GPU_DESCRIPTOR_HANDLE* out_destination)
{
    if (zindex >= MAX_SURFACES || g.srv_ring_used >= SRV_RING_TABLES)
        return 0;
    const u32 base = g.srv_ring_used++ * SRV_TABLE_SIZE;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu;
    g.srv_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(
        g.srv_heap, &cpu);
    cpu.ptr += (size_t)base * g.srv_step;
    g.dev->lpVtbl->CopyDescriptorsSimple(
        g.dev, 1, cpu, srv_cpu(SRV_DEPTH_SOURCE_BASE + zindex),
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    cpu.ptr += g.srv_step;
    g.dev->lpVtbl->CopyDescriptorsSimple(
        g.dev, 1, cpu, srv_cpu(UAV_ZDEPTH_BASE + zindex),
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    D3D12_GPU_DESCRIPTOR_HANDLE gpu;
    g.srv_heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(
        g.srv_heap, &gpu);
    gpu.ptr += (u64)base * g.srv_step;
    *out_source = gpu;
    gpu.ptr += g.srv_step;
    *out_destination = gpu;
    return 1;
}
static D3D12_CPU_DESCRIPTOR_HANDLE smp_cpu(u32 slot)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h;
    g.smp_cpu_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g.smp_cpu_heap, &h);
    h.ptr += (size_t)slot * g.smp_step;
    return h;
}
static u64 g_ld_sampler_evictions;
static u32 sampler_slot(const rsx_dsp_texture* t, u64 key)
{
    for (u32 i = 0; i < g.n_samplers; i++)
        if (g.smp_keys[i] == key) { g.smp_used[i] = ++g.smp_clock; return 1 + i; }
    /* Streamed textures fade their CONTROL0 minimum LOD down a step per frame
     * (Haze's deck: 1.46 -> 0.18 -> 0), so the key space is unbounded. Never
     * substitute the default sampler once the cache fills: its CLAMP address
     * mode turns a WRAP face atlas (u 1..2) into the atlas edge, rendering the
     * face black until the fade ends. Recycle the least recently used slot.
     * Shader-visible tables are copies taken by CopyDescriptors, so rewriting
     * the CPU descriptor cannot disturb recorded work; only this page's table
     * reuse cache still names the slot, and it is forgotten below. */
    u32 i = g.n_samplers;
    if (i < SMP_CACHE_SLOTS) {
        g.n_samplers++;
    } else {
        i = 0;
        for (u32 j = 1; j < SMP_CACHE_SLOTS; j++)
            if (g.smp_used[j] < g.smp_used[i]) i = j;
        for (u32 table = 0; table < g.smp_ring_used; table++)
            for (u32 u = 0; u < SMP_TABLE_SIZE; u++)
                if (g.smp_ring_slots[table][u] == 1 + i) {
                    g.smp_ring_slots[table][0] = UINT32_MAX;
                    break;
                }
        ++g_ld_sampler_evictions;
    }
    D3D12_SAMPLER_DESC sd = decode_sampler(t);
    g.dev->lpVtbl->CreateSampler(g.dev, &sd, smp_cpu(1 + i));
    g.smp_keys[i] = key;
    g.smp_used[i] = ++g.smp_clock;
    return 1 + i;
}
static struct {
    u64 advances, sampler_exhaustions, srv_exhaustions;
    u64 budget_flushes, upload_flushes, completions;
} g_ld_sampler_pages;
static rsx_profile_buffer g_ld_sampler_pages_csv;
static int g_ld_sampler_pages_csv_initialized;
static int g_ld_sampler_pages_dumped;
static void ld_sampler_pages_record(u32 frame)
{
    if (!g_ld_sampler_pages_csv_initialized) {
        g_ld_sampler_pages_csv_initialized = 1;
        const char* path = getenv("RSX_SAMPLER_PAGES_CSV");
        if (path && *path && !rsx_profile_buffer_init(&g_ld_sampler_pages_csv, path,
                "frame,qpc,qpc_frequency,pages,advances,sampler_exhaustions,srv_exhaustions,budget_flushes,upload_flushes,completions\n",
                32768, 240))
            fprintf(stderr, "[sampler-pages] diagnostic allocation failed\n");
    }
    if (g_ld_sampler_pages_csv.rows) {
        LARGE_INTEGER qpc, frequency;
        QueryPerformanceCounter(&qpc);
        QueryPerformanceFrequency(&frequency);
        rsx_profile_buffer_printf(&g_ld_sampler_pages_csv,
            "%u,%lld,%lld,%u,%llu,%llu,%llu,%llu,%llu,%llu\n",
            frame, qpc.QuadPart, frequency.QuadPart, g.smp_page_count,
            g_ld_sampler_pages.advances, g_ld_sampler_pages.sampler_exhaustions,
            g_ld_sampler_pages.srv_exhaustions, g_ld_sampler_pages.budget_flushes,
            g_ld_sampler_pages.upload_flushes, g_ld_sampler_pages.completions);
    }
}
static void ld_sampler_pages_dump(void)
{
    if (g_ld_sampler_pages_dumped) return;
    g_ld_sampler_pages_dumped = 1;
    if (g_ld_sampler_pages_csv.rows) {
        const int saved = rsx_profile_buffer_dump(&g_ld_sampler_pages_csv);
        fprintf(stderr, "[sampler-pages] saved=%d rows=%llu rejected=%llu capacity=%zu\n",
            saved, g_ld_sampler_pages_csv.recorded, g_ld_sampler_pages_csv.rejected,
            g_ld_sampler_pages_csv.capacity);
        rsx_profile_buffer_destroy(&g_ld_sampler_pages_csv);
    }
    fprintf(stderr, "[sampler-pages] pages=%u advances=%llu sampler_exhaustions=%llu srv_exhaustions=%llu budget_flushes=%llu upload_flushes=%llu completions=%llu\n",
        g.smp_page_count, g_ld_sampler_pages.advances,
        g_ld_sampler_pages.sampler_exhaustions, g_ld_sampler_pages.srv_exhaustions,
        g_ld_sampler_pages.budget_flushes, g_ld_sampler_pages.upload_flushes,
        g_ld_sampler_pages.completions);
}
/* Only the successful GPU-completion path can make prior pages writable.
 * The current-page host cache is not GPU memory and may be discarded on
 * advance. Descriptor contents on every earlier page remain untouched. */
static void ld_sampler_pages_reset(void)
{
    g.smp_page = 0;
    g.smp_heap = g.smp_pages[0];
    g.smp_ring_used = 0;
    g.smp_upload_reclaim_pending = 0;
}
static void ld_sampler_pages_completed(void)
{
    ld_sampler_pages_reset();
    ++g_ld_sampler_pages.completions;
}
static int ld_sampler_pages_advance(void)
{
    if (g.smp_page + 1 >= g.smp_page_count) return 0;
    g.smp_heap = g.smp_pages[++g.smp_page];
    g.smp_ring_used = 0;
    g.smp_upload_reclaim_pending = 1;
    ++g_ld_sampler_pages.advances;
    return 1;
}

static D3D12_GPU_DESCRIPTOR_HANDLE sampler_table(const u32 slots[SMP_TABLE_SIZE])
{
    for (u32 i = 0; i < g.smp_ring_used; i++) {
        if (memcmp(g.smp_ring_slots[i], slots, sizeof(g.smp_ring_slots[i])) == 0) {
            D3D12_GPU_DESCRIPTOR_HANDLE cached;
            g.smp_heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(
                g.smp_heap, &cached);
            cached.ptr += (u64)(i * SMP_TABLE_SIZE) * g.smp_step;
            return cached;
        }
    }
    /* The caller preflights capacity before recording render-state commands,
     * because a command-list flush here would discard that state. */
    if (g.smp_ring_used >= SMP_RING_TABLES) {
        D3D12_GPU_DESCRIPTOR_HANDLE invalid = {0};
        return invalid;
    }
    const u32 base = g.smp_ring_used++ * SMP_TABLE_SIZE;
    memcpy(g.smp_ring_slots[base / SMP_TABLE_SIZE], slots,
           sizeof(g.smp_ring_slots[0]));
    D3D12_CPU_DESCRIPTOR_HANDLE dst;
    D3D12_CPU_DESCRIPTOR_HANDLE src[SMP_TABLE_SIZE];
    const UINT dst_size = SMP_TABLE_SIZE;
    g.smp_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g.smp_heap, &dst);
    dst.ptr += (size_t)base * g.smp_step;
    for (u32 i = 0; i < SMP_TABLE_SIZE; i++)
        src[i] = smp_cpu(slots[i]);
    g.dev->lpVtbl->CopyDescriptors(
        g.dev, 1, &dst, &dst_size, SMP_TABLE_SIZE, src, NULL,
        D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
    D3D12_GPU_DESCRIPTOR_HANDLE h;
    g.smp_heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(g.smp_heap, &h);
    h.ptr += (u64)base * g.smp_step;
    return h;
}

/* ---------------------------------------------------------------------------
 * command list submit/wait (simple synchronous model, like the harness)
 * -----------------------------------------------------------------------*/

/* BEGIN RSX SLOW FLUSH DIAGNOSTIC */
/* Opt-in ordinary-build attribution for synchronous command-list flushes.
 * There is no allocation or file I/O on the flush path; when disabled the
 * only work is the once-initialized path check. Records are published only
 * after a flush completes (or returns through one of its existing failure
 * branches), so shutdown never observes a partially-written event. */
#define LD_SLOW_FLUSH_CAP 4096u
enum {
    LD_SLOW_FLUSH_CLOSE = 0,
    LD_SLOW_FLUSH_EXECUTE,
    LD_SLOW_FLUSH_SIGNAL,
    LD_SLOW_FLUSH_COMPLETED_VALUE,
    LD_SLOW_FLUSH_SET_EVENT,
    LD_SLOW_FLUSH_WAIT,
    LD_SLOW_FLUSH_INFO_QUEUE,
    LD_SLOW_FLUSH_RETIRED_RELEASE,
    LD_SLOW_FLUSH_ALLOC_RESET,
    LD_SLOW_FLUSH_LIST_RESET,
    LD_SLOW_FLUSH_STAGE_COUNT
};

typedef struct {
    u64 qpc_begin, qpc_end;
    u64 thread_cycles_begin, thread_cycles_end;
    u64 stage_ticks[LD_SLOW_FLUSH_STAGE_COUNT];
    u64 fence_value, completed_value;
    u64 sequence;
    u32 frame, host_tid, reason, retired_count;
    u32 thread_cycles_valid, waited, wait_result, wait_error;
    u32 stage_mask;
    u32 close_hr, signal_hr, set_event_hr;
    u32 alloc_reset_hr, list_reset_hr, failed_stage;
} ld_slow_flush_event;

typedef struct {
    int active;
    ld_slow_flush_event event;
} ld_slow_flush_scope;

static INIT_ONCE g_ld_slow_flush_once = INIT_ONCE_STATIC_INIT;
static volatile LONG g_ld_slow_flush_config_state = -1;
static const char* g_ld_slow_flush_path;
static u64 g_ld_slow_flush_frequency;
static u64 g_ld_slow_flush_threshold_ticks;
static u32 g_ld_slow_flush_threshold_us = 2000;
static SRWLOCK g_ld_slow_flush_lock = SRWLOCK_INIT;
static ld_slow_flush_event g_ld_slow_flush_events[LD_SLOW_FLUSH_CAP];
static u64 g_ld_slow_flush_next, g_ld_slow_flush_count;
static u64 g_ld_slow_flush_overwritten, g_ld_slow_flush_sequence;
static LONG g_ld_slow_flush_dumped;

static BOOL CALLBACK ld_slow_flush_configure(PINIT_ONCE once, PVOID param,
                                              PVOID* context)
{
    (void)once; (void)param; (void)context;
    const char* path = getenv("RSX_SLOW_FLUSH_CSV");
    if (path && *path) {
        LARGE_INTEGER frequency;
        if (QueryPerformanceFrequency(&frequency) && frequency.QuadPart > 0) {
            g_ld_slow_flush_path = path;
            g_ld_slow_flush_frequency = (u64)frequency.QuadPart;
            const char* threshold = getenv("RSX_SLOW_FLUSH_THRESHOLD_US");
            if (threshold && *threshold) {
                char* end = NULL;
                const unsigned long value = strtoul(threshold, &end, 10);
                if (end != threshold && *end == '\0' && value > 0 &&
                    value <= 1000000ul)
                    g_ld_slow_flush_threshold_us = (u32)value;
            }
            g_ld_slow_flush_threshold_ticks =
                g_ld_slow_flush_frequency * g_ld_slow_flush_threshold_us / 1000000ull;
        } else {
            fprintf(stderr, "[slow-rsx-flush] QPC frequency unavailable; diagnostic disabled\n");
        }
    }
    InterlockedExchange(&g_ld_slow_flush_config_state,
                        g_ld_slow_flush_path ? 1 : 0);
    return TRUE;
}

static u64 ld_slow_flush_qpc(void)
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (u64)now.QuadPart;
}

static u64 ld_slow_flush_cycles(u32* valid)
{
    ULONG64 cycles = 0;
    *valid = QueryThreadCycleTime(GetCurrentThread(), &cycles) != 0;
    return *valid ? (u64)cycles : 0;
}

static void ld_slow_flush_begin(ld_slow_flush_scope* scope,
                                ld_flush_reason reason)
{
    scope->active = 0;
    if (InterlockedCompareExchange(&g_ld_slow_flush_config_state, -1, -1) == -1)
        InitOnceExecuteOnce(&g_ld_slow_flush_once, ld_slow_flush_configure,
                            NULL, NULL);
    if (!g_ld_slow_flush_path || !g_ld_slow_flush_frequency ||
        InterlockedCompareExchange(&g_ld_slow_flush_dumped, 0, 0))
        return;
    memset(&scope->event, 0, sizeof(scope->event));
    scope->active = 1;
    scope->event.thread_cycles_begin = ld_slow_flush_cycles(
        &scope->event.thread_cycles_valid);
    scope->event.host_tid = GetCurrentThreadId();
    scope->event.frame = g_ld_frames;
    scope->event.reason = (u32)reason;
    scope->event.retired_count = g.n_retired_textures;
    scope->event.wait_result = UINT32_MAX;
    scope->event.completed_value = UINT64_MAX;
    scope->event.qpc_begin = ld_slow_flush_qpc();
}

static void ld_slow_flush_finish(ld_slow_flush_scope* scope)
{
    if (!scope->active) return;
    ld_slow_flush_event* event = &scope->event;
    event->qpc_end = ld_slow_flush_qpc();
    u32 cycles_end_valid = 0;
    event->thread_cycles_end = ld_slow_flush_cycles(&cycles_end_valid);
    event->thread_cycles_valid = event->thread_cycles_valid && cycles_end_valid;
    if (event->qpc_end < event->qpc_begin) return;
    const u64 elapsed = event->qpc_end - event->qpc_begin;
    if (elapsed <= g_ld_slow_flush_threshold_ticks && !event->failed_stage)
        return;

    AcquireSRWLockExclusive(&g_ld_slow_flush_lock);
    if (!InterlockedCompareExchange(&g_ld_slow_flush_dumped, 0, 0)) {
        event->sequence = ++g_ld_slow_flush_sequence;
        g_ld_slow_flush_events[g_ld_slow_flush_next] = *event;
        g_ld_slow_flush_next = (g_ld_slow_flush_next + 1u) % LD_SLOW_FLUSH_CAP;
        if (g_ld_slow_flush_count < LD_SLOW_FLUSH_CAP)
            ++g_ld_slow_flush_count;
        else
            ++g_ld_slow_flush_overwritten;
    }
    ReleaseSRWLockExclusive(&g_ld_slow_flush_lock);
}

static void ld_slow_flush_dump(void)
{
    if (InterlockedCompareExchange(&g_ld_slow_flush_config_state, -1, -1) == -1)
        InitOnceExecuteOnce(&g_ld_slow_flush_once, ld_slow_flush_configure,
                            NULL, NULL);
    if (!g_ld_slow_flush_path || !g_ld_slow_flush_frequency) return;
    AcquireSRWLockExclusive(&g_ld_slow_flush_lock);
    if (InterlockedCompareExchange(&g_ld_slow_flush_dumped, 1, 0)) {
        ReleaseSRWLockExclusive(&g_ld_slow_flush_lock);
        return;
    }
    FILE* file = fopen(g_ld_slow_flush_path, "wb");
    if (!file) {
        fprintf(stderr, "[slow-rsx-flush] cannot open %s\n", g_ld_slow_flush_path);
        ReleaseSRWLockExclusive(&g_ld_slow_flush_lock);
        return;
    }
    int io_error = 0;
    if (fprintf(file, "#qpc_frequency,%llu,threshold_us,%u,capacity,%u,retained,%llu,overwritten,%llu\n",
            (unsigned long long)g_ld_slow_flush_frequency,
            g_ld_slow_flush_threshold_us, LD_SLOW_FLUSH_CAP,
            (unsigned long long)g_ld_slow_flush_count,
            (unsigned long long)g_ld_slow_flush_overwritten) < 0)
        io_error = 1;
    if (fprintf(file,
            "sequence,frame,host_tid,reason,qpc_begin,qpc_end,total_ticks,"
            "thread_cycles_valid,thread_cycles_delta,fence_value,completed_value,"
            "retired_count,waited,wait_result,wait_error,stage_mask,close_hr,signal_hr,"
            "set_event_hr,alloc_reset_hr,list_reset_hr,failed_stage,"
            "unaccounted_ticks,close_ticks,execute_ticks,signal_ticks,completed_value_ticks,"
            "set_event_ticks,wait_ticks,info_queue_ticks,retired_release_ticks,"
            "alloc_reset_ticks,list_reset_ticks\n") < 0)
        io_error = 1;
    const u64 retained = g_ld_slow_flush_count;
    const u64 first = g_ld_slow_flush_count < LD_SLOW_FLUSH_CAP
        ? 0 : g_ld_slow_flush_next;
    for (u64 i = 0; i < retained; ++i) {
        const ld_slow_flush_event* e =
            &g_ld_slow_flush_events[(first + i) % LD_SLOW_FLUSH_CAP];
        const u64 cycles = e->thread_cycles_valid &&
            e->thread_cycles_end >= e->thread_cycles_begin
            ? e->thread_cycles_end - e->thread_cycles_begin : 0;
        u64 stages_total = 0;
        for (u32 stage = 0; stage < LD_SLOW_FLUSH_STAGE_COUNT; ++stage)
            stages_total += e->stage_ticks[stage];
        const u64 total_ticks = e->qpc_end - e->qpc_begin;
        const u64 unaccounted_ticks = total_ticks > stages_total
            ? total_ticks - stages_total : 0;
        if (fprintf(file,
            "%llu,%u,%u,%u,%llu,%llu,%llu,%u,%llu,%llu,%llu,%u,%u,%u,%u,%u,"
            "0x%08X,0x%08X,0x%08X,0x%08X,0x%08X,%u,%llu,"
            "%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu\n",
            (unsigned long long)e->sequence,e->frame,e->host_tid,e->reason,
            (unsigned long long)e->qpc_begin,(unsigned long long)e->qpc_end,
            (unsigned long long)(e->qpc_end-e->qpc_begin),
            e->thread_cycles_valid,(unsigned long long)cycles,
            (unsigned long long)e->fence_value,
            (unsigned long long)e->completed_value,e->retired_count,e->waited,
            e->wait_result,e->wait_error,e->stage_mask,e->close_hr,e->signal_hr,e->set_event_hr,
            e->alloc_reset_hr,e->list_reset_hr,e->failed_stage,
            (unsigned long long)unaccounted_ticks,
            (unsigned long long)e->stage_ticks[LD_SLOW_FLUSH_CLOSE],
            (unsigned long long)e->stage_ticks[LD_SLOW_FLUSH_EXECUTE],
            (unsigned long long)e->stage_ticks[LD_SLOW_FLUSH_SIGNAL],
            (unsigned long long)e->stage_ticks[LD_SLOW_FLUSH_COMPLETED_VALUE],
            (unsigned long long)e->stage_ticks[LD_SLOW_FLUSH_SET_EVENT],
            (unsigned long long)e->stage_ticks[LD_SLOW_FLUSH_WAIT],
            (unsigned long long)e->stage_ticks[LD_SLOW_FLUSH_INFO_QUEUE],
            (unsigned long long)e->stage_ticks[LD_SLOW_FLUSH_RETIRED_RELEASE],
            (unsigned long long)e->stage_ticks[LD_SLOW_FLUSH_ALLOC_RESET],
            (unsigned long long)e->stage_ticks[LD_SLOW_FLUSH_LIST_RESET]) < 0)
            io_error = 1;
    }
    if (ferror(file)) io_error = 1;
    if (fclose(file) != 0) io_error = 1;
    if (io_error)
        fprintf(stderr, "[slow-rsx-flush] write failed for %s\n", g_ld_slow_flush_path);
    ReleaseSRWLockExclusive(&g_ld_slow_flush_lock);
}
/* END RSX SLOW FLUSH DIAGNOSTIC */

/* BEGIN RSX SLOW FLUSH WRAPPER */
static void ld_flush(ld_flush_reason reason)
{
    if (!g.ready) return;
    ld_slow_flush_scope slow_flush;
    ld_slow_flush_begin(&slow_flush, reason);
#if defined(YZ_PERF_PROFILE)
    const LONGLONG flush_begin = ld_profile_qpc();
    g_ld_profile.total.flush_reason[reason]++;
    ld_profile_note_ring_highwater();
    if (!g_ld_gpu_queries) {
        D3D12_QUERY_HEAP_DESC qd = {0};
        qd.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP; qd.Count = 2;
        D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC rd = {0};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = 16;
        rd.Height = rd.DepthOrArraySize = rd.MipLevels = 1;
        rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (SUCCEEDED(g.dev->lpVtbl->CreateQueryHeap(g.dev,&qd,
                &IID_ID3D12QueryHeap,(void**)&g_ld_gpu_queries)) &&
            SUCCEEDED(g.dev->lpVtbl->CreateCommittedResource(g.dev,&hp,
                D3D12_HEAP_FLAG_NONE,&rd,D3D12_RESOURCE_STATE_COPY_DEST,NULL,
                &IID_ID3D12Resource,(void**)&g_ld_gpu_readback))) {
            D3D12_RANGE range = {0,16};
            g_ld_gpu_readback->lpVtbl->Map(g_ld_gpu_readback,0,&range,(void**)&g_ld_gpu_results);
            g.queue->lpVtbl->GetTimestampFrequency(g.queue,&g_ld_gpu_frequency);
        }
    }
    if (g_ld_gpu_armed) {
        g.list->lpVtbl->EndQuery(g.list,g_ld_gpu_queries,D3D12_QUERY_TYPE_TIMESTAMP,1);
        g.list->lpVtbl->ResolveQueryData(g.list,g_ld_gpu_queries,
            D3D12_QUERY_TYPE_TIMESTAMP,0,2,g_ld_gpu_readback,0);
    }
#else
    (void)reason;
#endif
    u64 stage_begin = slow_flush.active ? ld_slow_flush_qpc() : 0;
    const HRESULT close_hr = g.list->lpVtbl->Close(g.list);
    if (slow_flush.active) {
        slow_flush.event.stage_ticks[LD_SLOW_FLUSH_CLOSE] =
            ld_slow_flush_qpc() - stage_begin;
        slow_flush.event.stage_mask |= 1u << LD_SLOW_FLUSH_CLOSE;
        slow_flush.event.close_hr = (u32)close_hr;
    }
    if (FAILED(close_hr)) {
        fprintf(stderr,
                "[d3d-fail] command-list Close hr=0x%08lX frame=%u\n",
                (unsigned long)close_hr, g_ld_frames);
        ld_dump_dred("Close", close_hr);
        g.ready = 0;
        if (slow_flush.active)
            slow_flush.event.failed_stage = LD_SLOW_FLUSH_CLOSE + 1;
        ld_slow_flush_finish(&slow_flush);
        return;
    }
    ID3D12CommandList* lists[] = {(ID3D12CommandList*)g.list};
    stage_begin = slow_flush.active ? ld_slow_flush_qpc() : 0;
    g.queue->lpVtbl->ExecuteCommandLists(g.queue, 1, lists);
    if (slow_flush.active) {
        slow_flush.event.stage_ticks[LD_SLOW_FLUSH_EXECUTE] =
            ld_slow_flush_qpc() - stage_begin;
        slow_flush.event.stage_mask |= 1u << LD_SLOW_FLUSH_EXECUTE;
    }
    const u64 v = ++g.fence_value;
    if (slow_flush.active) slow_flush.event.fence_value = v;
    stage_begin = slow_flush.active ? ld_slow_flush_qpc() : 0;
    const HRESULT signal_hr =
        g.queue->lpVtbl->Signal(g.queue, g.fence, v);
    if (slow_flush.active) {
        slow_flush.event.stage_ticks[LD_SLOW_FLUSH_SIGNAL] =
            ld_slow_flush_qpc() - stage_begin;
        slow_flush.event.stage_mask |= 1u << LD_SLOW_FLUSH_SIGNAL;
        slow_flush.event.signal_hr = (u32)signal_hr;
    }
    if (FAILED(signal_hr)) {
        fprintf(stderr,
                "[d3d-fail] queue Signal hr=0x%08lX frame=%u\n",
                (unsigned long)signal_hr, g_ld_frames);
        ld_dump_dred("Signal", signal_hr);
        g.ready = 0;
        if (slow_flush.active)
            slow_flush.event.failed_stage = LD_SLOW_FLUSH_SIGNAL + 1;
        ld_slow_flush_finish(&slow_flush);
        return;
    }
    stage_begin = slow_flush.active ? ld_slow_flush_qpc() : 0;
    const u64 completed_value = g.fence->lpVtbl->GetCompletedValue(g.fence);
    if (slow_flush.active) {
        slow_flush.event.stage_ticks[LD_SLOW_FLUSH_COMPLETED_VALUE] =
            ld_slow_flush_qpc() - stage_begin;
        slow_flush.event.stage_mask |= 1u << LD_SLOW_FLUSH_COMPLETED_VALUE;
        slow_flush.event.completed_value = completed_value;
    }
    /* UINT64_MAX reports device removal, not completion. Never recycle GPU
     * storage on a failed fence, event wait, or command allocator reset. */
    if (completed_value == UINT64_MAX) {
        g.ready = 0;
        ld_dump_dred("GetCompletedValue", DXGI_ERROR_DEVICE_REMOVED);
        if (slow_flush.active)
            slow_flush.event.failed_stage = LD_SLOW_FLUSH_COMPLETED_VALUE + 1;
        ld_slow_flush_finish(&slow_flush);
        return;
    }
    if (completed_value < v) {
#if defined(YZ_PERF_PROFILE)
        const LONGLONG wait_begin = ld_profile_qpc();
#endif
        stage_begin = slow_flush.active ? ld_slow_flush_qpc() : 0;
        const HRESULT event_hr =
            g.fence->lpVtbl->SetEventOnCompletion(
                g.fence, v, g.fence_event);
        if (slow_flush.active) {
            slow_flush.event.stage_ticks[LD_SLOW_FLUSH_SET_EVENT] =
                ld_slow_flush_qpc() - stage_begin;
            slow_flush.event.stage_mask |= 1u << LD_SLOW_FLUSH_SET_EVENT;
            slow_flush.event.set_event_hr = (u32)event_hr;
        }
        if (FAILED(event_hr)) {
            fprintf(stderr,
                    "[d3d-fail] fence SetEventOnCompletion "
                    "hr=0x%08lX frame=%u\n",
                    (unsigned long)event_hr, g_ld_frames);
            ld_dump_dred("SetEventOnCompletion", event_hr);
            g.ready = 0;
            if (slow_flush.active)
                slow_flush.event.failed_stage = LD_SLOW_FLUSH_SET_EVENT + 1;
            ld_slow_flush_finish(&slow_flush);
            return;
        }
        if (slow_flush.active) slow_flush.event.waited = 1;
        stage_begin = slow_flush.active ? ld_slow_flush_qpc() : 0;
        const DWORD wait_result = WaitForSingleObject(g.fence_event, INFINITE);
        const DWORD wait_error = wait_result == WAIT_FAILED
            ? GetLastError() : 0;
        if (slow_flush.active) {
            slow_flush.event.stage_ticks[LD_SLOW_FLUSH_WAIT] =
                ld_slow_flush_qpc() - stage_begin;
            slow_flush.event.stage_mask |= 1u << LD_SLOW_FLUSH_WAIT;
            slow_flush.event.wait_result = wait_result;
            slow_flush.event.wait_error = wait_error;
            if (wait_result == WAIT_FAILED)
                slow_flush.event.failed_stage = LD_SLOW_FLUSH_WAIT + 1;
        }
#if defined(YZ_PERF_PROFILE)
        const u64 wait_ticks = (u64)(ld_profile_qpc() - wait_begin);
        g_ld_profile.total.fence_wait_qpc += wait_ticks;
        g_ld_profile.total.fence_reason_qpc[reason] += wait_ticks;
#endif
        const u64 after_wait = g.fence->lpVtbl->GetCompletedValue(g.fence);
        if (wait_result != WAIT_OBJECT_0 || after_wait == UINT64_MAX || after_wait < v) {
            fprintf(stderr, "[d3d-fail] fence wait result=%lu error=%lu completed=%llu expected=%llu\n",
                (unsigned long)wait_result, (unsigned long)wait_error, after_wait, v);
            g.ready = 0;
            if (slow_flush.active)
                slow_flush.event.failed_stage = LD_SLOW_FLUSH_WAIT + 1;
            ld_slow_flush_finish(&slow_flush);
            return;
        }
    }
    stage_begin = slow_flush.active ? ld_slow_flush_qpc() : 0;
    ld_drain_info_queue("flush");
    if (slow_flush.active) {
        slow_flush.event.stage_ticks[LD_SLOW_FLUSH_INFO_QUEUE] =
            ld_slow_flush_qpc() - stage_begin;
        slow_flush.event.stage_mask |= 1u << LD_SLOW_FLUSH_INFO_QUEUE;
    }
#if defined(YZ_PERF_PROFILE)
    if (g_ld_gpu_armed && g_ld_gpu_results[1] >= g_ld_gpu_results[0])
        g_ld_profile.total.gpu_ticks += g_ld_gpu_results[1] - g_ld_gpu_results[0];
#endif
    /* Dynamic guest textures can replace a cached D3D resource while an
     * earlier draw in this command list still references the old one.  The
     * fence above is the first safe point at which those old resources may be
     * released. */
    if (slow_flush.active)
        slow_flush.event.retired_count = g.n_retired_textures;
    stage_begin = slow_flush.active ? ld_slow_flush_qpc() : 0;
    for (u32 i = 0; i < g.n_retired_textures; i++)
        g.retired_textures[i]->lpVtbl->Release(g.retired_textures[i]);
    if (slow_flush.active) {
        slow_flush.event.stage_ticks[LD_SLOW_FLUSH_RETIRED_RELEASE] =
            ld_slow_flush_qpc() - stage_begin;
        slow_flush.event.stage_mask |= 1u << LD_SLOW_FLUSH_RETIRED_RELEASE;
    }
    g.n_retired_textures = 0;
    stage_begin = slow_flush.active ? ld_slow_flush_qpc() : 0;
    const HRESULT alloc_reset_hr = g.alloc->lpVtbl->Reset(g.alloc);
    if (slow_flush.active) {
        slow_flush.event.stage_ticks[LD_SLOW_FLUSH_ALLOC_RESET] =
            ld_slow_flush_qpc() - stage_begin;
        slow_flush.event.stage_mask |= 1u << LD_SLOW_FLUSH_ALLOC_RESET;
        slow_flush.event.alloc_reset_hr = (u32)alloc_reset_hr;
        if (FAILED(alloc_reset_hr) && !slow_flush.event.failed_stage)
            slow_flush.event.failed_stage = LD_SLOW_FLUSH_ALLOC_RESET + 1;
    }
    if (FAILED(alloc_reset_hr)) {
        g.ready = 0;
        ld_dump_dred("CommandAllocator::Reset", alloc_reset_hr);
        ld_slow_flush_finish(&slow_flush);
        return;
    }
    stage_begin = slow_flush.active ? ld_slow_flush_qpc() : 0;
    const HRESULT list_reset_hr = g.list->lpVtbl->Reset(g.list, g.alloc, NULL);
    if (slow_flush.active) {
        slow_flush.event.stage_ticks[LD_SLOW_FLUSH_LIST_RESET] =
            ld_slow_flush_qpc() - stage_begin;
        slow_flush.event.stage_mask |= 1u << LD_SLOW_FLUSH_LIST_RESET;
        slow_flush.event.list_reset_hr = (u32)list_reset_hr;
        if (FAILED(list_reset_hr) && !slow_flush.event.failed_stage)
            slow_flush.event.failed_stage = LD_SLOW_FLUSH_LIST_RESET + 1;
    }
    if (FAILED(list_reset_hr)) {
        g.ready = 0;
        ld_dump_dred("CommandList::Reset", list_reset_hr);
        ld_slow_flush_finish(&slow_flush);
        return;
    }
#if defined(YZ_PERF_PROFILE)
    g_ld_gpu_armed = g_ld_gpu_results && g_ld_gpu_frequency;
    if (g_ld_gpu_armed)
        g.list->lpVtbl->EndQuery(g.list,g_ld_gpu_queries,D3D12_QUERY_TYPE_TIMESTAMP,0);
#endif
    ld_sampler_pages_completed();
    g.upload_used = 0;
#if defined(YZ_PERF_PROFILE)
    const u64 flush_ticks = (u64)(ld_profile_qpc() - flush_begin);
    g_ld_profile.total.flush_qpc += flush_ticks;
    g_ld_profile.total.flush_reason_qpc[reason] += flush_ticks;
#endif
    ld_slow_flush_finish(&slow_flush);
}
/* END RSX SLOW FLUSH WRAPPER */

/* Scanout size: the window's client area (the display mode in exclusive
 * fullscreen). Before the window has a size, the raster size. */
static void ld_scanout_size(HWND window, u32* w, u32* h)
{
    RECT client;
    if (window && GetClientRect(window,&client) && client.right>0 && client.bottom>0) {
        *w=client.right>16384 ? 16384u : (u32)client.right;
        *h=client.bottom>16384 ? 16384u : (u32)client.bottom;
    } else {
        *w=g_ld_resolution.host_w; *h=g_ld_resolution.host_h;
    }
}
/* Resize the swap-chain buffers to the scanout size. The caller has fenced
 * every use of the old backbuffers. */
static HRESULT ld_resize_swap_buffers(void)
{
    u32 w,h; ld_scanout_size(g_ld_display_hwnd,&w,&h);
    for (u32 i=0;i<LD_SWAP_BUFFERS;++i) {
        if (g.backbuf[i]) g.backbuf[i]->lpVtbl->Release(g.backbuf[i]);
        g.backbuf[i]=NULL;
    }
    HRESULT hr=g.swap->lpVtbl->ResizeBuffers(g.swap,LD_SWAP_BUFFERS,w,h,DXGI_FORMAT_R8G8B8A8_UNORM,
        ld_swap_chain_flags());
    if (SUCCEEDED(hr)) for (u32 i=0;i<LD_SWAP_BUFFERS;++i) {
        hr=g.swap->lpVtbl->GetBuffer(g.swap,i,&IID_ID3D12Resource,(void**)&g.backbuf[i]);
        if (FAILED(hr)) break;
        g.dev->lpVtbl->CreateRenderTargetView(g.dev,g.backbuf[i],NULL,rtv_handle(i));
    }
    if (SUCCEEDED(hr)) { g_ld_swap_w=w; g_ld_swap_h=h; }
    return hr;
}
/* Follow window size changes (window_size, display mode changes, monitor
 * moves). A minimized window keeps its buffers. */
static int ld_refresh_scanout_size(void)
{
    if (!g_ld_display_hwnd || IsIconic(g_ld_display_hwnd)) return 1;
    /* While a minimized window is being restored it can be neither iconic nor
     * sized yet. Keep the current buffers rather than resizing to the render
     * size (ld_scanout_size's fallback) and back. */
    RECT client;
    if (!GetClientRect(g_ld_display_hwnd,&client) || client.right<=0 || client.bottom<=0) return 1;
    u32 w,h; ld_scanout_size(g_ld_display_hwnd,&w,&h);
    if (w==g_ld_swap_w && h==g_ld_swap_h) return 1;
    ld_flush(LD_FLUSH_PRESENT);
    if (!g.ready) return 0;
    const HRESULT hr=ld_resize_swap_buffers();
    if (FAILED(hr)) {
        fprintf(stderr,"[d3d-fail] scanout resize %ux%u hr=0x%08lX\n",w,h,(unsigned long)hr);
        g.ready=0; return 0;
    }
    MONITORINFOEXA monitor; monitor.cbSize=sizeof monitor;
    if (!GetMonitorInfoA(MonitorFromWindow(g_ld_display_hwnd,MONITOR_DEFAULTTONEAREST),(MONITORINFO*)&monitor))
        monitor.szDevice[0]=0;
    fprintf(stderr,"[display] scanout %ux%u on %s\n",g_ld_swap_w,g_ld_swap_h,
            monitor.szDevice[0] ? monitor.szDevice : "an unknown monitor");
    return 1;
}

/* DXGI can change fullscreen state on focus loss/restore. Refresh only the
 * scanout buffers after the present fence; guest surfaces and internal raster
 * dimensions remain intact. DXGI's automatic Alt+Enter is disabled. */
static int ld_refresh_display_state(void)
{
    if (!ld_refresh_scanout_size()) return 0;
    if (!g_ld_fullscreen_requested) return 1;
    BOOL fullscreen=FALSE;
    HRESULT hr=g.swap->lpVtbl->GetFullscreenState(g.swap,&fullscreen,NULL);
    if (FAILED(hr)) {
        fprintf(stderr,"[d3d-fail] GetFullscreenState hr=0x%08lX\n",(unsigned long)hr);
        g.ready=0; return 0;
    }
    const int focused=GetForegroundWindow()==g_ld_display_hwnd && !IsIconic(g_ld_display_hwnd);
    int transitioned=0;
    if (focused && !g_ld_display_focused && !fullscreen) {
        hr=g.swap->lpVtbl->SetFullscreenState(g.swap,TRUE,NULL);
        if (SUCCEEDED(hr)) {
            g.swap->lpVtbl->GetFullscreenState(g.swap,&fullscreen,NULL);
            transitioned=1;
        } else fprintf(stderr,"[display] DXGI fullscreen retry unavailable hr=0x%08lX; using borderless\n",(unsigned long)hr);
    }
    g_ld_display_focused=focused;
    if (!transitioned && fullscreen==g_ld_fullscreen_state) return 1;
    ld_flush(LD_FLUSH_PRESENT);
    if (!g.ready) return 0;
    hr=ld_resize_swap_buffers();
    if (FAILED(hr)) {
        fprintf(stderr,"[d3d-fail] fullscreen buffer refresh hr=0x%08lX\n",(unsigned long)hr);
        g.ready=0; return 0;
    }
    g_ld_fullscreen_state=fullscreen;
    fprintf(stderr,"[display] DXGI fullscreen active=%u buffers refreshed\n",(unsigned)fullscreen);
    return 1;
}

/* Public wrapper for the RSX SET_REFERENCE / sync fence: block until the GPU
 * has finished all queued draws (mirrors RPCS3 nv406e::set_reference's sync(),
 * RSXThread.cpp), so the game's REF poll advances only after the GPU has really
 * caught up. Without it our async consumer writes REF instantly and races ahead
 * of real GPU time (measured: ours skips the fence wait RPCS3 performs). Gated
 * at the call site by RSX_FENCE_SYNC. */
void rsx_live_draw_flush(void)
{
    if (g.ready) ld_flush(LD_FLUSH_GUEST_REFERENCE);
}

static void retire_texture(ID3D12Resource* tex)
{
    if (!tex || !g.ready) return;
    if (g.n_retired_textures >= MAX_RETIRED_TEXTURES)
        ld_flush(LD_FLUSH_RETIRE_QUEUE);
    if (!g.ready) return; /* Retain on terminal GPU failure; never overflow. */
    g.retired_textures[g.n_retired_textures++] = tex;
    ld_profile_note_ring_highwater();
}

/* ---------------------------------------------------------------------------
 * texture upload (single-level + mip)
 * -----------------------------------------------------------------------*/
static u32 log2_u32(u32 v) { u32 n = 0; while (v > 1) { v >>= 1; n++; } return n; }
static u32 morton_index(u32 x, u32 y, u32 lw, u32 lh)
{
    u32 idx = 0, shift = 0;
    while (lw || lh) {
        if (lw) { idx |= (x & 1) << shift; x >>= 1; shift++; lw--; }
        if (lh) { idx |= (y & 1) << shift; y >>= 1; shift++; lh--; }
    }
    return idx;
}
static u8 remap_comp(const u8 s[4], u32 remap, u32 comp)
{
    const u32 op  = (remap >> (8 + comp * 2)) & 3;
    const u32 sel = (remap >> (comp * 2)) & 3;
    if (op == 0) return 0;
    if (op == 1) return 255;
    return s[sel];
}
static void decode_texel(u32 base_fmt, const u8* p, u32 remap, u8 d[4])
{
    u8 s[4];
    switch (base_fmt) {
    /* B8 is one channel. Broadcasting it to alpha as well is arguably more
     * faithful (the YUV movie combine shader samples each plane's .w), but
     * DO NOT do it until the USM decode actually fills those planes: while
     * they are empty it only makes the garbage VISIBLE, putting green noise
     * behind the title screen and every other movie-backed UI. Tried
     * 2026-09-01, reverted the same session. See ydkj-live-draw-rebuild. */
    case TEX_FMT_B8: s[0] = 255; s[1] = s[2] = s[3] = p[0]; break;
    case TEX_FMT_A4R4G4B4: {
        const u16 v = (u16)((p[0] << 8) | p[1]);
        s[0] = (u8)(((v >> 12) & 0xF) * 17); s[1] = (u8)(((v >> 8) & 0xF) * 17);
        s[2] = (u8)(((v >> 4) & 0xF) * 17);  s[3] = (u8)((v & 0xF) * 17); break;
    }
    case TEX_FMT_A1R5G5B5: {
        const u16 v = (u16)((p[0] << 8) | p[1]);
        /* LD_FORCE_A1_OPAQUE=1: experiment, not a fix. A PS1 15-bit pixel uses
         * the top bit as a semi-transparency FLAG, and it is clear for ordinary
         * opaque pixels -- so decoding it as A1R5G5B5 alpha gives alpha=0 for
         * essentially the whole framebuffer. If the pipeline then blends on
         * source alpha, every pixel is discarded and the surface reads black,
         * which is exactly what LD_SURF_DUMP reports for all nine surfaces.
         * This flips alpha to opaque so that theory can be tested in one run
         * instead of argued about. */
        { static int fo = -1;
          if (fo < 0) fo = getenv("LD_FORCE_A1_OPAQUE") ? 1 : 0;
          s[0] = fo ? 255 : ((v & 0x8000) ? 255 : 0); }
        s[1] = (u8)(((v >> 10) & 0x1F) * 255 / 31);
        s[2] = (u8)(((v >> 5) & 0x1F) * 255 / 31);
        s[3] = (u8)((v & 0x1F) * 255 / 31); break;
    }
    case TEX_FMT_R5G6B5: {
        const u16 v = (u16)((p[0] << 8) | p[1]);
        s[0] = 255;
        s[1] = (u8)(((v >> 11) & 0x1F) * 255 / 31);
        s[2] = (u8)(((v >> 5) & 0x3F) * 255 / 63);
        s[3] = (u8)((v & 0x1F) * 255 / 31); break;
    }
    case TEX_FMT_G8B8:
        s[0] = 255;
        s[1] = s[2] = p[0];
        s[3] = p[1];
        break;
    case RSX_TEX_FMT_W16Z16Y16X16_FLOAT: {
        /* Four big-endian halves, X Y Z W -> R G B A. Values are linear and
         * may exceed 1.0 (these are render targets), so clamp rather than
         * wrap. Decoded to 8-bit because the cache is RGBA8 throughout. */
        for (int c = 0; c < 4; c++) {
            const u16 hbits = (u16)((p[c * 2] << 8) | p[c * 2 + 1]);
            const int  exp  = (hbits >> 10) & 0x1F;
            const int  man  = hbits & 0x3FF;
            float f;
            if (exp == 0)        f = (float)man * (1.0f / 16384.0f) * (1.0f / 64.0f);
            else if (exp == 31)  f = 1.0f;
            else {
                float m = 1.0f + (float)man / 1024.0f;
                int   e = exp - 15;
                while (e > 0) { m *= 2.0f; e--; }
                while (e < 0) { m *= 0.5f; e++; }
                f = m;
            }
            if (hbits & 0x8000) f = 0.0f;   /* negative -> clamp to zero */
            if (f > 1.0f) f = 1.0f;
            /* s[] is A,R,G,B; the halves arrive X,Y,Z,W = R,G,B,A. */
            const u8 v = (u8)(f * 255.0f + 0.5f);
            if (c == 3) s[0] = v; else s[c + 1] = v;
        }
        break;
    }
    case TEX_FMT_DEPTH24_D8: s[0] = 255; s[1] = s[2] = s[3] = p[0]; break;
    case TEX_FMT_D8R8G8B8:
        s[0] = 255; s[1] = p[1]; s[2] = p[2]; s[3] = p[3]; break;
    default: s[0] = p[0]; s[1] = p[1]; s[2] = p[2]; s[3] = p[3]; break;
    }
    d[0] = remap_comp(s, remap, 1);
    d[1] = remap_comp(s, remap, 2);
    d[2] = remap_comp(s, remap, 3);
    d[3] = remap_comp(s, remap, 0);
}

typedef struct { u32 w, h; const u8* data; u32 row_bytes, rows; } tex_level_t;

/* The old sampler rollover also reclaimed the texture upload arena. Preserve
 * that opportunity before the first subsequent texture allocation, rather
 * than discovering an exhausted arena after recording partial cube copies.
 * Warm resident draws keep recording without a submit/wait. */
static int ld_sampler_pages_before_upload(void)
{
    if (!g.smp_upload_reclaim_pending) return 1;
    ++g_ld_sampler_pages.upload_flushes;
    ld_flush(LD_FLUSH_SAMPLER_UPLOAD);
    return g.ready;
}

static ID3D12Resource* create_texture_mipped_scoped(DXGI_FORMAT fmt,
    const tex_level_t* lv, u32 n, ld_slow_texture_detail* slow_detail)
{
    if (n == 0 || n > 14) return NULL;
    if (!ld_sampler_pages_before_upload()) return NULL;
    /* Reject incomplete uploads before creating a resource or recording copy
     * commands. Cached entries must represent every requested mip. */
    if (g.upload_used > UPLOAD_SIZE) return NULL;
    u64 upload_end = g.upload_used;
    for (u32 m = 0; m < n; ++m) {
        if (!lv[m].data || !lv[m].w || !lv[m].h || !lv[m].row_bytes || !lv[m].rows)
            return NULL;
        const u64 pitch = ((u64)lv[m].row_bytes + 255) & ~255ull;
        upload_end = (upload_end + 511) & ~511ull;
        if (upload_end > UPLOAD_SIZE || lv[m].rows > (UPLOAD_SIZE - upload_end) / pitch)
            return NULL;
        upload_end += pitch * lv[m].rows;
    }
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {0};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = lv[0].w; rd.Height = lv[0].h; rd.DepthOrArraySize = 1;
    rd.MipLevels = (u16)n; rd.Format = fmt; rd.SampleDesc.Count = 1;
    ID3D12Resource* tex = NULL;
#if defined(YZ_PERF_PROFILE)
    const LONGLONG create_begin = g_ld_profile.texture_decode_active
        ? ld_profile_qpc() : 0;
#endif
    const u64 slow_create_begin = slow_detail ? ld_slow_draw_qpc() : 0;
    const HRESULT create_result = g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
                                                      D3D12_RESOURCE_STATE_COPY_DEST, NULL,
                                                      &IID_ID3D12Resource, (void**)&tex);
    if (slow_detail) ld_slow_texture_resource_create(slow_detail, slow_create_begin);
    if (FAILED(create_result)) {
#if defined(YZ_PERF_PROFILE)
        if (g_ld_profile.texture_decode_active)
            ld_profile_note_texture_create(create_begin, &rd);
#endif
        return NULL;
    }
#if defined(YZ_PERF_PROFILE)
    if (g_ld_profile.texture_decode_active)
        ld_profile_note_texture_create(create_begin, &rd);
#endif
    for (u32 m = 0; m < n; m++) {
        const u32 pitch = (lv[m].row_bytes + 255) & ~255u;
        const u32 start = (g.upload_used + 511) & ~511u;
#if defined(YZ_PERF_PROFILE)
        const LONGLONG memcpy_begin = g_ld_profile.texture_decode_active
            ? ld_profile_qpc() : 0;
#endif
        for (u32 y = 0; y < lv[m].rows; y++)
            memcpy(g.upload_mapped + start + (size_t)y * pitch,
                   lv[m].data + (size_t)y * lv[m].row_bytes, lv[m].row_bytes);
#if defined(YZ_PERF_PROFILE)
        if (g_ld_profile.texture_decode_active) {
            g_ld_profile.total.texture_decode_upload_memcpy_qpc +=
                (u64)(ld_profile_qpc() - memcpy_begin);
            g_ld_profile.total.texture_decode_upload_rows += lv[m].rows;
        }
#endif
        D3D12_TEXTURE_COPY_LOCATION src = {0}, dst = {0};
        src.pResource = g.upload; src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Offset = start;
        src.PlacedFootprint.Footprint.Format = fmt;
        src.PlacedFootprint.Footprint.Width = lv[m].w;
        src.PlacedFootprint.Footprint.Height = lv[m].h;
        src.PlacedFootprint.Footprint.Depth = 1;
        src.PlacedFootprint.Footprint.RowPitch = pitch;
        dst.pResource = tex; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.SubresourceIndex = m;
#if defined(YZ_PERF_PROFILE)
        const LONGLONG copy_begin = g_ld_profile.texture_decode_active
            ? ld_profile_qpc() : 0;
#endif
        g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, NULL);
#if defined(YZ_PERF_PROFILE)
        if (g_ld_profile.texture_decode_active) {
            g_ld_profile.total.texture_decode_copy_record_qpc +=
                (u64)(ld_profile_qpc() - copy_begin);
            ++g_ld_profile.total.texture_decode_copy_regions;
        }
#endif
        g.upload_used = start + pitch * lv[m].rows;
#if defined(YZ_PERF_PROFILE)
        g_ld_profile.total.texture_upload_bytes +=
            (u64)pitch * lv[m].rows;
#endif
        ld_profile_note_ring_highwater();
    }
    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition.pResource = tex;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
#if defined(YZ_PERF_PROFILE)
    const LONGLONG barrier_begin = g_ld_profile.texture_decode_active
        ? ld_profile_qpc() : 0;
#endif
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
#if defined(YZ_PERF_PROFILE)
    if (g_ld_profile.texture_decode_active) {
        g_ld_profile.total.texture_decode_barrier_record_qpc +=
            (u64)(ld_profile_qpc() - barrier_begin);
        ++g_ld_profile.total.texture_decode_barriers;
    }
#endif
    return tex;
}

static ID3D12Resource* create_texture_mipped(DXGI_FORMAT fmt,
    const tex_level_t* lv, u32 n)
{
    return create_texture_mipped_scoped(fmt, lv, n, NULL);
}

#include "rsx_texture_content_cache.h"
static void ld_texture_content_summary(void)
{
    fprintf(stderr,"[texture-content] requests=%llu hits=%llu misses=%llu bypasses=%llu "
        "evictions=%llu entries=%u cpu_bytes=%llu scratch_bytes=%u gpu_bytes=%llu "
        "compared_bytes=%llu snapshot_bytes=%llu\n",
        g_ld_texture_content.requests,g_ld_texture_content.hits,
        g_ld_texture_content.misses,g_ld_texture_content.bypasses,
        g_ld_texture_content.evictions,g_ld_texture_content.count,
        g_ld_texture_content.cpu_bytes,g_ld_texture_content.scratch_size,
        g_ld_texture_content.gpu_bytes,g_ld_texture_content.compared_bytes,
        g_ld_texture_content.snapshot_bytes);
}
#if defined(YZ_PERF_PROFILE)
static void ld_texture_content_profile(u32 frame,LONGLONG qpc)
{
    rsx_profile_buffer* csv=&g_ld_texture_content_csv;
    static int initialized;
    if (!initialized) {
        initialized=1;
        const char* output=getenv("RSX_PROFILE_CSV");
        if (output && *output) {
            char path[4096];
            const int n=snprintf(path,sizeof path,"%s.texture-content.csv",output);
            if (n>0 && n<sizeof path && !rsx_profile_buffer_init(csv,path,
                "frame,qpc,requests,hits,misses,bypasses,evictions,entries,cpu_bytes,scratch_bytes,gpu_bytes,compared_bytes,snapshot_bytes\n",32768,320))
                fprintf(stderr,"[profile-buffer] texture-content allocation failed\n");
        }
    }
    if (csv->rows) rsx_profile_buffer_printf(csv,
        "%u,%lld,%llu,%llu,%llu,%llu,%llu,%u,%llu,%u,%llu,%llu,%llu\n",
        frame,qpc,g_ld_texture_content.requests,g_ld_texture_content.hits,
        g_ld_texture_content.misses,g_ld_texture_content.bypasses,
        g_ld_texture_content.evictions,g_ld_texture_content.count,
        g_ld_texture_content.cpu_bytes,g_ld_texture_content.scratch_size,
        g_ld_texture_content.gpu_bytes,g_ld_texture_content.compared_bytes,
        g_ld_texture_content.snapshot_bytes);
}
#endif

/* Cubemap faces are stored face-major in guest memory. D3D12 subresources use
 * that same order: face * mip_count + mip. */
static ID3D12Resource* create_texture_cube(
    DXGI_FORMAT fmt, const tex_level_t* lv, u32 n_mips,
    ld_slow_texture_detail* slow_detail)
{
    if (!n_mips) return NULL;
    if (!ld_sampler_pages_before_upload()) return NULL;
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {0};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = lv[0].w; rd.Height = lv[0].h; rd.DepthOrArraySize = 6;
    rd.MipLevels = (u16)n_mips; rd.Format = fmt; rd.SampleDesc.Count = 1;
    ID3D12Resource* tex = NULL;
#if defined(YZ_PERF_PROFILE)
    const LONGLONG create_begin = g_ld_profile.texture_decode_active
        ? ld_profile_qpc() : 0;
#endif
    const u64 slow_create_begin = slow_detail ? ld_slow_draw_qpc() : 0;
    const HRESULT create_result = g.dev->lpVtbl->CreateCommittedResource(
            g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
            D3D12_RESOURCE_STATE_COPY_DEST, NULL,
            &IID_ID3D12Resource, (void**)&tex);
    if (slow_detail) ld_slow_texture_resource_create(slow_detail, slow_create_begin);
    if (FAILED(create_result)) {
#if defined(YZ_PERF_PROFILE)
        if (g_ld_profile.texture_decode_active)
            ld_profile_note_texture_create(create_begin, &rd);
#endif
        return NULL;
    }
#if defined(YZ_PERF_PROFILE)
    if (g_ld_profile.texture_decode_active)
        ld_profile_note_texture_create(create_begin, &rd);
#endif
    for (u32 face = 0; face < 6; face++) {
        for (u32 mip = 0; mip < n_mips; mip++) {
            const tex_level_t* level = &lv[face * n_mips + mip];
            const u32 pitch = (level->row_bytes + 255) & ~255u;
            const u32 start = (g.upload_used + 511) & ~511u;
            if ((u64)start + (u64)pitch * level->rows > UPLOAD_SIZE) {
                tex->lpVtbl->Release(tex);
                return NULL;
            }
#if defined(YZ_PERF_PROFILE)
            const LONGLONG memcpy_begin = g_ld_profile.texture_decode_active
                ? ld_profile_qpc() : 0;
#endif
            for (u32 y = 0; y < level->rows; y++)
                memcpy(g.upload_mapped + start + (size_t)y * pitch,
                       level->data + (size_t)y * level->row_bytes,
                       level->row_bytes);
#if defined(YZ_PERF_PROFILE)
            if (g_ld_profile.texture_decode_active) {
                g_ld_profile.total.texture_decode_upload_memcpy_qpc +=
                    (u64)(ld_profile_qpc() - memcpy_begin);
                g_ld_profile.total.texture_decode_upload_rows += level->rows;
            }
#endif
            D3D12_TEXTURE_COPY_LOCATION src = {0}, dst = {0};
            src.pResource = g.upload;
            src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint.Offset = start;
            src.PlacedFootprint.Footprint.Format = fmt;
            src.PlacedFootprint.Footprint.Width = level->w;
            src.PlacedFootprint.Footprint.Height = level->h;
            src.PlacedFootprint.Footprint.Depth = 1;
            src.PlacedFootprint.Footprint.RowPitch = pitch;
            dst.pResource = tex;
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.SubresourceIndex = face * n_mips + mip;
#if defined(YZ_PERF_PROFILE)
            const LONGLONG copy_begin = g_ld_profile.texture_decode_active
                ? ld_profile_qpc() : 0;
#endif
            g.list->lpVtbl->CopyTextureRegion(
                g.list, &dst, 0, 0, 0, &src, NULL);
#if defined(YZ_PERF_PROFILE)
            if (g_ld_profile.texture_decode_active) {
                g_ld_profile.total.texture_decode_copy_record_qpc +=
                    (u64)(ld_profile_qpc() - copy_begin);
                ++g_ld_profile.total.texture_decode_copy_regions;
            }
#endif
            g.upload_used = start + pitch * level->rows;
#if defined(YZ_PERF_PROFILE)
            g_ld_profile.total.texture_upload_bytes +=
                (u64)pitch * level->rows;
#endif
            ld_profile_note_ring_highwater();
        }
    }
    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = tex;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
#if defined(YZ_PERF_PROFILE)
    const LONGLONG barrier_begin = g_ld_profile.texture_decode_active
        ? ld_profile_qpc() : 0;
#endif
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
#if defined(YZ_PERF_PROFILE)
    if (g_ld_profile.texture_decode_active) {
        g_ld_profile.total.texture_decode_barrier_record_qpc +=
            (u64)(ld_profile_qpc() - barrier_begin);
        ++g_ld_profile.total.texture_decode_barriers;
    }
#endif
    return tex;
}

static ID3D12Resource* create_texture_rgba_scoped(const u8* rgba, u32 w, u32 h,
    ld_slow_texture_detail* slow_detail)
{
    tex_level_t lv = { w, h, rgba, w * 4, h };
    return create_texture_mipped_scoped(DXGI_FORMAT_R8G8B8A8_UNORM,
        &lv, 1, slow_detail);
}

static ID3D12Resource* create_texture_rgba(const u8* rgba, u32 w, u32 h)
{
    tex_level_t lv = { w, h, rgba, w * 4, h };
    return create_texture_mipped(DXGI_FORMAT_R8G8B8A8_UNORM, &lv, 1);
}

static u32 texture_source_span(const rsx_dsp_texture* t)
{
    const u32 base_fmt = t->format & TEX_FMT_BASE_MASK & ~(u32)TEX_FMT_UNNORM;
    const int linear = (t->format & TEX_FMT_LINEAR) != 0;
    u32 texel_size = 0, block_size = 0;
    switch (base_fmt) {
    case TEX_FMT_DXT1:  block_size = 8; break;
    case TEX_FMT_DXT23:
    case TEX_FMT_DXT45: block_size = 16; break;
    case TEX_FMT_B8: texel_size = 1; break;
    case TEX_FMT_A4R4G4B4:
    case TEX_FMT_A1R5G5B5:
    case TEX_FMT_R5G6B5:
    case TEX_FMT_G8B8: texel_size = 2; break;
    case RSX_TEX_FMT_W16Z16Y16X16_FLOAT: texel_size = 8; break;
    case TEX_FMT_A8R8G8B8:
    case TEX_FMT_D8R8G8B8:
    case TEX_FMT_DEPTH24_D8: texel_size = 4; break;
    default: return 0;
    }
    if (!t->width || !t->height || t->width > 4096 || t->height > 4096 ||
        t->dimension != 2)
        return 0;
    u32 n_mips = t->mipmaps ? t->mipmaps : 1;
    if (n_mips > 14) n_mips = 14;
    /* A pitch-linear (LN) texture cannot carry a mip chain -- the RSX samples
     * only its base level and ignores the mipmap count in SET_TEXTURE_FORMAT.
     * Honouring that count instead walks `off += pitch * mh` through whatever
     * guest memory follows the base image and builds every lower level out of
     * it, and a minified draw then samples that garbage.
     *
     * Cherry-picked by hand from flow/live-draw 3f4bdb9, where flOw's EULA
     * showed "banded olive stripes with a ghosted second copy of the page".
     * Twisted Metal binds PS1 VRAM pitch-linear (fmt 0xE2/0xE1 carry
     * TEX_FMT_LINEAR) and shows banded green/magenta stripes, which is the same
     * symptom on the same mechanism. */
    if (linear) n_mips = 1;
    u32 mw = t->width, mh = t->height, span = 0;
    for (u32 m = 0; m < n_mips; m++) {
        if (block_size)
            span += ((mw + 3) / 4) * block_size * ((mh + 3) / 4);
        else {
            const u32 pitch = (m == 0 && linear && t->pitch)
                ? t->pitch : mw * texel_size;
            span += pitch * mh;
        }
        if (mw == 1 && mh == 1) break;
        mw = mw > 1 ? mw >> 1 : 1;
        mh = mh > 1 ? mh >> 1 : 1;
    }
    // Cube faces contain their complete source mip pyramid, aligned to 128
    // bytes. The host may upload fewer levels, but that cannot shorten the
    // stride to the next guest face (especially the final 2x2/1x1 BC blocks).
    return t->cubemap ? ((span + 127u) & ~127u) * 6 : span;
}

#include "rsx_texture_hash.h"
static int texture_legacy_hash_enabled(void);
static unsigned texture_hash_algorithm_kind(void);
static u64 texture_content_hash_kind_scoped(const rsx_dsp_texture* t, int* readable,
    unsigned kind, ld_slow_texture_detail* slow_detail)
{
#if defined(YZ_PERF_PROFILE)
    const LONGLONG hash_begin = ld_profile_qpc();
#endif
    const u32 span = texture_source_span(t);
    const u8* src = span ? guest_ptr(t->location, t->offset, span) : NULL;
    if (!src) {
        *readable = 0;
        return 0;
    }
    /* LD_TEXSRC_DBG=1: is the guest data there AT ALL?
     *
     * "Draws execute, forced green fills the screen, the sampled texture is
     * black" keeps arriving as the same question, and the decoded-RGBA dump
     * cannot answer it: that dump lives on the uncompressed path, so a DXT
     * texture -- which is most of a real game's atlas -- never reaches it.
     * Counting non-zero SOURCE bytes covers every format and separates "the
     * upload never happened" from "decode ate it". */
    { static int ts = -1; static int tsn = 0;
      if (ts < 0) ts = getenv("LD_TEXSRC_DBG") ? 1 : 0;
      if (ts && tsn < 16) {
          u32 nz = 0;
          for (u32 q = 0; q < span; q++) if (src[q]) nz++;
          char head[80]; int hn = 0;
          for (u32 q = 0; q < 16 && q < span; q++)
              hn += snprintf(head + hn, sizeof head - hn, "%02X", src[q]);
          fprintf(stderr, "[tex-src] loc=%u off=0x%08X %ux%u fmt=0x%02X mips=%u"
                          " remap=0x%08X filter=0x%08X head=%s"
                          " span=%u nonzero=%u\n",
                  t->location, t->offset, t->width, t->height,
                  t->format & 0xFF, t->mipmaps, t->remap, t->filter, head,
                  span, nz);
          fflush(stderr);
          tsn++;
      } }

    u64 hash_cycles_begin = 0;
    const int hash_cycles_valid =
        ld_slow_texture_hash_cycles_begin(slow_detail, &hash_cycles_begin);
    /* One hash per cached texture per presented frame.  Word-at-a-time FNV is
     * deliberately cheap; this is a mutation detector, not a content ID. */
    u64 hash = 1469598103934665603ull;
    const int legacy_hash = texture_legacy_hash_enabled();
    if (kind == 1) hash = rsx_texture_hash_xxh3(src, span);
    else if (!legacy_hash) hash = rsx_texture_hash(src, span);
    else {
    u32 i = 0;
    for (; i + 8 <= span; i += 8) {
        u64 word;
        memcpy(&word, src + i, sizeof(word));
        hash ^= word;
        hash *= 1099511628211ull;
    }
    for (; i < span; i++) {
        hash ^= src[i];
        hash *= 1099511628211ull;
    }
    }
    ld_slow_texture_hash_cycles_end(slow_detail, hash_cycles_begin,
        hash_cycles_valid);
    *readable = 1;
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.texture_hash_bytes += span;
    g_ld_profile.total.texture_hash_qpc += ld_profile_qpc() - hash_begin;
#endif
    return hash;
}
static u64 texture_content_hash_kind(const rsx_dsp_texture* t, int* readable,
    unsigned kind)
{
    return texture_content_hash_kind_scoped(t, readable, kind, NULL);
}

static unsigned texture_hash_kind(void) { return (g_ld_cpu_work >> 2) & 1u; }
static int texture_watch_stamp(const rsx_dsp_texture* t, u64* stamp, u32* bytes)
{
    if (!(g_ld_cpu_work & 4096u) || !g_texture_watch.healthy) return 0;
    static int observation = -1;
    if (observation < 0) observation = getenv("LD_TEX_RACE") || getenv("LD_FBDBG");
    if (observation) return 0; /* Preserve full-read diagnostic semantics. */
#if defined(YZ_PERF_PROFILE)
    const LONGLONG begin = ld_profile_qpc();
#endif
    const u32 span = texture_source_span(t);
    const u8* source = span ? guest_ptr(t->location,t->offset,span) : NULL;
    size_t dirty = 0;
    const int healthy_before = g_texture_watch.healthy;
    const int ok = source && rsx_texture_write_watch_stamp(&g_texture_watch,source,span,stamp,&dirty);
    ++g_texture_watch_queries;
    g_texture_watch_dirty_pages += dirty;
    if (healthy_before && !g_texture_watch.healthy) {
        ++g_texture_watch_failures;
        fprintf(stderr,"[texture-write-watch] query failed; disabling reuse\n");
    }
    if (bytes) *bytes = span;
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.texture_watch_qpc += ld_profile_qpc()-begin;
#endif
    return ok;
}
static u64 texture_content_hash_scoped(const rsx_dsp_texture* t, int* readable,
    ld_slow_texture_detail* slow_detail)
{
    return texture_content_hash_kind_scoped(t, readable, texture_hash_kind(), slow_detail);
}
static u64 texture_content_hash(const rsx_dsp_texture* t, int* readable)
{
    return texture_content_hash_scoped(t, readable, NULL);
}
static int texture_legacy_hash_enabled(void)
{
    static int legacy_hash = -1;
    if (legacy_hash < 0) legacy_hash = getenv("RSX_LEGACY_TEXTURE_HASH") != NULL;
    return legacy_hash;
}
static unsigned texture_hash_algorithm_kind(void)
{
    const unsigned kind = texture_hash_kind();
    return kind == 1u ? 1u : (texture_legacy_hash_enabled() ? 2u : 0u);
}
static int texture_cached_content_changed_scoped(
    texcache_t* entry, const rsx_dsp_texture* t, u64 hash, int* readable,
    ld_slow_texture_detail* slow_detail)
{
    if (!*readable) return 0;
    if (entry->content_hash_kind == texture_hash_kind())
        return hash != entry->content_hash;
    /* A benchmark toggle must not trigger fake uploads or conceal mutation. */
    const u64 old_hash = texture_content_hash_kind_scoped(t, readable,
        entry->content_hash_kind, slow_detail);
    if (!*readable) return 0;
    if (old_hash != entry->content_hash) return 1;
    entry->content_hash = hash;
    entry->content_hash_kind = texture_hash_kind();
    return 0;
}
static int texture_cached_content_changed(
    texcache_t* entry, const rsx_dsp_texture* t, u64 hash, int* readable)
{
    return texture_cached_content_changed_scoped(entry, t, hash, readable, NULL);
}

static ID3D12Resource* decode_guest_texture_scoped(const rsx_dsp_texture* t,
    u32 remap, ld_slow_texture_detail* slow_detail)
{
    const u32 base_fmt = t->format & TEX_FMT_BASE_MASK & ~(u32)TEX_FMT_UNNORM;
    const int linear = (t->format & TEX_FMT_LINEAR) != 0;
    const u32 w = t->width, h = t->height;
    if (!w || !h || w > 4096 || h > 4096 || t->dimension != 2)
        return NULL;
    u32 n_mips = t->mipmaps ? t->mipmaps : 1;
    if (n_mips > 14) n_mips = 14;
    /* A pitch-linear (LN) texture cannot carry a mip chain -- the RSX samples
     * only its base level and ignores the mipmap count in SET_TEXTURE_FORMAT.
     * Honouring that count instead walks `off += pitch * mh` through whatever
     * guest memory follows the base image and builds every lower level out of
     * it, and a minified draw then samples that garbage.
     *
     * Cherry-picked by hand from flow/live-draw 3f4bdb9, where flOw's EULA
     * showed "banded olive stripes with a ghosted second copy of the page".
     * Twisted Metal binds PS1 VRAM pitch-linear (fmt 0xE2/0xE1 carry
     * TEX_FMT_LINEAR) and shows banded green/magenta stripes, which is the same
     * symptom on the same mechanism. */
    if (linear) n_mips = 1;

    if (base_fmt == TEX_FMT_DXT1 || base_fmt == TEX_FMT_DXT23 ||
        base_fmt == TEX_FMT_DXT45) {
        const DXGI_FORMAT dxgi = base_fmt == TEX_FMT_DXT1 ? DXGI_FORMAT_BC1_UNORM
                               : base_fmt == TEX_FMT_DXT23 ? DXGI_FORMAT_BC2_UNORM
                                                           : DXGI_FORMAT_BC3_UNORM;
        const u32 block = base_fmt == TEX_FMT_DXT1 ? 8 : 16;
        const u32 total = texture_source_span(t);
        const u8* src = guest_ptr(t->location, t->offset, total);
        if (!src) return NULL;
        if (t->cubemap) {
            n_mips = 1;
            for (u32 d = (w < h ? w : h) / 4; d > 1; d >>= 1)
                n_mips++;
            if (t->mipmaps && n_mips > t->mipmaps)
                n_mips = t->mipmaps;
            if (n_mips > 14) n_mips = 14;
            const u32 face_span = total / 6;
            tex_level_t cube_levels[6 * 14];
            u32 level = 0;
            for (u32 face = 0; face < 6; face++) {
                u32 mw = w, mh = h, off = 0;
                for (u32 mip = 0; mip < n_mips; mip++) {
                    const u32 bw = (mw + 3) / 4, bh = (mh + 3) / 4;
                    cube_levels[level].w = (mw + 3) & ~3u;
                    cube_levels[level].h = (mh + 3) & ~3u;
                    cube_levels[level].data =
                        src + (size_t)face * face_span + off;
                    cube_levels[level].row_bytes = bw * block;
                    cube_levels[level].rows = bh;
                    level++;
                    off += bw * block * bh;
                    mw = mw > 1 ? mw >> 1 : 1;
                    mh = mh > 1 ? mh >> 1 : 1;
                }
            }
            return create_texture_cube(dxgi, cube_levels, n_mips, slow_detail);
        }
        tex_level_t levels[14];
        u32 mw = w, mh = h, off = 0, n = 0;
        for (u32 m = 0; m < n_mips; m++) {
            const u32 bw = (mw + 3) / 4, bh = (mh + 3) / 4;
            levels[n].w = (mw + 3) & ~3u;
            levels[n].h = (mh + 3) & ~3u;
            levels[n].data = src + off;
            levels[n].row_bytes = bw * block;
            levels[n].rows = bh;
            n++;
            off += bw * block * bh;
            if (mw == 1 && mh == 1) break;
            mw = mw > 1 ? mw >> 1 : 1;
            mh = mh > 1 ? mh >> 1 : 1;
        }
        return slow_detail
            ? create_texture_mipped_cached_scoped(dxgi, levels, n, slow_detail)
            : create_texture_mipped_cached(dxgi, levels, n);
    }

    u32 texel_size;
    switch (base_fmt) {
    case TEX_FMT_B8: texel_size = 1; break;
    case TEX_FMT_A4R4G4B4:
    case TEX_FMT_A1R5G5B5:
    case TEX_FMT_R5G6B5:
    case TEX_FMT_G8B8: texel_size = 2; break;
    case TEX_FMT_A8R8G8B8:
    case TEX_FMT_D8R8G8B8:
    case TEX_FMT_DEPTH24_D8: texel_size = 4; break;
    case RSX_TEX_FMT_W16Z16Y16X16_FLOAT: texel_size = 8; break;
    default: return NULL;
    }
    if (!linear && ((w & (w - 1)) || (h & (h - 1)))) return NULL;
    const u32 span = texture_source_span(t);
    const u8* src = guest_ptr(t->location, t->offset, span);
    if (!src) return NULL;

    if (t->cubemap) {
        u32 available_mips = 1;
        for (u32 mw = w, mh = h; mw > 1 || mh > 1; available_mips++) {
            mw = mw > 1 ? mw >> 1 : 1;
            mh = mh > 1 ? mh >> 1 : 1;
        }
        if (n_mips > available_mips) n_mips = available_mips;
        const u32 face_span = span / 6;
        u8* rgba[6 * 14] = {0};
        tex_level_t cube_levels[6 * 14];
        u32 level = 0;
        int oom = 0;
        for (u32 face = 0; face < 6 && !oom; face++) {
            u32 mw = w, mh = h, off = 0;
            for (u32 mip = 0; mip < n_mips; mip++) {
                const u32 pitch = (mip == 0 && linear && t->pitch)
                    ? t->pitch : mw * texel_size;
                rgba[level] = (u8*)malloc((size_t)mw * mh * 4);
                if (!rgba[level]) {
                    oom = 1;
                    break;
                }
                const u32 lw = log2_u32(mw), lh = log2_u32(mh);
                const u8* level_src =
                    src + (size_t)face * face_span + off;
                for (u32 y = 0; y < mh; y++)
                    for (u32 x = 0; x < mw; x++) {
                        const u8* pixel = linear
                            ? level_src + (size_t)y * pitch +
                                (size_t)x * texel_size
                            : level_src +
                                (size_t)morton_index(x, y, lw, lh) *
                                    texel_size;
                        decode_texel(
                            base_fmt, pixel, remap,
                            rgba[level] + ((size_t)y * mw + x) * 4);
                    }
                cube_levels[level].w = mw;
                cube_levels[level].h = mh;
                cube_levels[level].data = rgba[level];
                cube_levels[level].row_bytes = mw * 4;
                cube_levels[level].rows = mh;
                level++;
                off += pitch * mh;
                if (mw == 1 && mh == 1) break;
                mw = mw > 1 ? mw >> 1 : 1;
                mh = mh > 1 ? mh >> 1 : 1;
            }
        }
        ID3D12Resource* resource = (!oom && level == 6 * n_mips)
            ? create_texture_cube(
                DXGI_FORMAT_R8G8B8A8_UNORM, cube_levels, n_mips, slow_detail)
            : NULL;
        for (u32 i = 0; i < level; i++) free(rgba[i]);
        return resource;
    }

    u8* rgba[14] = {0};
    tex_level_t levels[14];
    u32 mw = w, mh = h, off = 0, n = 0;
    int oom = 0;
    for (u32 m = 0; m < n_mips; m++) {
        const u32 pitch = (m == 0 && linear && t->pitch)
            ? t->pitch : mw * texel_size;
        rgba[n] = (u8*)malloc((size_t)mw * mh * 4);
        if (!rgba[n]) { oom = 1; break; }
        const u32 lw = log2_u32(mw), lh = log2_u32(mh);
        const u8* level_src = src + off;
        /* LD_PLANE_DUMP=1: write the first few big single-channel (B8) planes
         * straight out as PGM, exactly as the guest laid them down. Settles
         * "is the video decode producing an image?" without guessing from the
         * composited frame. ponytail: one-shot debug, costs nothing when off. */
        { static int pd = -1; static int pdn = 0;
          if (pd < 0) { const char* e = getenv("LD_PLANE_DUMP"); pd = e ? atoi(e) : 0; }
          if (pd && (int)g_ld_frames >= pd && m == 0 && base_fmt == TEX_FMT_B8 && mw >= 320 && pdn < 6) {
              char fn[128];
              snprintf(fn, sizeof fn, "scratch/plane_%02d_%ux%u_p%u.pgm", pdn, mw, mh, pitch);
              FILE* pf = fopen(fn, "wb");
              if (pf) {
                  fprintf(pf, "P5\n%u %u\n255\n", mw, mh);
                  for (u32 yy = 0; yy < mh; yy++)
                      fwrite(level_src + (size_t)yy * pitch, 1, mw, pf);
                  fclose(pf);
                  fprintf(stderr, "[plane-dump] %s linear=%d\n", fn, linear);
              }
              pdn++;
          } }
        for (u32 y = 0; y < mh; y++)
            for (u32 x = 0; x < mw; x++) {
                const u8* pixel = linear
                    ? level_src + (size_t)y * pitch + (size_t)x * texel_size
                    : level_src + (size_t)morton_index(x, y, lw, lh) * texel_size;
                decode_texel(base_fmt, pixel, remap,
                             rgba[n] + ((size_t)y * mw + x) * 4);
            }
        /* LD_TEXRGBA_DUMP=1: the DECODED level-0 RGBA, with a non-black count
         * and the remap that produced it.
         *
         * Forcing the fragment shader to green fills every surface completely
         * (368,640 = 720x512 and 921,600 = 1280x720), so the draws reach the
         * GPU and write every pixel -- the only thing left is that the sampled
         * texture comes back black. The guest MEMORY has content (PS1 VRAM
         * carries the BIOS boot screen), so the question is whether decode
         * preserves it. remap is applied here, and a remap that zeroes channels
         * would produce exactly this. */
        { static int td = -1; static int tdn = 0; static u32 tdf = 0;
          /* LD_TEXRGBA_DUMP=<hex fmt>: only that base format -- the 12-dump
           * cap otherwise fills with whatever decodes first. */
          if (td < 0) { const char* e = getenv("LD_TEXRGBA_DUMP");
                        td = e ? 1 : 0; tdf = e ? (u32)strtoul(e, 0, 16) : 0; }
          const int td_this = td && !(tdf > 1 && base_fmt != tdf);
          /* No size floor: the floor was picked for one title's full-screen
           * textures and silently skipped every UI atlas, which is the size
           * a 2D layer is made of. The dump is opt-in; dump what was asked. */
          if (td_this && m == 0 && tdn < 12 && mw && mh) {
              u64 nb = 0, na = 0;
              for (u32 q = 0; q < mw * mh; q++) {
                  const u8* px = rgba[n] + (size_t)q * 4;
                  if (px[0] || px[1] || px[2]) nb++;
                  if (px[3] > 0x1A) na++;
              }
              char fn[160];
              snprintf(fn, sizeof fn, "scratch/tex_%02d_%ux%u_f%02X.ppm",
                       tdn, mw, mh, base_fmt);
              FILE* tf = fopen(fn, "wb");
              if (tf) {
                  fprintf(tf, "P6\n%u %u\n255\n", mw, mh);
                  for (u32 q = 0; q < mw * mh; q++)
                      fwrite(rgba[n] + (size_t)q * 4, 1, 3, tf);
                  fclose(tf);
              }
              fprintf(stderr, "[tex-rgba] %s fmt=0x%02X remap=0x%04X linear=%d"
                              " pitch=%u nonblack=%llu/%u alpha>0x1A=%llu\n",
                      fn, base_fmt, remap, linear, pitch,
                      (unsigned long long)nb, mw * mh, (unsigned long long)na);
              tdn++;
          } }
        levels[n].w = mw;
        levels[n].h = mh;
        levels[n].data = rgba[n];
        levels[n].row_bytes = mw * 4;
        levels[n].rows = mh;
        n++;
        off += pitch * mh;
        if (mw == 1 && mh == 1) break;
        mw = mw > 1 ? mw >> 1 : 1;
        mh = mh > 1 ? mh >> 1 : 1;
    }
    ID3D12Resource* resource = (!oom && n)
        ? create_texture_mipped_scoped(DXGI_FORMAT_R8G8B8A8_UNORM, levels, n,
            slow_detail) : NULL;
    for (u32 m = 0; m < n; m++) free(rgba[m]);
    return resource;
}

static ID3D12Resource* decode_guest_texture(const rsx_dsp_texture* t, u32 remap)
{
    return decode_guest_texture_scoped(t, remap, NULL);
}

static u64 texture_override_revision(const rsx_dsp_texture* t)
{
    const u32 base_fmt=t->format & TEX_FMT_BASE_MASK & ~(u32)TEX_FMT_UNNORM;
    if (!g_texture_revision || !g_texture_pixels || t->cubemap ||
        t->dimension!=2 || t->mipmaps>1 || !t->width || !t->height ||
        t->width>4096 || t->height>4096 || (base_fmt>=0x90 && base_fmt<=0x93)) return 0;
    return g_texture_revision(t->format,t->width,t->height,g_texture_override_user);
}

static ID3D12Resource* decode_guest_texture_profiled(
    const rsx_dsp_texture* texture, u32 remap, int* override_rgba,
    ld_texture_decode_kind kind, ld_slow_texture_detail* slow_detail)
{
#if defined(YZ_PERF_PROFILE)
    const LONGLONG begin = ld_profile_qpc();
    g_ld_profile.total.texture_decode_calls++;
    if (kind == LD_TEXTURE_DECODE_MISS)
        ++g_ld_profile.total.texture_decode_miss_calls;
    else if (kind == LD_TEXTURE_DECODE_REFRESH)
        ++g_ld_profile.total.texture_decode_refresh_calls;
    else if (kind == LD_TEXTURE_DECODE_RETRY)
        ++g_ld_profile.total.texture_decode_retry_calls;
    g_ld_profile.texture_decode_active = 1;
    g_ld_profile.texture_decode_kind = (u32)kind;
#endif
    *override_rgba=0;
    ID3D12Resource* result = NULL;
    if (texture_override_revision(texture)) {
        const u32 bytes=texture_source_span(texture);
        const u8* source=guest_ptr(texture->location,texture->offset,bytes);
        const u8* pixels=source ? g_texture_pixels(texture->format,
            texture->width,texture->height,source,bytes,g_texture_override_user) : NULL;
        if (pixels) {
            result=create_texture_rgba_scoped(pixels,texture->width,
                texture->height, slow_detail);
            if (result) *override_rgba=1;
        }
    }
    if (!result) result = slow_detail
        ? decode_guest_texture_scoped(texture, remap, slow_detail)
        : decode_guest_texture(texture, remap);
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.texture_decode_qpc +=
        (u64)(ld_profile_qpc() - begin);
    g_ld_profile.texture_decode_active = 0;
    g_ld_profile.texture_decode_kind = 0;
#endif
    return result;
}

static void write_texture_srv(u32 index, const texcache_t* entry)
{
    const u32 base_fmt = entry->format & TEX_FMT_BASE_MASK & ~(u32)TEX_FMT_UNNORM;
    const int compressed = base_fmt == TEX_FMT_DXT1 ||
                           base_fmt == TEX_FMT_DXT23 ||
                           base_fmt == TEX_FMT_DXT45;
    if (entry->cubemap) {
        static const u32 sel2d3d[4] = { 3, 0, 1, 2 };
        static const u32 out2comp[4] = { 1, 2, 3, 0 };
        u32 mapping[4];
        for (u32 out = 0; out < 4; out++) {
            const u32 comp = out2comp[out];
            const u32 op = (entry->remap >> (8 + comp * 2)) & 3;
            const u32 sel = (entry->remap >> (comp * 2)) & 3;
            mapping[out] = op == 0 ? 4 : op == 1 ? 5 : sel2d3d[sel];
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC desc = {0};
        desc.Format = !compressed ? DXGI_FORMAT_R8G8B8A8_UNORM
                    : base_fmt == TEX_FMT_DXT1 ? DXGI_FORMAT_BC1_UNORM
                    : base_fmt == TEX_FMT_DXT23 ? DXGI_FORMAT_BC2_UNORM
                                                : DXGI_FORMAT_BC3_UNORM;
        desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
        desc.Shader4ComponentMapping =
            !compressed || entry->remap == 0xAAE4
            ? D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING
            : mapping[0] | (mapping[1] << 3) | (mapping[2] << 6) |
              (mapping[3] << 9) | (1u << 12);
        desc.TextureCube.MipLevels = (UINT)-1;
        g.dev->lpVtbl->CreateShaderResourceView(
            g.dev, entry->tex, &desc, srv_cpu(SRV_TEXTURE_BASE + index));
    } else if ((compressed || entry->override_rgba) && entry->remap != 0xAAE4) {
        static const u32 sel2d3d[4] = { 3, 0, 1, 2 };
        static const u32 out2comp[4] = { 1, 2, 3, 0 };
        u32 mapping[4];
        for (u32 out = 0; out < 4; out++) {
            const u32 comp = out2comp[out];
            const u32 op = (entry->remap >> (8 + comp * 2)) & 3;
            const u32 sel = (entry->remap >> (comp * 2)) & 3;
            mapping[out] = op == 0 ? 4 : op == 1 ? 5 : sel2d3d[sel];
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC desc = {0};
        desc.Format = entry->override_rgba ? DXGI_FORMAT_R8G8B8A8_UNORM
                    : base_fmt == TEX_FMT_DXT1 ? DXGI_FORMAT_BC1_UNORM
                    : base_fmt == TEX_FMT_DXT23 ? DXGI_FORMAT_BC2_UNORM
                                                : DXGI_FORMAT_BC3_UNORM;
        desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        desc.Shader4ComponentMapping = mapping[0] | (mapping[1] << 3) |
                                       (mapping[2] << 6) | (mapping[3] << 9) |
                                       (1u << 12);
        desc.Texture2D.MipLevels = (UINT)-1;
        g.dev->lpVtbl->CreateShaderResourceView(
            g.dev, entry->tex, &desc, srv_cpu(SRV_TEXTURE_BASE + index));
    } else {
        srv_write(SRV_TEXTURE_BASE + index, entry->tex);
    }
}

static u32 texture_cache_bucket(const rsx_dsp_texture* t)
{
    const u32 key[] = {t->location, t->offset, t->format, t->width, t->height,
                       t->pitch, t->remap & 0xFFFFu, t->cubemap,
                       t->mipmaps, t->dimension};
    return (u32)ld_key_hash(key, sizeof(key), 1469598103934665603ull) & (TEXTURE_BUCKETS - 1u);
}

static u32 texture_cache_find(const rsx_dsp_texture* t, u32 bucket)
{
    for (u32 link = g.texture_buckets[bucket]; link; ) {
        const u32 i = link - 1u;
        const texcache_t* e = &g.textures[i];
        if (e->location == t->location && e->offset == t->offset &&
            e->format == t->format && e->width == t->width &&
            e->height == t->height && e->pitch == t->pitch &&
            e->remap == (t->remap & 0xFFFFu) && e->cubemap == t->cubemap &&
            e->mipmaps == t->mipmaps && e->dimension == t->dimension)
            return i;
        link = e->hash_next;
    }
    return UINT32_MAX;
}

static void texture_cache_link(u32 index, u32 bucket)
{
    g.textures[index].hash_bucket = bucket;
    g.textures[index].hash_next = g.texture_buckets[bucket];
    g.texture_buckets[bucket] = index + 1u;
}

static void texture_cache_unlink(u32 index)
{
    u32* link = &g.texture_buckets[g.textures[index].hash_bucket];
    while (*link && *link != index + 1u)
        link = &g.textures[*link - 1u].hash_next;
    if (*link) *link = g.textures[index].hash_next;
}

/* BEGIN RSX_TEXTURE_DIAGNOSTIC_DEFERRED */
#define LD_TEXTURE_DIAG_CAP 256u
typedef enum {
    LD_TEXTURE_DIAG_CACHE_FULL = 1,
    LD_TEXTURE_DIAG_DECODE_FAILURE = 2,
    LD_TEXTURE_DIAG_REFRESH = 3
} ld_texture_diag_kind;
typedef struct {
    u64 count, evictions;
    u32 kind, frame, slot, capacity;
    u32 location, offset, format, width, height, pitch;
} ld_texture_diag_event;
typedef struct {
    ld_texture_diag_event events[LD_TEXTURE_DIAG_CAP];
    u64 records, overwritten;
    u32 next, retained, dumped;
} ld_texture_diag_ring;
static ld_texture_diag_ring g_ld_texture_diag;
static u32 g_ld_texture_refresh_count;

/* One renderer/cache owner writes this fixed ring. No allocation, formatting,
 * clock query, or I/O occurs here; records correspond to messages that the
 * old throttled diagnostics would have printed. */
static void ld_texture_diag_record(ld_texture_diag_kind kind, u64 count,
    const rsx_dsp_texture* texture, u32 slot, u32 capacity, u64 evictions)
{
    ld_texture_diag_event* event = &g_ld_texture_diag.events[g_ld_texture_diag.next];
    memset(event, 0, sizeof(*event));
    event->kind = (u32)kind;
    event->count = count;
    event->evictions = evictions;
    event->frame = g_ld_frames;
    event->slot = slot;
    event->capacity = capacity;
    if (texture) {
        event->location = texture->location;
        event->offset = texture->offset;
        event->format = texture->format;
        event->width = texture->width;
        event->height = texture->height;
        event->pitch = texture->pitch;
    }
    g_ld_texture_diag.next = (g_ld_texture_diag.next + 1u) % LD_TEXTURE_DIAG_CAP;
    if (g_ld_texture_diag.retained < LD_TEXTURE_DIAG_CAP)
        ++g_ld_texture_diag.retained;
    else
        ++g_ld_texture_diag.overwritten;
    ++g_ld_texture_diag.records;
}

static void ld_texture_diag_dump(void)
{
    if (g_ld_texture_diag.dumped) return;
    g_ld_texture_diag.dumped = 1;
    fprintf(stderr,
        "[texture-diagnostic-summary] full=%llu decode_failures=%llu refreshes=%llu "
        "records=%llu retained=%u overwritten=%llu capacity=%u\n",
        (unsigned long long)g_ld_texture_cache_full,
        (unsigned long long)g_ld_texture_decode_fail,
        (unsigned long long)g_ld_texture_refresh_count,
        (unsigned long long)g_ld_texture_diag.records,
        g_ld_texture_diag.retained,
        (unsigned long long)g_ld_texture_diag.overwritten,
        LD_TEXTURE_DIAG_CAP);
    const u32 first = (g_ld_texture_diag.next + LD_TEXTURE_DIAG_CAP -
        g_ld_texture_diag.retained) % LD_TEXTURE_DIAG_CAP;
    for (u32 i = 0; i < g_ld_texture_diag.retained; ++i) {
        const ld_texture_diag_event* event =
            &g_ld_texture_diag.events[(first + i) % LD_TEXTURE_DIAG_CAP];
        switch ((ld_texture_diag_kind)event->kind) {
        case LD_TEXTURE_DIAG_CACHE_FULL:
            fprintf(stderr,
                "[texture-cache] FULL cap=%u lru-evictions=%llu n=%llu frame=%u "
                "src=%u:0x%08X fmt=0x%02X %ux%u pitch=%u slot=%u\n",
                event->capacity, (unsigned long long)event->evictions,
                (unsigned long long)event->count, event->frame,
                event->location, event->offset, event->format, event->width,
                event->height, event->pitch, event->slot);
            break;
        case LD_TEXTURE_DIAG_DECODE_FAILURE:
            fprintf(stderr,
                "[texture-cache] decode failed n=%llu src=%u:0x%08X "
                "fmt=0x%02X %ux%u pitch=%u frame=%u slot=%u\n",
                (unsigned long long)event->count, event->location, event->offset,
                event->format, event->width, event->height, event->pitch,
                event->frame, event->slot);
            break;
        case LD_TEXTURE_DIAG_REFRESH:
            fprintf(stderr,
                "[tex-refresh] n=%llu frame=%u unit-src=%u:0x%08X "
                "fmt=0x%02X %ux%u pitch=%u slot=%u\n",
                (unsigned long long)event->count, event->frame, event->location,
                event->offset, event->format, event->width, event->height,
                event->pitch, event->slot);
            break;
        default:
            break;
        }
    }
    fflush(stderr);
}
/* END RSX_TEXTURE_DIAGNOSTIC_DEFERRED */

#if defined(YZ_PERF_PROFILE)
/* Record descriptor identities only on misses. Bounded storage and shutdown
 * output avoid disk traffic in the render loop. The content hash is already
 * computed by the cache; this trace performs no additional guest reads. */
static void texture_profile_miss(u32 slot, int evicted,
    const texcache_t* replacement, u64 previous_use)
{
    rsx_profile_buffer* csv = &g_ld_texture_misses_csv;
    static int initialized;
    if (!initialized) {
        initialized = 1;
        const char* output = getenv("RSX_PROFILE_CSV");
        if (output && *output) {
            char path[4096];
            const int n = snprintf(path, sizeof path, "%s.texture-misses.csv", output);
            if (n > 0 && n < sizeof path && !rsx_profile_buffer_init(csv, path,
                "event,frame,qpc,use_serial,slot,evicted,previous_use_serial,location,offset,format,width,height,pitch,remap,cubemap,mipmaps,dimension,content_hash,decoded\n",
                65536, 320))
                fprintf(stderr, "[profile-buffer] texture-misses allocation failed\n");
        }
    }
    if (!csv->rows) return;
    const texcache_t* e = replacement;
    rsx_profile_buffer_printf(csv,
        "%llu,%u,%lld,%llu,%u,%u,%llu,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%llu,%u\n",
        (unsigned long long)csv->recorded, g_ld_frames, ld_profile_qpc(),
        (unsigned long long)e->last_use_serial, slot, (unsigned)evicted,
        (unsigned long long)previous_use, e->location, e->offset, e->format,
        e->width, e->height, e->pitch, e->remap, e->cubemap, e->mipmaps,
        e->dimension, (unsigned long long)e->content_hash, e->tex != NULL);
}
#endif

/* Decode a guest texture descriptor into a cached SRV slot.  Unlike the old
 * descriptor-only cache, re-hash the source once per frame and refresh the
 * D3D resource when the game rewrites the same guest address. */
static u32 texture_srv_slot_scoped(const rsx_dsp_texture* t,
    ld_slow_draw_scope* slow_scope, ld_slow_texture_detail* slow_detail)
{
    const u32 remap = t->remap & 0xFFFF;
    if (slow_detail) {
        slow_detail->source_span = texture_source_span(t);
        slow_detail->mipmaps = t->mipmaps;
        slow_detail->hash_kind = texture_hash_algorithm_kind();
    }
    static int refresh_enabled = -1;
    if (refresh_enabled < 0)
        refresh_enabled = getenv("RSX_NO_TEX_REFRESH") ? 0 : 1;

    u64 phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
    const u32 bucket = texture_cache_bucket(t);
    const u64 override_revision=texture_override_revision(t);
    const u32 i = texture_cache_find(t, bucket);
    ld_slow_texture_phase_end(slow_scope, slow_detail,
        slow_detail ? &slow_detail->lookup_ticks : NULL, phase_begin);
    if (i != UINT32_MAX) {
        texcache_t* entry = &g.textures[i];
        /* Failed decodes need a cache identity too. Retry at most once per
         * frame so transient unmapped data can recover, without a full LRU
         * scan and decode attempt at every binding of an unsupported format. */
        if (!entry->tex && entry->last_hash_frame != g_ld_frames) {
            if (slow_detail) slow_detail->outcome = LD_SLOW_TEXTURE_RETRY;
            if (slow_detail) slow_detail->decode_attempted = 1;
            entry->last_hash_frame=g_ld_frames;
            phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
            entry->tex=decode_guest_texture_profiled(
                t, remap, &entry->override_rgba, LD_TEXTURE_DECODE_RETRY,
                slow_detail);
            ld_slow_texture_phase_end(slow_scope, slow_detail,
                slow_detail ? &slow_detail->decode_ticks : NULL, phase_begin);
            if (slow_detail) slow_detail->decode_succeeded = entry->tex != NULL;
            if (entry->tex) {
                entry->override_revision=override_revision;
                int readable=0;
                phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
                entry->content_hash=texture_content_hash_scoped(t,&readable,slow_detail);
                ld_slow_texture_phase_end(slow_scope, slow_detail,
                    slow_detail ? &slow_detail->hash_ticks : NULL, phase_begin);
                entry->content_hash_kind=texture_hash_kind();
                phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
                write_texture_srv(i,entry);
                ld_slow_texture_phase_end(slow_scope, slow_detail,
                    slow_detail ? &slow_detail->srv_ticks : NULL, phase_begin);
            } else ++g_ld_texture_decode_fail;
        }
        if (slow_detail && slow_detail->outcome == LD_SLOW_TEXTURE_UNCLASSIFIED)
            slow_detail->outcome = entry->tex ? LD_SLOW_TEXTURE_HIT : LD_SLOW_TEXTURE_NEGATIVE_HIT;
        const int override_changed=entry->override_revision!=override_revision;
        if ((refresh_enabled || override_changed) && entry->tex &&
            (entry->last_hash_frame != g_ld_frames || override_changed)) {
            u64 watch_stamp = 0;
            u32 watch_bytes = 0;
            phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
            int watch_valid = texture_watch_stamp(t,&watch_stamp,&watch_bytes);
            ld_slow_texture_phase_end(slow_scope, slow_detail,
                slow_detail ? &slow_detail->watch_ticks : NULL, phase_begin);
            int skip = !override_changed && watch_valid && entry->write_watch_valid &&
                entry->write_watch_stamp == watch_stamp &&
                entry->content_hash_kind == texture_hash_kind();
            static int validate = -1;
            if (validate < 0) {
                const char* option = getenv("RSX_TEXTURE_WRITE_WATCH_VALIDATE");
                validate = option && *option == '1';
            }
            if (slow_detail) {
                const int entry_valid = entry->write_watch_valid != 0;
                const int stamp_match = entry->write_watch_stamp == watch_stamp;
                const int hash_kind_match =
                    entry->content_hash_kind == texture_hash_kind();
                slow_detail->skip_evaluated = 1;
                slow_detail->skip_override_changed = override_changed != 0;
                slow_detail->skip_watch_valid = watch_valid != 0;
                slow_detail->skip_entry_valid = entry_valid;
                slow_detail->skip_stamp_match = stamp_match;
                slow_detail->skip_hash_kind_match = hash_kind_match;
                slow_detail->skip_validation = validate != 0;
                slow_detail->skip_rejection_mask =
                    (override_changed ? 1u : 0u) |
                    (!watch_valid ? 2u : 0u) |
                    (!entry_valid ? 4u : 0u) |
                    (!stamp_match ? 8u : 0u) |
                    (!hash_kind_match ? 16u : 0u);
            }
            int readable = skip && !validate;
            phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
            const u64 hash = readable ? entry->content_hash :
                texture_content_hash_scoped(t, &readable, slow_detail);
            ld_slow_texture_phase_end(slow_scope, slow_detail,
                slow_detail ? &slow_detail->hash_ticks : NULL, phase_begin);
            if (skip && validate) {
                ++g_texture_watch_audits;
                u64 after = 0;
                phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
                const int stable = texture_watch_stamp(t,&after,NULL) && after == watch_stamp;
                ld_slow_texture_phase_end(slow_scope, slow_detail,
                    slow_detail ? &slow_detail->watch_ticks : NULL, phase_begin);
                if (!stable) {
                    ++g_texture_watch_races;
                    watch_valid = 0;
                    skip = 0;
                } else if (!readable || hash != entry->content_hash) {
                    ++g_texture_watch_failures;
                    g_texture_watch.healthy = 0;
                    watch_valid = 0; skip = 0;
                    phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
                    fprintf(stderr,"[texture-write-watch] unchanged-stamp hash mismatch; disabling reuse\n");
                    ld_slow_texture_phase_end(slow_scope, slow_detail,
                        slow_detail ? &slow_detail->log_ticks : NULL, phase_begin);
                }
            }
            if (skip) {
                if (slow_detail) slow_detail->watch_skipped = 1;
                ++g_texture_watch_skips;
                g_texture_watch_skip_bytes += watch_bytes;
            }
            /* A failed decode must not stamp old GPU contents as current. */
            entry->write_watch_valid = 0;
            phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
            const int hash_changed = texture_cached_content_changed_scoped(
                entry,t,hash,&readable,slow_detail);
            ld_slow_texture_phase_end(slow_scope, slow_detail,
                slow_detail ? &slow_detail->hash_ticks : NULL, phase_begin);
            /* LD_TEX_RACE=1: hash the SAME source twice, back to back. The two
             * reads are microseconds apart, so they can only disagree if a
             * guest thread is writing this texture right now -- i.e. we are
             * decoding a half-written image. Pure observation; it changes
             * nothing. Counts per source so one torn texture is attributable. */
            { static int race = -1;
              if (race < 0) race = getenv("LD_TEX_RACE") ? 1 : 0;
              if (race && readable) {
                  int r2 = 0;
                  phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
                  const u64 again = texture_content_hash_scoped(t, &r2, slow_detail);
                  ld_slow_texture_phase_end(slow_scope, slow_detail,
                      slow_detail ? &slow_detail->hash_ticks : NULL, phase_begin);
                  static unsigned long long checks = 0, torn = 0;
                  checks++;
                  if (r2 && again != hash) torn++;
                  if ((checks % 256) == 0) {
                      phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
                      fprintf(stderr,
                              "[tex-race] src=%u:0x%08X %ux%u  torn %llu/%llu reads"
                              " (%.1f%%)\n",
                              t->location, t->offset, t->width, t->height,
                              (unsigned long long)torn,
                              (unsigned long long)checks,
                              100.0 * (double)torn / (double)checks);
                      ld_slow_texture_phase_end(slow_scope, slow_detail,
                          slow_detail ? &slow_detail->log_ticks : NULL, phase_begin);
                  }
              } }
            /* LD_FBDBG=1: account for the PS1 framebuffer specifically
             * (location 1, offset 0x400000, the 1024x512 fmt 0xE2 texture the
             * PS3 side composites). Its guest memory demonstrably fills up --
             * PS1 VRAM goes from 0 to 75,527 non-zero words -- yet
             * [tex-refresh] fires only 6 times in 90 seconds. Three different
             * things produce that, and they need different fixes: the texture
             * is rarely BOUND, the span is unreadable so `readable` is 0, or
             * the hash genuinely does not change. Count all three. */
            { static int fbd = -1;
              if (fbd < 0) fbd = getenv("LD_FBDBG") ? 1 : 0;
              if (fbd && t->location == 1u && t->offset == 0x400000u) {
                  static unsigned long long checks = 0, unread = 0, changed = 0;
                  checks++;
                  if (!readable) unread++;
                  if (hash_changed) changed++;
                  if ((checks % 64) == 0 || checks < 4) {
                      phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
                      fprintf(stderr, "[fbdbg] ps1fb checks=%llu unreadable=%llu"
                                      " changed=%llu span=%u %ux%u pitch=%u\n",
                              checks, unread, changed,
                              texture_source_span(t), t->width, t->height,
                              t->pitch);
                      ld_slow_texture_phase_end(slow_scope, slow_detail,
                          slow_detail ? &slow_detail->log_ticks : NULL, phase_begin);
                  }
              } }
            entry->last_hash_frame = g_ld_frames;
            if (hash_changed || override_changed) {
                int override_rgba=0;
                if (slow_detail) slow_detail->outcome = LD_SLOW_TEXTURE_REFRESH;
                if (slow_detail) slow_detail->decode_attempted = 1;
                phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
                ID3D12Resource* replacement =
                    decode_guest_texture_profiled(
                        t, remap, &override_rgba, LD_TEXTURE_DECODE_REFRESH,
                        slow_detail);
                ld_slow_texture_phase_end(slow_scope, slow_detail,
                    slow_detail ? &slow_detail->decode_ticks : NULL, phase_begin);
                if (slow_detail) slow_detail->decode_succeeded = replacement != NULL;
                if (replacement) {
                    ID3D12Resource* old = entry->tex;
                    entry->tex = replacement;
                    entry->override_rgba=override_rgba;
                    entry->override_revision=override_revision;
                    entry->content_hash = hash;
                    entry->content_hash_kind = texture_hash_kind();
                    phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
                    write_texture_srv(i, entry);
                    ld_slow_texture_phase_end(slow_scope, slow_detail,
                        slow_detail ? &slow_detail->srv_ticks : NULL, phase_begin);
                    phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
                    retire_texture(old);
                    ld_slow_texture_phase_end(slow_scope, slow_detail,
                        slow_detail ? &slow_detail->retire_ticks : NULL, phase_begin);
                    if (!g.ready) return SRV_WHITE;
                    ++g_ld_texture_refresh_count;
                    if (g_ld_texture_refresh_count <= 64 ||
                        (g_ld_texture_refresh_count & 255) == 0)
                        ld_texture_diag_record(LD_TEXTURE_DIAG_REFRESH,
                            g_ld_texture_refresh_count, t, i, 0, 0);
                }
            }
            if (readable && entry->content_hash == hash &&
                entry->override_revision == override_revision && g_texture_watch.healthy) {
                entry->write_watch_valid = watch_valid;
                entry->write_watch_stamp = watch_stamp;
            }
        }
        entry->last_use_serial = ++g_ld_texture_use_serial;
        return entry->tex ? SRV_TEXTURE_BASE + i : SRV_WHITE;
    }

    u32 index;
    ID3D12Resource* evicted = NULL;
    const int cache_was_full = g.n_textures >= MAX_TEXTURES;
    if (!cache_was_full) {
        index = g.n_textures++;
    } else {
        /*
         * A full boot plus a010 binds far more than 128 distinct guest
         * texture descriptors. Returning SRV_WHITE after the fixed cache
         * filled made the recovered orphanage render as flat green/black
         * geometry. Reuse the least-recently-used descriptor while keeping
         * its resource alive until the open command list reaches a fence.
         * The shader-visible draw table already contains a descriptor copy,
         * so rewriting this CPU cache slot cannot alter earlier draws.
         */
        g_ld_texture_cache_full++;
        index = 0;
        for (u32 i = 1; i < g.n_textures; i++)
            if (g.textures[i].last_use_serial <
                g.textures[index].last_use_serial)
                index = i;
        evicted = g.textures[index].tex;
        if (g_ld_texture_cache_full <= 16 ||
            (g_ld_texture_cache_full & (g_ld_texture_cache_full - 1)) == 0)
            ld_texture_diag_record(LD_TEXTURE_DIAG_CACHE_FULL,
                g_ld_texture_cache_full, t, index, MAX_TEXTURES,
                g_ld_texture_cache_evictions);
    }

    texcache_t replacement;
    memset(&replacement, 0, sizeof(replacement));
    replacement.location = t->location;
    replacement.offset = t->offset;
    replacement.format = t->format;
    replacement.width = t->width;
    replacement.height = t->height;
    replacement.pitch = t->pitch;
    replacement.remap = remap;
    replacement.cubemap = t->cubemap;
    replacement.mipmaps = t->mipmaps;
    replacement.dimension = t->dimension;
    replacement.last_hash_frame = g_ld_frames;
    replacement.last_use_serial = ++g_ld_texture_use_serial;
    {
        int readable = 0;
        phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
        replacement.content_hash = texture_content_hash_scoped(t, &readable, slow_detail);
        ld_slow_texture_phase_end(slow_scope, slow_detail,
            slow_detail ? &slow_detail->hash_ticks : NULL, phase_begin);
        replacement.content_hash_kind = texture_hash_kind();
    }
    if (slow_detail) {
        slow_detail->outcome = LD_SLOW_TEXTURE_MISS;
        slow_detail->cache_full = cache_was_full;
        slow_detail->decode_attempted = 1;
    }
    phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
    replacement.tex = decode_guest_texture_profiled(
        t, remap, &replacement.override_rgba, LD_TEXTURE_DECODE_MISS,
        slow_detail);
    ld_slow_texture_phase_end(slow_scope, slow_detail,
        slow_detail ? &slow_detail->decode_ticks : NULL, phase_begin);
    if (slow_detail) slow_detail->decode_succeeded = replacement.tex != NULL;
    replacement.override_revision=override_revision;
    /* Commit negative entries even when full. Previously this branch kept the
     * old LRU entry on failure, so the same descriptor missed forever. */
    texcache_t* entry = &g.textures[index];
#if defined(YZ_PERF_PROFILE)
    texture_profile_miss(index, cache_was_full, &replacement,
        cache_was_full ? entry->last_use_serial : 0);
#endif
    if (cache_was_full) {
        texture_cache_unlink(index);
        ++g_ld_texture_cache_evictions;
    }
    if (evicted) {
        phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
        retire_texture(evicted);
        ld_slow_texture_phase_end(slow_scope, slow_detail,
            slow_detail ? &slow_detail->retire_ticks : NULL, phase_begin);
        if (!g.ready) return SRV_WHITE;
    }
    *entry = replacement;
    texture_cache_link(index, bucket);
    if (replacement.tex) {
        phase_begin = ld_slow_texture_phase_begin(slow_scope, slow_detail);
        write_texture_srv(index, entry);
        ld_slow_texture_phase_end(slow_scope, slow_detail,
            slow_detail ? &slow_detail->srv_ticks : NULL, phase_begin);
    } else {
        g_ld_texture_decode_fail++;
        if (g_ld_texture_decode_fail <= 16 ||
            (g_ld_texture_decode_fail & (g_ld_texture_decode_fail - 1)) == 0)
            ld_texture_diag_record(LD_TEXTURE_DIAG_DECODE_FAILURE,
                g_ld_texture_decode_fail, t, index, 0, 0);
    }
    return replacement.tex ? SRV_TEXTURE_BASE + index : SRV_WHITE;
}

static u32 texture_srv_slot(const rsx_dsp_texture* t)
{
    return texture_srv_slot_scoped(t, NULL, NULL);
}

typedef struct {
    DXGI_FORMAT dxgi;
    u32 bytes_per_texel;
    u32 component_bytes;
} vertex_texture_format_t;

static int vertex_texture_format(
    const rsx_dsp_vertex_texture* vt, vertex_texture_format_t* out)
{
    if (!vt || vt->dimension != 2 || vt->cubemap)
        return 0;
    vertex_texture_format_t format = {DXGI_FORMAT_UNKNOWN, 0, 0};
    switch (vt->format & TEX_FMT_BASE_MASK) {
    case RSX_TEX_FMT_W16Z16Y16X16_FLOAT:
        format.dxgi = DXGI_FORMAT_R16G16B16A16_FLOAT;
        format.bytes_per_texel = 8;
        format.component_bytes = 2;
        break;
    case RSX_TEX_FMT_W32Z32Y32X32_FLOAT:
        format.dxgi = DXGI_FORMAT_R32G32B32A32_FLOAT;
        format.bytes_per_texel = 16;
        format.component_bytes = 4;
        break;
    case RSX_TEX_FMT_X32_FLOAT:
        format.dxgi = DXGI_FORMAT_R32_FLOAT;
        format.bytes_per_texel = 4;
        format.component_bytes = 4;
        break;
    case RSX_TEX_FMT_Y16X16_FLOAT:
        format.dxgi = DXGI_FORMAT_R16G16_FLOAT;
        format.bytes_per_texel = 4;
        format.component_bytes = 2;
        break;
    default:
        return 0;
    }
    if (out)
        *out = format;
    return 1;
}

static int vertex_texture_trace_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0)
        enabled = getenv("RSX_VTEX_TRACE") ? 1 : 0;
    return enabled;
}

static u32 vertex_texture_mask(void)
{
    u32 mask = 0;
    for (u32 u = 0; u < RSX_DSP_NUM_VERTEX_TEXTURES; u++) {
        rsx_dsp_vertex_texture vt;
        rsx_dsp_get_vertex_texture(&g.rsx, u, &vt);
        if (!vt.enabled) continue;
        g_ld_vtex_enabled++;
        if (vertex_texture_format(&vt, NULL)) {
            mask |= 1u << u;
        } else {
            g_ld_vtex_unsupported++;
            static u32 warned = 0;
            if (warned++ < 16 && vertex_texture_trace_enabled())
                fprintf(stderr,
                        "[vtex] enabled but unsupported unit=%u off=0x%08X "
                        "fmt=0x%02X dim=%u cube=%u %ux%u pitch=%u ctl=0x%08X\n",
                        u, vt.offset, vt.format, vt.dimension, vt.cubemap,
                        vt.width, vt.height, vt.pitch, vt.control0);
        }
    }
    return mask;
}

static u64 vertex_texture_hash(const rsx_dsp_vertex_texture* vt,
                               const u8** out_src, u32* out_pitch)
{
    vertex_texture_format_t format;
    if (!vertex_texture_format(vt, &format) || !vt->width || !vt->height ||
        vt->width > 4096 || vt->height > 4096)
        return 0;
    const u64 row_bytes64 = (u64)vt->width * format.bytes_per_texel;
    const u64 pitch64 = vt->pitch ? vt->pitch : row_bytes64;
    const u64 span64 = pitch64 * vt->height;
    if (row_bytes64 > UINT32_MAX || pitch64 < row_bytes64 ||
        pitch64 > UINT32_MAX || span64 > UINT32_MAX)
        return 0;
    const u32 pitch = (u32)pitch64;
    const u32 span = (u32)span64;
    const u8* src = span ? guest_ptr(vt->location, vt->offset, span) : NULL;
    if (out_src) *out_src = src;
    if (out_pitch) *out_pitch = pitch;
    return src ? fnv1a(src, span, 1469598103934665603ull) : 0;
}

static ID3D12Resource* decode_vertex_texture(
    const rsx_dsp_vertex_texture* vt, u64* out_hash)
{
    vertex_texture_format_t format;
    if (!vertex_texture_format(vt, &format) || !vt->width || !vt->height ||
        vt->width > 4096 || vt->height > 4096)
        return NULL;
    const u8* src = NULL;
    u32 pitch = 0;
    const u64 hash = vertex_texture_hash(vt, &src, &pitch);
    if (!src) return NULL;
    const u32 row_bytes = vt->width * format.bytes_per_texel;
    if (pitch < row_bytes)
        return NULL;
    u8* staging = (u8*)malloc((size_t)row_bytes * vt->height);
    if (!staging) return NULL;
    for (u32 y = 0; y < vt->height; y++) {
        const u8* srow = src + (size_t)y * pitch;
        u8* drow = staging + (size_t)y * row_bytes;
        const u32 components = row_bytes / format.component_bytes;
        for (u32 c = 0; c < components; c++) {
            const u8* source =
                srow + (size_t)c * format.component_bytes;
            u8* destination =
                drow + (size_t)c * format.component_bytes;
            for (u32 byte = 0; byte < format.component_bytes; byte++)
                destination[byte] =
                    source[format.component_bytes - 1u - byte];
        }
    }
    tex_level_t level = {
        vt->width, vt->height, staging, row_bytes, vt->height
    };
    ID3D12Resource* tex = create_texture_mipped(format.dxgi, &level, 1);
    free(staging);
    if (tex) {
        D3D12_RESOURCE_BARRIER b = {0};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = tex;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
        if (out_hash) *out_hash = hash;
    }
    return tex;
}

static void write_vertex_texture_srv(u32 index, ID3D12Resource* tex)
{
    rsx_dsp_vertex_texture descriptor = {0};
    vertex_texture_format_t format;
    if (index >= g.n_vtex)
        return;
    descriptor.format = g.vtex[index].format;
    descriptor.dimension = 2;
    if (!vertex_texture_format(&descriptor, &format))
        return;
    D3D12_SHADER_RESOURCE_VIEW_DESC sd = {0};
    sd.Format = format.dxgi;
    sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sd.Texture2D.MipLevels = 1;
    g.dev->lpVtbl->CreateShaderResourceView(
        g.dev, tex, &sd, srv_cpu(SRV_VTEX_BASE + index));
}

static u32 vertex_texture_srv_slot(const rsx_dsp_vertex_texture* vt)
{
    for (u32 i = 0; i < g.n_vtex; i++) {
        vtexcache_t* e = &g.vtex[i];
        if (e->location != vt->location || e->offset != vt->offset ||
            e->format != vt->format || e->width != vt->width ||
            e->height != vt->height || e->pitch != vt->pitch)
            continue;
        if (e->tex && e->last_hash_frame != g_ld_frames) {
            const u64 hash = vertex_texture_hash(vt, NULL, NULL);
            e->last_hash_frame = g_ld_frames;
            if (hash && hash != e->content_hash) {
                u64 replacement_hash = 0;
                ID3D12Resource* replacement =
                    decode_vertex_texture(vt, &replacement_hash);
                if (replacement) {
                    ID3D12Resource* old = e->tex;
                    e->tex = replacement;
                    e->content_hash = replacement_hash;
                    write_vertex_texture_srv(i, e->tex);
                    retire_texture(old);
                    if (!g.ready) return SRV_WHITE;
                    g_ld_vtex_refreshes++;
                }
            }
        }
        return e->tex ? SRV_VTEX_BASE + i : SRV_WHITE;
    }
    if (g.n_vtex >= MAX_VTEX) return SRV_WHITE;
    const u32 index = g.n_vtex++;
    vtexcache_t* e = &g.vtex[index];
    memset(e, 0, sizeof(*e));
    e->location = vt->location;
    e->offset = vt->offset;
    e->format = vt->format;
    e->width = vt->width;
    e->height = vt->height;
    e->pitch = vt->pitch;
    e->last_hash_frame = g_ld_frames;
    e->tex = decode_vertex_texture(vt, &e->content_hash);
    if (e->tex) {
        write_vertex_texture_srv(index, e->tex);
        g_ld_vtex_uploads++;
        if (vertex_texture_trace_enabled())
            fprintf(stderr,
                    "[vtex] upload unit-data %u:0x%08X fmt=0x%02X %ux%u pitch=%u\n",
                    vt->location, vt->offset, vt->format,
                    vt->width, vt->height, vt->pitch);
    }
    return e->tex ? SRV_VTEX_BASE + index : SRV_WHITE;
}

/* ---------------------------------------------------------------------------
 * surfaces (color RTs keyed by location/offset), rendered into then presented
 * -----------------------------------------------------------------------*/
/* fp constants are stored as raw bits; the shader reads them as floats. */
static float ld_c2f(u32 bits) { float f; memcpy(&f, &bits, sizeof f); return f; }

static u32 surface_get(u32 location, u32 offset, u32 want_w, u32 want_h,
                       DXGI_FORMAT want_fmt)
{
    if (!want_w) want_w = g.width;
    if (!want_h) want_h = g.height;
    u32 host_w, host_h;
    rsx_render_surface_extent(&g_ld_resolution, want_w, want_h, &host_w, &host_h);
    /* Key on the DIMENSIONS as well as location/offset.
     *
     * Keying on location/offset alone meant a redeclaration of the same offset
     * at a different size STOLE the slot and recreated the D3D12 resource,
     * throwing the old contents away. ps1_netemu renders two passes at two
     * sizes -- the PS1 composite at 720x512 and the PS3 output at 1280x720 --
     * and it alternates between them, so that path fired 9,573 times in a
     * 90-second run:
     *
     *     [surfsz] live surface 0x0 redeclared 720x512 -> 1280x720 (content dropped)
     *     [surfsz] live surface 0x1401C00 redeclared 1280x720 -> 720x512 (content dropped)
     *
     * Every frame of both passes was being destroyed by the other. Giving each
     * (offset, size) its own surface lets both keep their contents.
     *
     * ponytail: two surfaces over the same guest memory do not alias, so a pass
     * that renders at one size and samples at the other will not see the
     * other's pixels. That is strictly better than the old behaviour, which saw
     * NOBODY's pixels, and it is the smaller change. If a title ever needs true
     * aliasing, the fix is one surface plus a copy on redeclare -- not going
     * back to destroying content. */
    u32 slot = MAX_SURFACES;
    for (u32 i = 0; i < g.n_surfaces; i++)
        if (g.surfaces[i].location == location && g.surfaces[i].offset == offset &&
            g.surfaces[i].guest_w == want_w && g.surfaces[i].guest_h == want_h &&
            g.surfaces[i].fmt == want_fmt)
            return i;
    /* Never destroy a usable render target because a malformed live command
     * briefly decoded a guest pointer as clip dimensions.  The known-good
     * orphanage stream never exceeds 1280x1024; D3D12 rejects the observed
     * 1280x16452 declaration and the old path then dereferenced a null
     * resource.  Preserve the prior surface so diagnostics can capture the
     * actual world pass while the bad command link is isolated. */
    if (want_w > 8192u || want_h > 8192u ||
        host_w > 16384u || host_h > 16384u) {
        static u32 invalid_surface_logs = 0;
        if (invalid_surface_logs++ < 32u)
            fprintf(stderr,
                    "[surface-guard] rejected implausible surface 0x%X "
                    "%ux%u; preserving slot=%s\n",
                    offset, want_w, want_h,
                    slot < MAX_SURFACES ? "existing" : "none");
        return slot < MAX_SURFACES ? slot : LD_INVALID_SURFACE;
    }
    if (g.n_surfaces >= MAX_SURFACES) {
        /* Out of slots is now the only way a surface can be lost, so say so
         * once rather than silently returning an invalid handle. */
        static u32 full_logs = 0;
        if (full_logs++ < 8)
            fprintf(stderr, "[surfsz] surface table full (%u); dropping "
                            "%u:0x%X %ux%u\n",
                    (unsigned)MAX_SURFACES, location, offset, want_w, want_h);
        return LD_INVALID_SURFACE;
    }
    slot = g.n_surfaces;
    { static u32 new_logs = 0;
      if (new_logs++ < 24)
          fprintf(stderr, "[surfsz] new live surface %u:0x%X %ux%u (slot %u)\n",
                  location, offset, want_w, want_h, slot); }
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {0};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = host_w; rd.Height = host_h; rd.DepthOrArraySize = 1;
    rd.MipLevels = 1; rd.Format = want_fmt; rd.SampleDesc.Count = 1;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE cv = {0}; cv.Format = rd.Format;
    surface_t* s = &g.surfaces[slot];
    ID3D12Resource* replacement = NULL;
    const HRESULT create_hr = g.dev->lpVtbl->CreateCommittedResource(
        g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
        D3D12_RESOURCE_STATE_RENDER_TARGET, &cv,
        &IID_ID3D12Resource, (void**)&replacement);
    if (FAILED(create_hr)) {
        static u32 surface_fail_logs = 0;
        if (surface_fail_logs++ < 32) {
            const HRESULT removed = g.dev->lpVtbl->GetDeviceRemovedReason(g.dev);
            fprintf(stderr,
                    "[surface-fail] color %u:0x%X %ux%u hr=0x%08lX "
                    "removed=0x%08lX slot=%u count=%u\n",
                    location, offset, want_w, want_h,
                    (unsigned long)create_hr, (unsigned long)removed,
                    slot, g.n_surfaces);
        }
        /* A resize failure must not poison an existing usable slot. */
        return slot < g.n_surfaces && s->tex ? slot : LD_INVALID_SURFACE;
    }
    /* Draws already recorded in the open command list can still reference
     * the old render target.  Release it only after ld_flush fences that list,
     * just like dynamic texture and zeta replacements. */
    if (s->tex)
        retire_texture(s->tex);
    if (!g.ready) return LD_INVALID_SURFACE;
    if (s->fb_tex) {                 /* sized for the old resource */
        retire_texture(s->fb_tex);
        if (!g.ready) return LD_INVALID_SURFACE;
        s->fb_tex = NULL;
    }
    s->tex = replacement;
    s->location = location; s->offset = offset;
    s->guest_w = want_w; s->guest_h = want_h;
    s->w = host_w; s->h = host_h;
    fprintf(stderr, "[render-resolution] surface %u guest=%ux%u host=%ux%u\n",
        slot, want_w, want_h, s->w, s->h);
    s->fmt = want_fmt;
#if !defined(YZ_PERF_CLEAN)
    s->resource_serial = ++g_ld_surface_resource_serial;
#endif
    ld_surface_note_write(slot, LD_SURFACE_WRITE_CREATE);
    /* RTVs for surfaces live above the swap-chain backbuffer RTVs */
    g.dev->lpVtbl->CreateRenderTargetView(g.dev, s->tex,
        NULL, rtv_handle(LD_SWAP_BUFFERS + slot));
    srv_write(SRV_SURFACE_BASE + slot, s->tex);
    if (slot == g.n_surfaces) g.n_surfaces++;
    return slot;
}

/* A draw that samples its own render target. RSX reads and writes the same
 * surface in one pass (GH3's post pass reads the scene at 0x200000 while
 * drawing into 0x200000); D3D12 cannot, and the lookup used to fall back to
 * guest VRAM -- empty, so the pass painted the scene black. Snapshot the
 * target into a per-surface copy and sample that. Returns the SRV slot, or
 * SRV_WHITE if the copy cannot be made. */
static u32 surface_feedback_srv(u32 slot)
{
    surface_t* s = &g.surfaces[slot];
    if (!s->tex) return SRV_WHITE;
    D3D12_RESOURCE_BARRIER b[2] = {0};
    for (int k = 0; k < 2; k++) {
        b[k].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b[k].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    }
    int fresh = 0;
    if (!s->fb_tex) {
        D3D12_RESOURCE_DESC rd;
        s->tex->lpVtbl->GetDesc(s->tex, &rd);
        rd.Flags = D3D12_RESOURCE_FLAG_NONE;
        D3D12_HEAP_PROPERTIES hp = {0};
        hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        if (FAILED(g.dev->lpVtbl->CreateCommittedResource(
                g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
                D3D12_RESOURCE_STATE_COPY_DEST, NULL,
                &IID_ID3D12Resource, (void**)&s->fb_tex))) {
            s->fb_tex = NULL;
            return SRV_WHITE;
        }
        srv_write(SRV_FEEDBACK_BASE + slot, s->fb_tex);
        fresh = 1;
    }
    b[0].Transition.pResource = s->tex;
    b[0].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b[1].Transition.pResource = s->fb_tex;
    b[1].Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    g.list->lpVtbl->ResourceBarrier(g.list, fresh ? 1 : 2, b);
    g.list->lpVtbl->CopyResource(g.list, s->fb_tex, s->tex);
    b[0].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    b[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    g.list->lpVtbl->ResourceBarrier(g.list, 2, b);
    return SRV_FEEDBACK_BASE + slot;
}

/* Find the live surface whose guest rows (at `pitch`) contain byte `abs`, with
 * room for a w x h rect there. Returns the slot and the rect's origin. */
static int surface_containing(u32 location, u32 abs, u32 pitch, u32 w, u32 h,
                              u32* ox, u32* oy)
{
    for (u32 i = 0; i < g.n_surfaces; i++) {
        const surface_t* s = &g.surfaces[i];
        if (!s->tex || s->location != location || abs < s->offset) continue;
        const u32 d = abs - s->offset, y = d / pitch, x = (d % pitch) / 4u;
        if (x + w <= s->guest_w && y + h <= s->guest_h) { *ox = x; *oy = y; return (int)i; }
    }
    return -1;
}

/* NV3089 scaled-image blit whose SOURCE is a live surface: the pixels exist
 * only on the GPU, so the guest-memory copy in cellGcmSys moves black. GH3
 * copies its 1040x592 scene out to 0x1651500 every frame, runs its post pass
 * sampling that copy, and copies it back -- all black, so attract mode showed
 * only its overlay. Do the copy on the GPU, creating a live surface for the
 * destination so later texture lookups at that address find it. 1:1 only.
 * Returns 1 when handled, <= 0 when not (reason codes in ld_blit_gpu). */
static FILE* s_csv_file;       /* defined with live_draw_csv_emit */
static int   s_csv_gate_open;

static int ld_blit_gpu(u32 src_loc, u32 src_abs, u32 src_pitch,
                       u32 dst_loc, u32 dst_abs, u32 dst_pitch, u32 w, u32 h);
static int ld_blit_depth(u32 src_loc, u32 src_abs, u32 src_pitch,
                        u32 dst_loc, u32 dst_abs, u32 dst_pitch, u32 w, u32 h);
int rsx_live_draw_blit(u32 src_loc, u32 src_abs, u32 src_pitch,
                       u32 dst_loc, u32 dst_abs, u32 dst_pitch, u32 w, u32 h)
{
    const int r = ld_blit_gpu(src_loc, src_abs, src_pitch, dst_loc, dst_abs, dst_pitch, w, h);
    if (s_csv_file && s_csv_gate_open) {
        fprintf(s_csv_file, "#blit,%u,%u:0x%X/%u,%u:0x%X/%u,%ux%u,gpu=%d\n", g_ld_frames,
                src_loc, src_abs, src_pitch, dst_loc, dst_abs, dst_pitch, w, h, r);
        fflush(s_csv_file);
    }
    /* LD_BLIT_DUMP=<dir>: while the CSV gate is open, read back the first four
     * blits' destination surfaces right after the copy (one frame's worth). */
    { static const char* dir = (const char*)-1; static u32 n;
      if (dir == (const char*)-1) dir = getenv("LD_BLIT_DUMP");
      if (!(s_csv_file && s_csv_gate_open)) n = 0;
      else if (dir && r == 1 && n < 4) {
          u32 dx, dy;
          const int di = surface_containing(dst_loc, dst_abs, dst_pitch, w, h, &dx, &dy);
          if (di >= 0) {
              char path[MAX_PATH * 2];
              snprintf(path, sizeof(path), "%s\\blit_f%06u_%u_dst%08X.ppm", dir, g_ld_frames, n,
                       g.surfaces[di].offset);
              ld_dump_surface_ppm(path, &g.surfaces[di]);
          }
          n++;
      } }
    return r;
}

/* A SCALED NV3089 blit out of a live surface cannot be a CopyTextureRegion.
 * The one that matters is a supersampled scene resolved into a display buffer
 * (Tornado Outbreak renders 2x2 and downsamples into its scanout in 512x512
 * tiles): the guest-memory copy moves black and the flip presented whatever
 * surface happened to be current. When such a blit lands on a display buffer's
 * origin, remember the source surface; the flip presents it (at the host
 * surface's size) when the buffer has no live surface of its own.
 * ponytail: scanout alias, not a real scaled copy -- a title that samples the
 * resolved buffer as a texture still sees black; add a draw-based scaled blit
 * then. */
/* The copy half of a scaled resolve, done on the GPU. The source is a live
 * surface the host renders at display size although the guest laid it out
 * supersampled (Tornado Outbreak: pitch 10240 = 2560 guest pixels, host
 * surface 1280x720), so a ds x dt guest downsample is a 1:1 copy in host
 * pixels. Each tile lands in a live surface at the display buffer it writes
 * into, so the flip presents a snapshot taken at resolve time -- presenting
 * the source live (the alias below) showed whatever the title rendered into
 * it next, and the menu flickered to black on two frames in three.
 * Returns 1 when copied. */
int rsx_live_draw_resolve_blit(u32 src_loc, u32 src_abs, u32 src_pitch, u32 ds, u32 dt,
                               u32 dst_loc, u32 dst_abs, u32 dst_pitch,
                               u32 out_x, u32 out_y, u32 out_w, u32 out_h)
{
    if (!g.ready || !src_pitch || !dst_pitch || ds != dt || ds < 0x100000u) return 0;
    /* Source surface and the rect's guest position inside it. */
    /* The CLOSEST base at or below the address: surfaces' guest ranges
     * overlap (a stale surface at 0x0 "contains" 0x12804 too), and taking the
     * first match copied every 0x10000 tile out of that black surface. */
    int si = -1; u32 gx = 0, gy = 0;
    for (u32 i = 0; i < g.n_surfaces; i++) {
        const surface_t* s = &g.surfaces[i];
        if (!s->tex || s->location != src_loc || src_abs < s->offset) continue;
        const u32 d = src_abs - s->offset;
        if (d / src_pitch >= 2u * s->guest_h) continue;
        if (si >= 0 && g.surfaces[si].offset > s->offset) continue;
        si = (int)i; gx = (d % src_pitch) / 4u; gy = d / src_pitch;
    }
    if (si < 0) return 0;
    /* Destination: the display buffer this tile writes into. */
    int bi = -1;
    for (u32 b = 0; b < 8; b++) {
        const display_buffer_t* d = &g.display_buffers[b];
        if (d->valid && d->location == dst_loc && dst_abs >= d->offset &&
            dst_abs < d->offset + d->pitch * d->height) { bi = (int)b; break; }
    }
    if (bi < 0) return 0;
    const display_buffer_t* db = &g.display_buffers[bi];
    u32 dx = (dst_abs - db->offset) % db->pitch / 4u + out_x;
    u32 dy = (dst_abs - db->offset) / db->pitch + out_y;
    const u32 slot = surface_get(db->location, db->offset, db->width, db->height, g.surfaces[si].fmt);
    if (slot == LD_INVALID_SURFACE || (int)slot == si) return 0;
    surface_t* dst = &g.surfaces[slot];
    if (dst->fmt != g.surfaces[si].fmt) return 0;
    /* Host source position: guest position over the downsample factor. */
    const u32 k = ds >> 20;                       /* 20.12 fixed -> integer factor */
    u32 sx = gx / (k ? k : 1), sy = gy / (k ? k : 1);
    u32 w = out_w, h = out_h;
    const surface_t* source = &g.surfaces[si];
    const u32 ex = rsx_render_edge(sx+w, source->guest_w, source->w);
    const u32 ey = rsx_render_edge(sy+h, source->guest_h, source->h);
    sx = rsx_render_edge(sx, source->guest_w, source->w);
    sy = rsx_render_edge(sy, source->guest_h, source->h);
    dx = rsx_render_edge(dx, dst->guest_w, dst->w);
    dy = rsx_render_edge(dy, dst->guest_h, dst->h);
    w = ex-sx; h = ey-sy;
    if (dx >= dst->w || dy >= dst->h || sx >= g.surfaces[si].w || sy >= g.surfaces[si].h) return 0;
    if (dx + w > dst->w) w = dst->w - dx;
    if (dy + h > dst->h) h = dst->h - dy;
    if (sx + w > g.surfaces[si].w) w = g.surfaces[si].w - sx;
    if (sy + h > g.surfaces[si].h) h = g.surfaces[si].h - sy;
    ID3D12Resource* s = g.surfaces[si].tex;
    D3D12_RESOURCE_BARRIER b[2] = {0};
    for (int q = 0; q < 2; q++) {
        b[q].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b[q].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b[q].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    }
    b[0].Transition.pResource = s;        b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b[1].Transition.pResource = dst->tex; b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    g.list->lpVtbl->ResourceBarrier(g.list, 2, b);
    D3D12_TEXTURE_COPY_LOCATION sl = {0}, dl = {0};
    sl.pResource = s;        sl.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dl.pResource = dst->tex; dl.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_BOX box = { sx, sy, 0, sx + w, sy + h, 1 };
    g.list->lpVtbl->CopyTextureRegion(g.list, &dl, dx, dy, 0, &sl, &box);
    for (int q = 0; q < 2; q++) {
        b[q].Transition.StateBefore = b[q].Transition.StateAfter;
        b[q].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    }
    g.list->lpVtbl->ResourceBarrier(g.list, 2, b);
    ld_surface_note_write(slot, LD_SURFACE_WRITE_COPY);
    if (s_csv_file && s_csv_gate_open) {
        fprintf(s_csv_file, "#resolve,%u,%u:0x%X,%u:0x%X,%u,%u,%ux%u\n", g_ld_frames,
                src_loc, src_abs, dst_loc, dst_abs, sx, sy, w, h);
        fflush(s_csv_file);
    }
    return 1;
}

void rsx_live_draw_note_resolve(u32 src_loc, u32 src_abs, u32 dst_loc, u32 dst_abs)
{
    if (!g.ready) return;
    for (u32 b = 0; b < 8; b++) {
        display_buffer_t* d = &g.display_buffers[b];
        if (!d->valid || d->location != dst_loc || d->offset != dst_abs) continue;
        for (u32 i = 0; i < g.n_surfaces; i++) {
            const surface_t* s = &g.surfaces[i];
            if (s->tex && s->location == src_loc && s->offset == src_abs) {
                if (d->resolve_src != (int)i + 1)
                    fprintf(stderr, "[live-draw] display buffer %u resolves from surface %u (0x%X)\n",
                            b, i, s->offset);
                d->resolve_src = (int)i + 1;
                return;
            }
        }
    }
}

static int ld_blit_gpu(u32 src_loc, u32 src_abs, u32 src_pitch,
                       u32 dst_loc, u32 dst_abs, u32 dst_pitch, u32 w, u32 h)
{
    if (!g.ready || !src_pitch || !dst_pitch || !w || !h) return 0;
    u32 sx, sy, dx = 0, dy = 0;
    const int si = surface_containing(src_loc, src_abs, src_pitch, w, h, &sx, &sy);
    if (si < 0) return ld_blit_depth(src_loc, src_abs, src_pitch,
        dst_loc, dst_abs, dst_pitch, w, h);
    int di = surface_containing(dst_loc, dst_abs, dst_pitch, w, h, &dx, &dy);
    if (di < 0) {
        const u32 slot = surface_get(dst_loc, dst_abs, dst_pitch / 4u, h,
                                     g.surfaces[si].fmt);
        if (slot == LD_INVALID_SURFACE) return -2;
        di = (int)slot;
        if (w > g.surfaces[di].guest_w || h > g.surfaces[di].guest_h) return -3;
    }
    if (di == si) return -4;
    if (g.surfaces[di].fmt != g.surfaces[si].fmt) return -5;
    const surface_t* ss = &g.surfaces[si];
    const surface_t* ds = &g.surfaces[di];
    u32 ex = rsx_render_edge(sx+w, ss->guest_w, ss->w);
    u32 ey = rsx_render_edge(sy+h, ss->guest_h, ss->h);
    sx = rsx_render_edge(sx, ss->guest_w, ss->w);
    sy = rsx_render_edge(sy, ss->guest_h, ss->h);
    dx = rsx_render_edge(dx, ds->guest_w, ds->w);
    dy = rsx_render_edge(dy, ds->guest_h, ds->h);
    w = ex-sx; h = ey-sy;
    if (dx+w > ds->w || dy+h > ds->h) return -6;
    if (!w || !h) return 1;
    ID3D12Resource* src = g.surfaces[si].tex;
    ID3D12Resource* dst = g.surfaces[di].tex;
    D3D12_RESOURCE_BARRIER b[2] = {0};
    for (int k = 0; k < 2; k++) {
        b[k].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b[k].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b[k].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    }
    b[0].Transition.pResource = src; b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b[1].Transition.pResource = dst; b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    g.list->lpVtbl->ResourceBarrier(g.list, 2, b);
    D3D12_TEXTURE_COPY_LOCATION s = {0}, d = {0};
    s.pResource = src; s.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    d.pResource = dst; d.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_BOX box = { sx, sy, 0, sx + w, sy + h, 1 };
    g.list->lpVtbl->CopyTextureRegion(g.list, &d, dx, dy, 0, &s, &box);
    for (int k = 0; k < 2; k++) {
        b[k].Transition.StateBefore = b[k].Transition.StateAfter;
        b[k].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    }
    g.list->lpVtbl->ResourceBarrier(g.list, 2, b);
    ld_surface_note_write((u32)di, LD_SURFACE_WRITE_COPY);
    return 1;
}

static u32 current_surface(void)
{
    rsx_dsp_surface sf;
    rsx_dsp_get_surface(&g.rsx, &sf);
    return surface_get(sf.color_location[0], sf.color_offset[0],
                       sf.clip_w, sf.clip_h,
                       sf.color_format == RSX_SURFACE_FMT_F_W16Z16Y16X16
                           ? DXGI_FORMAT_R16G16B16A16_FLOAT
                           : DXGI_FORMAT_R8G8B8A8_UNORM);
}

static u32 surface_get_slow_draw(ld_slow_draw_scope* slow_draw,
    u32 location, u32 offset, u32 width, u32 height, DXGI_FORMAT format)
{
    const u64 begin = ld_slow_resource_begin(slow_draw);
    const u32 slot = surface_get(location, offset, width, height, format);
    ld_slow_resource_finish(slow_draw, LD_SLOW_RESOURCE_SURFACE, begin,
        location, offset, (u32)format, width, height, slot);
    return slot;
}

static u32 current_surface_slow_draw(ld_slow_draw_scope* slow_draw)
{
    const u64 begin = ld_slow_resource_begin(slow_draw);
    const u32 slot = current_surface();
    const u64 end = ld_slow_draw_qpc();
    rsx_dsp_surface sf;
    rsx_dsp_get_surface(&g.rsx, &sf);
    const DXGI_FORMAT format = sf.color_format == RSX_SURFACE_FMT_F_W16Z16Y16X16
        ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
    ld_slow_resource_finish_at(slow_draw, LD_SLOW_RESOURCE_SURFACE, begin,
        sf.color_location[0], sf.color_offset[0], (u32)format,
        sf.clip_w, sf.clip_h, slot, end);
    return slot;
}

/* On RSX each zeta (depth) address is distinct memory. The offline renderer's
 * s31 fix proved that sharing one D3D depth resource across all of this game's
 * shadow, scene and post-processing passes cross-contaminates later depth
 * tests. Keep the legacy shared target only as a bounded allocation fallback. */
static int honor_zeta_track(void)
{
    static int initialized = 0;
    static int enabled = 1;
    if (!initialized) {
        initialized = 1;
        enabled = getenv("RSX_NO_ZETA_TRACK") ? 0 : 1;
        fprintf(stderr, "[zetatrack] live per-zeta depth %s\n",
                enabled ? "ON" : "OFF (legacy shared target)");
    }
    return enabled;
}

static D3D12_CPU_DESCRIPTOR_HANDLE dsv_handle(u32 slot)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h;
    g.dsv_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g.dsv_heap, &h);
    h.ptr += (size_t)slot * g.dsv_step;
    return h;
}

/* Returns DSV slot 1+i. Slot 0 is the legacy shared depth fallback. */
static u32 zdepth_get(u32 location, u32 offset, u32 rt_w, u32 rt_h)
{
    if (!honor_zeta_track()) return 0;
    rsx_dsp_surface guest_surface;
    rsx_dsp_get_surface(&g.rsx, &guest_surface);
    const u32 antialias = (rsx_dsp_reg(&g.rsx, 0x0208) >> 12) & 15u;
    /* The DSV must cover the complete live framebuffer/viewport it is bound
     * with.  Some early passes declare a smaller clip than the active canvas;
     * allocating only that clip causes the D3D device to reject later
     * surface/PSO creation.  Sampling a declared-size window from this padded
     * backing remains a separate SRV concern. */
    u32 snapshot_w, snapshot_h;
    rsx_render_surface_extent(&g_ld_resolution, rt_w ? rt_w : g.width,
        rt_h ? rt_h : g.height, &snapshot_w, &snapshot_h);
    u32 want_w = snapshot_w > g_ld_resolution.host_w ? snapshot_w : g_ld_resolution.host_w;
    u32 want_h = snapshot_h > g_ld_resolution.host_h ? snapshot_h : g_ld_resolution.host_h;
    if (want_w > 16384u || want_h > 16384u) return 0;
    u32 slot = MAX_SURFACES;
    for (u32 i = 0; i < g.n_zdepths; i++) {
        zdepth_t* z = &g.zdepths[i];
        if (z->location == location && z->offset == offset) {
            if (guest_surface.zeta_location == location && guest_surface.zeta_offset == offset) {
                const u32 guest_w = rt_w ? rt_w : g.width;
                const u32 guest_h = rt_h ? rt_h : g.height;
                if (z->guest_w != guest_w || z->guest_h != guest_h ||
                    z->pitch != guest_surface.zeta_pitch || z->format != guest_surface.depth_format ||
                    z->antialias != antialias)
                    ++z->generation;
                z->guest_w = guest_w;
                z->guest_h = guest_h;
                z->pitch = guest_surface.zeta_pitch;
                z->format = guest_surface.depth_format;
                z->antialias = antialias;
            }
            if (z->w >= want_w && z->h >= want_h) return 1 + i;
            slot = i;
            break;
        }
    }
    if (slot == MAX_SURFACES) {
        if (g.n_zdepths >= MAX_SURFACES) {
            fprintf(stderr, "[zetatrack] live cache full; shared fallback\n");
            return 0;
        }
        slot = g.n_zdepths;
    } else {
        zdepth_t* old = &g.zdepths[slot];
        if (want_w < old->w) want_w = old->w;
        if (want_h < old->h) want_h = old->h;
        fprintf(stderr,
                "[zetatrack] live zeta %u:0x%X outgrown %ux%u -> %ux%u\n",
                location, offset, old->w, old->h, want_w, want_h);
        if (old->tex) {
            /* Draws already recorded in the open command list may still
             * reference this DSV.  D3D12 command lists do not retain resource
             * lifetimes for the application, so release it only after the
             * next submit/fence completes. */
            retire_texture(old->tex);
            if (!g.ready) return 0;
            old->tex = NULL;
        }
        if (old->snapshot) {
            retire_texture(old->snapshot);
            if (!g.ready) return 0;
            old->snapshot = NULL;
        }
    }

    D3D12_HEAP_PROPERTIES hp = {0};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {0};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = want_w;
    rd.Height = want_h;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_R32G8X24_TYPELESS;
    rd.SampleDesc.Count = 1;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE cv = {0};
    /* Optimized clear values must use the typed DSV format even though the
     * resource itself is typeless so it can also be exposed through an SRV. */
    cv.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    cv.DepthStencil.Depth = 1.0f;
    zdepth_t* z = &g.zdepths[slot];
    HRESULT create_hr = g.dev->lpVtbl->CreateCommittedResource(
            g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
            D3D12_RESOURCE_STATE_DEPTH_WRITE, &cv,
            &IID_ID3D12Resource, (void**)&z->tex);
    if (FAILED(create_hr)) {
        fprintf(stderr,
                "[zetatrack] live create failed %u:0x%X hr=0x%08lX; shared fallback\n",
                location, offset, (unsigned long)create_hr);
        z->tex = NULL;
        return 0;
    }
    z->location = location;
    z->offset = offset;
    z->guest_w = rt_w ? rt_w : g.width;
    z->guest_h = rt_h ? rt_h : g.height;
    z->pitch = guest_surface.zeta_pitch;
    z->format = guest_surface.depth_format;
    z->antialias = antialias;
    ++z->generation;
    z->w = want_w;
    z->h = want_h;
    z->had_write = 0;
    z->snapshot_valid = 0;
    z->snapshot_w = snapshot_w;
    z->snapshot_h = snapshot_h;
    if (z->snapshot_w > want_w) z->snapshot_w = want_w;
    if (z->snapshot_h > want_h) z->snapshot_h = want_h;
    D3D12_DEPTH_STENCIL_VIEW_DESC dsvd = {0};
    dsvd.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    dsvd.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    g.dev->lpVtbl->CreateDepthStencilView(
        g.dev, z->tex, &dsvd, dsv_handle(1 + slot));

    /* D3D12 forbids a partial CopyTextureRegion from a depth/stencil
     * resource.  Keep the replay-proven logical dimensions and resolve the
     * depth plane with a compute shader instead; that is a normal SRV read,
     * not a depth-resource copy operation. */
    D3D12_RESOURCE_DESC snapshot_rd = {0};
    snapshot_rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    snapshot_rd.Width = z->snapshot_w;
    snapshot_rd.Height = z->snapshot_h;
    snapshot_rd.DepthOrArraySize = 1;
    snapshot_rd.MipLevels = 1;
    snapshot_rd.Format = DXGI_FORMAT_R32_FLOAT;
    snapshot_rd.SampleDesc.Count = 1;
    snapshot_rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    HRESULT snapshot_hr = g.dev->lpVtbl->CreateCommittedResource(
            g.dev, &hp, D3D12_HEAP_FLAG_NONE, &snapshot_rd,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS, NULL,
            &IID_ID3D12Resource, (void**)&z->snapshot);
    if (FAILED(snapshot_hr)) {
        fprintf(stderr,
                "[zetatrack] live snapshot create failed %u:0x%X "
                "%ux%u hr=0x%08lX; guest fallback\n",
                location, offset, z->snapshot_w, z->snapshot_h,
                (unsigned long)snapshot_hr);
        z->snapshot = NULL;
    } else {
        z->snapshot_state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        srv_write_depth_source(SRV_DEPTH_SOURCE_BASE + slot, z->tex);
        srv_write_zdepth(SRV_ZDEPTH_BASE + slot, z->snapshot);
        uav_write_zdepth(UAV_ZDEPTH_BASE + slot, z->snapshot);
    }
    g.list->lpVtbl->ClearDepthStencilView(
        g.list, dsv_handle(1 + slot),
        D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL,
        1.0f, 0, 0, NULL);
    z->cleared = 1;
    fprintf(stderr,
            "[zetatrack] live new #%u %u:0x%X backing=%ux%u "
            "clip=%ux%u canvas=%ux%u\n",
            slot, location, offset, want_w, want_h,
            rt_w, rt_h, g.width, g.height);
    if (slot == g.n_zdepths) g.n_zdepths++;
    return 1 + slot;
}

/* Preserve the last completed depth-writing pass before the guest clears or
 * reuses its live zeta.  The replay renderer gets these bytes from its
 * captured cross-frame memory image; live rendering must explicitly retain
 * the equivalent GPU result because the guest never reads it back to CPU
 * VRAM. */
static int zdepth_snapshot(u32 slot)
{
    if (!slot) return 0;
    zdepth_t* z = &g.zdepths[slot - 1];
    if (!z->snapshot || !g.depth_snapshot_rootsig ||
        !g.depth_snapshot_pso)
        return 0;
    if (!z->had_write) return z->snapshot_valid;

    D3D12_GPU_DESCRIPTOR_HANDLE source_table, destination_table;
    if (!depth_snapshot_descriptors(
            slot - 1u, &source_table, &destination_table)) {
        fprintf(stderr,
                "[zetatrack] depth snapshot descriptor ring exhausted "
                "at frame %u\n",
                g_ld_frames);
        return z->snapshot_valid;
    }

    D3D12_RESOURCE_BARRIER bars[2] = {0};
    u32 nbar = 0;
    bars[nbar].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    bars[nbar].Transition.pResource = z->tex;
    bars[nbar].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    bars[nbar].Transition.StateBefore = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    bars[nbar].Transition.StateAfter =
        D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    nbar++;
    if (z->snapshot_state != D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
        bars[nbar].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        bars[nbar].Transition.pResource = z->snapshot;
        bars[nbar].Transition.Subresource =
            D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        bars[nbar].Transition.StateBefore = z->snapshot_state;
        bars[nbar].Transition.StateAfter =
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        nbar++;
    }
    g.list->lpVtbl->ResourceBarrier(g.list, nbar, bars);

    ID3D12DescriptorHeap* heaps[] = {g.srv_heap, g.smp_heap};
    g.list->lpVtbl->SetDescriptorHeaps(g.list, 2, heaps);
    g.list->lpVtbl->SetPipelineState(g.list, g.depth_snapshot_pso);
    g.list->lpVtbl->SetComputeRootSignature(
        g.list, g.depth_snapshot_rootsig);
    g.list->lpVtbl->SetComputeRootDescriptorTable(
        g.list, 0, source_table);
    g.list->lpVtbl->SetComputeRootDescriptorTable(
        g.list, 1, destination_table);
    g.list->lpVtbl->Dispatch(
        g.list, (z->snapshot_w + 7u) / 8u,
        (z->snapshot_h + 7u) / 8u, 1);

    D3D12_RESOURCE_BARRIER uav_done = {0};
    uav_done.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    uav_done.UAV.pResource = z->snapshot;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &uav_done);

    D3D12_RESOURCE_BARRIER done[2] = {0};
    done[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    done[0].Transition.pResource = z->tex;
    done[0].Transition.Subresource =
        D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    done[0].Transition.StateBefore =
        D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    done[0].Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    done[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    done[1].Transition.pResource = z->snapshot;
    done[1].Transition.Subresource =
        D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    done[1].Transition.StateBefore =
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    done[1].Transition.StateAfter =
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    g.list->lpVtbl->ResourceBarrier(g.list, 2, done);
    z->snapshot_state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    z->snapshot_valid = 1;
    z->had_write = 0;
    return 1;
}

/* Z24S8 may be read through an A8R8G8B8 view. Its big-endian guest bytes
 * become A=depth[23:16], R=depth[15:8], G=depth[7:0], B=stencil.
 * Keep this snapshot separate from the scalar depth SRV used by shadows. */
static u32 zdepth_samples_x(const zdepth_t* z)
{
    return z->antialias == 3u || z->antialias == 4u || z->antialias == 5u ? 2u : 1u;
}
static u32 zdepth_samples_y(const zdepth_t* z)
{
    return z->antialias == 4u || z->antialias == 5u ? 2u : 1u;
}
static int zdepth_pack(u32 index, u32 guest_w, u32 guest_h)
{
    if (index >= g.n_zdepths || !g.depth_pack_pso || !guest_w || !guest_h) return 0;
    zdepth_t* z = &g.zdepths[index];
    if (z->format != 2 || !z->tex || (u64)guest_w * 4 > z->pitch ||
        guest_h > z->guest_h * zdepth_samples_y(z)) return 0;
    u32 w, h;
    rsx_render_surface_extent(&g_ld_resolution, guest_w, guest_h, &w, &h);
    if (w > 16384 || h > 16384 || g.srv_ring_used >= SRV_RING_TABLES) return 0;
    if (!z->packed || z->packed_w != w || z->packed_h != h) {
        if (z->packed) {
            retire_texture(z->packed);
            if (!g.ready) return 0;
            z->packed = NULL;
        }
        D3D12_RESOURCE_DESC rd = {0};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        rd.Width = w; rd.Height = h; rd.DepthOrArraySize = rd.MipLevels = 1;
        rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rd.SampleDesc.Count = 1;
        rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        if (FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp,
                D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                NULL, &IID_ID3D12Resource, (void**)&z->packed))) return 0;
        z->packed_w = w; z->packed_h = h;
        z->packed_generation = UINT64_MAX;
        srv_write(SRV_PACKED_DEPTH_BASE + index, z->packed);
        D3D12_UNORDERED_ACCESS_VIEW_DESC ud = {0};
        ud.Format = rd.Format; ud.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        g.dev->lpVtbl->CreateUnorderedAccessView(g.dev, z->packed, NULL, &ud,
            srv_cpu(UAV_PACKED_DEPTH_BASE + index));
    }
    if (z->packed_generation == z->generation && z->packed_guest_w == guest_w &&
        z->packed_guest_h == guest_h) return 1;
    z->packed_guest_w = guest_w; z->packed_guest_h = guest_h;
    srv_write_depth_source(SRV_DEPTH_SOURCE_BASE + index, z->tex);
    D3D12_SHADER_RESOURCE_VIEW_DESC sd = {0};
    sd.Format = DXGI_FORMAT_X32_TYPELESS_G8X24_UINT;
    sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sd.Texture2D.MipLevels = 1; sd.Texture2D.PlaneSlice = 1;
    g.dev->lpVtbl->CreateShaderResourceView(g.dev, z->tex, &sd,
        srv_cpu(SRV_STENCIL_SOURCE_BASE + index));
    const u32 descriptors[3] = {SRV_DEPTH_SOURCE_BASE + index,
        SRV_STENCIL_SOURCE_BASE + index, UAV_PACKED_DEPTH_BASE + index};
    const u32 base = g.srv_ring_used++ * SRV_TABLE_SIZE;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu;
    D3D12_GPU_DESCRIPTOR_HANDLE gpu;
    g.srv_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g.srv_heap, &cpu);
    g.srv_heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(g.srv_heap, &gpu);
    cpu.ptr += (size_t)base * g.srv_step; gpu.ptr += (u64)base * g.srv_step;
    for (u32 i = 0; i < 3; ++i) {
        g.dev->lpVtbl->CopyDescriptorsSimple(g.dev, 1, cpu, srv_cpu(descriptors[i]),
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        cpu.ptr += g.srv_step;
    }
    D3D12_RESOURCE_BARRIER bars[2] = {0};
    for (u32 i = 0; i < 2; ++i) {
        bars[i].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        bars[i].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    }
    bars[0].Transition.pResource = z->tex;
    bars[0].Transition.StateBefore = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    bars[0].Transition.StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    bars[1].Transition.pResource = z->packed;
    bars[1].Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    bars[1].Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    g.list->lpVtbl->ResourceBarrier(g.list, 2, bars);
    ID3D12DescriptorHeap* heaps[] = {g.srv_heap, g.smp_heap};
    g.list->lpVtbl->SetDescriptorHeaps(g.list, 2, heaps);
    g.list->lpVtbl->SetPipelineState(g.list, g.depth_pack_pso);
    g.list->lpVtbl->SetComputeRootSignature(g.list, g.depth_pack_rootsig);
    g.list->lpVtbl->SetComputeRootDescriptorTable(g.list, 0, gpu);
    gpu.ptr += 2u * g.srv_step;
    g.list->lpVtbl->SetComputeRootDescriptorTable(g.list, 1, gpu);
    u32 source_w, source_h;
    rsx_render_surface_extent(&g_ld_resolution, z->guest_w, z->guest_h, &source_w, &source_h);
    /* A raw color view addresses samples, not pixels. RSX 2x stores a 2x1
     * sample grid; both 4x modes use 2x2. The host currently rasterizes one
     * sample per pixel, so replicate it across that grid. Treating the extra
     * samples as row padding squeezes depth silhouettes into the left half
     * of the texture, misplacing fog and particle occlusion over the scene.
     * Use the producer's saved AA mode: the sampling pass has its own mode. */
    float scale[2] = {(float)guest_w / w * source_w / z->guest_w / zdepth_samples_x(z),
                      (float)guest_h / h * source_h / z->guest_h / zdepth_samples_y(z)};
    g.list->lpVtbl->SetComputeRoot32BitConstants(g.list, 2, 2, scale, 0);
    g.list->lpVtbl->Dispatch(g.list, (w + 7) / 8, (h + 7) / 8, 1);
    for (u32 i = 0; i < 2; ++i) {
        D3D12_RESOURCE_STATES before = bars[i].Transition.StateBefore;
        bars[i].Transition.StateBefore = bars[i].Transition.StateAfter;
        bars[i].Transition.StateAfter = before;
    }
    g.list->lpVtbl->ResourceBarrier(g.list, 2, bars);
    z->packed_generation = z->generation;
    return 1;
}

static int ld_blit_depth(u32 sl, u32 sa, u32 sp, u32 dl, u32 da, u32 dp, u32 w, u32 h)
{
    for (u32 zi = 0; zi < g.n_zdepths; ++zi) {
        zdepth_t* z = &g.zdepths[zi];
        if (z->location != sl || z->offset != sa || z->pitch != sp ||
            w > sp / 4 || w > dp / 4 || h > z->guest_h * zdepth_samples_y(z) ||
            ((sa | da | sp | dp) & 3u)) continue;
        if (!zdepth_pack(zi, sp / 4, z->guest_h * zdepth_samples_y(z))) return -1;
        u32 dx = 0, dy = 0;
        int di = surface_containing(dl, da, dp, w, h, &dx, &dy);
        if (di < 0) di = (int)surface_get(dl, da, dp / 4, h, DXGI_FORMAT_R8G8B8A8_UNORM);
        if ((u32)di >= g.n_surfaces || g.surfaces[di].fmt != DXGI_FORMAT_R8G8B8A8_UNORM) return -2;
        surface_t* dst = &g.surfaces[di];
        const u32 cw = rsx_render_edge(w, z->packed_guest_w, z->packed_w);
        const u32 ch = rsx_render_edge(h, z->packed_guest_h, z->packed_h);
        const u32 ex = rsx_render_edge(dx + w, dst->guest_w, dst->w);
        const u32 ey = rsx_render_edge(dy + h, dst->guest_h, dst->h);
        dx = rsx_render_edge(dx, dst->guest_w, dst->w);
        dy = rsx_render_edge(dy, dst->guest_h, dst->h);
        if (ex > dst->w || ey > dst->h || ex - dx != cw || ey - dy != ch) return -6;
        D3D12_RESOURCE_BARRIER bars[2] = {0};
        for (u32 i = 0; i < 2; ++i) {
            bars[i].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            bars[i].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        }
        bars[0].Transition.pResource = z->packed;
        bars[0].Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        bars[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
        bars[1].Transition.pResource = dst->tex;
        bars[1].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        bars[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
        g.list->lpVtbl->ResourceBarrier(g.list, 2, bars);
        D3D12_TEXTURE_COPY_LOCATION src = {0}, dest = {0};
        src.pResource = z->packed; dest.pResource = dst->tex;
        src.Type = dest.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_BOX box = {0, 0, 0, cw, ch, 1};
        g.list->lpVtbl->CopyTextureRegion(g.list, &dest, dx, dy, 0, &src, &box);
        for (u32 i = 0; i < 2; ++i) {
            D3D12_RESOURCE_STATES before = bars[i].Transition.StateBefore;
            bars[i].Transition.StateBefore = bars[i].Transition.StateAfter;
            bars[i].Transition.StateAfter = before;
        }
        g.list->lpVtbl->ResourceBarrier(g.list, 2, bars);
        ld_surface_note_write((u32)di, LD_SURFACE_WRITE_COPY);
        return 1;
    }
    return -1;
}

/* ---------------------------------------------------------------------------
 * PSO cache (VP+FP+render-state keyed)
 * -----------------------------------------------------------------------*/
static u64 fnv1a(const void* data, u32 n, u64 h)
{
    const u8* p = (const u8*)data;
    for (u32 i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}

static int sampler_table_needs_flush(const u32 slots[SMP_TABLE_SIZE])
{
    if (g.smp_ring_used < SMP_RING_TABLES) return 0;
    for (u32 i = 0; i < g.smp_ring_used; i++)
        if (memcmp(g.smp_ring_slots[i], slots,
                   sizeof(g.smp_ring_slots[i])) == 0)
            return 0;
    return 1;
}

static u32 shader_disk_cache_stage_index(u32 stage)
{
    return stage == 'V' ? 0u : 1u;
}

static int shader_disk_cache_progress_due(u64 value)
{
    return value <= 4u || (value & (value - 1u)) == 0u;
}

static int shader_disk_cache_progress(u64 value)
{
    if (!shader_disk_cache_progress_due(value))
        return 0;
    fprintf(stderr,
            "[shader-disk-cache] hits{vs=%llu ps=%llu} "
            "misses{vs=%llu ps=%llu} writes{vs=%llu ps=%llu} "
            "rejects=%llu\n",
            (unsigned long long)g_ld_shader_disk_hits[0],
            (unsigned long long)g_ld_shader_disk_hits[1],
            (unsigned long long)g_ld_shader_disk_misses[0],
            (unsigned long long)g_ld_shader_disk_misses[1],
            (unsigned long long)g_ld_shader_disk_writes[0],
            (unsigned long long)g_ld_shader_disk_writes[1],
            (unsigned long long)g_ld_shader_disk_rejects);
    return 1;
}

/* Loads and stores share the progress message, but only load-side output is
 * included in the load subphase counters below. */
static void shader_disk_cache_load_progress(u64 value)
{
#if defined(YZ_PERF_PROFILE)
    if (!shader_disk_cache_progress_due(value)) {
        (void)shader_disk_cache_progress(value);
        return;
    }
    const LONGLONG begin = ld_profile_qpc();
    const int emitted = shader_disk_cache_progress(value);
    if (emitted) {
        g_ld_profile.total.shader_disk_load_progress_qpc +=
            ld_profile_qpc() - begin;
        ++g_ld_profile.total.shader_disk_load_progress_writes;
    }
#else
    (void)shader_disk_cache_progress(value);
#endif
}

static int shader_disk_cache_prepare(void)
{
    if (g_ld_shader_disk_ready >= 0)
        return g_ld_shader_disk_ready;
    g_ld_shader_disk_ready = 0;
    if (getenv("RSX_NO_SHADER_DISK_CACHE")) {
        fprintf(stderr, "[shader-disk-cache] disabled\n");
        return 0;
    }

    const char* override_dir = getenv("RSX_SHADER_CACHE_DIR");
    if (override_dir && override_dir[0]) {
        if (snprintf(g_ld_shader_disk_dir, sizeof(g_ld_shader_disk_dir),
                     "%s", override_dir) < 0 ||
            strlen(g_ld_shader_disk_dir) >= sizeof(g_ld_shader_disk_dir) - 1u)
            return 0;
    } else {
        CreateDirectoryA("scratch", NULL);
        snprintf(g_ld_shader_disk_dir, sizeof(g_ld_shader_disk_dir),
                 "scratch\\rsx_shader_cache_v%u",
                 SHADER_DISK_CACHE_VERSION);
    }

    if (!CreateDirectoryA(g_ld_shader_disk_dir, NULL) &&
        GetLastError() != ERROR_ALREADY_EXISTS) {
        fprintf(stderr,
                "[shader-disk-cache] cannot create '%s' error=%lu\n",
                g_ld_shader_disk_dir, (unsigned long)GetLastError());
        return 0;
    }
    const DWORD attributes = GetFileAttributesA(g_ld_shader_disk_dir);
    if (attributes == INVALID_FILE_ATTRIBUTES ||
        !(attributes & FILE_ATTRIBUTE_DIRECTORY))
        return 0;

    g_ld_shader_disk_ready = 1;
    fprintf(stderr, "[shader-disk-cache] enabled dir='%s' version=%u\n",
            g_ld_shader_disk_dir, SHADER_DISK_CACHE_VERSION);
    return 1;
}

/* Recipe collection has no hot-path file I/O. Recreate exact known driver
 * pipelines once during renderer loading, before guest draws can consume them.
 * The environment controls are private comparison switches, not graphics
 * options: defaults collect and prewarm automatically. */
static void ld_pipeline_recipes_initialize(const void* root_bytes, size_t root_size)
{
    const char* enabled = getenv("RSX_PIPELINE_RECIPES");
    char path[MAX_PATH];
    wchar_t wide_path[MAX_PATH];
    if ((enabled && !strcmp(enabled, "0")) || !shader_disk_cache_prepare())
        return;
    const int count = snprintf(path, sizeof(path), "%s\\pipeline_recipes_v1.bin",
                               g_ld_shader_disk_dir);
    if (count < 0 || (size_t)count >= sizeof(path) ||
        !MultiByteToWideChar(CP_ACP, 0, path, -1, wide_path, MAX_PATH))
        return;
    g_ld_pipeline_recipes = rsx_pipeline_recipes_create(
        g.dev, g.rootsig_x, root_bytes, root_size, wide_path);
}

static void ld_pipeline_recipes_prepare(void)
{
    if (!g_ld_pipeline_recipes) return;
    const char* prewarm = getenv("RSX_PIPELINE_PREWARM");
    rsx_pipeline_recipes_stats stats = {0};
    int loaded = 0;
    if (!prewarm || strcmp(prewarm, "0")) {
        fprintf(stderr, "[pipeline-recipes] preparing known graphics pipelines before gameplay\n");
        loaded = rsx_pipeline_recipes_load(g_ld_pipeline_recipes, &stats);
    }
    fprintf(stderr, "[pipeline-recipes] loaded=%d entries=%u ready=%u failed=%u "
        "invalid=%u bytes=%llu prepare_ms=%.3f\n", loaded, stats.loaded,
        stats.prewarmed, stats.prewarm_failed, stats.corrupt_archives,
        (unsigned long long)stats.owned_bytes, stats.prewarm_ms);
}

/* BEGIN RSX PIPELINE RECIPE SHUTDOWN */
static HANDLE g_ld_pipeline_recipe_writer;
static volatile LONG g_ld_pipeline_recipe_save_state;

static DWORD WINAPI ld_pipeline_recipe_write_worker(void* argument)
{
    rsx_pipeline_recipes* owned = (rsx_pipeline_recipes*)argument;
    const int saved = rsx_pipeline_recipes_save_atomic(owned);
    rsx_pipeline_recipes_destroy(owned);
    InterlockedExchange(&g_ld_pipeline_recipe_save_state, saved ? 2 : 3);
    return saved ? 1u : 0u;
}

int rsx_live_draw_finish_pipeline_recipes(unsigned timeout_ms)
{
    const ULONGLONG began = GetTickCount64();
    if (g_ld_pipeline_recipes) {
        rsx_pipeline_recipes_stats stats = {0};
        if (g_ld_pipeline_recipe_writer) return 0;
        rsx_pipeline_recipes_get_stats(g_ld_pipeline_recipes, &stats);
        InterlockedExchange(&g_ld_pipeline_recipe_save_state, 1);
        HANDLE writer = CreateThread(NULL, 0, ld_pipeline_recipe_write_worker,
                                     g_ld_pipeline_recipes, 0, NULL);
        if (!writer) {
            InterlockedExchange(&g_ld_pipeline_recipe_save_state, 0);
            return 0; /* No transfer: caller can retry with its original cache. */
        }
        g_ld_pipeline_recipe_writer = writer;
        g_ld_pipeline_recipes = NULL;
        fprintf(stderr, "[pipeline-recipes] loaded=%u remembered=%u ready=%u "
            "failed=%u hits=%u misses=%u unsupported=%u capacity_rejections=%u bytes=%llu\n",
            stats.loaded, stats.remembered, stats.prewarmed, stats.prewarm_failed,
            stats.find_hits, stats.find_misses, stats.unsupported_recipes,
            stats.capacity_rejections, (unsigned long long)stats.owned_bytes);
    }
    if (!g_ld_pipeline_recipe_writer) {
        const LONG state = InterlockedCompareExchange(&g_ld_pipeline_recipe_save_state, 0, 0);
        return state == 0 || state == 2;
    }
    const ULONGLONG elapsed = GetTickCount64() - began;
    const DWORD remaining = elapsed >= timeout_ms ? 0 : timeout_ms - (DWORD)elapsed;
    const DWORD waited = WaitForSingleObject(g_ld_pipeline_recipe_writer, remaining);
    /* A zero-time poll retains the join handle so the bundle/display shutdown
     * can run concurrently, then consume the remainder of one shared budget. */
    if (!timeout_ms && waited == WAIT_TIMEOUT) return 0;
    DWORD result = 0;
    const int saved = waited == WAIT_OBJECT_0 &&
        GetExitCodeThread(g_ld_pipeline_recipe_writer, &result) && result == 1;
    CloseHandle(g_ld_pipeline_recipe_writer);
    g_ld_pipeline_recipe_writer = NULL;
    /* A timed-out worker exclusively owns its cache and COM refs. It performs
     * no stdio or renderer/display access, and survives until process teardown. */
    fprintf(stderr, "[pipeline-recipes-save] status=%s elapsed_ms=%llu\n",
        saved ? "saved" : waited == WAIT_TIMEOUT ? "timeout" : "failed",
        (unsigned long long)(GetTickCount64() - began));
    return saved;
}
/* END RSX PIPELINE RECIPE SHUTDOWN */

static int shader_disk_cache_path(
    char path[MAX_PATH], u32 stage, u64 hash, u32 source_length)
{
    if (!shader_disk_cache_prepare())
        return 0;
    const int length = snprintf(
        path, MAX_PATH, "%s\\%c_%016llX_%08X.bin",
        g_ld_shader_disk_dir, (char)stage,
        (unsigned long long)hash, source_length);
    return length > 0 && length < MAX_PATH;
}

/* BEGIN RSX SHADER BUNDLE */
#define SHADER_BUNDLE_MAGIC "HZSHBND1"
#define SHADER_BUNDLE_SCHEMA_VERSION 1u
#define SHADER_BUNDLE_COMPILER_TAG 0xD59F4A31u /* D3DCompile vs/ps_5_0, flags=0 */
#define SHADER_BUNDLE_MAX_BYTES (128u * 1024u * 1024u)
#define SHADER_BUNDLE_MAX_ENTRIES (2u * MAX_SHADER_BLOBS)
#define SHADER_BUNDLE_MAX_MERGE_ITEMS (2u * SHADER_BUNDLE_MAX_ENTRIES)
#define SHADER_BUNDLE_MAX_SOURCE (256u * 1024u)
#define SHADER_BUNDLE_MAX_BLOB SHADER_DISK_CACHE_MAX_BLOB

typedef struct shader_bundle_header {
    char magic[8];
    u32 schema_version;
    u32 disk_cache_version;
    u32 compiler_tag;
    u32 entry_count;
    u32 entry_size;
    u32 total_size;
    u32 index_offset;
    u32 data_offset;
} shader_bundle_header;

typedef struct shader_bundle_record {
    u32 stage;
    u32 reserved;
    u64 hash;
    u32 source_length;
    u32 blob_length;
    u32 source_offset;
    u32 blob_offset;
    u64 blob_hash;
} shader_bundle_record;

typedef struct shader_bundle_view {
    const u8* bytes;
    size_t size;
    u32 count;
    const shader_bundle_record* records;
} shader_bundle_view;

typedef struct shader_bundle_item {
    u32 stage;
    u64 hash;
    u32 source_length;
    u32 blob_length;
    const u8* source;
    const u8* blob;
} shader_bundle_item;

typedef char shader_bundle_header_must_be_40_bytes[
    sizeof(shader_bundle_header) == 40 ? 1 : -1];
typedef char shader_bundle_record_must_be_40_bytes[
    sizeof(shader_bundle_record) == 40 ? 1 : -1];

static u64 shader_bundle_hash(const u8* source, u32 length)
{
    u64 hash = 1469598103934665603ull;
    u32 i;
    for (i = 0; i < length; ++i) {
        hash ^= source[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

static u64 shader_bundle_blob_hash(const u8* blob, u32 length)
{
    return shader_bundle_hash(blob, length);
}

static int shader_bundle_key_order(
    u32 stage_a, u64 hash_a, u32 length_a, const u8* source_a,
    u32 stage_b, u64 hash_b, u32 length_b, const u8* source_b)
{
    if (stage_a != stage_b) return stage_a < stage_b ? -1 : 1;
    if (hash_a != hash_b) return hash_a < hash_b ? -1 : 1;
    if (length_a != length_b) return length_a < length_b ? -1 : 1;
    if (!length_a) return 0;
    {
        const int result = memcmp(source_a, source_b, length_a);
        return result < 0 ? -1 : result > 0 ? 1 : 0;
    }
}

static int shader_bundle_item_compare(const void* left, const void* right)
{
    const shader_bundle_item* a = (const shader_bundle_item*)left;
    const shader_bundle_item* b = (const shader_bundle_item*)right;
    return shader_bundle_key_order(
        a->stage, a->hash, a->source_length, a->source,
        b->stage, b->hash, b->source_length, b->source);
}

/* The v1 layout is canonical: index immediately follows the header; source
 * and blob bytes follow records in index order with no gaps or aliases. */
static int shader_bundle_parse(
    const void* data, size_t length, shader_bundle_view* out)
{
    const u8* bytes = (const u8*)data;
    const shader_bundle_header* header;
    const shader_bundle_record* records;
    size_t expected;
    u32 i;
    if (out) memset(out, 0, sizeof(*out));
    if (!bytes || !out || length < sizeof(shader_bundle_header) ||
        length > SHADER_BUNDLE_MAX_BYTES)
        return 0;
    header = (const shader_bundle_header*)bytes;
    if (memcmp(header->magic, SHADER_BUNDLE_MAGIC, 8) != 0 ||
        header->schema_version != SHADER_BUNDLE_SCHEMA_VERSION ||
        header->disk_cache_version != SHADER_DISK_CACHE_VERSION ||
        header->compiler_tag != SHADER_BUNDLE_COMPILER_TAG ||
        header->entry_count > SHADER_BUNDLE_MAX_ENTRIES ||
        header->entry_size != sizeof(shader_bundle_record) ||
        header->total_size != length ||
        header->index_offset != sizeof(shader_bundle_header) ||
        header->data_offset != sizeof(shader_bundle_header) +
            (size_t)header->entry_count * sizeof(shader_bundle_record) ||
        header->data_offset > header->total_size)
        return 0;
    records = (const shader_bundle_record*)(bytes + header->index_offset);
    expected = header->data_offset;
    for (i = 0; i < header->entry_count; ++i) {
        const shader_bundle_record* record = &records[i];
        const u8* source;
        if ((record->stage != (u32)'V' && record->stage != (u32)'P') ||
            record->reserved != 0 ||
            record->source_length > SHADER_BUNDLE_MAX_SOURCE ||
            !record->blob_length ||
            record->blob_length > SHADER_BUNDLE_MAX_BLOB ||
            record->source_offset != expected ||
            record->source_length > header->total_size - expected)
            return 0;
        source = bytes + record->source_offset;
        expected += record->source_length;
        if (record->blob_offset != expected ||
            record->blob_length > header->total_size - expected)
            return 0;
        if (shader_bundle_blob_hash(bytes + record->blob_offset,
                record->blob_length) != record->blob_hash)
            return 0;
        expected += record->blob_length;
        if (shader_bundle_hash(source, record->source_length) != record->hash)
            return 0;
        if (i && shader_bundle_key_order(
                records[i - 1].stage, records[i - 1].hash,
                records[i - 1].source_length,
                bytes + records[i - 1].source_offset,
                record->stage, record->hash, record->source_length,
                source) >= 0)
            return 0;
    }
    if (expected != header->total_size)
        return 0;
    out->bytes = bytes;
    out->size = length;
    out->count = header->entry_count;
    out->records = records;
    return 1;
}

static const shader_bundle_record* shader_bundle_find(
    const shader_bundle_view* view, u32 stage, const char* source,
    u32 source_length, u64 hash)
{
    u32 low = 0, high;
    if (!view || !view->bytes || (!source && source_length) ||
        source_length > SHADER_BUNDLE_MAX_SOURCE)
        return NULL;
    high = view->count;
    while (low < high) {
        const u32 middle = low + (high - low) / 2u;
        const shader_bundle_record* record = &view->records[middle];
        if (record->stage < stage ||
            (record->stage == stage && record->hash < hash) ||
            (record->stage == stage && record->hash == hash &&
             record->source_length < source_length))
            low = middle + 1u;
        else
            high = middle;
    }
    while (low < view->count) {
        const shader_bundle_record* record = &view->records[low++];
        if (record->stage != stage || record->hash != hash ||
            record->source_length != source_length)
            break;
        if (!source_length || !memcmp(view->bytes + record->source_offset,
                    source, source_length))
            return record;
    }
    return NULL;
}

static int shader_bundle_serialize(
    shader_bundle_item* items, u32 count, u8** out_data, size_t* out_size)
{
    shader_bundle_header* header;
    shader_bundle_record* records;
    size_t total, data_offset;
    u32 i, unique_count;
    u8* bytes;
    if (!out_data || !out_size) return 0;
    *out_data = NULL;
    *out_size = 0;
    if (count > SHADER_BUNDLE_MAX_MERGE_ITEMS || (count && !items)) return 0;
    for (i = 0; i < count; ++i) {
        const shader_bundle_item* item = &items[i];
        if ((item->stage != (u32)'V' && item->stage != (u32)'P') ||
            (!item->source && item->source_length) || !item->blob ||
            item->source_length > SHADER_BUNDLE_MAX_SOURCE ||
            !item->blob_length || item->blob_length > SHADER_BUNDLE_MAX_BLOB ||
            shader_bundle_hash(item->source, item->source_length) != item->hash)
            return 0;
    }
    qsort(items, count, sizeof(*items), shader_bundle_item_compare);
    unique_count = 0;
    for (i = 0; i < count; ++i) {
        if (unique_count && shader_bundle_item_compare(
                &items[unique_count - 1u], &items[i]) == 0) {
            const shader_bundle_item* previous = &items[unique_count - 1u];
            if (previous->blob_length != items[i].blob_length ||
                memcmp(previous->blob, items[i].blob, previous->blob_length))
                return 0;
            continue;
        }
        if (unique_count && items[unique_count - 1u].stage == items[i].stage &&
            items[unique_count - 1u].hash == items[i].hash &&
            items[unique_count - 1u].source_length == items[i].source_length)
            return 0; /* same hash key with distinct bytes: refuse ambiguity */
        if (unique_count != i) items[unique_count] = items[i];
        ++unique_count;
        if (unique_count > SHADER_BUNDLE_MAX_ENTRIES) return 0;
    }
    data_offset = sizeof(shader_bundle_header) +
        (size_t)unique_count * sizeof(shader_bundle_record);
    total = data_offset;
    for (i = 0; i < unique_count; ++i) {
        if (items[i].source_length > SHADER_BUNDLE_MAX_BYTES - total)
            return 0;
        total += items[i].source_length;
        if (items[i].blob_length > SHADER_BUNDLE_MAX_BYTES - total)
            return 0;
        total += items[i].blob_length;
    }
    if (total > SHADER_BUNDLE_MAX_BYTES || total > 0xffffffffu)
        return 0;
    bytes = (u8*)calloc(1, total ? total : sizeof(shader_bundle_header));
    if (!bytes) return 0;
    header = (shader_bundle_header*)bytes;
    memcpy(header->magic, SHADER_BUNDLE_MAGIC, 8);
    header->schema_version = SHADER_BUNDLE_SCHEMA_VERSION;
    header->disk_cache_version = SHADER_DISK_CACHE_VERSION;
    header->compiler_tag = SHADER_BUNDLE_COMPILER_TAG;
    header->entry_count = unique_count;
    header->entry_size = sizeof(shader_bundle_record);
    header->total_size = (u32)total;
    header->index_offset = sizeof(shader_bundle_header);
    header->data_offset = (u32)data_offset;
    records = (shader_bundle_record*)(bytes + header->index_offset);
    total = data_offset;
    for (i = 0; i < unique_count; ++i) {
        shader_bundle_record* record = &records[i];
        const shader_bundle_item* item = &items[i];
        record->stage = item->stage;
        record->hash = item->hash;
        record->source_length = item->source_length;
        record->blob_length = item->blob_length;
        record->source_offset = (u32)total;
        if (item->source_length)
            memcpy(bytes + total, item->source, item->source_length);
        total += item->source_length;
        record->blob_offset = (u32)total;
        memcpy(bytes + total, item->blob, item->blob_length);
        record->blob_hash = shader_bundle_blob_hash(
            bytes + total, item->blob_length);
        total += item->blob_length;
    }
    *out_data = bytes;
    *out_size = total;
    return 1;
}
/* END RSX SHADER BUNDLE */

static u8* g_shader_bundle_bytes;
static shader_bundle_view g_shader_bundle;
static volatile LONG g_shader_bundle_dump_state;
static volatile LONG64 g_shader_bundle_hits;
static volatile LONG64 g_shader_bundle_misses;
static volatile LONG64 g_shader_bundle_fallbacks;
static volatile LONG64 g_shader_bundle_saved_bytes;
static volatile LONG g_shader_bundle_saved_entries;

static int shader_bundle_path(char path[MAX_PATH])
{
    const int length = snprintf(
        path, MAX_PATH, "%s\\shader_cache.bundle", g_ld_shader_disk_dir);
    return length > 0 && length < MAX_PATH;
}

/* BEGIN RSX SHADER BUNDLE PERSIST */
/* Return 1 for a valid existing bundle, 0 if absent, and -1 for an existing
 * but unreadable/invalid bundle. Callers never overwrite the latter. */
static int shader_bundle_read_file(
    const char* path, u8** data, size_t* size, shader_bundle_view* view)
{
    HANDLE file;
    LARGE_INTEGER file_size;
    u8* bytes;
    DWORD got;
    size_t offset = 0;
    if (data) *data = NULL;
    if (size) *size = 0;
    if (view) memset(view, 0, sizeof(*view));
    if (!data || !size || !view) return -1;
    file = CreateFileA(path, GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
        NULL);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND
            ? 0 : -1;
    }
    if (!GetFileSizeEx(file, &file_size) || file_size.QuadPart < 0 ||
        (u64)file_size.QuadPart > SHADER_BUNDLE_MAX_BYTES) {
        CloseHandle(file);
        return -1;
    }
    bytes = (u8*)malloc((size_t)file_size.QuadPart);
    if (!bytes) {
        CloseHandle(file);
        return -1;
    }
    while (offset < (size_t)file_size.QuadPart) {
        const DWORD request = (DWORD)(((size_t)file_size.QuadPart - offset) >
            1024u * 1024u ? 1024u * 1024u :
            (size_t)file_size.QuadPart - offset);
        if (!ReadFile(file, bytes + offset, request, &got, NULL) ||
            !got || got > request) {
            free(bytes);
            CloseHandle(file);
            return -1;
        }
        offset += got;
    }
    CloseHandle(file);
    if (!shader_bundle_parse(bytes, offset, view)) {
        free(bytes);
        return -1;
    }
    *data = bytes;
    *size = offset;
    return 1;
}

static int shader_bundle_lock_file(
    const char* path, HANDLE* lock_file, OVERLAPPED* lock_state)
{
    char lock_path[MAX_PATH];
    const int length = snprintf(lock_path, sizeof(lock_path), "%s.lock", path);
    ULONGLONG start;
    if (length <= 0 || length >= (int)sizeof(lock_path)) return 0;
    *lock_file = CreateFileA(lock_path, GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, NULL);
    if (*lock_file == INVALID_HANDLE_VALUE) return 0;
    memset(lock_state, 0, sizeof(*lock_state));
    start = GetTickCount64();
    for (;;) {
        if (LockFileEx(*lock_file,
                LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY,
                0, 1, 0, lock_state))
            return 1;
        if (GetLastError() != ERROR_LOCK_VIOLATION ||
            GetTickCount64() - start >= 5000u) {
            CloseHandle(*lock_file);
            *lock_file = INVALID_HANDLE_VALUE;
            return 0;
        }
        Sleep(10);
    }
}

static int shader_bundle_persist_file(
    const char* path, const shader_bundle_item* incoming, u32 incoming_count,
    u32* saved_entries, size_t* saved_bytes)
{
    HANDLE lock_file = INVALID_HANDLE_VALUE;
    OVERLAPPED lock_state;
    HANDLE file = INVALID_HANDLE_VALUE;
    char temporary[MAX_PATH] = {0};
    u8* old_bytes = NULL;
    size_t old_size = 0, output_size = 0;
    shader_bundle_view old_view;
    shader_bundle_item* merged = NULL;
    u8* output = NULL;
    u32 count = 0, i;
    int old_result, success = 0;
    LARGE_INTEGER nonce;
    if (saved_entries) *saved_entries = 0;
    if (saved_bytes) *saved_bytes = 0;
    if (!path || incoming_count > SHADER_BUNDLE_MAX_ENTRIES ||
        (incoming_count && !incoming) ||
        !shader_bundle_lock_file(path, &lock_file, &lock_state))
        return 0;

    old_result = shader_bundle_read_file(path, &old_bytes, &old_size, &old_view);
    if (old_result < 0)
        goto done; /* preserve a corrupt/unreadable archive for diagnosis */
    merged = (shader_bundle_item*)calloc(
        SHADER_BUNDLE_MAX_MERGE_ITEMS, sizeof(*merged));
    if (!merged) goto done;
    if (old_result == 1) {
        for (i = 0; i < old_view.count; ++i) {
            const shader_bundle_record* record = &old_view.records[i];
            merged[count].stage = record->stage;
            merged[count].hash = record->hash;
            merged[count].source_length = record->source_length;
            merged[count].blob_length = record->blob_length;
            merged[count].source = old_view.bytes + record->source_offset;
            merged[count].blob = old_view.bytes + record->blob_offset;
            ++count;
        }
    }
    if (incoming_count)
        memcpy(merged + count, incoming,
            (size_t)incoming_count * sizeof(*incoming));
    count += incoming_count;
    if (!shader_bundle_serialize(merged, count, &output, &output_size))
        goto done;

    QueryPerformanceCounter(&nonce);
    {
        const int length = snprintf(temporary, sizeof(temporary),
            "%s.tmp.%lu.%08lX", path, (unsigned long)GetCurrentProcessId(),
            (unsigned long)nonce.LowPart);
        if (length <= 0 || length >= (int)sizeof(temporary)) goto done;
    }
    file = CreateFileA(temporary, GENERIC_WRITE, 0, NULL, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, NULL);
    if (file == INVALID_HANDLE_VALUE) goto done;
    {
        size_t offset = 0;
        while (offset < output_size) {
            DWORD wrote = 0;
            const DWORD request = (DWORD)((output_size - offset) >
                1024u * 1024u ? 1024u * 1024u : output_size - offset);
            if (!WriteFile(file, output + offset, request, &wrote, NULL) ||
                !wrote || wrote > request)
                goto done;
            offset += wrote;
        }
    }
    if (!FlushFileBuffers(file)) goto done;
    if (!CloseHandle(file)) goto done;
    file = INVALID_HANDLE_VALUE;
    if (!MoveFileExA(temporary, path,
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        goto done;
    if (saved_entries)
        *saved_entries = ((const shader_bundle_header*)output)->entry_count;
    if (saved_bytes) *saved_bytes = output_size;
    success = 1;
done:
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    if (!success && temporary[0]) DeleteFileA(temporary);
    free(output);
    free(merged);
    free(old_bytes);
    if (lock_file != INVALID_HANDLE_VALUE) {
        UnlockFileEx(lock_file, 0, 1, 0, &lock_state);
        CloseHandle(lock_file);
    }
    return success;
}
/* END RSX SHADER BUNDLE PERSIST */

static void shader_bundle_load_initial(void)
{
    char path[MAX_PATH];
    u8* bytes = NULL;
    size_t size = 0;
    shader_bundle_view view;
    LARGE_INTEGER begin, end, frequency;
    const int64_t started = QueryPerformanceCounter(&begin) ? begin.QuadPart : 0;
    if (!shader_disk_cache_prepare() || !shader_bundle_path(path)) {
        fprintf(stderr,
            "[shader-cache-bundle-init] status=disabled entries=0 bytes=0 "
            "read_ms=0.000 schema=%u compiler_tag=%08X\n",
            SHADER_BUNDLE_SCHEMA_VERSION, SHADER_BUNDLE_COMPILER_TAG);
        return;
    }
    const int result = shader_bundle_read_file(path, &bytes, &size, &view);
    if (result < 0) {
        fprintf(stderr,
            "[shader-cache-bundle] ignored invalid/unreadable archive; "
            "legacy per-file cache remains enabled\n");
    } else if (result == 0) {
        fprintf(stderr,
            "[shader-cache-bundle] absent; legacy per-file cache remains enabled\n");
    } else {
        g_shader_bundle_bytes = bytes;
        g_shader_bundle = view;
    }
    QueryPerformanceCounter(&end);
    QueryPerformanceFrequency(&frequency);
    fprintf(stderr,
        "[shader-cache-bundle-init] status=%s entries=%u bytes=%llu "
        "read_ms=%.3f schema=%u compiler_tag=%08X\n",
        result == 1 ? "loaded" : result == 0 ? "absent" : "rejected",
        result == 1 ? view.count : 0,
        (unsigned long long)(result == 1 ? size : 0),
        started && end.QuadPart >= started && frequency.QuadPart > 0
            ? 1000.0 * (double)(end.QuadPart - started) /
                (double)frequency.QuadPart : 0.0,
        SHADER_BUNDLE_SCHEMA_VERSION, SHADER_BUNDLE_COMPILER_TAG);
}

static ID3DBlob* shader_bundle_load_blob(
    u32 stage, const char* source, u32 source_length, u64 hash)
{
    const shader_bundle_record* record = shader_bundle_find(
        &g_shader_bundle, stage, source, source_length, hash);
    ID3DBlob* blob = NULL;
    if (!record) {
        InterlockedIncrement64(&g_shader_bundle_misses);
        return NULL;
    }
    if (FAILED(D3DCreateBlob(record->blob_length, &blob)) || !blob) {
        InterlockedIncrement64(&g_shader_bundle_misses);
        return NULL;
    }
    memcpy(blob->lpVtbl->GetBufferPointer(blob),
        g_shader_bundle.bytes + record->blob_offset, record->blob_length);
    InterlockedIncrement64(&g_shader_bundle_hits);
    return blob;
}

static void shader_bundle_append_cache(
    shader_bundle_item* items, u32* count, const shader_blob_cache_t* cache,
    u32 stage, u32 capacity)
{
    u32 i;
    for (i = 0; i < cache->count && *count < capacity; ++i) {
        const shader_blob_t* entry = &cache->entries[i];
        const size_t blob_length = entry->blob
            ? entry->blob->lpVtbl->GetBufferSize(entry->blob) : 0;
        const char* blob_bytes = entry->blob
            ? (const char*)entry->blob->lpVtbl->GetBufferPointer(entry->blob) : NULL;
        if (!entry->source || !blob_bytes || !blob_length ||
            entry->source_length > SHADER_BUNDLE_MAX_SOURCE ||
            blob_length > SHADER_BUNDLE_MAX_BLOB)
            continue;
        items[*count].stage = stage;
        items[*count].hash = entry->hash;
        items[*count].source_length = entry->source_length;
        items[*count].blob_length = (u32)blob_length;
        items[*count].source = (const u8*)entry->source;
        items[*count].blob = (const u8*)blob_bytes;
        ++*count;
    }
}

static int shader_bundle_write_merged(void)
{
    char path[MAX_PATH];
    shader_bundle_item* items;
    u32 count = 0, saved_entries = 0;
    size_t saved_bytes = 0;
    int success;
    if (!shader_disk_cache_prepare() || !shader_bundle_path(path))
        return 0;
    items = (shader_bundle_item*)calloc(
        SHADER_BUNDLE_MAX_ENTRIES, sizeof(*items));
    if (!items) return 0;
    shader_bundle_append_cache(items, &count, &g.vs_blobs, (u32)'V',
        SHADER_BUNDLE_MAX_ENTRIES);
    shader_bundle_append_cache(items, &count, &g.ps_blobs, (u32)'P',
        SHADER_BUNDLE_MAX_ENTRIES);
    success = shader_bundle_persist_file(
        path, items, count, &saved_entries, &saved_bytes);
    if (success) {
        InterlockedExchange64(&g_shader_bundle_saved_bytes,
            (LONG64)saved_bytes);
        InterlockedExchange(&g_shader_bundle_saved_entries,
            (LONG)saved_entries);
    }
    free(items);
    return success;
}

void rsx_live_draw_dump_shader_cache(void)
{
    rsx_live_draw_finish_pipeline_recipes(2000);
    LARGE_INTEGER begin, end, frequency;
    if (!g.ready) return;
    if (InterlockedCompareExchange(&g_shader_bundle_dump_state, 1, 0) != 0)
        return;
    QueryPerformanceCounter(&begin);
    const int success = shader_bundle_write_merged();
    QueryPerformanceCounter(&end);
    QueryPerformanceFrequency(&frequency);
    fprintf(stderr,
        "[shader-cache-bundle-save] status=%s entries=%u bytes=%llu "
        "hits=%llu misses=%llu legacy_fallbacks=%llu elapsed_ms=%.3f\n",
        success ? "saved" : "skipped",
        success ? (u32)InterlockedCompareExchange(
            &g_shader_bundle_saved_entries, 0, 0) : 0,
        (unsigned long long)InterlockedCompareExchange64(
            &g_shader_bundle_saved_bytes, 0, 0),
        (unsigned long long)InterlockedCompareExchange64(
            &g_shader_bundle_hits, 0, 0),
        (unsigned long long)InterlockedCompareExchange64(
            &g_shader_bundle_misses, 0, 0),
        (unsigned long long)InterlockedCompareExchange64(
            &g_shader_bundle_fallbacks, 0, 0),
        frequency.QuadPart > 0
            ? 1000.0 * (double)(end.QuadPart - begin.QuadPart) /
                (double)frequency.QuadPart : -1.0);
    /* This is an orderly-exit hook; free the startup index before process
     * teardown so merging does not retain both archive generations. */
    free(g_shader_bundle_bytes);
    g_shader_bundle_bytes = NULL;
    memset(&g_shader_bundle, 0, sizeof(g_shader_bundle));
    InterlockedExchange(&g_shader_bundle_dump_state, success ? 2 : 0);
}

/* BEGIN RSX SHADER BUNDLE SHUTDOWN
 * Terminal, renderer-owner operation. Transfer the cache's existing owned
 * source allocations and blob references; no shader payload copies or disk
 * access occur on the owner. A timed-out worker never references renderer
 * state, so display/GPU teardown can proceed independently. */
static void shader_blob_cache_release(shader_blob_cache_t* cache);
typedef struct shader_bundle_shutdown_job {
    char path[MAX_PATH];
    shader_blob_cache_t vs;
    shader_blob_cache_t ps;
} shader_bundle_shutdown_job;

static DWORD WINAPI shader_bundle_shutdown_worker(void* argument)
{
    shader_bundle_shutdown_job* job = (shader_bundle_shutdown_job*)argument;
    shader_bundle_item* items = (shader_bundle_item*)calloc(
        SHADER_BUNDLE_MAX_ENTRIES, sizeof(*items));
    u32 count = 0, entries = 0;
    size_t bytes = 0;
    int saved = 0;
    if (items) {
        shader_bundle_append_cache(items, &count, &job->vs, (u32)'V',
            SHADER_BUNDLE_MAX_ENTRIES);
        shader_bundle_append_cache(items, &count, &job->ps, (u32)'P',
            SHADER_BUNDLE_MAX_ENTRIES);
        saved = shader_bundle_persist_file(job->path, items, count,
            &entries, &bytes);
    }
    free(items);
    shader_blob_cache_release(&job->vs);
    shader_blob_cache_release(&job->ps);
    free(job);
    /* Only process-lifetime status counters are shared. Never log from this
     * worker: CRT exit must not wait on its stdio lock after a timeout. */
    if (saved) {
        InterlockedExchange(&g_shader_bundle_saved_entries, (LONG)entries);
        InterlockedExchange64(&g_shader_bundle_saved_bytes, (LONG64)bytes);
    }
    InterlockedExchange(&g_shader_bundle_dump_state, saved ? 2 : 3);
    return saved ? 1u : 0u;
}

static void ld_compile_pool_finish(void);

int rsx_live_draw_finish_shader_bundle(unsigned timeout_ms)
{
    const ULONGLONG began = GetTickCount64();
    shader_bundle_shutdown_job* job;
    HANDLE thread;
    DWORD result = 0;
    if (!g.ready || g_ld_shader_disk_ready != 1) return 1;
    const LONG prior = InterlockedCompareExchange(
        &g_shader_bundle_dump_state, 1, 0);
    if (prior != 0) return prior == 2;
    /* No more draws follow: keep finished background compiles in the
     * bundle and disk cache, and stop the workers before the caches move. */
    ld_compile_pool_finish();
    job = (shader_bundle_shutdown_job*)calloc(1, sizeof(*job));
    if (!job || !shader_bundle_path(job->path)) {
        free(job);
        InterlockedExchange(&g_shader_bundle_dump_state, 0);
        return 0;
    }
    memcpy(&job->vs, &g.vs_blobs, sizeof(job->vs));
    memcpy(&job->ps, &g.ps_blobs, sizeof(job->ps));
    memset(&g.vs_blobs, 0, sizeof(g.vs_blobs));
    memset(&g.ps_blobs, 0, sizeof(g.ps_blobs));
    thread = CreateThread(NULL, 0, shader_bundle_shutdown_worker, job, 0, NULL);
    if (!thread) {
        /* No worker acquired ownership. Leave a retryable original cache. */
        memcpy(&g.vs_blobs, &job->vs, sizeof(g.vs_blobs));
        memcpy(&g.ps_blobs, &job->ps, sizeof(g.ps_blobs));
        free(job);
        InterlockedExchange(&g_shader_bundle_dump_state, 0);
        return 0;
    }
    const ULONGLONG elapsed = GetTickCount64() - began;
    const DWORD remaining = elapsed >= timeout_ms ? 0 :
        timeout_ms - (DWORD)elapsed;
    const DWORD waited = WaitForSingleObject(thread, remaining);
    const int saved = waited == WAIT_OBJECT_0 &&
        GetExitCodeThread(thread, &result) && result == 1;
    CloseHandle(thread);
    /* On timeout the detached job owns everything it uses. Do not terminate
     * it, free it, or unload this module until it finishes/process exits. */
    fprintf(stderr, "[shader-cache-bundle-shutdown] status=%s entries=%u "
        "bytes=%llu elapsed_ms=%llu\n",
        saved ? "saved" : waited == WAIT_TIMEOUT ? "timeout" : "failed",
        saved ? (u32)InterlockedCompareExchange(
            &g_shader_bundle_saved_entries, 0, 0) : 0,
        saved ? (unsigned long long)InterlockedCompareExchange64(
            &g_shader_bundle_saved_bytes, 0, 0) : 0,
        (unsigned long long)(GetTickCount64() - began));
    return saved;
}
/* END RSX SHADER BUNDLE SHUTDOWN */

static HRESULT shader_disk_create_blob(size_t size, ID3DBlob** blob)
{
#if defined(YZ_PERF_PROFILE)
    const LONGLONG begin = ld_profile_qpc();
#endif
    const HRESULT result = D3DCreateBlob(size, blob);
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.shader_blob_create_qpc += ld_profile_qpc() - begin;
#endif
    return result;
}

#if defined(YZ_PERF_PROFILE)
static size_t shader_disk_cache_load_fread(
    void* buffer, size_t size, size_t count, FILE* file)
{
    const LONGLONG begin = ld_profile_qpc();
    ++g_ld_profile.total.shader_disk_load_read_calls;
    const size_t result = fread(buffer, size, count, file);
    g_ld_profile.total.shader_disk_load_read_qpc +=
        ld_profile_qpc() - begin;
    return result;
}
#else
#define shader_disk_cache_load_fread fread
#endif

static ID3DBlob* shader_disk_cache_load_impl(
    u32 stage, const char* source, u32 source_length, u64 hash)
{
    char path[MAX_PATH];
    const u32 stage_index = shader_disk_cache_stage_index(stage);
    if (!shader_disk_cache_path(path, stage, hash, source_length))
        return NULL;

    {
        ID3DBlob* bundle_blob = shader_bundle_load_blob(
            stage, source, source_length, hash);
        if (bundle_blob) {
            ++g_ld_shader_disk_hits[stage_index];
            return bundle_blob;
        }
        InterlockedIncrement64(&g_shader_bundle_fallbacks);
    }

#if defined(YZ_PERF_PROFILE)
    const LONGLONG open_begin = ld_profile_qpc();
    ++g_ld_profile.total.shader_disk_load_open_calls;
#endif
    FILE* file = fopen(path, "rb");
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.shader_disk_load_open_qpc +=
        ld_profile_qpc() - open_begin;
#endif
    if (!file) {
        const u64 value = ++g_ld_shader_disk_misses[stage_index];
        shader_disk_cache_load_progress(value);
        return NULL;
    }

    shader_disk_cache_header header;
    memset(&header, 0, sizeof(header));
    int valid = shader_disk_cache_load_fread(
        &header, sizeof(header), 1, file) == 1 &&
        header.magic == SHADER_DISK_CACHE_MAGIC &&
        header.version == SHADER_DISK_CACHE_VERSION &&
        header.stage == stage && header.source_hash == hash &&
        header.source_length == source_length && source_length <= 256u * 1024u &&
        header.blob_length > 0 &&
        header.blob_length <= SHADER_DISK_CACHE_MAX_BLOB;
    char* stored_source = NULL;
    ID3DBlob* blob = NULL;
    if (valid) {
        stored_source = (char*)malloc(source_length ? source_length : 1u);
        valid = stored_source != NULL &&
            shader_disk_cache_load_fread(
                stored_source, 1, source_length, file) == source_length &&
            memcmp(stored_source, source, source_length) == 0;
    }
    if (valid) {
        valid = SUCCEEDED(shader_disk_create_blob(header.blob_length, &blob)) && blob &&
            shader_disk_cache_load_fread(
                blob->lpVtbl->GetBufferPointer(blob), 1,
                header.blob_length, file) == header.blob_length;
    }
    free(stored_source);
#if defined(YZ_PERF_PROFILE)
    const LONGLONG close_begin = ld_profile_qpc();
    ++g_ld_profile.total.shader_disk_load_close_calls;
#endif
    fclose(file);
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.shader_disk_load_close_qpc +=
        ld_profile_qpc() - close_begin;
#endif

    if (!valid) {
        if (blob)
            blob->lpVtbl->Release(blob);
        DeleteFileA(path);
        g_ld_shader_disk_rejects++;
        const u64 value = ++g_ld_shader_disk_misses[stage_index];
        shader_disk_cache_load_progress(value);
        return NULL;
    }

    const u64 value = ++g_ld_shader_disk_hits[stage_index];
    shader_disk_cache_load_progress(value);
    return blob;
}

static ID3DBlob* shader_disk_cache_load(
    u32 stage, const char* source, u32 source_length, u64 hash,
    ld_slow_draw_scope* slow_draw)
{
#if defined(YZ_PERF_PROFILE)
    const LONGLONG begin = ld_profile_qpc();
    ++g_ld_profile.total.shader_disk_load_calls;
#endif
    const u64 slow_begin = slow_draw && slow_draw->active
        ? ld_slow_draw_qpc() : 0;
    ID3DBlob* blob = shader_disk_cache_load_impl(stage, source, source_length, hash);
    if (slow_draw && slow_draw->active) {
        const u64 slow_end = ld_slow_draw_qpc();
        if (slow_end >= slow_begin)
            slow_draw->event.shader_disk_load_ticks += slow_end - slow_begin;
    }
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.shader_disk_load_qpc += ld_profile_qpc() - begin;
#endif
    return blob;
}

static void shader_disk_cache_store_impl(
    u32 stage, const char* source, u32 source_length, u64 hash,
    ID3DBlob* blob)
{
    if (!blob || source_length > 256u * 1024u)
        return;
    const size_t blob_length = blob->lpVtbl->GetBufferSize(blob);
    if (!blob_length || blob_length > SHADER_DISK_CACHE_MAX_BLOB)
        return;

    char path[MAX_PATH], temporary[MAX_PATH];
    if (!shader_disk_cache_path(path, stage, hash, source_length))
        return;
    const int temporary_length = snprintf(
        temporary, sizeof(temporary), "%s.tmp.%lu", path,
        (unsigned long)GetCurrentProcessId());
    if (temporary_length <= 0 || temporary_length >= sizeof(temporary))
        return;

    shader_disk_cache_header header;
    memset(&header, 0, sizeof(header));
    header.magic = SHADER_DISK_CACHE_MAGIC;
    header.version = SHADER_DISK_CACHE_VERSION;
    header.stage = stage;
    header.source_length = source_length;
    header.blob_length = (u32)blob_length;
    header.source_hash = hash;

    FILE* file = fopen(temporary, "wb");
    if (!file)
        return;
    const int wrote = fwrite(&header, sizeof(header), 1, file) == 1 &&
        fwrite(source, 1, source_length, file) == source_length &&
        fwrite(blob->lpVtbl->GetBufferPointer(blob), 1,
               blob_length, file) == blob_length &&
        fflush(file) == 0;
    fclose(file);
    if (!wrote || !MoveFileExA(
            temporary, path,
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileA(temporary);
        return;
    }

    const u32 stage_index = shader_disk_cache_stage_index(stage);
    const u64 value = ++g_ld_shader_disk_writes[stage_index];
    shader_disk_cache_progress(value);
}

static void shader_disk_cache_store(
    u32 stage, const char* source, u32 source_length, u64 hash, ID3DBlob* blob)
{
#if defined(YZ_PERF_PROFILE)
    const LONGLONG begin = ld_profile_qpc();
    ++g_ld_profile.total.shader_disk_store_calls;
#endif
    shader_disk_cache_store_impl(stage, source, source_length, hash, blob);
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.shader_disk_store_qpc += ld_profile_qpc() - begin;
#endif
}

static u64 ld_hash_structural_render_state(
    const render_state_t* state, u64 hash)
{
#define LD_HASH_RENDER_FIELD(name) \
    hash = fnv1a(&state->name, sizeof(state->name), hash)
    /* Alpha payload is deliberately absent. Enable and compare mode still
     * select distinct shader/PSO behavior. Every other D3D12 render-state
     * field is listed explicitly so struct padding can never become identity. */
    LD_HASH_RENDER_FIELD(alpha_test_enable);
    LD_HASH_RENDER_FIELD(alpha_func);
    LD_HASH_RENDER_FIELD(blend_enable);
    LD_HASH_RENDER_FIELD(sf_rgb);
    LD_HASH_RENDER_FIELD(df_rgb);
    LD_HASH_RENDER_FIELD(sf_a);
    LD_HASH_RENDER_FIELD(df_a);
    LD_HASH_RENDER_FIELD(eq_rgb);
    LD_HASH_RENDER_FIELD(eq_a);
    LD_HASH_RENDER_FIELD(depth_test);
    LD_HASH_RENDER_FIELD(depth_write);
    LD_HASH_RENDER_FIELD(depth_func);
    LD_HASH_RENDER_FIELD(depth_clip);
    if (!g_ld_bias_list) {
        LD_HASH_RENDER_FIELD(bias_factor);
        LD_HASH_RENDER_FIELD(bias_units);
    }
    LD_HASH_RENDER_FIELD(cull_enable);
    LD_HASH_RENDER_FIELD(cull_face);
    LD_HASH_RENDER_FIELD(front_face);
    LD_HASH_RENDER_FIELD(color_mask);
    LD_HASH_RENDER_FIELD(rt_fp16);
    LD_HASH_RENDER_FIELD(rt_count);
    LD_HASH_RENDER_FIELD(stencil_enable);
    LD_HASH_RENDER_FIELD(stencil_two_sided);
    LD_HASH_RENDER_FIELD(s_func);
    LD_HASH_RENDER_FIELD(s_func_mask);
    LD_HASH_RENDER_FIELD(s_write_mask);
    LD_HASH_RENDER_FIELD(s_fail);
    LD_HASH_RENDER_FIELD(s_zfail);
    LD_HASH_RENDER_FIELD(s_zpass);
    LD_HASH_RENDER_FIELD(bs_func);
    LD_HASH_RENDER_FIELD(bs_fail);
    LD_HASH_RENDER_FIELD(bs_zfail);
    LD_HASH_RENDER_FIELD(bs_zpass);
#undef LD_HASH_RENDER_FIELD
    return hash;
}

/*
 * PSO identity includes render state, but D3DCompile only consumes the final
 * generated shader text.  Keep those cache boundaries separate: one exact
 * HLSL program is compiled once and its bytecode is reused by every PSO state
 * variant that references it.  The source bytes are retained for collision-
 * safe equality; the 64-bit hash is only an index accelerator.
 */
static ID3DBlob* shader_blob_cache_find(
    shader_blob_cache_t* cache, const char* source, u32 source_length,
    u64 hash, int* post_boundary_hit, int* hash_seen)
{
    if (post_boundary_hit)
        *post_boundary_hit = 0;
    if (hash_seen)
        *hash_seen = 0;
    for (u32 i = 0; i < cache->count; i++) {
        shader_blob_t* entry = &cache->entries[i];
        if (entry->hash != hash)
            continue;
        if (hash_seen)
            *hash_seen = 1;
        if (
            entry->source_length != source_length ||
            memcmp(entry->source, source, source_length) != 0)
            continue;
        if (post_boundary_hit && i >= FORMER_MAX_SHADER_BLOBS)
            *post_boundary_hit = 1;
        entry->blob->lpVtbl->AddRef(entry->blob);
        return entry->blob;
    }
    return NULL;
}

typedef enum {
    SHADER_BLOB_INSERT_SKIPPED = 0,
    SHADER_BLOB_INSERTED,
    SHADER_BLOB_INSERT_FULL
} shader_blob_insert_result;

static shader_blob_insert_result shader_blob_cache_insert(
    shader_blob_cache_t* cache, const char* source, u32 source_length,
    u64 hash, ID3DBlob* blob)
{
    if (!blob)
        return SHADER_BLOB_INSERT_SKIPPED;
    if (cache->count >= MAX_SHADER_BLOBS)
        return SHADER_BLOB_INSERT_FULL;
    char* source_copy = (char*)malloc((size_t)source_length + 1u);
    if (!source_copy)
        return SHADER_BLOB_INSERT_SKIPPED;
    memcpy(source_copy, source, source_length);
    source_copy[source_length] = '\0';
    shader_blob_t* entry = &cache->entries[cache->count++];
    entry->hash = hash;
    entry->source_length = source_length;
    entry->source = source_copy;
    entry->blob = blob;
    blob->lpVtbl->AddRef(blob);
    cache->retained_source_bytes += source_length;
    cache->retained_blob_bytes += blob->lpVtbl->GetBufferSize(blob);
    return SHADER_BLOB_INSERTED;
}

static void shader_blob_cache_insert_accounted(
    shader_blob_cache_t* cache, const char* source, u32 source_length,
    u64 hash, ID3DBlob* blob, u32 stage, int hash_seen)
{
    const u32 count_before = cache->count;
    const shader_blob_insert_result result = shader_blob_cache_insert(
        cache, source, source_length, hash, blob);
#if defined(YZ_PERF_PROFILE)
    if (stage == 'V') {
        if (result == SHADER_BLOB_INSERTED) {
            g_ld_profile.total.vs_blob_inserts++;
            if (count_before >= FORMER_MAX_SHADER_BLOBS && !hash_seen)
                g_ld_profile.total.vs_post_boundary_distinct++;
        } else if (result == SHADER_BLOB_INSERT_FULL) {
            g_ld_profile.total.vs_blob_full_rejects++;
        }
    } else {
        if (result == SHADER_BLOB_INSERTED) {
            g_ld_profile.total.ps_blob_inserts++;
            if (count_before >= FORMER_MAX_SHADER_BLOBS && !hash_seen)
                g_ld_profile.total.ps_post_boundary_distinct++;
        } else if (result == SHADER_BLOB_INSERT_FULL) {
            g_ld_profile.total.ps_blob_full_rejects++;
        }
    }
#else
    (void)count_before;
    (void)result;
    (void)stage;
    (void)hash_seen;
#endif
}

static void shader_blob_cache_release(shader_blob_cache_t* cache)
{
    for (u32 i = 0; i < cache->count; i++) {
        shader_blob_t* entry = &cache->entries[i];
        if (entry->blob)
            entry->blob->lpVtbl->Release(entry->blob);
        free(entry->source);
    }
    memset(cache, 0, sizeof(*cache));
}

#if defined(YZ_PERF_PROFILE)
static void ld_profile_note_hlsl(
    const char* hlsl, u64 hashes[MAX_SHADER_BLOBS], u32* count, u64* unique)
{
    const size_t length = strlen(hlsl);
    const u64 hash = fnv1a(
        hlsl, (u32)length, 1469598103934665603ull);
    for (u32 i = 0; i < *count; i++)
        if (hashes[i] == hash)
            return;
    if (*count < MAX_SHADER_BLOBS)
        hashes[(*count)++] = hash;
    (*unique)++;
}

static int ld_profile_note_hash(
    u64 hash, u64 hashes[LD_VARIANT_SET_CAPACITY], u32* count)
{
    if (!hash)
        hash = 1;
    u32 slot = (u32)hash & (LD_VARIANT_SET_CAPACITY - 1u);
    for (u32 probe = 0; probe < LD_VARIANT_SET_CAPACITY; ++probe) {
        if (hashes[slot] == hash)
            return 0;
        if (hashes[slot] == 0) {
            hashes[slot] = hash;
            (*count)++;
            return 1;
        }
        slot = (slot + 1u) & (LD_VARIANT_SET_CAPACITY - 1u);
    }
    g_ld_profile.ps_variant_tracking_overflow++;
    return 0;
}

static void ld_profile_note_fp_variants(
    const u8* fp_uc, u32 fp_size, u32 fp_ctrl_key, u32 cube_mask,
    const render_state_t* state)
{
    const u64 seed = 1469598103934665603ull;
    u64 raw_constant = fnv1a(fp_uc, fp_size, seed);
    u64 raw_exact = raw_constant;
    u64 canonical = rsx_fp_structural_hash(fp_uc, fp_size, seed);
    if (!canonical)
        return;

    const u32 alpha_enable = state->alpha_test_enable ? 1u : 0u;
    const u32 alpha_func = alpha_enable ? state->alpha_func : 0u;
#define LD_HASH_FP_SOURCE_FIELD(value) do { \
    const u32 _field = (value); \
    raw_exact = fnv1a(&_field, sizeof(_field), raw_exact); \
    raw_constant = fnv1a( \
        &_field, sizeof(_field), raw_constant); \
    canonical = fnv1a(&_field, sizeof(_field), canonical); \
} while (0)
    LD_HASH_FP_SOURCE_FIELD(fp_ctrl_key);
    LD_HASH_FP_SOURCE_FIELD(cube_mask);
    LD_HASH_FP_SOURCE_FIELD(alpha_enable);
    LD_HASH_FP_SOURCE_FIELD(alpha_func);
#undef LD_HASH_FP_SOURCE_FIELD

    float alpha_ref = 0.0f;
    if (alpha_enable && alpha_func != 0x0207u) {
        alpha_ref = rsx_fp_alpha_ref(
            state->alpha_ref_raw, state->alpha_ref_format);
        raw_exact = fnv1a(
            &alpha_ref, sizeof(alpha_ref), raw_exact);
    }

    const int new_raw_constant = ld_profile_note_hash(
        raw_constant, g_ld_profile.ps_raw_constant_hashes,
        &g_ld_profile.n_ps_raw_constant_hashes);
    const int new_raw_exact = ld_profile_note_hash(
        raw_exact, g_ld_profile.ps_raw_exact_hashes,
        &g_ld_profile.n_ps_raw_exact_hashes);
    if (new_raw_constant || new_raw_exact) {
        u64 literal = rsx_fp_literal_source_hash(
            fp_uc, fp_size, seed);
        literal = fnv1a(
            &fp_ctrl_key, sizeof(fp_ctrl_key), literal);
        literal = fnv1a(
            &cube_mask, sizeof(cube_mask), literal);
        literal = fnv1a(
            &alpha_enable, sizeof(alpha_enable), literal);
        literal = fnv1a(
            &alpha_func, sizeof(alpha_func), literal);
        if (new_raw_constant)
            ld_profile_note_hash(
                literal,
                g_ld_profile.ps_constant_specialized_hashes,
                &g_ld_profile.n_ps_constant_specialized_hashes);
        if (new_raw_exact) {
            u64 exact_source = literal;
            if (alpha_enable && alpha_func != 0x0207u) {
                char alpha_literal[64];
                const int length = snprintf(
                    alpha_literal, sizeof(alpha_literal), "%.9g",
                    (double)alpha_ref);
                if (length > 0 &&
                    (u32)length < sizeof(alpha_literal))
                    exact_source = fnv1a(
                        alpha_literal, (u32)length, exact_source);
            }
            ld_profile_note_hash(
                exact_source, g_ld_profile.ps_exact_source_hashes,
                &g_ld_profile.n_ps_exact_source_hashes);
        }
    }
    ld_profile_note_hash(
        canonical, g_ld_profile.ps_canonical_hashes,
        &g_ld_profile.n_ps_canonical_hashes);
}
#endif

#if defined(YZ_PERF_PROFILE)
#define LD_SHADER_PREP(type,name,parameters,expression,field) \
    static type name parameters { \
        const LONGLONG begin=ld_profile_qpc(); \
        const type result=(expression); \
        g_ld_profile.total.field+=ld_profile_qpc()-begin; \
        return result; \
    }
LD_SHADER_PREP(u32,ld_vp_program_size,(const u8* code,u32 bytes),
    rsx_vp_program_size_instrs(code,bytes),vp_prepare_qpc)
LD_SHADER_PREP(int,ld_vp_analyze_inputs,(const u8* code,u32 bytes,rsx_vp_input_analysis* out),
    rsx_vp_analyze_inputs(code,bytes,out),vp_prepare_qpc)
LD_SHADER_PREP(u64,ld_vp_hash,(const u8* code,u32 bytes),
    fnv1a(code,bytes,1469598103934665603ull),vp_prepare_qpc)
LD_SHADER_PREP(u32,ld_fp_program_size,(const u8* code,u32 bytes),
    rsx_fp_program_size(code,bytes),fp_prepare_qpc)
LD_SHADER_PREP(int,ld_fp_collect_constants,(const u8* code,u32 bytes,rsx_fp_constant_block* out),
    rsx_fp_collect_constants(code,bytes,out),fp_prepare_qpc)
LD_SHADER_PREP(u64,ld_fp_structural_hash,(const u8* code,u32 bytes,u64 seed),
    rsx_fp_structural_hash(code,bytes,seed),fp_prepare_qpc)
static rsx_fp_program_plan* ld_fp_program_plan_uncounted(u32 location, u32 offset);
static rsx_fp_program_plan* ld_fp_program_plan(u32 location, u32 offset)
{
    const LONGLONG begin = ld_profile_qpc();
    rsx_fp_program_plan* result = ld_fp_program_plan_uncounted(location, offset);
    g_ld_profile.total.fp_prepare_qpc += ld_profile_qpc() - begin;
    return result;
}
LD_SHADER_PREP(int,ld_fp_plan_constants,
    (const rsx_fp_program_plan* plan,const u8* code,u32 bytes,rsx_fp_constant_block* out),
    rsx_fp_program_plan_constants(plan,code,bytes,out),fp_prepare_qpc)
LD_SHADER_PREP(u64,ld_fp_plan_hash,(rsx_fp_program_plan* plan,u64 seed),
    rsx_fp_program_plan_hash(plan,seed),fp_prepare_qpc)
#undef LD_SHADER_PREP
#else
#define ld_vp_program_size rsx_vp_program_size_instrs
#define ld_vp_analyze_inputs rsx_vp_analyze_inputs
#define ld_vp_hash(code,bytes) fnv1a(code,bytes,1469598103934665603ull)
#define ld_fp_program_size rsx_fp_program_size
#define ld_fp_collect_constants rsx_fp_collect_constants
#define ld_fp_structural_hash rsx_fp_structural_hash
#define ld_fp_program_plan_uncounted ld_fp_program_plan
#define ld_fp_plan_constants rsx_fp_program_plan_constants
#define ld_fp_plan_hash rsx_fp_program_plan_hash
#endif

static u32 vp_txl_unit_mask(const u8* ucode, u32 instrs)
{
#if defined(YZ_PERF_PROFILE)
    const LONGLONG begin=ld_profile_qpc();
#endif
    u32 mask = 0;
    for (u32 i = 0; i < instrs; i++) {
        const u8* p = ucode + i * 16;
        const u32 d1 = (u32)p[4] | ((u32)p[5] << 8) |
                       ((u32)p[6] << 16) | ((u32)p[7] << 24);
        if (((d1 >> 22) & 0x1Fu) != 0x19u) continue;
        const u32 d2 = (u32)p[8] | ((u32)p[9] << 8) |
                       ((u32)p[10] << 16) | ((u32)p[11] << 24);
        mask |= 1u << ((d2 >> 8) & 3u);
    }
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.vp_prepare_qpc+=ld_profile_qpc()-begin;
#endif
    return mask;
}

static void ld_vp_cached_info(const u8* code, u32 bytes, rsx_vp_program_info* out)
{
#if defined(YZ_PERF_PROFILE)
    const LONGLONG begin = ld_profile_qpc();
    const int hit =
#endif
        rsx_vp_program_cache_get(&g_ld_vp_program_cache, code, bytes, out);
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.vp_prepare_qpc += ld_profile_qpc() - begin;
    if (hit) g_ld_profile.total.vp_cache_hits++;
    else g_ld_profile.total.vp_cache_misses++;
#endif
}

static rsx_vertex_pull_payload g_ld_pull_payload;
static int g_ld_pull_active, g_ld_pull_enabled=-1;
static u64 g_ld_pull_draws, g_ld_pull_vertices, g_ld_pull_bytes, g_ld_pull_bypasses;
static void ld_pull_summary(void);
static void ld_pull_update(void)
{
    static const char* control;
    static ULONGLONG next;
    const ULONGLONG now=GetTickCount64();
    int changed=0;
    if (g_ld_pull_enabled<0) {
        const char* option=getenv("RSX_GPU_VERTEX_PULL");
        g_ld_pull_enabled=option && option[0]>='1' && option[0]<='2' && !option[1]
            ? option[0]-'0' : 0;
        control=getenv("RSX_GPU_VERTEX_PULL_FILE"); changed=1;
    }
    if (control && now>=next) {
        next=now+100;
        FILE* file=fopen(control,"r"); unsigned enabled;
        if (file) {
            if (fscanf(file,"%u",&enabled)==1 && enabled<=2 && (int)enabled!=g_ld_pull_enabled) {
                g_ld_pull_enabled=(int)enabled; changed=1;
            }
            fclose(file);
        }
    }
    if (changed) {
        ld_pull_summary();
        LARGE_INTEGER qpc; QueryPerformanceCounter(&qpc);
        fprintf(stderr,"[gpu-vertex-pull-mode] enabled=%d qpc=%lld\n",g_ld_pull_enabled,qpc.QuadPart);
    }
}
static void ld_pull_summary(void)
{
    LARGE_INTEGER qpc; QueryPerformanceCounter(&qpc);
    fprintf(stderr,"[gpu-vertex-pull-summary] enabled=%d qpc=%lld prepared_draws=%llu vertices=%llu upload_bytes=%llu bypasses=%llu\n",
        g_ld_pull_enabled,qpc.QuadPart,g_ld_pull_draws,g_ld_pull_vertices,g_ld_pull_bytes,g_ld_pull_bypasses);
}
#if defined(YZ_PERF_PROFILE)
/* Cumulative counters paired by QPC with the renderer stage CSV. Keep these
 * out of ordinary measurements; subtraction retains all frames in a window. */
static void ld_pull_profile(u32 frame, LONGLONG qpc)
{
    ld_texture_content_profile(frame,qpc);
    rsx_profile_buffer* csv=&g_ld_geometry_csv;
    static int initialized;
    if (!initialized) {
        initialized=1;
        const char* output=getenv("RSX_PROFILE_CSV");
        if (output && *output) {
            char path[4096];
            const int n=snprintf(path,sizeof path,"%s.geometry.csv",output);
            if (n>0 && n<sizeof path && !rsx_profile_buffer_init(csv,path,
                "frame,qpc,enabled,prepared_draws,vertices,raw_upload_bytes,bypasses,total_vertex_upload_bytes\n",32768,256))
                fprintf(stderr,"[profile-buffer] geometry allocation failed\n");
        }
    }
    if (csv->rows) {
        rsx_profile_buffer_printf(csv,"%u,%lld,%d,%llu,%llu,%llu,%llu,%llu\n",frame,qpc,
            g_ld_pull_enabled,g_ld_pull_draws,g_ld_pull_vertices,g_ld_pull_bytes,
            g_ld_pull_bypasses,g_ld_profile.total.vertex_upload_bytes);
    }
}
#endif

/* Shader compile pool (rsx_shader_compile_pool.h). Started on the first
 * compile miss; RSX_SHADER_COMPILE_THREADS=<n> sets the worker count for
 * diagnostics, 0 compiles every shader inline on the renderer thread. */
static rsx_shader_compile_pool g_ld_compile_pool;
static int g_ld_compile_pool_state; /* 0 not started, 1 running, -1 off */

static int ld_compile_pool_on(void)
{
    if (!g_ld_compile_pool_state) {
        const char* configured = getenv("RSX_SHADER_COMPILE_THREADS");
        u32 threads;
        if (configured && *configured) {
            threads = (u32)strtoul(configured, NULL, 10);
        } else {
            const DWORD cpus = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
            threads = cpus >= 8 ? cpus / 2 : 2;
            if (threads > 8) threads = 8;
        }
        const u32 started = threads
            ? rsx_shader_compile_pool_start(&g_ld_compile_pool, threads) : 0;
        g_ld_compile_pool_state = started ? 1 : -1;
        fprintf(stderr, "[shader-prefetch] %u compile workers\n", started);
    }
    return g_ld_compile_pool_state > 0;
}

static void ld_compile_pool_submit(u32 stage, const char* source, u32 length, u64 hash)
{
    if (ld_compile_pool_on())
        rsx_shader_compile_pool_submit(&g_ld_compile_pool, stage, source, length, hash);
}

/* The pool's result when it owns this source, otherwise an inline compile:
 * both are rsx_shader_compile_stage, so the bytecode is the same. */
static HRESULT ld_compile_take(u32 stage, const char* source, u32 length, u64 hash,
                               ID3DBlob** code, ID3DBlob** errors)
{
    HRESULT hr = E_FAIL;
    if (g_ld_compile_pool_state > 0 &&
        rsx_shader_compile_pool_take(&g_ld_compile_pool, stage, source, length, hash,
                                     code, errors, &hr))
        return hr;
    return rsx_shader_compile_stage(stage, source, length, code, errors);
}

static void ld_compile_pool_store(void* user, u32 stage, const char* source, u32 length,
                                  u64 hash, HRESULT hr, ID3DBlob* code)
{
    (void)user; (void)hr;
    if (!code) return;
    shader_blob_cache_t* cache = stage == 'V' ? &g.vs_blobs : &g.ps_blobs;
    int seen = 0;
    ID3DBlob* existing = shader_blob_cache_find(cache, source, length, hash, NULL, &seen);
    if (existing) { existing->lpVtbl->Release(existing); return; }
    shader_disk_cache_store(stage, source, length, hash, code);
    shader_blob_cache_insert_accounted(cache, source, length, hash, code, stage, seen);
}

static void ld_shader_prefetch(void);

static ID3D12PipelineState* build_pso(
    const char* vs_hlsl, const char* ps_hlsl, const render_state_t* rs,
    const rsx_vertex_layout_plan* masked_layout, int packed_offsets,
    ld_slow_draw_scope* slow_draw)
{
    ID3DBlob *vs = NULL, *ps = NULL, *err = NULL;
    static u32 compile_fail_logs = 0;
    static u32 create_fail_logs = 0;
    const u32 vs_length = (u32)strlen(vs_hlsl);
    const u32 ps_length = (u32)strlen(ps_hlsl);
    const u64 vs_hash = fnv1a(
        vs_hlsl, vs_length, 1469598103934665603ull);
    const u64 ps_hash = fnv1a(
        ps_hlsl, ps_length, 1469598103934665603ull);
#if defined(YZ_PERF_PROFILE)
    ld_profile_note_hlsl(
        vs_hlsl, g_ld_profile.vs_hashes, &g_ld_profile.n_vs_hashes,
        &g_ld_profile.total.vs_unique);
    ld_profile_note_hlsl(
        ps_hlsl, g_ld_profile.ps_hashes, &g_ld_profile.n_ps_hashes,
        &g_ld_profile.total.ps_unique);
    g_ld_profile.total.vs_blob_lookups++;
    const LONGLONG vs_lookup_begin = ld_profile_qpc();
#endif
    int vs_post_boundary_hit = 0;
    int vs_hash_seen = 0;
    vs = shader_blob_cache_find(
        &g.vs_blobs, vs_hlsl, vs_length, vs_hash,
        &vs_post_boundary_hit, &vs_hash_seen);
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.vs_blob_lookup_qpc +=
        (u64)(ld_profile_qpc() - vs_lookup_begin);
    if (vs) {
        g_ld_profile.total.vs_blob_hits++;
        if (vs_post_boundary_hit)
            g_ld_profile.total.vs_post_boundary_repeats++;
    } else {
        g_ld_profile.total.vs_blob_misses++;
    }
#endif
    if (!vs) {
        vs = shader_disk_cache_load('V', vs_hlsl, vs_length, vs_hash, slow_draw);
        if (vs)
            shader_blob_cache_insert_accounted(
                &g.vs_blobs, vs_hlsl, vs_length, vs_hash, vs,
                'V', vs_hash_seen);
    }
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.ps_blob_lookups++;
    const LONGLONG ps_lookup_begin = ld_profile_qpc();
#endif
    int ps_post_boundary_hit = 0;
    int ps_hash_seen = 0;
    ps = shader_blob_cache_find(
        &g.ps_blobs, ps_hlsl, ps_length, ps_hash,
        &ps_post_boundary_hit, &ps_hash_seen);
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.ps_blob_lookup_qpc +=
        (u64)(ld_profile_qpc() - ps_lookup_begin);
    if (ps) {
        g_ld_profile.total.ps_blob_hits++;
        if (ps_post_boundary_hit)
            g_ld_profile.total.ps_post_boundary_repeats++;
    } else {
        g_ld_profile.total.ps_blob_misses++;
    }
#endif
    if (!ps) {
        ps = shader_disk_cache_load('P', ps_hlsl, ps_length, ps_hash, slow_draw);
        if (ps)
            shader_blob_cache_insert_accounted(
                &g.ps_blobs, ps_hlsl, ps_length, ps_hash, ps,
                'P', ps_hash_seen);
    }
    HRESULT vs_hr = S_OK, ps_hr = S_OK;
    ID3DBlob* ps_err = NULL;
    if (!vs || !ps) {
        const u64 slow_compile_begin = slow_draw && slow_draw->active
            ? ld_slow_draw_qpc() : 0;
        /* Queue this draw's own compiles first so workers start on them while
         * the prefetch looks ahead for the rest of the frame's new shaders. */
        if (!vs) ld_compile_pool_submit('V', vs_hlsl, vs_length, vs_hash);
        if (!ps) ld_compile_pool_submit('P', ps_hlsl, ps_length, ps_hash);
        ld_shader_prefetch();
        if (!vs) {
#if defined(YZ_PERF_PROFILE)
            g_ld_profile.total.vs_compile_calls++;
            const LONGLONG compile_begin = ld_profile_qpc();
#endif
            vs_hr = ld_compile_take('V', vs_hlsl, vs_length, vs_hash, &vs, &err);
#if defined(YZ_PERF_PROFILE)
            g_ld_profile.total.vs_compile_qpc +=
                (u64)(ld_profile_qpc() - compile_begin);
#endif
            if (SUCCEEDED(vs_hr)) {
                shader_disk_cache_store(
                    'V', vs_hlsl, vs_length, vs_hash, vs);
                shader_blob_cache_insert_accounted(
                    &g.vs_blobs, vs_hlsl, vs_length, vs_hash, vs,
                    'V', vs_hash_seen);
            }
        }
        if (!ps) {
#if defined(YZ_PERF_PROFILE)
            g_ld_profile.total.ps_compile_calls++;
            const LONGLONG compile_begin = ld_profile_qpc();
#endif
            ps_hr = ld_compile_take('P', ps_hlsl, ps_length, ps_hash, &ps, &ps_err);
#if defined(YZ_PERF_PROFILE)
            g_ld_profile.total.ps_compile_qpc +=
                (u64)(ld_profile_qpc() - compile_begin);
#endif
            if (SUCCEEDED(ps_hr)) {
                shader_disk_cache_store(
                    'P', ps_hlsl, ps_length, ps_hash, ps);
                shader_blob_cache_insert_accounted(
                    &g.ps_blobs, ps_hlsl, ps_length, ps_hash, ps,
                    'P', ps_hash_seen);
            }
        }
        if (slow_draw && slow_draw->active) {
            const u64 slow_compile_end = ld_slow_draw_qpc();
            if (slow_compile_end >= slow_compile_begin)
                slow_draw->event.d3d_compile_ticks +=
                    slow_compile_end - slow_compile_begin;
        }
    }
    if (FAILED(vs_hr) || FAILED(ps_hr)) {
        if (compile_fail_logs++ < 32) {
            ID3DBlob* failed = FAILED(vs_hr) ? err : ps_err;
            const char* msg = failed
                ? (const char*)failed->lpVtbl->GetBufferPointer(failed)
                : "no compiler diagnostic";
            fprintf(stderr, "[pso-fail] %s compile: %.768s\n",
                    FAILED(vs_hr) ? "vertex" : "pixel", msg);
        }
        if (err) err->lpVtbl->Release(err);
        if (ps_err) ps_err->lpVtbl->Release(ps_err);
        if (vs) vs->lpVtbl->Release(vs);
        if (ps) ps->lpVtbl->Release(ps);
        return NULL;
    }
    if (err) {
        err->lpVtbl->Release(err);
        err = NULL;
    }
    if (ps_err) ps_err->lpVtbl->Release(ps_err);
    D3D12_INPUT_ELEMENT_DESC il[16];
    const u32 input_count = g_ld_pull_active ? 0 :
        (masked_layout ? masked_layout->count : RSX_DSP_NUM_VERTEX_ATTR);
    for (u32 slot = 0; slot < input_count; slot++) {
        const u32 attr =
            masked_layout ? masked_layout->attrs[slot] : slot;
        D3D12_INPUT_ELEMENT_DESC e = {
            "ATTR", attr, DXGI_FORMAT_R32G32B32A32_FLOAT, 0,
            masked_layout && !packed_offsets ? attr * 16u : slot * 16u,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0
        };
        il[slot] = e;
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd = {0};
    pd.pRootSignature = g.rootsig_x;
    pd.VS.pShaderBytecode = vs->lpVtbl->GetBufferPointer(vs);
    pd.VS.BytecodeLength = vs->lpVtbl->GetBufferSize(vs);
    pd.PS.pShaderBytecode = ps->lpVtbl->GetBufferPointer(ps);
    pd.PS.BytecodeLength = ps->lpVtbl->GetBufferSize(ps);
    pd.InputLayout.pInputElementDescs = input_count ? il : NULL;
    pd.InputLayout.NumElements = input_count;
    apply_render_state(&pd, rs);
    pd.SampleMask = 0xFFFFFFFFu;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = rs->rt_count ? rs->rt_count : 1;
    for (u32 r = 0; r < pd.NumRenderTargets; r++)
        pd.RTVFormats[r] = rs->rt_fp16 ? DXGI_FORMAT_R16G16B16A16_FLOAT
                                       : DXGI_FORMAT_R8G8B8A8_UNORM;
    pd.SampleDesc.Count = 1;
    ID3D12PipelineState* pso = rsx_pipeline_recipes_find(g_ld_pipeline_recipes, &pd);
    HRESULT hr = S_OK;
    if (!pso) {
#if defined(YZ_PERF_PROFILE)
        g_ld_profile.total.create_pso_calls++;
        const LONGLONG create_begin = ld_profile_qpc();
#endif
        const u64 slow_create_begin = slow_draw && slow_draw->active
            ? ld_slow_draw_qpc() : 0;
        hr = g.dev->lpVtbl->CreateGraphicsPipelineState(
            g.dev, &pd, &IID_ID3D12PipelineState, (void**)&pso);
        if (slow_draw && slow_draw->active) {
            const u64 slow_create_end = ld_slow_draw_qpc();
            if (slow_create_end >= slow_create_begin)
                slow_draw->event.create_graphics_pso_ticks +=
                    slow_create_end - slow_create_begin;
        }
#if defined(YZ_PERF_PROFILE)
        g_ld_profile.total.create_pso_qpc +=
            (u64)(ld_profile_qpc() - create_begin);
#endif
        if (SUCCEEDED(hr) && pso)
            rsx_pipeline_recipes_remember(g_ld_pipeline_recipes, &pd, pso);
    }
    if (FAILED(hr)) {
        const HRESULT removed = g.dev->lpVtbl->GetDeviceRemovedReason(g.dev);
        if (create_fail_logs++ < 32)
            fprintf(stderr,
                    "[pso-fail] create hr=0x%08lX removed=0x%08lX "
                    "depth{test=%u write=%u func=%u} blend=%u "
                    "cull{enable=%u face=%u}\n",
                    (unsigned long)hr, (unsigned long)removed,
                    rs->depth_test, rs->depth_write, rs->depth_func,
                    rs->blend_enable, rs->cull_enable, rs->cull_face);
        if (removed != S_OK)
            ld_dump_dred("CreateGraphicsPipelineState", hr);
    }
    vs->lpVtbl->Release(vs); ps->lpVtbl->Release(ps);
    return SUCCEEDED(hr) ? pso : NULL;
}

static int ld_current_vertex_layout(rsx_vertex_layout_plan* layout)
{
    const u32 start = rsx_dsp_vp_start(&g.rsx);
    if (start >= RSX_DSP_VP_INSTR) {
        ld_layout_plan_get(0xFFFFu, layout);
        return 0;
    }
    const u8* vp_uc = (const u8*)(g.rsx.vp + start * 4);
    if (g_ld_cpu_work & 512u) {
        rsx_vp_program_info info;
        ld_vp_cached_info(vp_uc, (RSX_DSP_VP_INSTR - start) * 16, &info);
        ld_layout_plan_get(info.input_mask, layout);
        return info.instructions != 0;
    }
    const u32 vp_instrs = ld_vp_program_size(
        vp_uc, (RSX_DSP_VP_INSTR - start) * 16);
    rsx_vp_input_analysis analysis = {0xFFFFu, 0};
    if (!vp_instrs ||
        ld_vp_analyze_inputs(
            vp_uc, vp_instrs * 16, &analysis) != (int)vp_instrs ||
        !analysis.exact)
        analysis.input_mask = 0xFFFFu;
    ld_layout_plan_get(analysis.input_mask, layout);
    return vp_instrs != 0;
}

/* LD_PSO_DBG=1: name the first bail-out of each kind in get_pso(). Every exit
 * there returns NULL silently and the caller only counts drop{pso=N}, so a
 * title whose draws ALL die in this function has no way to say which gate
 * rejected them. One line per distinct reason, so a stuck title prints a
 * handful of lines rather than one per draw. */
static void ld_pso_bail(int* said, const char* reason)
{
    static int dbg = -1;
    if (dbg < 0) dbg = getenv("LD_PSO_DBG") ? 1 : 0;
    if (!dbg || *said) return;
    *said = 1;
    fprintf(stderr, "[pso-bail] %s\n", reason);
    fflush(stderr);
}
#define LD_PSO_BAIL(reason) \
    do { static int _said_ = 0; ld_pso_bail(&_said_, (reason)); } while (0)

/* Exact-validated CPU metadata only; mutable constants are gathered anew.
 * This cache is owned by the FIFO renderer and owns no GPU resources. */
static rsx_fp_program_plan* ld_fp_program_plan_uncounted(u32 location, u32 offset)
{
    if (!RSX_NATIVE_FP_PLAN_ENABLED || !ld_fp_constants_buffered())
        return NULL;
    const u8* code = guest_ptr(location, offset, RSX_FP_PROGRAM_PLAN_MAX_BYTES);
    if (!code)
        return NULL;
    if (!g_ld_fp_program_cache)
        g_ld_fp_program_cache = rsx_fp_program_cache_create();
    return rsx_fp_program_cache_acquire(g_ld_fp_program_cache,
        ((u64)location << 32) | offset, code, RSX_FP_PROGRAM_PLAN_MAX_BYTES);
}

/* Everything a draw's pipeline identity and generated HLSL depend on.
 * Derived from the renderer state (g.rsx, guest memory, settings) by
 * ld_pso_derive, which also refreshes g.fp_constants/g.fp_alpha_ref the
 * way the draw path always has. Shared by get_pso and the shader prefetch
 * so a predicted compile uses exactly the source the draw will. */
typedef struct ld_pso_inputs {
    const u8* vp_uc;
    u32 start;
    u32 vp_instrs;
    u32 txl_mask;
    u64 vp_hash;
    u64 key;
    const u8* fp_uc;
    u32 fp_loc;
    u32 fp_off;
    u32 fp_size;
    u32 fp_ctrl_raw;
    u32 fp_ctrl;
    u32 fp_ctrl_key;
    u32 cube_mask;
    u32 shadow_mask;
    u32 vtex_mask;
    u32 unnorm_mask;
    u32 shader_window;
    u32 reciprocal_w;
    u32 unnorm_dim[16][2];
    float raster_scale[2];
    render_state_t rs;
} ld_pso_inputs;
static int ld_pso_derive(const rsx_vertex_layout_plan* masked_layout,
                         int packed_payload, ld_pso_inputs* out)
{
    const u32 start = rsx_dsp_vp_start(&g.rsx);
    if (start >= RSX_DSP_VP_INSTR) { LD_PSO_BAIL("no vertex program uploaded (vp start out of range)"); return 0; }
    const u8* vp_uc = (const u8*)(g.rsx.vp + start * 4);
    rsx_vp_program_info vp_info;
    const int cache_vp = (g_ld_cpu_work & 512u) != 0;
    if (cache_vp)
        ld_vp_cached_info(vp_uc, (RSX_DSP_VP_INSTR - start) * 16, &vp_info);
    const u32 vp_instrs = cache_vp ? vp_info.instructions :
        ld_vp_program_size(vp_uc, (RSX_DSP_VP_INSTR - start) * 16);
    if (!vp_instrs) { LD_PSO_BAIL("vertex program has zero instructions"); return 0; }

    u32 fp_loc = 0;
    const u32 fp_off = rsx_dsp_fragment_program(&g.rsx, &fp_loc);
    const u8* fp_uc = guest_ptr(fp_loc, fp_off, 16);
    if (!fp_uc) { LD_PSO_BAIL("fragment program address does not resolve to guest memory"); return 0; }
    rsx_fp_program_plan* fp_plan = ld_fp_program_plan(fp_loc, fp_off);
    const u32 fp_size = fp_plan ? rsx_fp_program_plan_size(fp_plan)
                              : ld_fp_program_size(fp_uc, 0x10000);
    if (!fp_size) {
        /* No END-bit instruction in 64 KB: the bytes at (location, offset) are
         * not a fragment program. Almost always the LOCATION is wrong, not the
         * offset -- the same class of bug caner hit in Yakuza with textures --
         * so report the register the guest actually wrote and the head of what
         * we read, which is what says local-vs-main. */
        static int said = 0;
        if (!said && getenv("LD_PSO_DBG")) {
            said = 1;
            fprintf(stderr,
                    "[pso-bail] fragment program size reads as zero: "
                    "reg=0x%08X -> loc=%u off=0x%08X, first words "
                    "%08X %08X %08X %08X\n",
                    rsx_dsp_reg(&g.rsx, 0x08E4 /* M_FP_ACTIVE_PROGRAM */), fp_loc, fp_off,
                    rsx_fp_read_word(fp_uc + 0), rsx_fp_read_word(fp_uc + 4),
                    rsx_fp_read_word(fp_uc + 8), rsx_fp_read_word(fp_uc + 12));
            /* All-zero here has two very different causes: the offset resolved
             * into the wrong memory, or nothing ever wrote the buffer. Scan
             * forward for the first non-zero byte -- a hit a few hundred bytes
             * on means the region IS populated and the offset is wrong; no hit
             * across 64 KB means the producer never ran. */
            {
                const u8* q = guest_ptr(fp_loc, fp_off, 0x10000);
                u32 i = 0;
                if (q) { while (i < 0x10000u && !q[i]) i++; }
                if (!q)
                    fprintf(stderr, "[pso-bail]   (64 KB window not mapped)\n");
                else if (i == 0x10000u)
                    fprintf(stderr, "[pso-bail]   64 KB from here is entirely "
                                    "zero -- nothing ever wrote this buffer\n");
                else
                    fprintf(stderr, "[pso-bail]   first non-zero byte at "
                                    "+0x%X -- the region is populated, the "
                                    "offset is wrong\n", i);
            }
            fflush(stderr);
        }
        return 0;
    }
    /* re-resolve with the true size to validate the whole program is mapped */
    fp_uc = guest_ptr(fp_loc, fp_off, fp_size);
    if (!fp_uc) { LD_PSO_BAIL("fragment program is not fully mapped in guest memory"); return 0; }

    /* Fragment output register mode (fp16 h0 vs fp32 r0) is driven by the
     * SHADER_CONTROL word bit 0x40 (same fix as the replay harness â€” the
     * AUTO heuristic returned stale fp32 scratch for h0-writing materials);
     * fold the deciding bit into the cache key so a program reused under a
     * different export mode gets its own PSO. Kill-switch RSX_FP_CTRL_AUTO=1
     * restores the old heuristic for the A/B. */
    static int ctrl_auto = -1;
    if (ctrl_auto < 0) ctrl_auto = getenv("RSX_FP_CTRL_AUTO") ? 1 : 0;
    const u32 fp_ctrl_raw = ctrl_auto ? RSX_FP_CTRL_AUTO : rsx_dsp_shader_control(&g.rsx);
    const u32 fp_ctrl = fp_ctrl_raw==RSX_FP_CTRL_AUTO || g_ld_depth_export ?
        fp_ctrl_raw : (fp_ctrl_raw & ~RSX_FP_CTRL_DEPTH_EXPORT);
    u32 cube_mask = 0, shadow_mask = 0;
    for (u32 unit = 0; unit < RSX_DSP_NUM_TEXTURES; unit++) {
        rsx_dsp_texture texture;
        rsx_dsp_get_texture(&g.rsx, unit, &texture);
        if (texture.enabled && texture.cubemap)
            cube_mask |= 1u << unit;
        if (texture.enabled && ld_texture_shadow(&texture))
            shadow_mask |= 1u << unit;
    }
    const u32 vtex_mask = vertex_texture_mask();
    const u32 txl_mask = cache_vp ? vp_info.txl_mask : vp_txl_unit_mask(vp_uc, vp_instrs);
    if (txl_mask && !(txl_mask & vtex_mask)) {
        g_ld_vtex_missing_for_txl++;
        static u32 warned = 0;
        if (warned++ < 32 && vertex_texture_trace_enabled()) {
            fprintf(stderr,
                    "[vtex] TXL shader has no supported binding txl=0x%X "
                    "bound=0x%X start=%u instrs=%u\n",
                    txl_mask, vtex_mask, start, vp_instrs);
            for (u32 u = 0; u < RSX_DSP_NUM_VERTEX_TEXTURES; u++) {
                if (!((txl_mask >> u) & 1u)) continue;
                const u32 base = 0x0900 + u * 0x20;
                fprintf(stderr,
                        "[vtex] raw u%u off=%08X fmt=%08X wrap=%08X "
                        "ctl0=%08X ctl3=%08X filter=%08X rect=%08X\n",
                        u, rsx_dsp_reg(&g.rsx, base),
                        rsx_dsp_reg(&g.rsx, base + 4),
                        rsx_dsp_reg(&g.rsx, base + 8),
                        rsx_dsp_reg(&g.rsx, base + 12),
                        rsx_dsp_reg(&g.rsx, base + 16),
                        rsx_dsp_reg(&g.rsx, base + 20),
                        rsx_dsp_reg(&g.rsx, base + 24));
            }
        }
    }

    render_state_t rs;
    decode_render_state(&rs);
    const int constant_count = fp_plan
        ? ld_fp_plan_constants(fp_plan, fp_uc, fp_size, &g.fp_constants)
        : ld_fp_collect_constants(fp_uc, fp_size, &g.fp_constants);
    if (constant_count < 0) {
        LD_PSO_BAIL("fragment program constant collection failed");
        return 0;
    }
    g.fp_alpha_ref = rsx_fp_alpha_ref(
        rs.alpha_ref_raw, rs.alpha_ref_format);

    /* g.rsx.vp belongs to this renderer thread and does not change within
     * get_pso. Keep this lookup's hash for the diagnostic identity below,
     * rather than walking the same program bytes twice on every draw. */
    const u64 vp_hash = cache_vp ? vp_info.hash : ld_vp_hash(vp_uc, vp_instrs * 16);
    u64 key = vp_hash;
    if (ld_fp_constants_buffered())
        key = fp_plan ? ld_fp_plan_hash(fp_plan, key)
                      : ld_fp_structural_hash(fp_uc, fp_size, key);
    else
        key = fnv1a(fp_uc, fp_size, key);
    if (!key) {
        LD_PSO_BAIL("shader hash collapsed to zero");
        return 0;
    }
    const u32 fp_ctrl_key = fp_ctrl & (0x40u | RSX_FP_CTRL_DEPTH_EXPORT);
    key = fnv1a(&fp_ctrl_key, sizeof(fp_ctrl_key), key);
    const u32 shader_window = g_ld_window_position
        ? rsx_dsp_reg(&g.rsx, 0x1D88) & 0xFFFFFu : 0u;
    key = fnv1a(&shader_window, sizeof(shader_window), key);
    const u32 reciprocal_w = g_ld_window_position == 2;
    key = fnv1a(&reciprocal_w, sizeof(reciprocal_w), key);
    rsx_dsp_surface raster_surface; rsx_dsp_get_surface(&g.rsx, &raster_surface);
    const u32 raster_w = raster_surface.clip_w ? raster_surface.clip_w : g.width;
    const u32 raster_h = raster_surface.clip_h ? raster_surface.clip_h : g.height;
    u32 raster_host_w, raster_host_h;
    rsx_render_surface_extent(&g_ld_resolution, raster_w, raster_h, &raster_host_w, &raster_host_h);
    const float raster_scale[2] = {(float)raster_w / raster_host_w,
                                  (float)raster_h / raster_host_h};
    key = fnv1a(raster_scale, sizeof(raster_scale), key);
    key = fnv1a(&cube_mask, sizeof(cube_mask), key);
    key = fnv1a(&shadow_mask, sizeof(shadow_mask), key);
    key = fnv1a(&vtex_mask, sizeof(vtex_mask), key);
    /* Texel-addressed (RSX_TEX_FMT_UNNORM) units need their coordinates divided
     * by the texture size in the shader -- D3D12 has no unnormalised addressing
     * mode. The divisor is baked into the HLSL, so the sizes are part of the
     * PSO identity and must be in the key. */
    u32 unnorm_mask = 0;
    u32 unnorm_dim[16][2] = {{0}};
    for (u32 uu = 0; uu < 16; uu++) {
        rsx_dsp_texture ut; rsx_dsp_get_texture(&g.rsx, uu, &ut);
        if (!ut.enabled || !(ut.format & TEX_FMT_UNNORM)) continue;
        if (!ut.width || !ut.height) continue;
        unnorm_mask |= 1u << uu;
        unnorm_dim[uu][0] = ut.width;
        unnorm_dim[uu][1] = ut.height;
    }
    key = fnv1a(&unnorm_mask, sizeof(unnorm_mask), key);
    if (unnorm_mask) key = fnv1a(unnorm_dim, sizeof(unnorm_dim), key);
    if (masked_layout) {
        static const u32 masked_layout_tag = 0x314B534Du; /* "MSK1" */
        const u32 payload_stride =
            packed_payload ? masked_layout->stride : VERT_STRIDE;
        key = fnv1a(
            &masked_layout_tag, sizeof(masked_layout_tag), key);
        key = fnv1a(
            &masked_layout->mask, sizeof(masked_layout->mask), key);
        key = fnv1a(
            &payload_stride, sizeof(payload_stride), key);
        key = fnv1a(
            &packed_payload, sizeof(packed_payload), key);
    }
    if (ld_fp_constants_buffered())
        key = ld_hash_structural_render_state(&rs, key);
    else
        key = fnv1a(&rs, sizeof(rs), key);
    if (g_ld_pull_active) {
        const u32 tag=0x31555047u; /* GPU1: raw vertex shader input */
        key=fnv1a(&tag,sizeof tag,key);
    }
    out->vp_uc = vp_uc;
    out->start = start;
    out->vp_instrs = vp_instrs;
    out->txl_mask = txl_mask;
    out->vp_hash = vp_hash;
    out->key = key;
    out->fp_uc = fp_uc;
    out->fp_loc = fp_loc;
    out->fp_off = fp_off;
    out->fp_size = fp_size;
    out->fp_ctrl_raw = fp_ctrl_raw;
    out->fp_ctrl = fp_ctrl;
    out->fp_ctrl_key = fp_ctrl_key;
    out->cube_mask = cube_mask;
    out->shadow_mask = shadow_mask;
    out->vtex_mask = vtex_mask;
    out->unnorm_mask = unnorm_mask;
    out->shader_window = shader_window;
    out->reciprocal_w = reciprocal_w;
    memcpy(out->unnorm_dim, unnorm_dim, sizeof(out->unnorm_dim));
    out->raster_scale[0] = raster_scale[0];
    out->raster_scale[1] = raster_scale[1];
    out->rs = rs;
    (void)constant_count;
    return 1;
}

/* Decompiles and patches the HLSL for derived inputs. *vi/*fi > 0 on success. */
static void ld_pso_generate(const ld_pso_inputs* in,
                            const rsx_vertex_layout_plan* masked_layout,
                            char* vs_hlsl, size_t vs_cap,
                            char* ps_hlsl, size_t ps_cap, int* vi_out, int* fi_out)
{
    const u8* vp_uc = in->vp_uc;
    const u32 start = in->start;
    const u32 vp_instrs = in->vp_instrs;
    const u32 txl_mask = in->txl_mask;
    const u64 vp_hash = in->vp_hash;
    const u64 key = in->key;
    const u8* fp_uc = in->fp_uc;
    const u32 fp_loc = in->fp_loc;
    const u32 fp_off = in->fp_off;
    const u32 fp_size = in->fp_size;
    const u32 fp_ctrl_raw = in->fp_ctrl_raw;
    const u32 fp_ctrl = in->fp_ctrl;
    const u32 fp_ctrl_key = in->fp_ctrl_key;
    const u32 cube_mask = in->cube_mask;
    const u32 shadow_mask = in->shadow_mask;
    const u32 vtex_mask = in->vtex_mask;
    const u32 unnorm_mask = in->unnorm_mask;
    const u32 shader_window = in->shader_window;
    const u32 reciprocal_w = in->reciprocal_w;
    const u32 (*unnorm_dim)[2] = in->unnorm_dim;
    const float* raster_scale = in->raster_scale;
    const render_state_t rs = in->rs;
    (void)vp_uc;
    (void)start;
    (void)vp_instrs;
    (void)txl_mask;
    (void)vp_hash;
    (void)key;
    (void)fp_uc;
    (void)fp_loc;
    (void)fp_off;
    (void)fp_size;
    (void)fp_ctrl_raw;
    (void)fp_ctrl;
    (void)fp_ctrl_key;
    (void)cube_mask;
    (void)shadow_mask;
    (void)vtex_mask;
    (void)unnorm_mask;
    (void)shader_window;
    (void)reciprocal_w;
    (void)unnorm_dim; (void)raster_scale; (void)rs;
#if defined(YZ_PERF_PROFILE)
    const LONGLONG decompile_begin = ld_profile_qpc();
#endif
    rsx_vp_set_branch_base(rsx_dsp_vp_start(&g.rsx));
    int vi = masked_layout
        ? rsx_vp_decompile_compact_ex(
            vp_uc, vp_instrs * 16, vtex_mask, masked_layout->mask,
            vs_hlsl, vs_cap)
        : rsx_vp_decompile_ex(
            vp_uc, vp_instrs * 16, vtex_mask, vs_hlsl, vs_cap);
    if (vi>0 && g_ld_pull_active &&
        !rsx_vertex_pull_wrap(vs_hlsl,vs_cap,masked_layout?masked_layout->mask:0xFFFFu)) vi=-1;
    u32 decompiled_constant_count = 0;
    int fi;
    if (ld_fp_constants_buffered()) {
        fi = rsx_fp_decompile_shadow_ex(
            fp_uc, fp_size, fp_ctrl, cube_mask, shadow_mask, 1, ps_hlsl,
            ps_cap, &decompiled_constant_count);
        if (fi > 0 &&
            decompiled_constant_count != g.fp_constants.count)
            fi = -1;
        if (fi > 0 && rs.alpha_test_enable &&
            rsx_fp_apply_alpha_test_buffered(
                ps_hlsl, ps_cap, rs.alpha_func) < 0)
            fi = -1;
        if (fi > 0) {
            const int np = rsx_fp_apply_unnorm_scale(
                ps_hlsl, ps_cap, unnorm_mask, (u32 (*)[2])unnorm_dim, cube_mask);
            { static int n = 0;
              if (n++ < 8)
                  fprintf(stderr, "[unnorm] mask=0x%X cube=0x%X dim0=%ux%u"
                                  " patched=%d\n",
                          unnorm_mask, cube_mask, unnorm_dim[0][0],
                          unnorm_dim[0][1], np); }
            if (np < 0) fi = -1;
        }
    } else {
        fi = rsx_fp_decompile_shadow_ex(
            fp_uc, fp_size, fp_ctrl, cube_mask, shadow_mask, 0,
            ps_hlsl, ps_cap, NULL);
        if (fi > 0 && rs.alpha_test_enable &&
            rsx_fp_apply_alpha_test(
                ps_hlsl, ps_cap, rs.alpha_func,
                g.fp_alpha_ref) < 0)
            fi = -1;
        if (fi > 0 && rsx_fp_apply_unnorm_scale(
                ps_hlsl, ps_cap, unnorm_mask,
                (u32 (*)[2])unnorm_dim, cube_mask) < 0)
            fi = -1;
    }
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.decompile_qpc +=
        (u64)(ld_profile_qpc() - decompile_begin);
#endif
    if (fi > 0 && rsx_fp_apply_window_position_scaled(
            ps_hlsl, ps_cap, shader_window, reciprocal_w, raster_scale[0], raster_scale[1]) < 0)
        fi = -1;
    *vi_out = vi;
    *fi_out = fi;
}

/* ---- shader prefetch -------------------------------------------------------
 * On a compile miss the frame usually holds more new shaders (Haze deck: 23,
 * 48 and 20 in three consecutive frames). The guest has normally published
 * the rest of the frame already, so walk the FIFO ahead of the consumer
 * (cellGcm_fifo_lookahead) through a scratch copy of the register file and
 * queue every predicted draw's shaders on the compile pool. Draws still take
 * their pipeline in order; they just find most compiles finished or running.
 * A wrong prediction only costs a background compile. The real state is
 * restored byte for byte before the miss continues. */
static rsx_live_draw_fifo_put_fn g_ld_fifo_source_put;
static rsx_live_draw_fifo_lookahead_fn g_ld_fifo_source_lookahead;

void rsx_live_draw_set_fifo_source(rsx_live_draw_fifo_put_fn put,
                                   rsx_live_draw_fifo_lookahead_fn lookahead)
{
    g_ld_fifo_source_put = put;
    g_ld_fifo_source_lookahead = lookahead;
}

#define LD_PREFETCH_KEYS 8192u
static struct {
    rsx_dispatch* saved_rsx;
    rsx_fp_constant_block* saved_constants;
    char* vs;
    char* ps;
    u64* keys;
    u32 key_count;
    u32 batches;
    u32 last_put;
    int ready;
    int running;
    u64 scans, words, draws, predicted, queued, disk_hits, scan_qpc;
} g_ld_prefetch;

static void ld_prefetch_method(void* user, u32 method, u32 arg)
{
    (void)user;
    rsx_dispatch_method(&g.rsx, method, arg);
}

/* Returns 1 if the key was already present (or the set is full). */
static int ld_prefetch_note_key(u64 key)
{
    u32 slot = (u32)(key ^ (key >> 29)) & (LD_PREFETCH_KEYS - 1u);
    for (u32 probe = 0; probe < LD_PREFETCH_KEYS; probe++) {
        u64* entry = &g_ld_prefetch.keys[(slot + probe) & (LD_PREFETCH_KEYS - 1u)];
        if (*entry == key) return 1;
        if (!*entry) {
            if (g_ld_prefetch.key_count >= LD_PREFETCH_KEYS / 2u) return 1;
            *entry = key;
            g_ld_prefetch.key_count++;
            return 0;
        }
    }
    return 1;
}

static void ld_prefetch_shader(u32 stage, const char* source)
{
    const u32 length = (u32)strlen(source);
    const u64 hash = fnv1a(source, length, 1469598103934665603ull);
    shader_blob_cache_t* cache = stage == 'V' ? &g.vs_blobs : &g.ps_blobs;
    int seen = 0;
    ID3DBlob* blob = shader_blob_cache_find(cache, source, length, hash, NULL, &seen);
    if (!blob) {
        blob = shader_disk_cache_load(stage, source, length, hash, NULL);
        if (blob) {
            shader_blob_cache_insert_accounted(cache, source, length, hash, blob, stage, seen);
            g_ld_prefetch.disk_hits++;
        } else if (rsx_shader_compile_pool_submit(&g_ld_compile_pool, stage, source,
                                                  length, hash)) {
            g_ld_prefetch.queued++;
        }
    }
    if (blob) blob->lpVtbl->Release(blob);
}

static void ld_prefetch_draw(void)
{
    g_ld_prefetch.draws++;
    rsx_vertex_layout_plan used_layout;
    ld_current_vertex_layout(&used_layout);
    const rsx_vertex_layout_plan* masked =
        ld_vertex_mask_signature() ? &used_layout : NULL;
    const int packed = ld_vertex_compact_payload();
    /* The draw path enables GPU pull when packing succeeds, which is the
     * common case; predict that. */
    g_ld_pull_active = packed && g_ld_pull_enabled > 0 &&
        ld_vertex_mask_signature() && !ld_geometry_cache_enabled();
    ld_pso_inputs in;
    if (!ld_pso_derive(masked, packed, &in) || ld_prefetch_note_key(in.key))
        return;
    for (u32 i = 0; i < g.n_psos; i++)
        if (g.psos[i].key == in.key) return;
    int vi = 0, fi = 0;
    ld_pso_generate(&in, masked, g_ld_prefetch.vs, 256 * 1024,
                    g_ld_prefetch.ps, 256 * 1024, &vi, &fi);
    g_ld_prefetch.predicted++;
    if (vi > 0) ld_prefetch_shader('V', g_ld_prefetch.vs);
    if (fi > 0) ld_prefetch_shader('P', g_ld_prefetch.ps);
}

static void ld_prefetch_begin(void* u, const rsx_dispatch* r, u32 primitive)
{
    (void)u; (void)r; (void)primitive;
    g_ld_prefetch.batches = 0;
}
static void ld_prefetch_batch(void* u, const rsx_dispatch* r, u32 first, u32 count)
{
    (void)u; (void)r; (void)first; (void)count;
    g_ld_prefetch.batches++;
}
static void ld_prefetch_inline(void* u, const rsx_dispatch* r, const u8* data, u32 bytes)
{
    (void)u; (void)r; (void)data; (void)bytes;
    g_ld_prefetch.batches++;
}
static void ld_prefetch_end(void* u, const rsx_dispatch* r)
{
    (void)u; (void)r;
    if (g_ld_prefetch.batches) ld_prefetch_draw();
    g_ld_prefetch.batches = 0;
}

static void ld_shader_prefetch(void)
{
    if (g_ld_prefetch.running || !g_ld_fifo_source_put || !g_ld_fifo_source_lookahead ||
        !ld_compile_pool_on()) return;
    if (!g_ld_prefetch.ready) {
        g_ld_prefetch.saved_rsx = (rsx_dispatch*)malloc(sizeof(rsx_dispatch));
        g_ld_prefetch.saved_constants =
            (rsx_fp_constant_block*)malloc(sizeof(rsx_fp_constant_block));
        g_ld_prefetch.vs = (char*)malloc(256 * 1024);
        g_ld_prefetch.ps = (char*)malloc(256 * 1024);
        g_ld_prefetch.keys = (u64*)calloc(LD_PREFETCH_KEYS, sizeof(u64));
        g_ld_prefetch.last_put = 0xFFFFFFFFu;
        g_ld_prefetch.ready = g_ld_prefetch.saved_rsx && g_ld_prefetch.saved_constants &&
            g_ld_prefetch.vs && g_ld_prefetch.ps && g_ld_prefetch.keys ? 1 : -1;
    }
    if (g_ld_prefetch.ready < 0) return;
    /* Nothing new published since the last walk: it already queued it all. */
    if (g_ld_fifo_source_put() == g_ld_prefetch.last_put) return;
    const u64 begin = ld_slow_draw_qpc();
    g_ld_prefetch.running = 1;
    memcpy(g_ld_prefetch.saved_rsx, &g.rsx, sizeof(rsx_dispatch));
    memcpy(g_ld_prefetch.saved_constants, &g.fp_constants, sizeof(rsx_fp_constant_block));
    const float saved_alpha_ref = g.fp_alpha_ref;
    const int saved_pull_active = g_ld_pull_active;
    const ld_pso_metadata saved_current_pso = g_ld_current_pso;
    rsx_dispatch_sink sink = {0};
    sink.begin = ld_prefetch_begin;
    sink.draw_arrays = ld_prefetch_batch;
    sink.draw_index_array = ld_prefetch_batch;
    sink.inline_array = ld_prefetch_inline;
    sink.end = ld_prefetch_end;
    g.rsx.sink = sink;
    g_ld_prefetch.batches = 0;
    u32 put = 0;
    g_ld_prefetch.words += g_ld_fifo_source_lookahead(ld_prefetch_method, NULL, 1u << 20, &put);
    memcpy(&g.rsx, g_ld_prefetch.saved_rsx, sizeof(rsx_dispatch));
    memcpy(&g.fp_constants, g_ld_prefetch.saved_constants, sizeof(rsx_fp_constant_block));
    g.fp_alpha_ref = saved_alpha_ref;
    g_ld_pull_active = saved_pull_active;
    g_ld_current_pso = saved_current_pso;
    rsx_vp_set_branch_base(rsx_dsp_vp_start(&g.rsx));
    g_ld_prefetch.last_put = put;
    g_ld_prefetch.scans++;
    g_ld_prefetch.scan_qpc += ld_slow_draw_qpc() - begin;
    g_ld_prefetch.running = 0;
}

static void ld_shader_prefetch_summary(void)
{
    if (g_ld_compile_pool_state <= 0) return;
    const rsx_shader_compile_pool_stats* p = &g_ld_compile_pool.stats;
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    fprintf(stderr,
            "[shader-prefetch] scans=%llu words=%llu draws=%llu predicted=%llu "
            "queued=%llu disk=%llu scan_ms=%.1f | pool submitted=%llu dup=%llu "
            "rejected=%llu worker=%llu taken_done=%llu waited=%llu stolen=%llu "
            "drained=%llu\n",
            (unsigned long long)g_ld_prefetch.scans, (unsigned long long)g_ld_prefetch.words,
            (unsigned long long)g_ld_prefetch.draws, (unsigned long long)g_ld_prefetch.predicted,
            (unsigned long long)g_ld_prefetch.queued, (unsigned long long)g_ld_prefetch.disk_hits,
            frequency.QuadPart ? g_ld_prefetch.scan_qpc * 1000.0 / frequency.QuadPart : 0.0,
            (unsigned long long)p->submitted, (unsigned long long)p->duplicates,
            (unsigned long long)p->rejected, (unsigned long long)p->worker_compiles,
            (unsigned long long)p->taken_done, (unsigned long long)p->taken_waited,
            (unsigned long long)p->taken_stolen, (unsigned long long)p->drained);
}

static void ld_compile_pool_finish(void)
{
    if (g_ld_compile_pool_state <= 0) return;
    ld_shader_prefetch_summary();
    rsx_shader_compile_pool_stop(&g_ld_compile_pool);
    rsx_shader_compile_pool_drain(&g_ld_compile_pool, ld_compile_pool_store, NULL);
    rsx_shader_compile_pool_release(&g_ld_compile_pool);
    g_ld_compile_pool_state = -1;
}

static ID3D12PipelineState* get_pso(
    const rsx_vertex_layout_plan* masked_layout, int packed_payload,
    ld_slow_draw_scope* slow_draw)
{
    memset(&g_ld_current_pso, 0, sizeof(g_ld_current_pso));
    ld_pso_inputs in;
    if (!ld_pso_derive(masked_layout, packed_payload, &in)) return NULL;
    const u8* vp_uc = in.vp_uc;
    const u32 start = in.start;
    const u32 vp_instrs = in.vp_instrs;
    const u32 txl_mask = in.txl_mask;
    const u64 vp_hash = in.vp_hash;
    const u64 key = in.key;
    const u8* fp_uc = in.fp_uc;
    const u32 fp_loc = in.fp_loc;
    const u32 fp_off = in.fp_off;
    const u32 fp_size = in.fp_size;
    const u32 fp_ctrl_raw = in.fp_ctrl_raw;
    const u32 fp_ctrl = in.fp_ctrl;
    const u32 fp_ctrl_key = in.fp_ctrl_key;
    const u32 cube_mask = in.cube_mask;
    const u32 shadow_mask = in.shadow_mask;
    const u32 vtex_mask = in.vtex_mask;
    const u32 unnorm_mask = in.unnorm_mask;
    const u32 shader_window = in.shader_window;
    const u32 reciprocal_w = in.reciprocal_w;
    const u32 (*unnorm_dim)[2] = in.unnorm_dim;
    const float* raster_scale = in.raster_scale;
    const render_state_t rs = in.rs;
    (void)vp_uc;
    (void)start;
    (void)vp_instrs;
    (void)txl_mask;
    (void)vp_hash;
    (void)key;
    (void)fp_uc;
    (void)fp_loc;
    (void)fp_off;
    (void)fp_size;
    (void)fp_ctrl_raw;
    (void)fp_ctrl;
    (void)fp_ctrl_key;
    (void)cube_mask;
    (void)shadow_mask;
    (void)vtex_mask;
    (void)unnorm_mask;
    (void)shader_window;
    (void)reciprocal_w;
    (void)unnorm_dim; (void)raster_scale;
#if defined(YZ_PERF_PROFILE)
    { static int variants = -1;
      if (variants < 0) variants = getenv("RSX_PROFILE_LIGHT") == NULL;
      if (variants) ld_profile_note_fp_variants(
          fp_uc, fp_size, fp_ctrl_key, cube_mask, &rs); }
#endif
    g_ld_current_pso.valid = 1;
    g_ld_current_pso.key = key;
    g_ld_current_pso.vp_hash = vp_hash;
    g_ld_current_pso.vp_start = start;
    g_ld_current_pso.vp_instrs = vp_instrs;
    g_ld_current_pso.fp_location = fp_loc;
    g_ld_current_pso.fp_offset = fp_off;
    g_ld_current_pso.fp_size = fp_size;
    g_ld_current_pso.fp_control = fp_ctrl;
    {
        static int trace=-1;
        static u64 seen[32]; static u32 count;
        if (trace<0) trace=getenv("RSX_DEPTH_TRACE")!=NULL;
        if (trace && fp_ctrl_raw!=RSX_FP_CTRL_AUTO &&
            (fp_ctrl_raw & RSX_FP_CTRL_DEPTH_EXPORT) && count<32u) {
            u32 i;for(i=0;i<count;++i)if(seen[i]==key)break;
            if(i==count) {
                seen[count++]=key;
                rsx_dsp_surface surface;rsx_dsp_get_surface(&g.rsx,&surface);
                fprintf(stderr,"[depth-export-shader] frame=%u raw=%08X effective=%08X "
                    "pso=%016llX size=%u surface=%08X zeta=%08X\n",g_ld_frames,
                    fp_ctrl_raw,fp_ctrl,(unsigned long long)key,fp_size,
                    surface.color_offset[0],surface.zeta_offset);
                char path[80];snprintf(path,sizeof(path),"export_shader_%016llX.bin",
                    (unsigned long long)key);
                FILE* file=fopen(path,"wb");
                if(file){fwrite(fp_uc,1,fp_size,file);fclose(file);}
            }
        }
    }
    g_ld_current_pso.cube_mask = cube_mask;
    g_ld_current_pso.vtex_mask = vtex_mask;
    g_ld_current_pso.txl_mask = txl_mask;
    g_ld_current_pso.input_mask =
        masked_layout ? masked_layout->mask : 0xFFFFu;
    g_ld_current_pso.input_stride =
        masked_layout && packed_payload
            ? masked_layout->stride : VERT_STRIDE;
    g_ld_current_pso.packed_offsets =
        masked_layout && packed_payload;

#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.pso_lookups++;
    const LONGLONG lookup_begin = ld_profile_qpc();
#endif
    for (u32 i = 0; i < g.n_psos; i++) {
#if defined(YZ_PERF_PROFILE)
        g_ld_profile.total.pso_probes++;
#endif
        if (g.psos[i].key == key) {
            if (slow_draw && slow_draw->active)
                slow_draw->event.pso_lookup = LD_SLOW_DRAW_PSO_HIT;
#if defined(YZ_PERF_PROFILE)
            g_ld_profile.total.pso_hits++;
            g_ld_profile.total.pso_lookup_qpc += ld_profile_qpc() - lookup_begin;
#endif
            return g.psos[i].pso;
        }
    }
    if (slow_draw && slow_draw->active)
        slow_draw->event.pso_lookup = LD_SLOW_DRAW_PSO_MISS;
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.pso_lookup_qpc += ld_profile_qpc() - lookup_begin;
    g_ld_profile.total.pso_misses++;
#endif
    if (g.n_psos >= MAX_PSOS) {
#if defined(YZ_PERF_PROFILE)
        g_ld_profile.total.pso_full++;
#endif
        LD_PSO_BAIL("PSO cache full (MAX_PSOS)");
        return NULL;
    }

    static char vs_hlsl[256 * 1024];
    static char ps_hlsl[256 * 1024];
    ID3D12PipelineState* pso = NULL;
    int vi = 0, fi = 0;
    ld_pso_generate(&in, masked_layout, vs_hlsl, sizeof(vs_hlsl),
                    ps_hlsl, sizeof(ps_hlsl), &vi, &fi);
    /* LD_FORCE_GREEN=1: make every fragment program return solid green.
     *
     * The same trick as LD_CLEAR_TEST, applied one stage later. Clears are
     * visible on these surfaces and draws are not, while the engine reports
     * 18,452 groups executed with zero drops and the GPU state cannot discard
     * anything (viewport 0,0 720x512, scissor full, depth test off, colour mask
     * all channels, blend off, cull off). Two possibilities remain and they need
     * opposite fixes: the draws reach the GPU and the SAMPLED DATA is black, or
     * they never reach it and the accounting is wrong. Green separates them. */
    { static int fg = -1;
      /* LD_FORCE_GREEN=<pso key hex> limits it to one PSO. */
      static u64 gk = 0;
      static u32 green_attributes = 0;
      if (fg < 0) { const char* e = getenv("LD_FORCE_GREEN"); fg = e ? 1 : 0;
                    gk = e ? _strtoui64(e, 0, 16) : 0; if (gk == 1) gk = 0;
                    e = getenv("LD_FORCE_GREEN_ATTRIBUTES");
                    green_attributes = e ? (u32)strtoul(e, NULL, 16) & 0xFFFFu : 0; }
      rsx_vp_input_analysis green_inputs = {0};
      if (fg && green_attributes)
          rsx_vp_analyze_inputs(vp_uc, vp_instrs * 16, &green_inputs);
      if (fg && fi > 0 && (!gk || gk == live_legacy_pso_key()) &&
          (!green_attributes || (green_inputs.exact &&
              (green_inputs.input_mask & green_attributes) == green_attributes))) {
          /* The emulated alpha test discards before the return, so replacing
           * only the return still showed nothing for a failing alpha. */
          for (char* d = strstr(ps_hlsl, "discard;"); d; d = strstr(d, "discard;"))
              memcpy(d, "        ", 8);
          char* r = strstr(ps_hlsl, "    return ");
          if (r) {
              char* semi = strchr(r, ';');
              if (semi) {
                  char rep[320] = "    return float4(0,1,0,1);";
                  /* Preserve the return type of MRT programs. */
                  if (strstr(ps_hlsl, "struct PSOutput")) {
                      rep[0] = 0;
                      for (u32 t = 0; t < 4; t++) {
                          char field[32], assignment[64];
                          snprintf(field, sizeof field, "SV_TARGET%u", t);
                          if (!strstr(ps_hlsl, field)) continue;
                          snprintf(assignment, sizeof assignment,
                                   "    _out.t%u = float4(0,1,0,1);\n", t);
                          strcat(rep, assignment);
                      }
                      strcat(rep, "    return _out;");
                  }
                  const size_t rl = strlen(rep);
                  const size_t old = (size_t)(semi + 1 - r);
                  const size_t used = strlen(ps_hlsl);
                  if (used - old + rl + 1 <= sizeof(ps_hlsl)) {
                      memmove(r + rl, semi + 1, used - (size_t)(semi + 1 - ps_hlsl) + 1);
                      memcpy(r, rep, rl);
                  }
              }
          }
      } }
    /* LD_FORCE_COL0=1: every vertex program outputs white COLOR0 -- separates
     * "the VS computes a wrong colour" from everything downstream of it. */
    /* LD_FORCE_COL0=<pso key hex> limits it to one PSO. */
    { static int fc = -1; static u64 fk = 0;
      if (fc < 0) { const char* e = getenv("LD_FORCE_COL0"); fc = e ? 1 : 0;
                    fk = e ? _strtoui64(e, 0, 16) : 0; if (fk == 1) fk = 0; }
      char* c0 = fc && vi > 0 && (!fk || fk == live_legacy_pso_key())
                 ? strstr(vs_hlsl, "Out.col0 = o[1];") : NULL;
      if (c0) memcpy(c0, "Out.col0=1+0*_p;", 16); }   /* same length, in place */
    /* LD_HLSL_DUMP=<dir>: files named by the PSO key the draw CSV prints. */
    { static const char* hd = (const char*)-1;
      if (hd == (const char*)-1) hd = getenv("LD_HLSL_DUMP");
      if (hd) {
        /* Compatibility names include runtime CONST bytes and omit some
         * modern pipeline state. Opt in to exact live-key names for a capture
         * that must correlate every selected pipeline without overwrites. */
        const u64 dump_key = getenv("LD_HLSL_DUMP_LIVE_KEYS")
            ? key : live_legacy_pso_key();
        char fn[MAX_PATH]; FILE* f;
        snprintf(fn, sizeof fn, "%s/hlsl_%016llx.vs.txt", hd, (unsigned long long)dump_key);
        f = fopen(fn, "wb"); if (f) { fputs(vi > 0 ? vs_hlsl : "<vp fail>", f); fclose(f); }
        snprintf(fn, sizeof fn, "%s/hlsl_%016llx.ps.txt", hd, (unsigned long long)dump_key);
        f = fopen(fn, "wb"); if (f) { fputs(fi > 0 ? ps_hlsl : "<fp fail>", f); fclose(f); }
        snprintf(fn, sizeof fn, "%s/hlsl_%016llx.fp.bin", hd, (unsigned long long)dump_key);
        f = fopen(fn, "wb"); if (f) { fwrite(fp_uc, 1, fp_size, f); fclose(f); }
        snprintf(fn, sizeof fn, "%s/hlsl_%016llx.state.txt", hd, (unsigned long long)dump_key);
        f = fopen(fn, "w"); if (f) {
            fprintf(f, "fp_location=%u fp_offset=%08X fp_size=%u fp_control=%08X "
                    "live_pso_key=%016llX cube_mask=%04X shadow_mask=%04X\n",
                    fp_loc, fp_off, fp_size, fp_ctrl,
                    (unsigned long long)key, cube_mask, shadow_mask);
            fclose(f);
        }
      } }
    if (vi > 0 && fi > 0)
    {
        const u64 slow_build_begin = slow_draw && slow_draw->active
            ? ld_slow_draw_qpc() : 0;
        pso = build_pso(
            vs_hlsl, ps_hlsl, &rs, masked_layout, packed_payload, slow_draw);
        if (slow_draw && slow_draw->active) {
            const u64 slow_build_end = ld_slow_draw_qpc();
            if (slow_build_end >= slow_build_begin)
                slow_draw->event.build_pso_ticks +=
                    slow_build_end - slow_build_begin;
        }
    }

    g.psos[g.n_psos].key = key;
    g.psos[g.n_psos].pso = pso;
    g.n_psos++;
    return pso;
}

static int ld_upload_pixel_constants(u32* out_offset)
{
    if (out_offset)
        *out_offset = 0;
    if (!ld_fp_constants_buffered())
        return 1;
    if (!g.ps_cb || !g.ps_cb_mapped)
        return 0;

    /* HLSL uses a one-element placeholder array for programs with no inline
     * constants so fp_alpha retains a valid 16-byte slot. */
    const u32 value_slots =
        g.fp_constants.count ? g.fp_constants.count : 1u;
    const u32 data_bytes = (value_slots + 1u) * 16u;
    u32 offset = 0;
    u32 allocation_bytes = 0;
    int plan = rsx_fp_constant_ring_plan(
        g.ps_cb_used, PS_CB_RING_BYTES, data_bytes,
        &offset, &allocation_bytes);
    if (plan < 0) {
#if defined(YZ_PERF_PROFILE)
        g_ld_profile.total.ps_constant_capacity_failures++;
#endif
        return 0;
    }
    if (plan == 0) {
        ld_flush(LD_FLUSH_PIXEL_CONSTANT_RING);
        if (!g.ready)
            return 0;
        g.ps_cb_used = 0;
        plan = rsx_fp_constant_ring_plan(
            g.ps_cb_used, PS_CB_RING_BYTES, data_bytes,
            &offset, &allocation_bytes);
        if (plan != 1) {
#if defined(YZ_PERF_PROFILE)
            g_ld_profile.total.ps_constant_capacity_failures++;
#endif
            return 0;
        }
    }

#if defined(YZ_PERF_PROFILE)
    const LONGLONG upload_begin = ld_profile_qpc();
#endif
    u8* destination = g.ps_cb_mapped + offset;
    memset(destination, 0, data_bytes);
    if (g.fp_constants.count)
        memcpy(
            destination, g.fp_constants.values,
            (size_t)g.fp_constants.count * 16u);
    memcpy(
        destination + value_slots * 16u,
        &g.fp_alpha_ref, sizeof(g.fp_alpha_ref));
    g.ps_cb_used += allocation_bytes;
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.ps_constant_allocations++;
    g_ld_profile.total.ps_constant_upload_bytes += data_bytes;
    g_ld_profile.total.ps_constant_upload_qpc +=
        (u64)(ld_profile_qpc() - upload_begin);
#endif
    if (out_offset)
        *out_offset = offset;
    return 1;
}

/* ---------------------------------------------------------------------------
 * Draw accumulation sink (mirrors the harness sink)
 * -----------------------------------------------------------------------*/
typedef struct { float a[16][4]; } vtx_t;
#include "rsx_draw_batches.h"
typedef rsx_draw_batch batch_t;

typedef struct {
    /* INLINE_ARRAY source for this primitive, or NULL. The stream is the
     * vertices themselves, in guest byte order, so the fetch path reads it
     * with the same big-endian decoders it uses for a vertex array -- only
     * the base pointer differs. inl_off[i] is attribute i's byte offset
     * within one inline vertex; the attributes are packed in ascending
     * index order, which is what makes the offsets derivable at all (an
     * inline stream carries no per-array offset registers). */
    const u8* inl; u32 inl_bytes, inl_stride; u32 inl_off[16];
    batch_t* arr; u32 n_arr, cap_arr;
    batch_t* idx; u32 n_idx, cap_idx;
    u32     n_packets;
    vtx_t*  verts; u32 n_verts, cap_verts;
    rsx_vertex_ref* refs; u32 n_refs, cap_refs;
    u32     n_source_refs;
    int     refs_remapped;
    rsx_vertex_remap ref_remap;
    u8* compact_verts; u64 compact_capacity;
    rsx_vertex_layout_plan layout;
    rsx_vertex_fetch_plan fetch_plan;
    int     fetch_ok;
    /* Primitive-restart cut points (s25 port of the replay-harness fix):
     * a guest index equal to the RSX restart sentinel is a cut marker, not
     * a vertex reference (RPCS3 RSXThread.cpp:398); fetch_batches records
     * the n_verts position at each one and the STRIP/FAN expansion must
     * not bridge across a cut. */
    u32*    cuts; u32 n_cuts, cap_cuts;
} draw_ctx;

static draw_ctx dc;

static void dc_reset(void)
{
    dc.n_arr = dc.n_idx = dc.n_verts = dc.n_refs = 0;
    dc.n_source_refs = 0;
    dc.refs_remapped = 0;
    dc.n_packets = 0;
    dc.n_cuts = 0;
    dc.fetch_ok = 1;
    dc.inl = NULL; dc.inl_bytes = dc.inl_stride = 0;
}
static void push_vert(const vtx_t* v)
{
    if (dc.n_verts >= dc.cap_verts) {
        u32 nc = dc.cap_verts ? dc.cap_verts * 2 : 4096;
        vtx_t* nv = (vtx_t*)realloc(dc.verts, (size_t)nc * sizeof(vtx_t));
        if (!nv) { dc.fetch_ok = 0; return; }
        dc.verts = nv; dc.cap_verts = nc;
    }
    dc.verts[dc.n_verts++] = *v;
}

static int reserve_compact_refs(u32 additional)
{
    if (additional > UINT32_MAX-dc.n_refs) return 0;
    const u32 required = dc.n_refs+additional;
    if (required > dc.cap_refs) {
        u32 next_capacity = dc.cap_refs ? dc.cap_refs : 4096u;
        while (next_capacity < required) {
            if (next_capacity > UINT32_MAX/2u) return 0;
            next_capacity *= 2u;
        }
        rsx_vertex_ref* refs = (rsx_vertex_ref*)realloc(
            dc.refs, (size_t)next_capacity * sizeof(*refs));
        if (!refs) return 0;
        dc.refs = refs;
        dc.cap_refs = next_capacity;
    }
    return 1;
}

static void push_compact_ref(u32 vertex_id, u32 base_index)
{
    if (!reserve_compact_refs(1)) { dc.fetch_ok = 0; return; }
    dc.refs[dc.n_refs].vertex_id = vertex_id;
    dc.refs[dc.n_refs].base_index = base_index;
    dc.n_refs++;
}

static int reserve_compact_vertices(u64 bytes)
{
    if (bytes <= dc.compact_capacity)
        return 1;
    if (bytes > SIZE_MAX)
        return 0;
    u64 next_capacity = dc.compact_capacity ? dc.compact_capacity : 1u << 20;
    while (next_capacity < bytes) {
        if (next_capacity > SIZE_MAX / 2u)
            return 0;
        next_capacity *= 2u;
    }
    u8* vertices = (u8*)realloc(
        dc.compact_verts, (size_t)next_capacity);
    if (!vertices)
        return 0;
    dc.compact_verts = vertices;
    dc.compact_capacity = next_capacity;
    return 1;
}

static int reserve_legacy_vertices(u32 count)
{
    if (count <= dc.cap_verts)
        return 1;
    u32 next_capacity = dc.cap_verts ? dc.cap_verts : 4096u;
    while (next_capacity < count) {
        if (next_capacity > UINT32_MAX / 2u)
            return 0;
        next_capacity *= 2u;
    }
    vtx_t* vertices = (vtx_t*)realloc(
        dc.verts, (size_t)next_capacity * sizeof(*vertices));
    if (!vertices)
        return 0;
    dc.verts = vertices;
    dc.cap_verts = next_capacity;
    return 1;
}

static float ld_be_f32(const u8* p)
{
    const u32 v = ((u32)p[0] << 24) | ((u32)p[1] << 16) |
                  ((u32)p[2] << 8) | (u32)p[3];
    float f;
    memcpy(&f, &v, 4);
    return f;
}

static float ld_be_f16(const u8* p)
{
    const u16 h = (u16)((p[0] << 8) | p[1]);
    const u32 sign = (u32)(h >> 15) << 31;
    const u32 exp = (h >> 10) & 0x1F;
    const u32 man = h & 0x3FF;
    u32 out;
    if (exp == 0)
        out = sign;
    else if (exp == 31)
        out = sign | 0x7F800000u | (man << 13);
    else
        out = sign | ((exp + 112) << 23) | (man << 13);
    float f;
    memcpy(&f, &out, 4);
    return f;
}

static int fetch_attr(u32 i, u32 base, u32 vertex_id, u32 base_index,
                      float out[4])
{
    rsx_dsp_vertex_attr a;
    rsx_dsp_get_vertex_attr(&g.rsx, i, &a);
    if (!a.type || !a.size) return 0;
    out[0] = out[1] = out[2] = 0.0f;
    out[3] = 1.0f;
    const u32 elem_size = rsx_vertex_attrib_size(a.type, a.size);
    const u32 stride = a.stride ? a.stride : elem_size;
    const u32 divider_mask = rsx_dsp_reg(&g.rsx, 0x1FC0);
    if (a.frequency >= 2)
        g_ld_divider_fetches++;
    const u32 source_element = rsx_vertex_element_index(
        vertex_id, base_index, a.frequency,
        (divider_mask >> i) & 1u);
    const u8* p;
    if (dc.inl) {
        /* Inline vertices ignore the array offset and the data base: the
         * stream IS the array, packed at the declared stride. */
        const u64 at = (u64)source_element * dc.inl_stride + dc.inl_off[i];
        if (at + elem_size > dc.inl_bytes) return 0;
        p = dc.inl + at;
    } else {
        p = guest_ptr(
            a.location, base + a.offset + source_element * stride, elem_size);
    }
    if (!p) return 0;
    for (u32 c = 0; c < a.size && c < 4; c++) {
        switch (a.type) {
        case RSX_VTX_TYPE_FLOAT:
            out[c] = ld_be_f32(p + c * 4);
            break;
        case RSX_VTX_TYPE_HALF:
            out[c] = ld_be_f16(p + c * 2);
            break;
        case RSX_VTX_TYPE_UNORM8:
            out[c] = p[c] / 255.0f;
            break;
        case RSX_VTX_TYPE_UINT8:
            out[c] = (float)p[c];
            break;
        case RSX_VTX_TYPE_SNORM16: {
            const s16 v = (s16)((p[c * 2] << 8) | p[c * 2 + 1]);
            out[c] = v / 32767.0f;
            break;
        }
        case RSX_VTX_TYPE_SINT16: {
            const s16 v = (s16)((p[c * 2] << 8) | p[c * 2 + 1]);
            out[c] = (float)v;
            break;
        }
        case RSX_VTX_TYPE_CMP32: {
            const u32 w = ((u32)p[0] << 24) | ((u32)p[1] << 16) |
                          ((u32)p[2] << 8) | (u32)p[3];
            s32 x = (s32)(w & 0x7FF);          if (x & 0x400) x -= 0x800;
            s32 y = (s32)((w >> 11) & 0x7FF); if (y & 0x400) y -= 0x800;
            s32 z = (s32)((w >> 22) & 0x3FF); if (z & 0x200) z -= 0x400;
            out[0] = (float)x / 1023.0f;
            out[1] = (float)y / 1023.0f;
            out[2] = (float)z / 511.0f;
            out[3] = 1.0f;
            return 1;
        }
        default:
            return 0;
        }
    }
    return 1;
}

static void fetch_one(u32 base, u32 vertex_id, u32 base_index)
{
    vtx_t v;
    for (u32 i = 0; i < 16; i++) {
        rsx_dsp_vertex_attr a;
        rsx_dsp_get_vertex_attr(&g.rsx, i, &a);
        if (a.type && a.size &&
            fetch_attr(i, base, vertex_id, base_index, v.a[i])) continue;
        if (i == 0) { dc.fetch_ok = 0; return; }
        rsx_dsp_vertex_default(&g.rsx, i, v.a[i]);
        if (i == 3 && v.a[3][0] == 0 && v.a[3][1] == 0 && v.a[3][2] == 0 && v.a[3][3] == 1)
            v.a[3][0] = v.a[3][1] = v.a[3][2] = 1.0f;
    }
    push_vert(&v);
}

static void fetch_batches(void)
{
    const u32 base = rsx_dsp_vertex_data_base_offset(&g.rsx);
    for (u32 r = 0; r < dc.n_arr && dc.fetch_ok; r++)
        for (u32 i = 0; i < dc.arr[r].count && dc.fetch_ok; i++)
            fetch_one(base, dc.arr[r].first + i, 0);
    if (!dc.n_idx) return;
    const u32 base_index = rsx_dsp_vertex_data_base_index(&g.rsx);
    rsx_dsp_index_array ia; rsx_dsp_get_index_array(&g.rsx, &ia);
    /* Restart sentinel handling, same rule as the replay harness (RPCS3
     * RSXThread.cpp:398 "if (value == restart) continue" + rsx_methods.h
     * restart_index_enabled()/restart_index()): record a cut, never fetch
     * the phantom vertex. Kill-switch RSX_NO_RESTART shared with the
     * harness for byte-exact A/B. */
    static int s_no_restart = -1;
    if (s_no_restart < 0) s_no_restart = getenv("RSX_NO_RESTART") ? 1 : 0;
    const int restart_en = !s_no_restart && rsx_dsp_restart_index_enabled(&g.rsx, ia.is_u32);
    const u32 restart_val = rsx_dsp_restart_index(&g.rsx);
    for (u32 r = 0; r < dc.n_idx && dc.fetch_ok; r++)
        for (u32 i = 0; i < dc.idx[r].count && dc.fetch_ok; i++) {
            const u32 esz = ia.is_u32 ? 4 : 2;
            const u8* ip = guest_ptr(ia.location, ia.offset + (dc.idx[r].first + i) * esz, esz);
            if (!ip) { dc.fetch_ok = 0; return; }
            const u32 index = ia.is_u32
                ? (((u32)ip[0] << 24) | ((u32)ip[1] << 16) | ((u32)ip[2] << 8) | ip[3])
                : (u32)((ip[0] << 8) | ip[1]);
            if (restart_en && index == restart_val) {
                if (!rsx_restart_cut_push(&dc.cuts, &dc.n_cuts, &dc.cap_cuts,
                                          dc.n_verts)) {
                    dc.fetch_ok = 0;
                    return;
                }
                continue;
            }
            fetch_one(base, index, base_index);
        }
}

#include "rsx_live_geometry_cache.h"
#include "rsx_live_vertex_workers.h"
static void fetch_batches_hoisted(
    const rsx_vertex_layout_plan* layout, int packed_payload)
{
    if (ld_geom_begin(layout,packed_payload)) return;
#if defined(YZ_PERF_PROFILE)
    LONGLONG stage_begin = ld_profile_qpc();
#endif
    const int bulk_refs = (g_ld_cpu_work & 1u) != 0;
    for (u32 batch = 0; batch < dc.n_arr && dc.fetch_ok; batch++) {
        const u32 count = dc.arr[batch].count;
        if (bulk_refs) {
            if (!reserve_compact_refs(count)) { dc.fetch_ok = 0; return; }
            rsx_vertex_ref* output = dc.refs + dc.n_refs;
            for (u32 i = 0; i < count; ++i) {
                output[i].vertex_id = dc.arr[batch].first + i;
                output[i].base_index = 0;
            }
            dc.n_refs += count;
        } else for (u32 i = 0; i < count && dc.fetch_ok; i++)
            push_compact_ref(dc.arr[batch].first + i, 0);
    }

    if (dc.n_idx && dc.fetch_ok) {
        const u32 base_index = rsx_dsp_vertex_data_base_index(&g.rsx);
        rsx_dsp_index_array index_array;
        rsx_dsp_get_index_array(&g.rsx, &index_array);
        const u32 element_size = index_array.is_u32 ? 4u : 2u;
        static int no_restart = -1;
        if (no_restart < 0)
            no_restart = getenv("RSX_NO_RESTART") ? 1 : 0;
        const int restart_enabled =
            !no_restart &&
            rsx_dsp_restart_index_enabled(&g.rsx, index_array.is_u32);
        const u32 restart_value = rsx_dsp_restart_index(&g.rsx);

        for (u32 batch = 0; batch < dc.n_idx && dc.fetch_ok; batch++) {
            const u32 first = dc.idx[batch].first;
            const u32 count = dc.idx[batch].count;
            if (bulk_refs && !reserve_compact_refs(count)) {
                dc.fetch_ok = 0;
                return;
            }
            const u64 start64 =
                (u64)index_array.offset + (u64)first * element_size;
            const u64 bytes64 = (u64)count * element_size;
            const u8* contiguous = NULL;
            if (count && start64 <= UINT32_MAX &&
                bytes64 <= UINT32_MAX &&
                start64 + bytes64 <= 0x100000000ull) {
                contiguous = guest_ptr(
                    index_array.location, (u32)start64, (u32)bytes64);
            }
            /* Speculative batch writes are unpublished until every index has
             * passed restart detection. A restart uses the original cut path;
             * it overwrites any partial output at the unchanged n_refs. */
            if ((g_ld_cpu_work & 8192u) && bulk_refs && contiguous &&
                rsx_vertex_refs_decode_be(contiguous, count, index_array.is_u32,
                    base_index, restart_enabled, restart_value, dc.refs + dc.n_refs)) {
                dc.n_refs += count;
                continue;
            }
            for (u32 i = 0; i < count && dc.fetch_ok; i++) {
                const u32 source_offset =
                    index_array.offset + (first + i) * element_size;
                const u8* source = contiguous
                    ? contiguous + (size_t)i * element_size
                    : guest_ptr(
                        index_array.location, source_offset, element_size);
                if (!source) {
                    dc.fetch_ok = 0;
                    break;
                }
                const u32 index = index_array.is_u32
                    ? (((u32)source[0] << 24) |
                       ((u32)source[1] << 16) |
                       ((u32)source[2] << 8) | source[3])
                    : (u32)((source[0] << 8) | source[1]);
                if (restart_enabled && index == restart_value) {
                    if (!rsx_restart_cut_push(
                            &dc.cuts, &dc.n_cuts, &dc.cap_cuts,
                            dc.n_refs)) {
                        dc.fetch_ok = 0;
                        break;
                    }
                    continue;
                }
                if (bulk_refs) {
                    dc.refs[dc.n_refs].vertex_id = index;
                    dc.refs[dc.n_refs++].base_index = base_index;
                } else push_compact_ref(index, base_index);
            }
        }
    }

    if (!dc.fetch_ok)
        return;
    dc.n_source_refs = dc.n_refs;
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.vertex_refs_qpc += ld_profile_qpc() - stage_begin;
    stage_begin = ld_profile_qpc();
#endif
    /* Mode 2 trades repeated GPU vertex invocations for no CPU deduplication.
     * Keep occurrence order and the existing restart/topology machinery. Even
     * if raw packing later falls back, CPU fetching accepts unremapped refs.
     * Geometry-cache operation deliberately retains its existing contract. */
    const int pull_occurrences = g_ld_pull_enabled==2 &&
        ld_vertex_mask_signature() && !ld_geometry_cache_enabled();
    if (packed_payload && !pull_occurrences && dc.n_refs > 1) {
        u32 unique_refs = dc.n_refs;
        if (rsx_vertex_remap_build_ex(
                &dc.ref_remap, dc.refs, dc.n_refs, &unique_refs,
                (g_ld_cpu_work & 2u) != 0)) {
            dc.refs_remapped = unique_refs < dc.n_refs;
            dc.n_refs = unique_refs;
        }
    }
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.vertex_remap_qpc += ld_profile_qpc() - stage_begin;
    stage_begin = ld_profile_qpc();
#endif
    dc.layout = *layout;
    rsx_vertex_fetch_plan_init(
        &dc.fetch_plan, &g.rsx, layout,
        (rsx_vertex_guest_ptr_fn)g.guest_ptr, g.guest_user);
    rsx_vertex_fetch_plan_set_inline(&dc.fetch_plan, &g.rsx, dc.inl, dc.inl_bytes);
    rsx_vertex_fetch_plan_prepare(&dc.fetch_plan, dc.refs, dc.n_refs);
    for (u32 slot = 0; slot < layout->count; slot++) {
        const u32 attr = layout->attrs[slot];
        if (dc.fetch_plan.attr[attr].desc.frequency >= 2)
            g_ld_divider_fetches += dc.n_refs;
    }
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.vertex_plan_qpc += ld_profile_qpc() - stage_begin;
    stage_begin = ld_profile_qpc();
#endif
    if (packed_payload) {
        if (g_ld_pull_enabled>0 && ld_vertex_mask_signature() && !ld_geometry_cache_enabled() &&
            rsx_vertex_pull_pack(&g_ld_pull_payload,&dc.fetch_plan,dc.refs,dc.n_refs,VERT_BUFFER_SIZE)) {
            g_ld_pull_active=1; dc.n_verts=dc.n_refs;
            ++g_ld_pull_draws; g_ld_pull_vertices+=dc.n_refs; g_ld_pull_bytes+=g_ld_pull_payload.bytes;
#if defined(YZ_PERF_PROFILE)
            g_ld_profile.total.vertex_decode_qpc += ld_profile_qpc()-stage_begin;
#endif
            return;
        }
        if (g_ld_pull_enabled>0) ++g_ld_pull_bypasses;
        ld_geom_prepare();
        const u64 required = (u64)dc.n_refs * layout->stride;
        if (!reserve_compact_vertices(required)) {
            dc.fetch_ok = 0;
            return;
        }
        static int scalar = -1;
        if (scalar < 0) scalar = getenv("RSX_SCALAR_VERTEX_FETCH") != NULL;
        if (!scalar) {
            dc.fetch_ok = ld_vertex_cache_enabled()
                ? rsx_vertex_fetch_cached(&g_ld_vertex_cache,&dc.fetch_plan,dc.refs,dc.n_refs,dc.compact_verts)
                : ld_vertex_fetch_parallel(&dc.fetch_plan,dc.refs,dc.n_refs,dc.compact_verts,
                    ((g_ld_cpu_work & 256u) ? RSX_VERTEX_BATCH_FLOAT_BYTE : 0u) |
                    ((g_ld_cpu_work & 2048u) ? RSX_VERTEX_BATCH_SINT16 : 0u));
        } else for (u32 i = 0; i < dc.n_refs; i++) {
            u8* destination = layout->stride
                ? dc.compact_verts + (u64)i * layout->stride : NULL;
            if (!rsx_vertex_fetch_one(
                    &dc.fetch_plan, &dc.refs[i], destination)) {
                dc.fetch_ok = 0;
                return;
            }
        }
    } else {
        /*
         * H and M deliberately retain the complete legacy payload.  With an
         * all-attribute layout, slot order is register order, so the helper
         * writes exactly the original attribute*16 byte offsets.
         */
        if (!reserve_legacy_vertices(dc.n_refs)) {
            dc.fetch_ok = 0;
            return;
        }
        /* Legacy treats an absent ATTR0 as a failed group, even though other
         * absent attributes use their RSX current/default value. */
        if (dc.n_refs &&
            (!dc.fetch_plan.attr[0].desc.type ||
             !dc.fetch_plan.attr[0].desc.size)) {
            dc.fetch_ok = 0;
            return;
        }
        for (u32 i = 0; i < dc.n_refs; i++) {
            if (!rsx_vertex_fetch_one(
                    &dc.fetch_plan, &dc.refs[i],
                    (u8*)&dc.verts[i])) {
                dc.fetch_ok = 0;
                return;
            }
        }
    }
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.vertex_decode_qpc += ld_profile_qpc() - stage_begin;
#endif
    dc.n_verts = dc.n_refs;
    if (packed_payload) ld_geom_finish();
}

static const float* dc_vertex_attr(
    u32 vertex, u32 attr, float fallback[4])
{
    if (!ld_vertex_compact_payload())
        return dc.verts[vertex].a[attr];
    const s8 slot = dc.layout.slot_by_attr[attr];
    if (g_ld_pull_active && slot>=0 && vertex<dc.n_verts) {
        float decoded[16*4];
        if (rsx_vertex_fetch_one(&dc.fetch_plan,&dc.refs[vertex],(u8*)decoded)) {
            memcpy(fallback,decoded+(u32)slot*4,16); return fallback;
        }
        memcpy(fallback,dc.fetch_plan.attr[attr].default_value,16);
        return fallback;
    }
    if (slot >= 0 && vertex < dc.n_verts)
        return (const float*)(
            dc.compact_verts + (u64)vertex * dc.layout.stride +
            (u32)slot * 16u);
    memcpy(fallback, dc.fetch_plan.attr[attr].default_value, 16);
    return fallback;
}

/* Diagnostic-only counterpart to dc_vertex_attr().  Compact rendering omits
 * attributes the active vertex program does not read, but the legacy replay
 * fingerprint contains all sixteen RSX attributes.  Re-fetch an omitted,
 * enabled attribute from the original guest reference so a CSV hash compares
 * the producer bytes rather than the two renderers' different upload layouts. */
static const float* dc_vertex_attr_canonical(
    u32 vertex, u32 attr, float fallback[4])
{
    if (!ld_vertex_compact_payload())
        return dc.verts[vertex].a[attr];
    const s8 slot = dc.layout.slot_by_attr[attr];
    if (g_ld_pull_active && slot>=0 && vertex<dc.n_verts)
        return dc_vertex_attr(vertex,attr,fallback);
    if (slot >= 0 && vertex < dc.n_verts)
        return (const float*)(
            dc.compact_verts + (u64)vertex * dc.layout.stride +
            (u32)slot * 16u);

    const rsx_vertex_fetch_attr* fetch = &dc.fetch_plan.attr[attr];
    if (vertex < dc.n_verts && fetch->desc.type && fetch->desc.size &&
        fetch->elem_size) {
        const rsx_vertex_ref* ref = &dc.refs[vertex];
        const u32 element = rsx_vertex_element_index(
            ref->vertex_id, ref->base_index, fetch->desc.frequency,
            (dc.fetch_plan.divider_mask >> attr) & 1u);
        const u64 offset =
            (u64)dc.fetch_plan.base_offset + fetch->desc.offset +
            (u64)element * fetch->stride;
        if (offset <= UINT32_MAX) {
            const u8* source = guest_ptr(
                fetch->desc.location, (u32)offset, fetch->elem_size);
            if (source && rsx_vertex_decode_element(
                    fetch->desc.type, fetch->desc.size,
                    source, fallback))
                return fallback;
        }
    }
    memcpy(fallback, fetch->default_value, 16);
    return fallback;
}

/* primitive ids = raw NV4097 VERTEX_BEGIN_END arg (rsx_dispatch stores it raw;
 * matches the replay harness). These were off by one (4/5/6/7), which dropped
 * EVERY quad/triangle draw through the switch's default: return -> black. */
#define PRIM_TRIANGLES       5
#define PRIM_TRIANGLE_STRIP  6
#define PRIM_TRIANGLE_FAN    7
#define PRIM_QUADS           8

/* Live-draw activity counters (verification: is real geometry flowing, or only
 * clears?). Reported per presented frame in rsx_live_draw_present. */
/* DRAW_ARRAYS/DRAW_INDEX_ARRAY writes are packets. Multiple packets between a
 * single BEGIN/END are deliberately coalesced into one D3D12 DrawInstanced,
 * so comparing packet count directly with executed D3D draws was invalid.
 * Keep two independently balanced ledgers instead:
 *
 *   packets_seen = packets_queued + packets_movie + packets_queue_full
 *   groups_seen  = groups_executed + groups_probe_skipped + every group_drop_* outcome
 *
 * An END with no accepted packet is counted separately as groups_empty and is
 * not a render attempt. This makes every early return explicit. */
typedef struct ld_stats {
    unsigned long long packets_seen;
    unsigned long long packets_queued;
    unsigned long long packets_movie;
    unsigned long long packets_queue_full;
    unsigned long long groups_seen;
    unsigned long long groups_empty;
    unsigned long long groups_executed;
    unsigned long long groups_probe_skipped;
    unsigned long long group_drop_fetch;
    unsigned long long group_drop_degenerate;
    unsigned long long group_drop_primitive;
    unsigned long long group_drop_alloc;
    unsigned long long group_drop_pso;
    unsigned long long group_drop_ring;
    unsigned long long group_drop_surface;
    unsigned long long clears;
    unsigned long long clear_drop_surface;
    unsigned long long implicit_depth_clears;
} ld_stats;

static ld_stats g_ld_stats;

void rsx_live_draw_a010_probe_begin(void)
{
    if ((!getenv("RSX_A010_PROBE") &&
         !getenv("RSX_A010_SURFACE_DUMP")) || !g.ready)
        return;
    /*
     * Targeted surface readbacks submit and fence the open D3D12 list. When
     * surface capture alone is requested, defer that cost until AUTH confirms
     * that both the character palette and verified camera are synchronized.
     * Explicit RSX_A010_PROBE retains its scene-open diagnostic behavior.
     */
    if (!getenv("RSX_A010_PROBE") &&
        InterlockedCompareExchange(
            &g_yz_a010_reference_camera_active, 0, 0) == 0)
        return;
    if (g_yz_runtime_config.a010_start_reference) {
        /* Deterministic visual-verification camera derived from the shipped
         * cam_Came_000_002.cmt frame 612. Install it on the RSX thread as soon
         * as the a010 probe opens so a later blocked PPU scene update cannot
         * prevent the reference matrix from reaching the first world draws. */
        static const float reference_matrix_612[16] = {
             3.18890834f,   -0.000270011135f,  0.08452246f,   5.81511511f,
            -0.0102274104f,  5.65674844f,      0.403935942f, -18.5085361f,
             0.0264371686f,  0.0712562195f,   -0.997207931f,  9.99292802f,
             0.0264345249f,  0.0712490938f,   -0.99710821f,  10.0919287f,
        };
        static const float reference_matrix_874[16] = {
             6.80647601f,   -0.00327668415f,  0.611324803f, -36.9135075f,
             0.00523179535f, 12.1491076f,     0.00686819648f, -38.8146474f,
             0.0894642733f,  0.000524588748f,-0.996090306f, -11.7467763f,
             0.0894553268f,  0.000524536289f,-0.995990697f, -11.6456016f,
        };
        const float* reference_matrix =
            g_yz_runtime_config.a010_reference_874
                ? reference_matrix_874 : reference_matrix_612;
        rsx_live_draw_set_a010_camera_matrix(reference_matrix);
    }
    CreateDirectoryA("scratch\\a010_probe", NULL);
    g_ld_a010_probe_start_frame = g_ld_frames;
    g_ld_a010_probe_sample = 0;
    g_ld_a010_probe_touched = 0;
    InterlockedExchange(&g_ld_a010_world_ready, 0);
    InterlockedExchange(&g_ld_a010_probe_active, 1);
    fprintf(stderr,
            "[a010-probe] BEGIN live_frame=%u surfaces=%u packets=%llu groups=%llu\n",
            g_ld_frames, g.n_surfaces, g_ld_stats.packets_seen,
            g_ld_stats.groups_seen);
    fflush(stderr);
}

int rsx_live_draw_a010_probe_active(void)
{
    return InterlockedCompareExchange(&g_ld_a010_probe_active, 0, 0) != 0;
}

int rsx_live_draw_a010_world_ready(void)
{
    return InterlockedCompareExchange(&g_ld_a010_world_ready, 0, 0) != 0;
}

static unsigned long long ld_groups_accounted(void)
{
    return g_ld_stats.groups_executed + g_ld_stats.groups_probe_skipped +
           g_ld_stats.group_drop_fetch +
           g_ld_stats.group_drop_degenerate + g_ld_stats.group_drop_primitive +
           g_ld_stats.group_drop_alloc + g_ld_stats.group_drop_pso +
           g_ld_stats.group_drop_ring + g_ld_stats.group_drop_surface;
}

#if defined(YZ_PERF_PROFILE)
static double ld_profile_ticks_ms(u64 ticks)
{
    return g_ld_profile.qpc_frequency
        ? (double)ticks * 1000.0 / (double)g_ld_profile.qpc_frequency
        : 0.0;
}

static void ld_profile_present(u32 frame)
{
    const LONGLONG now = ld_profile_qpc();
    const double frame_ms = ld_profile_ticks_ms(
        (u64)(now - g_ld_profile.previous_present_qpc));
    const ld_profile_counts* total = &g_ld_profile.total;
    const ld_profile_counts* previous = &g_ld_profile.previous;
#define LD_PROFILE_DELTA(field) (total->field - previous->field)
    const u64 packets =
        g_ld_stats.packets_seen - g_ld_profile.previous_packets;
    const u64 groups =
        g_ld_stats.groups_seen - g_ld_profile.previous_groups;
    const u64 executed =
        g_ld_stats.groups_executed - g_ld_profile.previous_executed;
    const u64 evictions =
        g_ld_texture_cache_evictions - g_ld_profile.previous_evictions;
    const u64 refreshes =
        g_ld_vtex_refreshes - g_ld_profile.previous_refreshes;
    const u64 used_attribute_draws =
        LD_PROFILE_DELTA(used_attribute_draws);
    const double used_attribute_average = used_attribute_draws
        ? (double)LD_PROFILE_DELTA(used_attribute_sum) /
              (double)used_attribute_draws
        : 0.0;
    const int compile_free =
        LD_PROFILE_DELTA(vs_compile_calls) == 0 &&
        LD_PROFILE_DELTA(ps_compile_calls) == 0;
    /* Bounded in-memory CSV, saved on normal close. No file I/O or duplicate
     * stderr/adapter reports in CSV mode. Scopes still overlap. */
    rsx_profile_buffer* csv=&g_ld_profile_csv;
    static int csv_initialized;
    if (!csv_initialized) {
        csv_initialized = 1;
        const char* output = getenv("RSX_PROFILE_CSV");
        if (output && *output) {
            if (!rsx_profile_buffer_init(csv,output,"frame,qpc,dt_ms,draw_cpu_ms,vertex_pack_ms,"
                "flush_ms,fence_wait_ms,decompile_ms,vs_compile_ms,ps_compile_ms,"
                "create_pso_ms,texture_decode_ms,draws,vertices,texture_upload_bytes,"
                "evictions,pso_misses,ref_flushes,gpu_ms,texture_hash_ms,texture_hash_bytes,pso_prepare_ms,"
                "pso_lookup_ms,vertex_refs_ms,vertex_remap_ms,vertex_plan_ms,vertex_decode_ms,cpu_work,"
                "blit_cpu_ms,blit_requested_pixels,blit_row_pixels,qpc_frequency,draw_begin_qpc,draw_end_qpc,frame_limit_ms,vp_prepare_ms,fp_prepare_ms,vp_cache_hits,vp_cache_misses,topology_index_ms,"
                "texture_watch_ms,texture_watch_queries,texture_watch_dirty_pages,texture_watch_skip_bytes,texture_watch_skips,texture_watch_audits,texture_watch_races,texture_watch_failures,vertex_cache,vertex_cache_hits,vertex_cache_misses,vertex_cache_bypasses,vertex_cache_compared_bytes,vertex_cache_storage_bytes,geometry_cache,geometry_cache_hits,geometry_cache_misses,geometry_cache_bypasses,geometry_cache_queries,geometry_cache_dirty_pages,geometry_cache_storage_bytes,geometry_cache_audits,geometry_cache_races,geometry_cache_failures,geometry_cache_query_ms,geometry_cache_begin_ms,geometry_cache_store_ms,geometry_cache_copy_ms,geometry_cache_hit_vertices,geometry_cache_hit_refs,vertex_workers,vertex_worker_draws,vertex_worker_vertices,vertex_worker_large_draws,vertex_worker_large_vertices,vertex_worker_parallel_draws,vertex_worker_parallel_vertices,vertex_worker_jobs,vertex_worker_bypasses,vertex_worker_audits,vertex_worker_races,vertex_worker_failures,vertex_worker_wait_ms,shader_disk_load_ms,shader_disk_store_ms,shader_blob_create_ms,shader_disk_load_calls,shader_disk_store_calls,vs_blob_lookup_ms,ps_blob_lookup_ms,shader_disk_load_open_ms,shader_disk_load_read_ms,shader_disk_load_close_ms,shader_disk_load_progress_ms,shader_disk_load_other_ms,shader_disk_load_open_calls,shader_disk_load_read_calls,shader_disk_load_close_calls,shader_disk_load_progress_writes,texture_decode_calls,texture_decode_miss_calls,texture_decode_refresh_calls,texture_decode_retry_calls,texture_decode_create_ms,texture_decode_create_calls,texture_decode_create_max_ms,texture_decode_create_max_width,texture_decode_create_max_height,texture_decode_create_max_format,texture_decode_create_max_mips,texture_decode_create_max_array_size,texture_decode_create_max_kind,texture_decode_upload_memcpy_ms,texture_decode_upload_rows,texture_decode_copy_record_ms,texture_decode_copy_regions,texture_decode_barrier_record_ms,texture_decode_barriers,texture_decode_other_ms\n",32768,2048))
                fprintf(stderr,"[profile-buffer] renderer allocation failed\n");
        }
    }
    if (csv->rows) {
        extern void cellGcmGetBlitProfile(u64*,u64*,u64*);
        static u64 previous_ticks,previous_pixels,previous_row_pixels;
        u64 blit_ticks,blit_pixels,blit_row_pixels;
        cellGcmGetBlitProfile(&blit_ticks,&blit_pixels,&blit_row_pixels);
        static u64 previous_limit_ticks;
        static u64 previous_watch_queries, previous_watch_dirty_pages, previous_watch_skip_bytes;
        static u64 previous_watch_skips, previous_watch_audits, previous_watch_races, previous_watch_failures;
        static u64 previous_vertex_hits, previous_vertex_misses, previous_vertex_bypasses, previous_vertex_compared;
        static u64 previous_geom_hits, previous_geom_misses, previous_geom_bypasses, previous_geom_queries;
        static u64 previous_geom_dirty, previous_geom_audits, previous_geom_races, previous_geom_failures, previous_geom_query_ticks;
        static u64 previous_geom_begin_ticks, previous_geom_store_ticks, previous_geom_copy_ticks, previous_geom_hit_vertices, previous_geom_hit_refs;
        static ld_vertex_worker_stats previous_workers;
        static u64 previous_worker_wait_ticks;
        const u64 shader_load_ticks = LD_PROFILE_DELTA(shader_disk_load_qpc);
        const u64 shader_load_subphase_ticks =
            LD_PROFILE_DELTA(shader_disk_load_open_qpc) +
            LD_PROFILE_DELTA(shader_disk_load_read_qpc) +
            LD_PROFILE_DELTA(shader_disk_load_close_qpc) +
            LD_PROFILE_DELTA(shader_disk_load_progress_qpc) +
            LD_PROFILE_DELTA(shader_blob_create_qpc);
        const u64 shader_load_other_ticks =
            shader_load_ticks > shader_load_subphase_ticks
                ? shader_load_ticks - shader_load_subphase_ticks : 0;
        const u64 texture_decode_ticks = LD_PROFILE_DELTA(texture_decode_qpc);
        const u64 texture_decode_subphase_ticks =
            LD_PROFILE_DELTA(texture_decode_create_qpc) +
            LD_PROFILE_DELTA(texture_decode_upload_memcpy_qpc) +
            LD_PROFILE_DELTA(texture_decode_copy_record_qpc) +
            LD_PROFILE_DELTA(texture_decode_barrier_record_qpc);
        const u64 texture_decode_other_ticks =
            texture_decode_ticks > texture_decode_subphase_ticks
                ? texture_decode_ticks - texture_decode_subphase_ticks : 0;
        rsx_profile_buffer_printf(csv, "%u,%lld,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,"
            "%.6f,%.6f,%llu,%llu,%llu,%llu,%llu,%llu,%.6f,%.6f,%llu,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%u,%.6f,%llu,%llu,%lld,%lld,%lld,%.6f,%.6f,%.6f,%llu,%llu,%.6f,%.6f,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%u,%llu,%llu,%llu,%llu,%llu,%u,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%.6f,%.6f,%.6f,%.6f,%llu,%llu,%u,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%.6f,%.6f,%.6f,%.6f,%llu,%llu,%.6f,%.6f,"
            "%.6f,%.6f,%.6f,%.6f,%.6f,%llu,%llu,%llu,%llu,"
            "%llu,%llu,%llu,%llu,%.6f,%llu,%.6f,%u,%u,%u,%u,%u,%u,"
            "%.6f,%llu,%.6f,%llu,%.6f,%llu,%.6f\n", frame, now, frame_ms,
            ld_profile_ticks_ms(LD_PROFILE_DELTA(sink_end_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(vertex_fetch_pack_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(flush_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(fence_wait_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(decompile_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(vs_compile_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(ps_compile_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(create_pso_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(texture_decode_qpc)),
            (unsigned long long)executed,
            (unsigned long long)LD_PROFILE_DELTA(expanded_vertices),
            (unsigned long long)LD_PROFILE_DELTA(texture_upload_bytes),
            (unsigned long long)evictions,
            (unsigned long long)LD_PROFILE_DELTA(pso_misses),
            (unsigned long long)LD_PROFILE_DELTA(flush_reason[LD_FLUSH_GUEST_REFERENCE]),
            g_ld_gpu_frequency ? (double)LD_PROFILE_DELTA(gpu_ticks)*1000.0/g_ld_gpu_frequency : -1.0,
            ld_profile_ticks_ms(LD_PROFILE_DELTA(texture_hash_qpc)),
            (unsigned long long)LD_PROFILE_DELTA(texture_hash_bytes),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(pso_prepare_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(pso_lookup_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(vertex_refs_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(vertex_remap_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(vertex_plan_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(vertex_decode_qpc)),g_ld_cpu_work,
            ld_profile_ticks_ms(blit_ticks-previous_ticks),
            (unsigned long long)(blit_pixels-previous_pixels),
            (unsigned long long)(blit_row_pixels-previous_row_pixels),
            g_ld_profile.qpc_frequency,g_ld_profile.first_draw_qpc,g_ld_profile.last_draw_qpc,
            ld_profile_ticks_ms(g_ld_frame_limit_wait_ticks-previous_limit_ticks),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(vp_prepare_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(fp_prepare_qpc)),
            (unsigned long long)LD_PROFILE_DELTA(vp_cache_hits),
            (unsigned long long)LD_PROFILE_DELTA(vp_cache_misses),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(topology_index_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(texture_watch_qpc)),
            (unsigned long long)(g_texture_watch_queries-previous_watch_queries),
            (unsigned long long)(g_texture_watch_dirty_pages-previous_watch_dirty_pages),
            (unsigned long long)(g_texture_watch_skip_bytes-previous_watch_skip_bytes),
            (unsigned long long)(g_texture_watch_skips-previous_watch_skips),
            (unsigned long long)(g_texture_watch_audits-previous_watch_audits),
            (unsigned long long)(g_texture_watch_races-previous_watch_races),
            (unsigned long long)(g_texture_watch_failures-previous_watch_failures),
            (unsigned)ld_vertex_cache_enabled(),
            (unsigned long long)(g_ld_vertex_cache.hits-previous_vertex_hits),
            (unsigned long long)(g_ld_vertex_cache.misses-previous_vertex_misses),
            (unsigned long long)(g_ld_vertex_cache.bypasses-previous_vertex_bypasses),
            (unsigned long long)(g_ld_vertex_cache.compared_bytes-previous_vertex_compared),
            (unsigned long long)g_ld_vertex_cache.bytes,
            (unsigned)ld_geometry_cache_enabled(),
            (unsigned long long)(g_geom_stats.hits-previous_geom_hits),
            (unsigned long long)(g_geom_stats.misses-previous_geom_misses),
            (unsigned long long)(g_geom_stats.bypasses-previous_geom_bypasses),
            (unsigned long long)(g_geom_stats.queries-previous_geom_queries),
            (unsigned long long)(g_geom_stats.dirty_pages-previous_geom_dirty),
            (unsigned long long)g_geom_stats.bytes,
            (unsigned long long)(g_geom_stats.audits-previous_geom_audits),
            (unsigned long long)(g_geom_stats.races-previous_geom_races),
            (unsigned long long)(g_geom_stats.failures-previous_geom_failures),
            ld_profile_ticks_ms(g_geom_query_ticks-previous_geom_query_ticks),
            ld_profile_ticks_ms(g_geom_begin_ticks-previous_geom_begin_ticks),
            ld_profile_ticks_ms(g_geom_store_ticks-previous_geom_store_ticks),
            ld_profile_ticks_ms(g_geom_copy_ticks-previous_geom_copy_ticks),
            (unsigned long long)(g_geom_stats.hit_vertices-previous_geom_hit_vertices),
            (unsigned long long)(g_geom_stats.hit_refs-previous_geom_hit_refs),
            (unsigned)ld_vertex_worker_count(),
            (unsigned long long)(g_vertex_worker_stats.draws-previous_workers.draws),
            (unsigned long long)(g_vertex_worker_stats.vertices-previous_workers.vertices),
            (unsigned long long)(g_vertex_worker_stats.large_draws-previous_workers.large_draws),
            (unsigned long long)(g_vertex_worker_stats.large_vertices-previous_workers.large_vertices),
            (unsigned long long)(g_vertex_worker_stats.parallel_draws-previous_workers.parallel_draws),
            (unsigned long long)(g_vertex_worker_stats.parallel_vertices-previous_workers.parallel_vertices),
            (unsigned long long)(g_vertex_worker_stats.jobs-previous_workers.jobs),
            (unsigned long long)(g_vertex_worker_stats.bypasses-previous_workers.bypasses),
            (unsigned long long)(g_vertex_worker_stats.audits-previous_workers.audits),
            (unsigned long long)(g_vertex_worker_stats.races-previous_workers.races),
            (unsigned long long)(g_vertex_worker_stats.failures-previous_workers.failures),
            ld_profile_ticks_ms(g_vertex_worker_wait_ticks-previous_worker_wait_ticks),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(shader_disk_load_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(shader_disk_store_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(shader_blob_create_qpc)),
            (unsigned long long)LD_PROFILE_DELTA(shader_disk_load_calls),
            (unsigned long long)LD_PROFILE_DELTA(shader_disk_store_calls),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(vs_blob_lookup_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(ps_blob_lookup_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(shader_disk_load_open_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(shader_disk_load_read_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(shader_disk_load_close_qpc)),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(shader_disk_load_progress_qpc)),
            ld_profile_ticks_ms(shader_load_other_ticks),
            (unsigned long long)LD_PROFILE_DELTA(shader_disk_load_open_calls),
            (unsigned long long)LD_PROFILE_DELTA(shader_disk_load_read_calls),
            (unsigned long long)LD_PROFILE_DELTA(shader_disk_load_close_calls),
            (unsigned long long)LD_PROFILE_DELTA(shader_disk_load_progress_writes),
            (unsigned long long)LD_PROFILE_DELTA(texture_decode_calls),
            (unsigned long long)LD_PROFILE_DELTA(texture_decode_miss_calls),
            (unsigned long long)LD_PROFILE_DELTA(texture_decode_refresh_calls),
            (unsigned long long)LD_PROFILE_DELTA(texture_decode_retry_calls),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(texture_decode_create_qpc)),
            (unsigned long long)LD_PROFILE_DELTA(texture_decode_create_calls),
            ld_profile_ticks_ms(g_ld_profile.frame_texture_create_max_qpc),
            g_ld_profile.frame_texture_create_max_width,
            g_ld_profile.frame_texture_create_max_height,
            g_ld_profile.frame_texture_create_max_format,
            g_ld_profile.frame_texture_create_max_mips,
            g_ld_profile.frame_texture_create_max_array_size,
            g_ld_profile.frame_texture_create_max_kind,
            ld_profile_ticks_ms(LD_PROFILE_DELTA(texture_decode_upload_memcpy_qpc)),
            (unsigned long long)LD_PROFILE_DELTA(texture_decode_upload_rows),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(texture_decode_copy_record_qpc)),
            (unsigned long long)LD_PROFILE_DELTA(texture_decode_copy_regions),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(texture_decode_barrier_record_qpc)),
            (unsigned long long)LD_PROFILE_DELTA(texture_decode_barriers),
            ld_profile_ticks_ms(texture_decode_other_ticks));
        previous_workers=g_vertex_worker_stats;
        previous_worker_wait_ticks=g_vertex_worker_wait_ticks;
        previous_geom_hits=g_geom_stats.hits; previous_geom_misses=g_geom_stats.misses;
        previous_geom_bypasses=g_geom_stats.bypasses; previous_geom_queries=g_geom_stats.queries;
        previous_geom_dirty=g_geom_stats.dirty_pages; previous_geom_audits=g_geom_stats.audits;
        previous_geom_races=g_geom_stats.races; previous_geom_failures=g_geom_stats.failures;
        previous_geom_query_ticks=g_geom_query_ticks;
        previous_geom_begin_ticks=g_geom_begin_ticks; previous_geom_store_ticks=g_geom_store_ticks;
        previous_geom_copy_ticks=g_geom_copy_ticks; previous_geom_hit_vertices=g_geom_stats.hit_vertices;
        previous_geom_hit_refs=g_geom_stats.hit_refs;
        previous_vertex_hits=g_ld_vertex_cache.hits; previous_vertex_misses=g_ld_vertex_cache.misses;
        previous_vertex_bypasses=g_ld_vertex_cache.bypasses; previous_vertex_compared=g_ld_vertex_cache.compared_bytes;
        previous_watch_queries=g_texture_watch_queries; previous_watch_dirty_pages=g_texture_watch_dirty_pages;
        previous_watch_skip_bytes=g_texture_watch_skip_bytes; previous_watch_skips=g_texture_watch_skips;
        previous_watch_audits=g_texture_watch_audits; previous_watch_races=g_texture_watch_races;
        previous_watch_failures=g_texture_watch_failures;
        previous_limit_ticks=g_ld_frame_limit_wait_ticks;
        previous_ticks=blit_ticks; previous_pixels=blit_pixels; previous_row_pixels=blit_row_pixels;
    }
    ld_pull_profile(frame,now);
    g_ld_profile.measured_frames++;
    g_ld_profile.total_frame_ms += frame_ms;
    if (compile_free) {
        g_ld_profile.compile_free_frames++;
        g_ld_profile.compile_free_frame_ms += frame_ms;
    }
    /*
     * The two matched visual-validation windows are deliberately small.
     * Emit one aggregate line per presented frame there so an improvement
     * below the generic 250 ms slow-frame threshold remains measurable.
     * Scene identity is still established by the run driver's asset marker
     * and screenshots; these values are only run-local capture locators.
     */
    const int matched_window =
        (frame >= 2240u && frame <= 2300u) ||
        (frame >= 4800u && frame <= 4900u);
    const int emit =
        frame <= 16u || matched_window || (frame & 63u) == 0u ||
        frame_ms >= 250.0 ||
        LD_PROFILE_DELTA(pso_misses) != 0 ||
        LD_PROFILE_DELTA(pso_full) != 0 ||
        LD_PROFILE_DELTA(flush_reason[LD_FLUSH_VERTEX_RING]) != 0 ||
        LD_PROFILE_DELTA(flush_reason[LD_FLUSH_RETIRE_QUEUE]) != 0 ||
        LD_PROFILE_DELTA(
            flush_reason[LD_FLUSH_PIXEL_CONSTANT_RING]) != 0 ||
        LD_PROFILE_DELTA(ps_constant_capacity_failures) != 0;

    if (emit && !csv->rows) {
        DXGI_QUERY_VIDEO_MEMORY_INFO memory = {0};
        if (g_ld_profile.adapter)
            g_ld_profile.adapter->lpVtbl->QueryVideoMemoryInfo(
                g_ld_profile.adapter, 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL,
                &memory);
        fprintf(stderr,
                "[rsx-perf] frame=%u dt_ms=%.3f "
                "pso{look=%llu hit=%llu miss=%llu miss_total=%llu "
                "probes=%llu full=%llu cached=%u capacity=%u mem_kb=%.1f} "
                "reject{requests=%llu unique=%u "
                "world=%llu/%u character=%llu/%u "
                "ui=%llu/%u other=%llu/%u} "
                "hlsl{vs_lookup=%llu vs_hit=%llu vs_compile=%llu "
                "vs_new=%llu vs_unique=%u ps_lookup=%llu ps_hit=%llu "
                "ps_compile=%llu ps_new=%llu ps_unique=%u} "
                "time_ms{decompile=%.3f vs_compile=%.3f ps_compile=%.3f "
                "create_pso=%.3f flush=%.3f fence=%.3f draw_cpu=%.3f} "
                "vertex{path=%s used_avg=%.3f used_draws=%llu used_max=%u "
                "legacy_mb=%.3f actual_mb=%.3f fetch_pack_ms=%.3f} "
                "vb_sync{flushes=%llu flush_ms=%.3f wait_ms=%.3f} "
                "frame{compile_free=%u} "
                "draw{packets=%llu groups=%llu exec=%llu "
                "input_v=%llu expanded_v=%llu vb_mb=%.3f} "
                "flush{present=%llu ref=%llu vb=%llu retire=%llu "
                "movie=%llu movie_present=%llu readback=%llu} "
                "tex{cached=%u evict=%llu refresh=%llu upload_mb=%.3f "
                "decode=%llu decode_ms=%.3f upload_hi_mb=%.3f "
                "retired_hi=%u} "
                "rings{vb_hi_mb=%.3f upload_total_hi_mb=%.3f "
                "vb_total_hi_mb=%.3f retired_total_hi=%u} "
                "vram{usage_mb=%.1f budget_mb=%.1f reservation_mb=%.1f}\n",
                frame, frame_ms,
                (unsigned long long)LD_PROFILE_DELTA(pso_lookups),
                (unsigned long long)LD_PROFILE_DELTA(pso_hits),
                (unsigned long long)LD_PROFILE_DELTA(pso_misses),
                (unsigned long long)total->pso_misses,
                (unsigned long long)LD_PROFILE_DELTA(pso_probes),
                (unsigned long long)LD_PROFILE_DELTA(pso_full),
                g.n_psos,
                MAX_PSOS,
                (double)sizeof(g.psos) / 1024.0,
                (unsigned long long)total->pso_full,
                g_ld_profile.n_rejected_pso_keys,
                (unsigned long long)
                    g_ld_profile.rejected_pso_requests[LD_REJECT_WORLD],
                g_ld_profile.rejected_pso_unique[LD_REJECT_WORLD],
                (unsigned long long)
                    g_ld_profile.rejected_pso_requests[LD_REJECT_CHARACTER],
                g_ld_profile.rejected_pso_unique[LD_REJECT_CHARACTER],
                (unsigned long long)
                    g_ld_profile.rejected_pso_requests[LD_REJECT_UI],
                g_ld_profile.rejected_pso_unique[LD_REJECT_UI],
                (unsigned long long)
                    g_ld_profile.rejected_pso_requests[LD_REJECT_OTHER],
                g_ld_profile.rejected_pso_unique[LD_REJECT_OTHER],
                (unsigned long long)LD_PROFILE_DELTA(vs_blob_lookups),
                (unsigned long long)LD_PROFILE_DELTA(vs_blob_hits),
                (unsigned long long)LD_PROFILE_DELTA(vs_compile_calls),
                (unsigned long long)LD_PROFILE_DELTA(vs_unique),
                g_ld_profile.n_vs_hashes,
                (unsigned long long)LD_PROFILE_DELTA(ps_blob_lookups),
                (unsigned long long)LD_PROFILE_DELTA(ps_blob_hits),
                (unsigned long long)LD_PROFILE_DELTA(ps_compile_calls),
                (unsigned long long)LD_PROFILE_DELTA(ps_unique),
                g_ld_profile.n_ps_hashes,
                ld_profile_ticks_ms(LD_PROFILE_DELTA(decompile_qpc)),
                ld_profile_ticks_ms(LD_PROFILE_DELTA(vs_compile_qpc)),
                ld_profile_ticks_ms(LD_PROFILE_DELTA(ps_compile_qpc)),
                ld_profile_ticks_ms(LD_PROFILE_DELTA(create_pso_qpc)),
                ld_profile_ticks_ms(LD_PROFILE_DELTA(flush_qpc)),
                ld_profile_ticks_ms(LD_PROFILE_DELTA(fence_wait_qpc)),
                ld_profile_ticks_ms(LD_PROFILE_DELTA(sink_end_qpc)),
                ld_vertex_mode_name(),
                used_attribute_average,
                (unsigned long long)used_attribute_draws,
                g_ld_profile.frame_used_attribute_max,
                (double)LD_PROFILE_DELTA(legacy_vertex_upload_bytes) /
                    (1024.0 * 1024.0),
                (double)LD_PROFILE_DELTA(vertex_upload_bytes) /
                    (1024.0 * 1024.0),
                ld_profile_ticks_ms(
                    LD_PROFILE_DELTA(vertex_fetch_pack_qpc)),
                (unsigned long long)
                    LD_PROFILE_DELTA(
                        flush_reason[LD_FLUSH_VERTEX_RING]),
                ld_profile_ticks_ms(
                    LD_PROFILE_DELTA(
                        flush_reason_qpc[LD_FLUSH_VERTEX_RING])),
                ld_profile_ticks_ms(
                    LD_PROFILE_DELTA(
                        fence_reason_qpc[LD_FLUSH_VERTEX_RING])),
                compile_free ? 1u : 0u,
                (unsigned long long)packets,
                (unsigned long long)groups,
                (unsigned long long)executed,
                (unsigned long long)LD_PROFILE_DELTA(input_vertices),
                (unsigned long long)LD_PROFILE_DELTA(expanded_vertices),
                (double)LD_PROFILE_DELTA(vertex_upload_bytes) /
                    (1024.0 * 1024.0),
                (unsigned long long)
                    LD_PROFILE_DELTA(flush_reason[LD_FLUSH_PRESENT]),
                (unsigned long long)
                    LD_PROFILE_DELTA(flush_reason[LD_FLUSH_GUEST_REFERENCE]),
                (unsigned long long)
                    LD_PROFILE_DELTA(flush_reason[LD_FLUSH_VERTEX_RING]),
                (unsigned long long)
                    LD_PROFILE_DELTA(flush_reason[LD_FLUSH_RETIRE_QUEUE]),
                (unsigned long long)
                    LD_PROFILE_DELTA(flush_reason[LD_FLUSH_MOVIE]),
                (unsigned long long)
                    LD_PROFILE_DELTA(flush_reason[LD_FLUSH_MOVIE_PRESENT]),
                (unsigned long long)
                    LD_PROFILE_DELTA(flush_reason[LD_FLUSH_READBACK]),
                g.n_textures,
                (unsigned long long)evictions,
                (unsigned long long)refreshes,
                (double)LD_PROFILE_DELTA(texture_upload_bytes) /
                    (1024.0 * 1024.0),
                (unsigned long long)
                    LD_PROFILE_DELTA(texture_decode_calls),
                ld_profile_ticks_ms(
                    LD_PROFILE_DELTA(texture_decode_qpc)),
                (double)g_ld_profile.frame_upload_high /
                    (1024.0 * 1024.0),
                g_ld_profile.frame_retired_high,
                (double)g_ld_profile.frame_vb_high /
                    (1024.0 * 1024.0),
                (double)g_ld_profile.total_upload_high /
                    (1024.0 * 1024.0),
                (double)g_ld_profile.total_vb_high /
                    (1024.0 * 1024.0),
                g_ld_profile.total_retired_high,
                (double)memory.CurrentUsage / (1024.0 * 1024.0),
                (double)memory.Budget / (1024.0 * 1024.0),
                (double)memory.CurrentReservation / (1024.0 * 1024.0));
        fprintf(stderr,
                "[shader-cache-perf] frame=%u "
                "vs{count=%u capacity=%u lookups=%llu hits=%llu "
                "misses=%llu inserts=%llu full_rejects=%llu "
                "compile_calls=%llu lookup_ms=%.3f compile_ms=%.3f "
                "post2048_distinct=%llu post2048_repeats=%llu "
                "source_bytes=%llu blob_bytes=%llu} "
                "ps{count=%u capacity=%u lookups=%llu hits=%llu "
                "misses=%llu inserts=%llu full_rejects=%llu "
                "compile_calls=%llu lookup_ms=%.3f compile_ms=%.3f "
                "post2048_distinct=%llu post2048_repeats=%llu "
                "source_bytes=%llu blob_bytes=%llu}\n",
                frame,
                g.vs_blobs.count, MAX_SHADER_BLOBS,
                (unsigned long long)total->vs_blob_lookups,
                (unsigned long long)total->vs_blob_hits,
                (unsigned long long)total->vs_blob_misses,
                (unsigned long long)total->vs_blob_inserts,
                (unsigned long long)total->vs_blob_full_rejects,
                (unsigned long long)total->vs_compile_calls,
                ld_profile_ticks_ms(total->vs_blob_lookup_qpc),
                ld_profile_ticks_ms(total->vs_compile_qpc),
                (unsigned long long)total->vs_post_boundary_distinct,
                (unsigned long long)total->vs_post_boundary_repeats,
                (unsigned long long)g.vs_blobs.retained_source_bytes,
                (unsigned long long)g.vs_blobs.retained_blob_bytes,
                g.ps_blobs.count, MAX_SHADER_BLOBS,
                (unsigned long long)total->ps_blob_lookups,
                (unsigned long long)total->ps_blob_hits,
                (unsigned long long)total->ps_blob_misses,
                (unsigned long long)total->ps_blob_inserts,
                (unsigned long long)total->ps_blob_full_rejects,
                (unsigned long long)total->ps_compile_calls,
                ld_profile_ticks_ms(total->ps_blob_lookup_qpc),
                ld_profile_ticks_ms(total->ps_compile_qpc),
                (unsigned long long)total->ps_post_boundary_distinct,
                (unsigned long long)total->ps_post_boundary_repeats,
                 (unsigned long long)g.ps_blobs.retained_source_bytes,
                 (unsigned long long)g.ps_blobs.retained_blob_bytes);
        const u32 collapsed_by_constants =
            g_ld_profile.n_ps_constant_specialized_hashes >=
                    g_ld_profile.n_ps_canonical_hashes
                ? g_ld_profile.n_ps_constant_specialized_hashes -
                      g_ld_profile.n_ps_canonical_hashes
                : 0;
        const u32 collapsed_by_alpha =
            g_ld_profile.n_ps_exact_source_hashes >=
                    g_ld_profile.n_ps_constant_specialized_hashes
                ? g_ld_profile.n_ps_exact_source_hashes -
                      g_ld_profile.n_ps_constant_specialized_hashes
                : 0;
        fprintf(
            stderr,
            "[fp-constant-perf] frame=%u mode=%s "
            "variants{exact_source=%u constant_specialized=%u "
            "canonical=%u collapsed_constants=%u collapsed_alpha=%u "
            "tracking_overflow=%llu} "
            "cb{allocations=%llu upload_bytes=%llu upload_ms=%.3f "
            "ring_used=%u ring_capacity=%u capacity_failures=%llu "
            "flushes=%llu flush_ms=%.3f wait_ms=%.3f}\n",
            frame, ld_fp_constant_mode_name(),
            g_ld_profile.n_ps_exact_source_hashes,
            g_ld_profile.n_ps_constant_specialized_hashes,
            g_ld_profile.n_ps_canonical_hashes,
            collapsed_by_constants, collapsed_by_alpha,
            (unsigned long long)
                g_ld_profile.ps_variant_tracking_overflow,
            (unsigned long long)
                LD_PROFILE_DELTA(ps_constant_allocations),
            (unsigned long long)
                LD_PROFILE_DELTA(ps_constant_upload_bytes),
            ld_profile_ticks_ms(
                LD_PROFILE_DELTA(ps_constant_upload_qpc)),
            g.ps_cb_used, PS_CB_RING_BYTES,
            (unsigned long long)
                LD_PROFILE_DELTA(ps_constant_capacity_failures),
            (unsigned long long)LD_PROFILE_DELTA(
                flush_reason[LD_FLUSH_PIXEL_CONSTANT_RING]),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(
                flush_reason_qpc[LD_FLUSH_PIXEL_CONSTANT_RING])),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(
                fence_reason_qpc[LD_FLUSH_PIXEL_CONSTANT_RING])));
        fflush(stderr);
    }

    g_ld_profile.previous = g_ld_profile.total;
    g_ld_profile.previous_packets = g_ld_stats.packets_seen;
    g_ld_profile.previous_groups = g_ld_stats.groups_seen;
    g_ld_profile.previous_executed = g_ld_stats.groups_executed;
    g_ld_profile.previous_evictions = g_ld_texture_cache_evictions;
    g_ld_profile.previous_refreshes = g_ld_vtex_refreshes;
    g_ld_profile.previous_present_qpc = now;
    g_ld_profile.first_draw_qpc=g_ld_profile.last_draw_qpc=0;
    g_ld_profile.frame_upload_high = 0;
    g_ld_profile.frame_vb_high = 0;
    g_ld_profile.frame_retired_high = 0;
    g_ld_profile.frame_texture_create_max_qpc = 0;
    g_ld_profile.frame_texture_create_max_width = 0;
    g_ld_profile.frame_texture_create_max_height = 0;
    g_ld_profile.frame_texture_create_max_format = 0;
    g_ld_profile.frame_texture_create_max_mips = 0;
    g_ld_profile.frame_texture_create_max_array_size = 0;
    g_ld_profile.frame_texture_create_max_kind = 0;
    g_ld_profile.frame_used_attribute_max = 0;
#undef LD_PROFILE_DELTA
}
#endif

static int ld_target_trace_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) enabled = getenv("RSX_TARGET_TRACE") ? 1 : 0;
    return enabled;
}

static void ld_trace_target(const char* event, u32 target, u32 mask)
{
    if (!ld_target_trace_enabled()) return;
    rsx_dsp_surface sf;
    rsx_dsp_get_surface(&g.rsx, &sf);
    fprintf(stderr,
            "[rsx-target] frame=%u event=%s target=%u loc=%u off=0x%08X "
            "fmt=0x%X pitch=%u clip=%u,%u+%ux%u mask=0x%02X\n",
            g_ld_frames, event, target, sf.color_location[0], sf.color_offset[0],
            sf.color_format, sf.color_pitch[0], sf.clip_x, sf.clip_y,
            sf.clip_w, sf.clip_h, mask);
}

/* Movie mode: while a host-decoded movie owns the window
 * (rsx_live_draw_present_rgba), do not make the default boot process the
 * guest's otherwise invisible RSX stream.  That experiment materially changes
 * CRI/movie handoff scheduling and regressed the proven title/menu path.
 * RSX_MOVIE_TRACK keeps the state-tracking experiment available for a
 * focused post-movie A/B once the transition itself is deterministic. */
static volatile int g_ld_movie_mode = 0;
static int g_ld_movie_track_rsx = -1;
static int g_ld_movie_composite_ui = -1;

#if defined(YZ_PERF_PROFILE)
static int ld_vp_has_indexed_constants(const u8* ucode, u32 instrs)
{
    for (u32 i = 0; i < instrs; i++) {
        const u8* p = ucode + i * 16u + 12u;
        const u32 d3 = (u32)p[0] | ((u32)p[1] << 8) |
                       ((u32)p[2] << 16) | ((u32)p[3] << 24);
        if ((d3 >> 1) & 1u)
            return 1;
    }
    return 0;
}

static ld_reject_class ld_classify_rejected_pso(u32 target)
{
    const u32 start = g_ld_current_pso.vp_start;
    const u8* vp_uc = start < RSX_DSP_VP_INSTR
        ? (const u8*)(g.rsx.vp + start * 4)
        : NULL;
    if (vp_uc && ld_vp_has_indexed_constants(
            vp_uc, g_ld_current_pso.vp_instrs))
        return LD_REJECT_CHARACTER;

    render_state_t rs;
    decode_render_state(&rs);
    if (target < g.n_surfaces) {
        const surface_t* surface = &g.surfaces[target];
        int scanout = 0;
        for (u32 i = 0; i < 8; i++) {
            const display_buffer_t* display = &g.display_buffers[i];
            if (display->valid &&
                display->location == surface->location &&
                display->offset == surface->offset) {
                scanout = 1;
                break;
            }
        }
        if (scanout && !rs.depth_test && rs.blend_enable)
            return LD_REJECT_UI;
        if (rs.depth_test ||
            surface->offset == 0x00E40000u ||
            surface->offset == 0x01800000u)
            return LD_REJECT_WORLD;
    }
    return LD_REJECT_OTHER;
}

static void ld_profile_note_rejected_pso(void)
{
    if (!g_ld_current_pso.valid || g.n_psos < MAX_PSOS)
        return;

    rsx_dsp_surface rsx_surface;
    rsx_dsp_get_surface(&g.rsx, &rsx_surface);
    u32 target = LD_INVALID_SURFACE;
    for (u32 i = 0; i < g.n_surfaces; i++) {
        if (g.surfaces[i].location == rsx_surface.color_location[0] &&
            g.surfaces[i].offset == rsx_surface.color_offset[0]) {
            target = i;
            break;
        }
    }
    const ld_reject_class draw_class = ld_classify_rejected_pso(target);
    const u8 class_bit = (u8)(1u << (u32)draw_class);
    g_ld_profile.rejected_pso_requests[draw_class]++;

    u32 key_index = g_ld_profile.n_rejected_pso_keys;
    for (u32 i = 0; i < g_ld_profile.n_rejected_pso_keys; i++) {
        if (g_ld_profile.rejected_pso_keys[i] ==
            g_ld_current_pso.key) {
            key_index = i;
            break;
        }
    }
    if (key_index == g_ld_profile.n_rejected_pso_keys) {
        if (key_index >= MAX_REJECTED_PSO_KEYS)
            return;
        g_ld_profile.rejected_pso_keys[key_index] =
            g_ld_current_pso.key;
        g_ld_profile.rejected_pso_class_masks[key_index] = 0;
        g_ld_profile.n_rejected_pso_keys++;
    }
    if (!(g_ld_profile.rejected_pso_class_masks[key_index] & class_bit)) {
        g_ld_profile.rejected_pso_class_masks[key_index] |= class_bit;
        g_ld_profile.rejected_pso_unique[draw_class]++;
    }

    if (!g_ld_profile.first_pso_full_frame) {
        g_ld_profile.first_pso_full_frame = g_ld_frames;
        const u32 surface_offset = target < g.n_surfaces
            ? g.surfaces[target].offset
            : 0;
        fprintf(stderr,
                "[pso-capacity] reached count=%u capacity=%u "
                "movie=%d orphanage_world_ready=%d "
                "first_rejected_key=%016llx class=%u "
                "surface=0x%08X frame_locator=%u\n",
                g.n_psos, MAX_PSOS, g_ld_movie_mode,
                InterlockedCompareExchange(
                    &g_ld_a010_world_ready, 0, 0) != 0,
                (unsigned long long)g_ld_current_pso.key,
                (u32)draw_class, surface_offset, g_ld_frames);
        fflush(stderr);
    }
}
#endif

static int ld_movie_composite_ui_enabled(void)
{
    if (g_ld_movie_composite_ui < 0)
        g_ld_movie_composite_ui = getenv("RSX_MOVIE_COMPOSITE_UI") ? 1 : 0;
    return g_ld_movie_composite_ui;
}

static void ld_movie_reset_rings(void)
{
    g.vb_used = 0;
    g.ib_used = 0;
    g.cb_used = 0;
    g.ps_cb_used = 0;
    g.srv_ring_used = 0;
    g.smp_ring_used = 0;
    g.depth_cleared = 0;
}

static int ld_movie_overlay_ensure(void)
{
    if (g.movie_upload && g.movie_upload_mapped &&
        g.movie_overlay_readback && g.movie_overlay_rgba &&
        g.movie_overlay_mask)
        return 1;

    g.movie_overlay_pitch = (g_ld_resolution.host_w * 4 + 255) & ~255u;
    const UINT64 rb_size = (UINT64)g.movie_overlay_pitch * g_ld_resolution.host_h;
    D3D12_HEAP_PROPERTIES hp = {0};
    D3D12_RESOURCE_DESC bd = {0};
    hp.Type = D3D12_HEAP_TYPE_READBACK;
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = rb_size;
    bd.Height = 1;
    bd.DepthOrArraySize = 1;
    bd.MipLevels = 1;
    bd.Format = DXGI_FORMAT_UNKNOWN;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(
            g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
            D3D12_RESOURCE_STATE_COPY_DEST, NULL,
            &IID_ID3D12Resource, (void**)&g.movie_overlay_readback))) {
        fprintf(stderr, "[movie-ui] readback allocation failed\n");
        return 0;
    }
    g.movie_overlay_rgba = (u8*)malloc((size_t)g_ld_resolution.host_w * g_ld_resolution.host_h * 4);
    g.movie_overlay_mask = (u8*)malloc((size_t)g_ld_resolution.host_w * g_ld_resolution.host_h);
    if (!g.movie_overlay_rgba || !g.movie_overlay_mask) {
        free(g.movie_overlay_rgba);
        free(g.movie_overlay_mask);
        g.movie_overlay_rgba = NULL;
        g.movie_overlay_mask = NULL;
        g.movie_overlay_readback->lpVtbl->Release(g.movie_overlay_readback);
        g.movie_overlay_readback = NULL;
        fprintf(stderr, "[movie-ui] CPU overlay allocation failed\n");
        return 0;
    }

    /* Do not reuse the general guest upload ring for host frames. Guest draw
     * commands recorded between flips can still reference that memory; a
     * dedicated upload buffer lets host presentation append to the same
     * command list without a second fence/wait on every movie frame. */
    hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(
            g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
            D3D12_RESOURCE_STATE_GENERIC_READ, NULL,
            &IID_ID3D12Resource, (void**)&g.movie_upload))) {
        free(g.movie_overlay_rgba);
        free(g.movie_overlay_mask);
        g.movie_overlay_rgba = NULL;
        g.movie_overlay_mask = NULL;
        g.movie_overlay_readback->lpVtbl->Release(g.movie_overlay_readback);
        g.movie_overlay_readback = NULL;
        fprintf(stderr, "[movie-ui] host upload allocation failed\n");
        return 0;
    }
    D3D12_RANGE no_read = {0, 0};
    if (FAILED(g.movie_upload->lpVtbl->Map(
            g.movie_upload, 0, &no_read, (void**)&g.movie_upload_mapped))) {
        g.movie_upload->lpVtbl->Release(g.movie_upload);
        g.movie_upload = NULL;
        free(g.movie_overlay_rgba);
        free(g.movie_overlay_mask);
        g.movie_overlay_rgba = NULL;
        g.movie_overlay_mask = NULL;
        g.movie_overlay_readback->lpVtbl->Release(g.movie_overlay_readback);
        g.movie_overlay_readback = NULL;
        fprintf(stderr, "[movie-ui] host upload map failed\n");
        return 0;
    }
    return 1;
}

/* Start movies from a known transparent guest surface. This removes the stale
 * pre-movie frame before the game begins drawing captions, while leaving the
 * swap chain entirely owned by the 30 Hz host presenter. */
static void ld_movie_overlay_begin(void)
{
    g.movie_overlay_valid = 0;
    g.movie_overlay_frames = 0;
    if (!ld_movie_overlay_ensure()) return;

    ld_flush(LD_FLUSH_MOVIE);
    const float transparent[4] = {0, 0, 0, 0};
    if (!g.ready) return;
    for (u32 i = 0; i < g.n_surfaces; i++) {
        g.list->lpVtbl->ClearRenderTargetView(
            g.list, rtv_handle(LD_SWAP_BUFFERS + i), transparent, 0, NULL);
        ld_surface_note_write(i, LD_SURFACE_WRITE_OTHER);
    }
    if (g.n_surfaces) ld_flush(LD_FLUSH_MOVIE);
    if (!g.ready) return;
    ld_movie_reset_rings();
    fprintf(stderr, "[movie-ui] compositor armed (%ux%u, %u guest surfaces)\n",
            g_ld_resolution.host_w, g_ld_resolution.host_h, g.n_surfaces);
    fflush(stderr);
}

/* Capture the guest's latest offscreen result without presenting it. The
 * guest target is not a true transparent overlay: depending on the auth
 * sequence it can contain black, a fade, or a complete rendered scene.
 * Extract only low-saturation bright glyphs from the subtitle-safe lower band
 * and synthesize a small dark outline. The decoded movie therefore remains the
 * background even when the guest rendered an opaque full-screen image. */
static void ld_movie_capture_overlay(void)
{
    if (!ld_movie_overlay_ensure()) return;
    const u32 target = current_surface();
    if (target == LD_INVALID_SURFACE) {
        g.movie_overlay_valid = 0;
        return;
    }
    ID3D12Resource* rt = g.surfaces[target].tex;
    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = rt;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);

    D3D12_TEXTURE_COPY_LOCATION src = {0}, dst = {0};
    src.pResource = rt;
    src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.pResource = g.movie_overlay_readback;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    dst.PlacedFootprint.Footprint.Width = g_ld_resolution.host_w;
    dst.PlacedFootprint.Footprint.Height = g_ld_resolution.host_h;
    dst.PlacedFootprint.Footprint.Depth = 1;
    dst.PlacedFootprint.Footprint.RowPitch = g.movie_overlay_pitch;
    g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, NULL);

    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
    ld_flush(LD_FLUSH_MOVIE);

    if (!g.ready) return;
    const SIZE_T rb_size = (SIZE_T)g.movie_overlay_pitch * g_ld_resolution.host_h;
    u8* mapped = NULL;
    D3D12_RANGE rr = {0, rb_size};
    if (FAILED(g.movie_overlay_readback->lpVtbl->Map(
            g.movie_overlay_readback, 0, &rr, (void**)&mapped))) {
        g.movie_overlay_valid = 0;
        return;
    }
    for (u32 y = 0; y < g_ld_resolution.host_h; y++)
        memcpy(g.movie_overlay_rgba + (size_t)y * g_ld_resolution.host_w * 4,
               mapped + (size_t)y * g.movie_overlay_pitch,
               (size_t)g_ld_resolution.host_w * 4);
    D3D12_RANGE wr = {0, 0};
    g.movie_overlay_readback->lpVtbl->Unmap(
        g.movie_overlay_readback, 0, &wr);

    const u64 total = (u64)g_ld_resolution.host_w * g_ld_resolution.host_h;
    const u32 band_y0 = g_ld_resolution.host_h * 52 / 100;
    const u32 band_y1 = g_ld_resolution.host_h * 96 / 100;
    const u32 band_x0 = g_ld_resolution.host_w * 5 / 100;
    const u32 band_x1 = g_ld_resolution.host_w * 95 / 100;
    const u64 band_pixels =
        (u64)(band_y1 - band_y0) * (band_x1 - band_x0);
    u64 glyph_pixels = 0;
    memset(g.movie_overlay_mask, 0, (size_t)total);

    for (u32 y = band_y0; y < band_y1; y++) {
        for (u32 x = band_x0; x < band_x1; x++) {
            const u64 i = (u64)y * g_ld_resolution.host_w + x;
            const u8* p = g.movie_overlay_rgba + i * 4;
            const int hi = p[0] > p[1]
                ? (p[0] > p[2] ? p[0] : p[2])
                : (p[1] > p[2] ? p[1] : p[2]);
            const int lo = p[0] < p[1]
                ? (p[0] < p[2] ? p[0] : p[2])
                : (p[1] < p[2] ? p[1] : p[2]);
            if (hi < 145 || hi - lo > 52)
                continue;
            int coverage = (hi - 96) * 255 / 159;
            if (coverage < 64) coverage = 64;
            if (coverage > 255) coverage = 255;
            g.movie_overlay_mask[i] = (u8)coverage;
            glyph_pixels++;
        }
    }

    /* A value of 1 denotes the synthetic outline; 64..255 are glyph
     * coverage. Work from a copy condition (>=64) so dilation does not grow
     * recursively. */
    if (glyph_pixels >= 8 && glyph_pixels < band_pixels / 6) {
        for (u32 y = band_y0; y < band_y1; y++) {
            for (u32 x = band_x0; x < band_x1; x++) {
                const u64 i = (u64)y * g_ld_resolution.host_w + x;
                if (g.movie_overlay_mask[i] < 64)
                    continue;
                const u32 ya = y > 1 ? y - 2 : 0;
                const u32 yb = y + 2 < g_ld_resolution.host_h ? y + 2 : g_ld_resolution.host_h - 1;
                const u32 xa = x > 1 ? x - 2 : 0;
                const u32 xb = x + 2 < g_ld_resolution.host_w ? x + 2 : g_ld_resolution.host_w - 1;
                for (u32 oy = ya; oy <= yb; oy++)
                    for (u32 ox = xa; ox <= xb; ox++) {
                        u8* m = &g.movie_overlay_mask[(u64)oy * g_ld_resolution.host_w + ox];
                        if (!*m) *m = 1;
                    }
            }
        }
    }
    g.movie_overlay_valid =
        glyph_pixels >= 8 && glyph_pixels < band_pixels / 6;
    g.movie_overlay_frames++;
    if (g.movie_overlay_frames <= 16 ||
        (g.movie_overlay_frames & 63) == 0 ||
        (!g.movie_overlay_valid && glyph_pixels)) {
        fprintf(stderr,
                "[movie-ui] overlay=%llu glyphs=%llu/%llu %s\n",
                (unsigned long long)g.movie_overlay_frames,
                (unsigned long long)glyph_pixels,
                (unsigned long long)band_pixels,
                g.movie_overlay_valid ? "accepted" : "rejected");
        fflush(stderr);
    }

    /* A guest flip still marks a new texture-generation boundary even though
     * the guest surface is not sent to the swap chain. */
    g_ld_frames++;
    ld_movie_reset_rings();
}

static void sink_begin(void* u, const rsx_dispatch* r, u32 prim) { (void)u; (void)r; (void)prim; dc_reset(); }
static void sink_draw_arrays(void* u, const rsx_dispatch* r, u32 first, u32 count)
{
    (void)u; (void)r; g_ld_stats.packets_seen++;
    if (g_ld_movie_mode && !ld_movie_composite_ui_enabled()) {
        g_ld_stats.packets_movie++;
        return;
    }
    dc.n_packets++;
    if (!rsx_draw_batch_append(&dc.arr, &dc.n_arr, &dc.cap_arr, first, count)) {
        g_ld_stats.packets_queue_full++; return;
    }
    g_ld_stats.packets_queued++;
}
/* INLINE_ARRAY arrives as one finished stream instead of a (first, count)
 * range, so plan the layout here -- offsets and stride come from the VTXFMT
 * declaration -- and queue it as an ordinary consecutive batch. Everything
 * downstream (topology, textures, PSO, upload) is then identical to a draw
 * out of a vertex array, because by then it IS one. */
static void sink_inline_array(void* u, const rsx_dispatch* r,
                              const u8* data, u32 bytes)
{
    (void)u; (void)r;
    g_ld_stats.packets_seen++;
    if (g_ld_movie_mode && !ld_movie_composite_ui_enabled()) {
        g_ld_stats.packets_movie++;
        return;
    }

    const u32 stride = rsx_vertex_inline_layout(&g.rsx, dc.inl_off);
    if (!stride || bytes < stride) { g_ld_stats.packets_queue_full++; return; }

    dc.inl = data; dc.inl_bytes = bytes; dc.inl_stride = stride;
    dc.n_packets++;
    if (!rsx_draw_batch_append(&dc.arr, &dc.n_arr, &dc.cap_arr, 0, bytes / stride)) {
        g_ld_stats.packets_queue_full++; return;
    }
    g_ld_stats.packets_queued++;
}

static void sink_draw_index(void* u, const rsx_dispatch* r, u32 first, u32 count)
{
    (void)u; (void)r; g_ld_stats.packets_seen++;
    if (g_ld_movie_mode && !ld_movie_composite_ui_enabled()) {
        g_ld_stats.packets_movie++;
        return;
    }
    dc.n_packets++;
    if (!rsx_draw_batch_append(&dc.idx, &dc.n_idx, &dc.cap_idx, first, count)) {
        g_ld_stats.packets_queue_full++; return;
    }
    g_ld_stats.packets_queued++;
}

void rsx_live_draw_set_a010_camera_matrix(const float* matrix16)
{
    if (!matrix16) {
        InterlockedExchange(&g_ld_a010_camera_ready, 0);
        return;
    }
    memcpy(g_ld_a010_camera_bits, matrix16, sizeof(g_ld_a010_camera_bits));
    MemoryBarrier();
    InterlockedExchange(&g_ld_a010_camera_ready, 1);
}

/* Hash the same pre-cubemap/pre-VTF PSO inputs used by the reference replay's
 * RSX_DRAW_CSV.  Keeping this legacy key lets a live draw be matched directly
 * to the known-good a010 capture even though the current live PSO key contains
 * additional feature masks. */
static u64 live_legacy_pso_key(void)
{
    const u32 start = rsx_dsp_vp_start(&g.rsx);
    if (start >= RSX_DSP_VP_INSTR)
        return 0;
    const u8* vp_uc = (const u8*)(g.rsx.vp + start * 4);
    const u32 vp_instrs = rsx_vp_program_size_instrs(
        vp_uc, (RSX_DSP_VP_INSTR - start) * 16);
    if (!vp_instrs)
        return 0;

    u32 fp_loc = 0;
    const u32 fp_off = rsx_dsp_fragment_program(&g.rsx, &fp_loc);
    const u8* fp_uc = guest_ptr(fp_loc, fp_off, 16);
    if (!fp_uc)
        return 0;
    const u32 fp_size = rsx_fp_program_size(fp_uc, 0x10000);
    if (!fp_size)
        return 0;
    fp_uc = guest_ptr(fp_loc, fp_off, fp_size);
    if (!fp_uc)
        return 0;

    u64 key = fnv1a(vp_uc, vp_instrs * 16, 1469598103934665603ull);
    key = fnv1a(fp_uc, fp_size, key);
    const u32 fp_ctrl_key = rsx_dsp_shader_control(&g.rsx) & 0x40u;
    key = fnv1a(&fp_ctrl_key, sizeof(fp_ctrl_key), key);
    render_state_t rs;
    decode_render_state(&rs);
    return fnv1a(&rs, sizeof(rs), key);
}

/* Hash the canonical sixteen-attribute vertex stream in source occurrence
 * order.  Compact mode may deduplicate the uploaded payload, so hashing its
 * packed bytes directly is not comparable with the legacy replay renderer.
 * Re-expanding through the remap and applying the RSX defaults produces the
 * same vtx_t byte stream on both paths and places the producer/consumer
 * boundary immediately after guest-memory vertex decoding. */
static u64 live_decoded_vertex_hash(u64 attr_hash[16])
{
    u64 hash = 1469598103934665603ull;
    for (u32 attr = 0; attr < 16; attr++)
        attr_hash[attr] = 1469598103934665603ull;
    const u32 count = dc.n_source_refs ? dc.n_source_refs : dc.n_verts;
    for (u32 occurrence = 0; occurrence < count; occurrence++) {
        const u32 vertex = dc.refs_remapped
            ? rsx_vertex_remap_index(&dc.ref_remap, occurrence)
            : occurrence;
        for (u32 attr = 0; attr < 16; attr++) {
            float fallback[4];
            const float* value =
                dc_vertex_attr_canonical(vertex, attr, fallback);
            hash = fnv1a(value, 16u, hash);
            attr_hash[attr] = fnv1a(value, 16u, attr_hash[attr]);
        }
    }
    return hash;
}

/* RSX_DRAW_CSV=path: uncapped per-draw fingerprints for direct comparison
 * with the working RPCS3 .rxs replay.  Default-off and renderer-neutral. */
/* The open RSX_DRAW_CSV and its gate, for marker rows from outside a draw
 * (rsx_live_draw_blit notes each 2D copy where it falls in the draw stream). */
static FILE* s_csv_file;
static int   s_csv_gate_open = 1;

static void live_draw_csv_emit(u32 prim, u32 n_tri, const char* outcome)
{
#if defined(YZ_PERF_CLEAN) && !defined(YZ_PERF_PROFILE)
    (void)prim;
    (void)n_tri;
    (void)outcome;
#else
    static int inited = 0;
    static FILE* file = NULL;
    static u64 draw = 0;
    /* RSX_DRAW_CSV_FROM=<frame>: skip rows before that frame. Logging every
     * draw from boot slows a 10-minute run to an hour. */
    { static long from = -1;
      if (from < 0) { const char* e = getenv("RSX_DRAW_CSV_FROM"); from = e ? atol(e) : 0; }
      if ((long)g_ld_frames < from) return; }
    /* RSX_DRAW_CSV_GATE=<file>: rows only while <file> exists (polled every
     * 512 draws), so a capture can be switched on when the scene of interest
     * is on screen instead of guessing its frame number. */
    { static const char* gate = (const char*)-1; static int open_gate = 0; static unsigned poll;
      if (gate == (const char*)-1) gate = getenv("RSX_DRAW_CSV_GATE");
      if (gate) {
          if ((poll++ & 511u) == 0) { struct stat st; open_gate = stat(gate, &st) == 0; }
          s_csv_gate_open = open_gate;
          if (!open_gate) return;
      } }
    static int a010_only = -1;
    if (a010_only < 0) a010_only = getenv("RSX_DRAW_CSV_A010_ONLY") != NULL;
    if (a010_only) {
        if (InterlockedCompareExchange(
                &g_yz_a010_root_active, 0, 0) == 0)
            return;
    }
    if (!inited) {
        inited = 1;
        const char* path = getenv("RSX_DRAW_CSV");
        if (path && path[0]) {
            file = fopen(path, "w");
            s_csv_file = file;
            if (file) {
                fprintf(file,
                    "draw,frame,outcome,surf,prim,verts,source_verts,decoded_hash,"
                    "pso_key,regs_hash,vp_hash,"
                    "const_hash,blend,dtest,dwrite,dfunc,cull,cullface,"
                    "frontface,cmask,vpx,vpy,vpw,vph,sclx,scly,sclz,"
                    "trnx,trny,trnz,clipw,cliph,zeta_off,zeta_pitch,zeta_loc,"
                    "seen_vtex,seen_vtxfmt,seen_freqdiv,"
                    "attr0_hash,attr1_hash,attr2_hash,attr3_hash,"
                    "attr4_hash,attr5_hash,attr6_hash,attr7_hash,"
                    "attr8_hash,attr9_hash,attr10_hash,attr11_hash,"
                    "attr12_hash,attr13_hash,attr14_hash,attr15_hash,"
                    "active_attr_mask,used_attr_mask,live_pso_key,fp_location,fp_offset,fp_size,fp_control,tex\n");
                fprintf(stderr, "[live-diff] RSX_DRAW_CSV armed: %s\n", path);
            } else {
                fprintf(stderr, "[live-diff] cannot open RSX_DRAW_CSV: %s\n",
                        path);
            }
            fflush(stderr);
        }
    }
    if (!file)
        return;

    const u32 target = current_surface();
    const u32 surf = target < g.n_surfaces ? g.surfaces[target].offset : 0;
    /* LD_DRAW_DUMP=<dir> [LD_DRAW_DUMP_EVERY=k, default 10]: in the first
     * complete frame after the gate opens, read back each k-th draw's target BEFORE it is recorded,
     * named by frame-relative index -- bisects which draw changes a surface. */
    { static const char* dir = (const char*)-1; static u32 every, frame = ~0u, idx, armed_frame = ~0u, capture_frame = ~0u;
      if (dir == (const char*)-1) { dir = getenv("LD_DRAW_DUMP");
          const char* e = getenv("LD_DRAW_DUMP_EVERY"); every = e ? (u32)atoi(e) : 10; if (!every) every = 10; }
      if (frame != g_ld_frames) { frame = g_ld_frames; idx = 0; }
      if (dir && armed_frame == ~0u) armed_frame = frame;
      /* Presentation can advance the counter more than once between draws. */
      if (dir && capture_frame == ~0u && frame != armed_frame) capture_frame = frame;
      if (dir && target < g.n_surfaces && capture_frame == frame &&
          (idx % every) == 0) {
          char path[MAX_PATH * 2];
          snprintf(path, sizeof(path), "%s\\draw_f%06u_i%04u_%08X.ppm", dir, frame, idx, surf);
          ld_dump_surface_ppm(path, &g.surfaces[target]);
          if (getenv("LD_DUMP_RAW")) {
              /* A complete host-order register image preserves texture
               * crossbars and window state omitted by the compact CSV. */
              snprintf(path, sizeof(path), "%s\\draw_f%06u_i%04u_%08X.regs.bin", dir, frame, idx, surf);
              FILE* raw = fopen(path, "wb");
              if (raw) { fwrite(g.rsx.regs, 1, sizeof(g.rsx.regs), raw); fclose(raw); }
              snprintf(path, sizeof(path), "%s\\draw_f%06u_i%04u_%08X.fp_constants.bin", dir, frame, idx, surf);
              raw = fopen(path, "wb");
              if (raw) {
                  fwrite(&g.fp_constants.count, sizeof(g.fp_constants.count), 1, raw);
                  fwrite(g.fp_constants.values, 16, g.fp_constants.count, raw);
                  fwrite(&g.fp_alpha_ref, sizeof(g.fp_alpha_ref), 1, raw);
                  fclose(raw);
              }
          }
      }
      idx++; }
    const u64 regs_hash = fnv1a(
        g.rsx.regs, RSX_DSP_NUM_REGS * sizeof(g.rsx.regs[0]),
        1469598103934665603ull);
    const u64 vp_hash = fnv1a(
        g.rsx.vp, sizeof(g.rsx.vp), 1469598103934665603ull);
    const u64 const_hash = fnv1a(
        g.rsx.constants, sizeof(g.rsx.constants), 1469598103934665603ull);
    render_state_t rs;
    decode_render_state(&rs);
    rsx_dsp_viewport vp;
    rsx_dsp_get_viewport(&g.rsx, &vp);
    rsx_dsp_surface sf;
    rsx_dsp_get_surface(&g.rsx, &sf);

    u32 seen_vtex = 0, seen_vtxfmt = 0;
    for (u32 i = 0; i < 32; i++)
        seen_vtex += g.rsx.seen[(0x0900u >> 2) + i];
    for (u32 i = 0; i < 16; i++)
        seen_vtxfmt += g.rsx.seen[(0x1740u >> 2) + i];
    const u32 seen_freqdiv = g.rsx.seen[0x1FC0u >> 2];
    u64 attr_hash[16];
    const u64 decoded_hash = live_decoded_vertex_hash(attr_hash);
    u32 active_attr_mask = 0;
    for (u32 attr = 0; attr < 16; attr++)
        if (dc.fetch_plan.attr[attr].desc.type &&
            dc.fetch_plan.attr[attr].desc.size)
            active_attr_mask |= 1u << attr;

    fprintf(file,
        "%llu,%u,%s,0x%X,%u,%u,%u,%016llx,"
        "%016llx,%016llx,%016llx,%016llx,"
        "%u,%u,%u,0x%X,%u,0x%X,0x%X,0x%08X,"
        "%u,%u,%u,%u,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,"
        "%u,%u,0x%X,%u,%u,%u,%u,%u",
        (unsigned long long)draw++, g_ld_frames, outcome, surf, prim, n_tri,
        dc.n_source_refs ? dc.n_source_refs : dc.n_verts,
        (unsigned long long)decoded_hash,
        (unsigned long long)live_legacy_pso_key(),
        (unsigned long long)regs_hash, (unsigned long long)vp_hash,
        (unsigned long long)const_hash,
        rs.blend_enable, rs.depth_test, rs.depth_write, rs.depth_func,
        rs.cull_enable, rs.cull_face, rs.front_face, rs.color_mask,
        vp.x, vp.y, vp.w, vp.h,
        vp.scale[0], vp.scale[1], vp.scale[2],
        vp.translate[0], vp.translate[1], vp.translate[2],
        sf.clip_w, sf.clip_h, sf.zeta_offset, sf.zeta_pitch, sf.zeta_location,
        seen_vtex, seen_vtxfmt, seen_freqdiv);
    for (u32 attr = 0; attr < 16; attr++)
        fprintf(file, ",%016llx", (unsigned long long)attr_hash[attr]);
    fprintf(file, ",0x%04X,0x%04X,",
            active_attr_mask, dc.layout.mask & 0xFFFFu);
    /* Unlike the compatibility key, the live key survives inline-constant
     * changes and identifies the pipeline actually selected for this draw. */
    fprintf(file, "%016llx,%u,0x%X,%u,0x%X,",
            (unsigned long long)g_ld_current_pso.key,
            g_ld_current_pso.fp_location, g_ld_current_pso.fp_offset,
            g_ld_current_pso.fp_size, g_ld_current_pso.fp_control);
    /* Enabled fragment texture units, so a pass that samples a surface (or an
     * empty copy of one) is visible in the row: unit:loc:offset:fmt:WxH. */
    for (u32 u = 0; u < 16; u++) {
        rsx_dsp_texture t; rsx_dsp_get_texture(&g.rsx, u, &t);
        if (t.enabled)
            fprintf(file, "%u:%u:%X:%02X:%ux%u ", u, t.location, t.offset,
                    t.format & 0xFF, t.width, t.height);
    }
    if (rs.blend_enable)
        fprintf(file, "bf=%X/%X/%X/%X eq=%X/%X ", rs.sf_rgb, rs.df_rgb, rs.sf_a, rs.df_a,
                rs.eq_rgb, rs.eq_a);
    fprintf(file, "at=%u/0x%X/0x%X ", rs.alpha_test_enable, rs.alpha_func, rs.alpha_ref_raw);
    fprintf(file, "sc=%08X/%08X ", rsx_dsp_reg(&g.rsx, M_SCISSOR_HORIZONTAL), rsx_dsp_reg(&g.rsx, M_SCISSOR_VERTICAL));
    if (rs.stencil_enable)
        fprintf(file, "st=%X/%X/%X/%X/%X/%X ref=%X ", rs.s_func, rs.s_func_mask, rs.s_write_mask, rs.s_fail, rs.s_zfail, rs.s_zpass, rsx_dsp_reg(&g.rsx, M_STENCIL_FUNC + 4));
    /* Inline draws (HUD sprites): the largest vertex-colour alpha byte, attr 3
     * as UB4 -- an element faded to 0 is drawn but invisible. */
    if (dc.inl && dc.inl_stride) {
        rsx_dsp_vertex_attr va; rsx_dsp_get_vertex_attr(&g.rsx, 3, &va);
        if (va.type == RSX_VTX_TYPE_UNORM8 && va.size == 4) {
            u32 amax = 0;
            for (u32 o = dc.inl_off[3] + 3; o < dc.inl_bytes; o += dc.inl_stride)
                if (dc.inl[o] > amax) amax = dc.inl[o];
            fprintf(file, "va=%u ", amax);
        }
        /* ...and the xy bounding box of attr 0 when it is float (screen-space HUD). */
        rsx_dsp_vertex_attr p0; rsx_dsp_get_vertex_attr(&g.rsx, 0, &p0);
        if (p0.type == RSX_VTX_TYPE_FLOAT && p0.size >= 2) {
            float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
            for (u32 o = dc.inl_off[0]; o + 8 <= dc.inl_bytes; o += dc.inl_stride) {
                u32 xb = (dc.inl[o] << 24) | (dc.inl[o+1] << 16) | (dc.inl[o+2] << 8) | dc.inl[o+3];
                u32 yb = (dc.inl[o+4] << 24) | (dc.inl[o+5] << 16) | (dc.inl[o+6] << 8) | dc.inl[o+7];
                float x, y; memcpy(&x, &xb, 4); memcpy(&y, &yb, 4);
                if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
            }
            fprintf(file, "bb=%.0f,%.0f-%.0f,%.0f ", x0, y0, x1, y1);
        }
    }
    fprintf(file, "A=%u:%X/%u fmt=%u rt=%u ", sf.color_location[0], sf.color_offset[0], sf.color_pitch[0], sf.color_format, sf.raster_type);
    fprintf(file, "ct=0x%X B=%u:%X C=%u:%X D=%u:%X ", sf.color_target,
            sf.color_location[1], sf.color_offset[1], sf.color_location[2], sf.color_offset[2],
            sf.color_location[3], sf.color_offset[3]);
    fputc('\n', file);
    fflush(file);
#endif
}

/* RSX_A010_GEOM: trace one stable orphanage mesh.  This is draw 520 from
 * the healthy a010 reference: a 270-vertex triangle strip on the main world
 * surface with PSO 7d9f....  The model-initialization repair now reproduces
 * this exact tuple in the live stream.  Keeping the tuple exact makes the gate
 * quiet outside a010 while allowing capture/playback only after known-good
 * world geometry has actually reached the backend. */
static void live_a010_geom_trace(u32 prim, u32 n_tri)
{
    static int enabled = -1;
    static u32 logged = 0;
    static u32 reference_logged = 0;
    if (enabled < 0)
        enabled = getenv("RSX_A010_GEOM") ? 1 : 0;
    if (prim != PRIM_TRIANGLE_STRIP || n_tri != 270)
        return;

    const u32 target = current_surface();
    const u32 surf =
        target < g.n_surfaces ? g.surfaces[target].offset : 0;
    const u64 key = live_legacy_pso_key();
    if (surf != 0x01800000u || key != 0x7d9f528329f20c52ull)
        return;
    /*
     * This topology/PSO/surface tuple is the stable Kiryu mesh measured in
     * the healthy a010 capture. Reaching this point means vertex fetch has
     * completed and the scene has produced real world geometry, rather than
     * only clears and fullscreen post-processing draws.
     */
    if (InterlockedCompareExchange(&g_ld_a010_world_ready, 1, 0) == 0) {
        fprintf(stderr,
                "[a010-world-ready] frame=%u surface=0x%X "
                "pso=%016llx vertices=%u\n",
                g_ld_frames, surf, (unsigned long long)key, n_tri);
        fflush(stderr);
    }
    if (!enabled)
        return;
    if (InterlockedCompareExchange(
            &g_yz_a010_reference_camera_active, 0, 0) != 0) {
        if (reference_logged >= 8)
            return;
        reference_logged++;
    } else {
        if (logged >= 8)
            return;
        logged++;
    }

    float mn[4] = {1e30f, 1e30f, 1e30f, 1e30f};
    float mx[4] = {-1e30f, -1e30f, -1e30f, -1e30f};
    u32 nan_count = 0;
    for (u32 vi = 0; vi < dc.n_verts; vi++) {
        float fallback[4];
        const float* p = dc_vertex_attr(vi, 0, fallback);
        for (u32 k = 0; k < 4; k++) {
            if (p[k] != p[k]) {
                nan_count++;
                continue;
            }
            if (p[k] < mn[k]) mn[k] = p[k];
            if (p[k] > mx[k]) mx[k] = p[k];
        }
    }

    const u32 base = rsx_dsp_vertex_data_base_offset(&g.rsx);
    const u32 base_index = rsx_dsp_vertex_data_base_index(&g.rsx);
    rsx_dsp_index_array ia;
    rsx_dsp_get_index_array(&g.rsx, &ia);
    rsx_dsp_vertex_attr a0, a7;
    rsx_dsp_get_vertex_attr(&g.rsx, 0, &a0);
    rsx_dsp_get_vertex_attr(&g.rsx, 7, &a7);

    fprintf(stderr,
        "[a010-geom] match=%u frame=%u fetched=%u expanded=%u cuts=%u "
        "pos=[%.6g %.6g %.6g %.6g]-[%.6g %.6g %.6g %.6g] nan=%u "
        "decoded_hash=%016llx\n",
        logged, g_ld_frames, dc.n_verts, n_tri, dc.n_cuts,
        mn[0], mn[1], mn[2], mn[3], mx[0], mx[1], mx[2], mx[3],
        nan_count,
        (unsigned long long)fnv1a(
            ld_vertex_compact_payload()
                ? (const void*)dc.compact_verts
                : (const void*)dc.verts,
            ld_vertex_compact_payload()
                ? (u32)((u64)dc.n_verts * dc.layout.stride)
                : (u32)((u64)dc.n_verts * sizeof(vtx_t)),
            1469598103934665603ull));
    fprintf(stderr,
        "[a010-geom] base=0x%X base_index=%u "
        "idx(loc=%u off=0x%X u32=%u first=%u count=%u) "
        "a0(type=%u size=%u stride=%u loc=%u off=0x%X freq=%u) "
        "a7(type=%u size=%u stride=%u loc=%u off=0x%X freq=%u)\n",
        base, base_index,
        ia.location, ia.offset, ia.is_u32,
        dc.n_idx ? dc.idx[0].first : 0,
        dc.n_idx ? dc.idx[0].count : 0,
        a0.type, a0.size, a0.stride, a0.location, a0.offset, a0.frequency,
        a7.type, a7.size, a7.stride, a7.location, a7.offset, a7.frequency);

    for (u32 slot = 108; slot <= 115; slot++) {
        const u32* c = rsx_dsp_constant(&g.rsx, slot);
        union { u32 u; float f; } v[4];
        for (u32 k = 0; k < 4; k++) v[k].u = c[k];
        fprintf(stderr,
            "[a010-geom] c%u=(%.6g %.6g %.6g %.6g) "
            "raw=%08X/%08X/%08X/%08X\n",
            slot, v[0].f, v[1].f, v[2].f, v[3].f,
            v[0].u, v[1].u, v[2].u, v[3].u);
    }
    {
        const u32* c = rsx_dsp_constant(&g.rsx, 467);
        union { u32 u; float f; } v[4];
        for (u32 k = 0; k < 4; k++) v[k].u = c[k];
        fprintf(stderr,
            "[a010-geom] c467=(%.6g %.6g %.6g %.6g)\n",
            v[0].f, v[1].f, v[2].f, v[3].f);
    }
    {
        float camera[4][4];
        float c467[4];
        for (u32 row = 0; row < 4; row++)
            memcpy(camera[row], rsx_dsp_constant(&g.rsx, 108u + row),
                   sizeof(camera[row]));
        memcpy(c467, rsx_dsp_constant(&g.rsx, 467), sizeof(c467));
        rsx_dsp_viewport vp;
        rsx_dsp_get_viewport(&g.rsx, &vp);
        float sx_min = 1e30f, sy_min = 1e30f;
        float sx_max = -1e30f, sy_max = -1e30f;
        float w_min = 1e30f, w_max = -1e30f;
        u32 finite = 0, in_front = 0, in_view = 0;
        for (u32 vi = 0; vi < dc.n_verts; vi++) {
            float p_fallback[4], weight_fallback[4], bone_fallback[4];
            const float* p = dc_vertex_attr(vi, 0, p_fallback);
            const float* weight =
                dc_vertex_attr(vi, 1, weight_fallback);
            const float* bone =
                dc_vertex_attr(vi, 7, bone_fallback);
            const float pw = p[3] != 0.0f ? p[3] : 1.0f;
            /*
             * Exact transform used by healthy PSO 7d9f...: ATTR7 selects
             * four 3-row bone matrices at c112+, ATTR1.yzw supplies weights
             * 1..3, and weight 0 is implicit.  The old probe incorrectly
             * treated c112..c115 as one fixed 4x4 matrix.
             */
            const float influence[4] = {
                c467[1] - weight[1] - weight[2] - weight[3],
                weight[1], weight[2], weight[3]
            };
            float skin[3][4] = {{0}};
            for (u32 inf = 0; inf < 4; inf++) {
                const u32 base_slot =
                    (u32)(bone[inf] * c467[0]);
                for (u32 row = 0; row < 3; row++) {
                    const float* palette = (const float*)
                        rsx_dsp_constant(
                            &g.rsx, (112u + base_slot + row) & 511u);
                    for (u32 lane = 0; lane < 4; lane++)
                        skin[row][lane] +=
                            influence[inf] * palette[lane];
                }
            }
            const float r7x =
                p[0]*skin[0][0] + p[1]*skin[0][1] +
                p[2]*skin[0][2] + pw*skin[0][3];
            const float r7y =
                p[0]*skin[1][0] + p[1]*skin[1][1] +
                p[2]*skin[1][2] + pw*skin[1][3];
            const float r7z =
                p[0]*skin[2][0] + p[1]*skin[2][1] +
                p[2]*skin[2][2] + pw*skin[2][3];
            const float r4w =
                c467[2] * (p[0] + p[1] + p[2]) + pw;
            const float cx =
                r7x*camera[0][0] + r7y*camera[0][1] +
                r7z*camera[0][2] + r4w*camera[0][3];
            const float cy =
                r7x*camera[1][0] + r7y*camera[1][1] +
                r7z*camera[1][2] + r4w*camera[1][3];
            const float cw =
                r7x*camera[3][0] + r7y*camera[3][1] +
                r7z*camera[3][2] + r4w*camera[3][3];
            if (cx != cx || cy != cy || cw != cw || cw == 0.0f)
                continue;
            finite++;
            if (cw > 0.0f) in_front++;
            if (cw < w_min) w_min = cw;
            if (cw > w_max) w_max = cw;
            const float sx = (cx / cw) * vp.scale[0] + vp.translate[0];
            const float sy = (cy / cw) * vp.scale[1] + vp.translate[1];
            if (sx < sx_min) sx_min = sx;
            if (sx > sx_max) sx_max = sx;
            if (sy < sy_min) sy_min = sy;
            if (sy > sy_max) sy_max = sy;
            if (cw > 0.0f && sx >= 0.0f && sx < (float)vp.w &&
                sy >= 0.0f && sy < (float)vp.h)
                in_view++;
        }
        fprintf(stderr,
                "[a010-clip] frame=%u finite=%u/%u front=%u view=%u "
                "screen=[%.3f %.3f]-[%.3f %.3f] w=[%.6g %.6g] "
                "viewport=%ux%u\n",
                g_ld_frames, finite, dc.n_verts, in_front, in_view,
                sx_min, sy_min, sx_max, sy_max, w_min, w_max,
                vp.w, vp.h);
        if (InterlockedCompareExchange(
                &g_yz_a010_reference_camera_active, 0, 0) != 0) {
            static LONG acceptance_written = 0;
            if (InterlockedCompareExchange(
                    &acceptance_written, 1, 0) == 0) {
                FILE* acceptance =
                    fopen("scratch\\a010_acceptance.txt", "a");
                if (acceptance) {
                    fprintf(acceptance,
                            "reference-mesh frame=%u finite=%u/%u "
                            "front=%u view=%u screen=%.3f,%.3f,"
                            "%.3f,%.3f viewport=%u,%u\n",
                            g_ld_frames, finite, dc.n_verts,
                            in_front, in_view, sx_min, sy_min,
                            sx_max, sy_max, vp.w, vp.h);
                    fclose(acceptance);
                }
            }
        }
    }
    fflush(stderr);
}

typedef enum {
    LD_COMPACT_EXPAND_OK = 1,
    LD_COMPACT_EXPAND_DEGENERATE = 0,
    LD_COMPACT_EXPAND_ALLOC = -1,
    LD_COMPACT_EXPAND_PRIMITIVE = -2
} ld_compact_expand_result;

static void compact_vertex_copy(
    u8* destination, u32 destination_vertex, u32 source_vertex)
{
    if (!dc.layout.stride)
        return;
    memcpy(
        destination + (u64)destination_vertex * dc.layout.stride,
        dc.compact_verts + (u64)source_vertex * dc.layout.stride,
        dc.layout.stride);
}

static ld_compact_expand_result expand_compact_topology(
    u32 prim, u8** expanded, u32* expanded_vertices, int* owned)
{
    *expanded = dc.compact_verts;
    *expanded_vertices = 0;
    *owned = 0;
    const u32 segment_count = dc.n_cuts + 1;
    switch (prim) {
    case PRIM_TRIANGLES:
        *expanded_vertices = dc.n_verts - dc.n_verts % 3;
        break;
    case PRIM_TRIANGLE_STRIP: {
        if (dc.n_verts < 3)
            return LD_COMPACT_EXPAND_DEGENERATE;
        u32 total = 0;
        for (u32 segment = 0; segment < segment_count; segment++) {
            u32 begin, count;
            rsx_restart_segment_bounds(
                dc.cuts, dc.n_cuts, dc.n_verts, segment, &begin, &count);
            if (count >= 3) total += (count - 2) * 3;
        }
        if (!total)
            return LD_COMPACT_EXPAND_DEGENERATE;
        *expanded_vertices = total;
        if (!dc.layout.stride)
            break;
        *expanded = (u8*)malloc((size_t)total * dc.layout.stride);
        if (!*expanded)
            return LD_COMPACT_EXPAND_ALLOC;
        *owned = 1;
        u32 write = 0;
        for (u32 segment = 0; segment < segment_count; segment++) {
            u32 begin, count;
            rsx_restart_segment_bounds(
                dc.cuts, dc.n_cuts, dc.n_verts, segment, &begin, &count);
            if (count < 3) continue;
            for (u32 i = 0; i + 2 < count; i++) {
                if (i & 1) {
                    compact_vertex_copy(*expanded, write++, begin + i + 1);
                    compact_vertex_copy(*expanded, write++, begin + i);
                    compact_vertex_copy(*expanded, write++, begin + i + 2);
                } else {
                    compact_vertex_copy(*expanded, write++, begin + i);
                    compact_vertex_copy(*expanded, write++, begin + i + 1);
                    compact_vertex_copy(*expanded, write++, begin + i + 2);
                }
            }
        }
        break;
    }
    case PRIM_TRIANGLE_FAN: {
        if (dc.n_verts < 3)
            return LD_COMPACT_EXPAND_DEGENERATE;
        u32 total = 0;
        for (u32 segment = 0; segment < segment_count; segment++) {
            u32 begin, count;
            rsx_restart_segment_bounds(
                dc.cuts, dc.n_cuts, dc.n_verts, segment, &begin, &count);
            if (count >= 3) total += (count - 2) * 3;
        }
        if (!total)
            return LD_COMPACT_EXPAND_DEGENERATE;
        *expanded_vertices = total;
        if (!dc.layout.stride)
            break;
        *expanded = (u8*)malloc((size_t)total * dc.layout.stride);
        if (!*expanded)
            return LD_COMPACT_EXPAND_ALLOC;
        *owned = 1;
        u32 write = 0;
        for (u32 segment = 0; segment < segment_count; segment++) {
            u32 begin, count;
            rsx_restart_segment_bounds(
                dc.cuts, dc.n_cuts, dc.n_verts, segment, &begin, &count);
            if (count < 3) continue;
            for (u32 i = 1; i + 1 < count; i++) {
                compact_vertex_copy(*expanded, write++, begin);
                compact_vertex_copy(*expanded, write++, begin + i);
                compact_vertex_copy(*expanded, write++, begin + i + 1);
            }
        }
        break;
    }
    case PRIM_QUADS: {
        const u32 quads = dc.n_verts / 4;
        if (!quads)
            return LD_COMPACT_EXPAND_DEGENERATE;
        *expanded_vertices = quads * 6;
        if (!dc.layout.stride)
            break;
        *expanded = (u8*)malloc(
            (size_t)*expanded_vertices * dc.layout.stride);
        if (!*expanded)
            return LD_COMPACT_EXPAND_ALLOC;
        *owned = 1;
        u32 write = 0;
        for (u32 quad = 0; quad < quads; quad++) {
            const u32 base = quad * 4;
            compact_vertex_copy(*expanded, write++, base);
            compact_vertex_copy(*expanded, write++, base + 1);
            compact_vertex_copy(*expanded, write++, base + 2);
            compact_vertex_copy(*expanded, write++, base + 2);
            compact_vertex_copy(*expanded, write++, base + 3);
            compact_vertex_copy(*expanded, write++, base);
        }
        break;
    }
    default:
        return LD_COMPACT_EXPAND_PRIMITIVE;
    }
    return *expanded_vertices
        ? LD_COMPACT_EXPAND_OK : LD_COMPACT_EXPAND_DEGENERATE;
}

static u32 topology_index_count(u32 prim)
{
    const u32 segment_count = dc.n_cuts + 1;
    switch (prim) {
    case PRIM_TRIANGLES:
        return dc.n_source_refs - dc.n_source_refs % 3u;
    case PRIM_TRIANGLE_STRIP:
    case PRIM_TRIANGLE_FAN: {
        u32 total = 0;
        for (u32 segment = 0; segment < segment_count; segment++) {
            u32 begin, count;
            rsx_restart_segment_bounds(
                dc.cuts, dc.n_cuts, dc.n_source_refs,
                segment, &begin, &count);
            (void)begin;
            if (count >= 3) total += (count - 2) * 3;
        }
        return total;
    }
    case PRIM_QUADS:
        return (dc.n_source_refs / 4) * 6;
    default:
        return 0;
    }
}

static u32 topology_vertex_index(u32 occurrence)
{
    return dc.refs_remapped
        ? rsx_vertex_remap_index(&dc.ref_remap, occurrence)
        : occurrence;
}

static void write_topology_indices(u32 prim, u32* indices)
{
    u32 write = 0;
    const u32 segment_count = dc.n_cuts + 1;
    switch (prim) {
    case PRIM_TRIANGLES: {
        const u32 count =
            dc.n_source_refs - dc.n_source_refs % 3u;
        /* The remapper already emits the triangle list's complete occurrence
         * order. Copy that validated prefix instead of calling the external
         * bounds-checked accessor for every index. Other topologies still need
         * their winding/restart conversion. Bit 1024 selects this copy path. */
        if ((g_ld_cpu_work & 1024u) && dc.refs_remapped &&
            dc.ref_remap.occurrence_to_unique &&
            dc.ref_remap.occurrence_capacity >= count) {
            memcpy(indices, dc.ref_remap.occurrence_to_unique,
                   (size_t)count * sizeof(*indices));
            break;
        }
        for (u32 occurrence = 0; occurrence < count; occurrence++)
            indices[write++] = topology_vertex_index(occurrence);
        break;
    }
    case PRIM_TRIANGLE_STRIP:
        for (u32 segment = 0; segment < segment_count; segment++) {
            u32 begin, count;
            rsx_restart_segment_bounds(
                dc.cuts, dc.n_cuts, dc.n_source_refs,
                segment, &begin, &count);
            if (count < 3) continue;
            for (u32 i = 0; i + 2 < count; i++) {
                indices[write++] = topology_vertex_index(
                    begin + i + (i & 1u));
                indices[write++] = topology_vertex_index(
                    begin + i + 1u - (i & 1u));
                indices[write++] = topology_vertex_index(begin + i + 2u);
            }
        }
        break;
    case PRIM_TRIANGLE_FAN:
        for (u32 segment = 0; segment < segment_count; segment++) {
            u32 begin, count;
            rsx_restart_segment_bounds(
                dc.cuts, dc.n_cuts, dc.n_source_refs,
                segment, &begin, &count);
            if (count < 3) continue;
            for (u32 i = 1; i + 1 < count; i++) {
                indices[write++] = topology_vertex_index(begin);
                indices[write++] = topology_vertex_index(begin + i);
                indices[write++] = topology_vertex_index(begin + i + 1u);
            }
        }
        break;
    case PRIM_QUADS:
        for (u32 quad = 0; quad < dc.n_source_refs / 4; quad++) {
            const u32 base = quad * 4;
            indices[write++] = topology_vertex_index(base);
            indices[write++] = topology_vertex_index(base + 1u);
            indices[write++] = topology_vertex_index(base + 2u);
            indices[write++] = topology_vertex_index(base + 2u);
            indices[write++] = topology_vertex_index(base + 3u);
            indices[write++] = topology_vertex_index(base);
        }
        break;
    }
}

static void sink_end_impl(void* user, const rsx_dispatch* r,
                          ld_slow_draw_scope* slow_draw)
{
    g_ld_pull_active=0;
    (void)user; (void)r;
    if (g_ld_movie_mode && !ld_movie_composite_ui_enabled()) return;
    if (!dc.n_packets) { g_ld_stats.groups_empty++; return; }
    g_ld_stats.groups_seen++;
    /*
     * a010's native per-mesh constant builder can overwrite the otherwise
     * valid reconstructed camera with NaNs after the ordinary camera upload.
     * Repair at the last measured boundary, immediately before the draw
     * consumes the constants. Once the synchronized a010 reference is armed,
     * replace finite-but-wrong native uploads too: the measured failure
     * matrix is finite, yet projects the model thousands of pixels offscreen.
     */
    if (InterlockedCompareExchange(&g_ld_a010_camera_ready, 0, 0) != 0) {
        int camera_has_nan = 0;
        for (u32 slot = 108; slot <= 111 && !camera_has_nan; slot++)
            for (u32 lane = 0; lane < 4; lane++) {
                const u32 bits = g.rsx.constants[slot][lane];
                if ((bits & 0x7F800000u) == 0x7F800000u &&
                    (bits & 0x007FFFFFu) != 0) {
                    camera_has_nan = 1;
                    break;
                }
            }
        if (camera_has_nan || g_yz_runtime_config.a010_start_reference ||
            InterlockedCompareExchange(
                &g_yz_a010_reference_camera_active, 0, 0) != 0) {
            for (u32 i = 0; i < 16; i++)
                g.rsx.constants[108 + i / 4][i % 4] =
                    g_ld_a010_camera_bits[i];
            static u64 repairs = 0;
            repairs++;
            if (repairs <= 16 || (repairs & (repairs - 1)) == 0) {
                fprintf(stderr,
                        "[a010-rsx-camera-repair] n=%llu frame=%u "
                        "c108=%08X/%08X/%08X/%08X\n",
                        (unsigned long long)repairs, g_ld_frames,
                        g.rsx.constants[108][0], g.rsx.constants[108][1],
                        g.rsx.constants[108][2], g.rsx.constants[108][3]);
                fflush(stderr);
            }
        }
    }
    const u32 prim = g.rsx.current_primitive;
    if (slow_draw && slow_draw->active) {
        slow_draw->event.primitive = prim;
        slow_draw->event.packets = dc.n_packets;
        slow_draw->event.vertices = dc.n_verts;
        slow_draw->event.source_refs = dc.n_source_refs;
    }
    rsx_vertex_layout_plan used_layout;
    ld_current_vertex_layout(&used_layout);
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.used_attribute_draws++;
    g_ld_profile.total.used_attribute_sum += used_layout.count;
    if (used_layout.count > g_ld_profile.frame_used_attribute_max)
        g_ld_profile.frame_used_attribute_max = used_layout.count;
    if (used_layout.count > g_ld_profile.total_used_attribute_max)
        g_ld_profile.total_used_attribute_max = used_layout.count;
    const LONGLONG fetch_pack_begin = ld_profile_qpc();
#endif
    if (ld_vertex_compact_payload()) {
        fetch_batches_hoisted(&used_layout, 1);
    } else if (ld_vertex_hoist_fetch()) {
        rsx_vertex_layout_plan legacy_layout;
        ld_layout_plan_get(0xFFFFu, &legacy_layout);
        fetch_batches_hoisted(&legacy_layout, 0);
    } else {
        fetch_batches();
    }
    if (!dc.n_source_refs)
        dc.n_source_refs = dc.n_verts;
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.vertex_fetch_pack_qpc +=
        (u64)(ld_profile_qpc() - fetch_pack_begin);
#endif
    if (!dc.n_verts || !dc.fetch_ok) { g_ld_stats.group_drop_fetch++; return; }

    /* Preserve validated occurrence order while allowing repeated compact
     * vertex references to share one fetched and uploaded payload. */
    int indexed = 0;
    if (!rsx_vertex_topology_plan(prim, dc.refs_remapped, &indexed)) {
        g_ld_stats.group_drop_primitive++;
        return;
    }
    u32 n_tri = indexed
        ? topology_index_count(prim)
        : dc.n_source_refs - dc.n_source_refs % 3;

    if (!n_tri) {
        g_ld_stats.group_drop_degenerate++;
        return;
    }
    if (slow_draw && slow_draw->active) {
        slow_draw->event.source_refs = dc.n_source_refs;
        slow_draw->event.vertices = dc.n_verts;
        slow_draw->event.topology_count = n_tri;
    }

    live_a010_geom_trace(prim, n_tri);

    const u32 vertex_stride =
        ld_vertex_compact_payload() ? used_layout.stride : VERT_STRIDE;
    const u32 uploaded_vertices = indexed ? dc.n_verts : n_tri;
    const void* vertex_data = g_ld_pull_active ? (const void*)g_ld_pull_payload.data : ld_vertex_compact_payload()
        ? (const void*)dc.compact_verts : (const void*)dc.verts;
    const u64 draw_vb_bytes = g_ld_pull_active ? g_ld_pull_payload.bytes : (u64)uploaded_vertices * vertex_stride;
    const u64 draw_ib_bytes = indexed ? (u64)n_tri * sizeof(u32) : 0;
    const u64 vb_capacity = VERT_BUFFER_SIZE;
    if (draw_vb_bytes > vb_capacity || draw_ib_bytes > INDEX_BUFFER_SIZE) {
        live_draw_csv_emit(prim, n_tri, "drop_vbring_oversize");
        g_ld_stats.group_drop_ring++;
        return;
    }
    if ((u64)g.vb_used + draw_vb_bytes > vb_capacity ||
        (u64)g.ib_used + draw_ib_bytes > INDEX_BUFFER_SIZE) {
        /*
         * The replay-proven renderer recycles this upload ring mid-frame.
         * Live used to drop every remaining draw instead, which discarded
         * 181/184 sampled a010 groups after the orphanage workload filled the
         * 256K-vertex ring.  We are still before this draw's memcpy, so it is
         * safe to submit/wait and reuse every transient draw ring here.
         */
        ld_flush(LD_FLUSH_VERTEX_RING);
        if (!g.ready) return;
        g.vb_used = 0;
        g.ib_used = 0;
        g.cb_used = 0;
        g.ps_cb_used = 0;
        g.srv_ring_used = 0;
        g.smp_ring_used = 0;
    }
    if (draw_vb_bytes)
        memcpy(
            g.vb_mapped + g.vb_used, vertex_data,
            (size_t)draw_vb_bytes);
    if (indexed) {
#if defined(YZ_PERF_PROFILE)
        const LONGLONG topology_begin = ld_profile_qpc();
#endif
        write_topology_indices(
            prim, (u32*)((u8*)g.ib_mapped + g.ib_used));
#if defined(YZ_PERF_PROFILE)
        g_ld_profile.total.topology_index_qpc += ld_profile_qpc() - topology_begin;
#endif
    }

    ld_slow_draw_advance(slow_draw, LD_SLOW_DRAW_PIPELINE_CONSTANTS);
#if defined(YZ_PERF_PROFILE)
    const LONGLONG pso_begin=ld_profile_qpc();
#endif
    const u64 slow_pso_begin = slow_draw && slow_draw->active
        ? ld_slow_draw_qpc() : 0;
    ID3D12PipelineState* pso = get_pso(
        ld_vertex_mask_signature() ? &used_layout : NULL,
        ld_vertex_compact_payload(), slow_draw);
    if (slow_draw && slow_draw->active) {
        const u64 slow_pso_end = ld_slow_draw_qpc();
        if (slow_pso_end >= slow_pso_begin)
            slow_draw->event.get_pso_ticks = slow_pso_end - slow_pso_begin;
    }
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.pso_prepare_qpc+=ld_profile_qpc()-pso_begin;
#endif
    if (!pso) {
#if defined(YZ_PERF_PROFILE)
        ld_profile_note_rejected_pso();
#endif
        live_draw_csv_emit(prim, n_tri, "drop_pso");
        g_ld_stats.group_drop_pso++;
        return;   /* no fallback in live path */
    }
    u32 vertex_cb_offset = 0;
    int vertex_cb_plan = rsx_vertex_constant_ring_plan(
        g.cb_used, CB_RING_BYTES, CB_BLOCK_ALIGNED, &vertex_cb_offset);
    if (vertex_cb_plan == 0) {
#if !defined(YZ_PERF_CLEAN)
        g_ld_vertex_constant_ring_recycles++;
        g_ld_frame_vertex_constant_ring_recycles++;
        yz_frontier_trace_emit(
            YZ_FT_PARITY_CB_RECYCLE, g_ld_frames, g_ld_last_present_target,
            g.cb_used, CB_RING_BYTES, CB_BLOCK_ALIGNED,
            (u32)g_ld_stats.groups_executed,
            g_ld_fifo_get, g_ld_fifo_put);
#endif
        ld_flush(LD_FLUSH_VERTEX_CONSTANT_RING);
        if (!g.ready)
            return;
        g.cb_used = 0;
        vertex_cb_plan = rsx_vertex_constant_ring_plan(
            g.cb_used, CB_RING_BYTES, CB_BLOCK_ALIGNED,
            &vertex_cb_offset);
    }
    if (vertex_cb_plan != 1) {
        live_draw_csv_emit(prim, n_tri, "drop_cbring_invalid");
        g_ld_stats.group_drop_ring++;
        return;
    }
    g.cb_used = vertex_cb_offset;
    u32 ps_cb_offset = 0;
    if (!ld_upload_pixel_constants(&ps_cb_offset)) {
        live_draw_csv_emit(prim, n_tri, "drop_ps_cbring");
        g_ld_stats.group_drop_ring++;
        return;
    }

    ld_slow_draw_advance(slow_draw, LD_SLOW_DRAW_RESOURCE_RESOLUTION);
    const u32 target = slow_draw && slow_draw->active
        ? current_surface_slow_draw(slow_draw) : current_surface();
    if (target == LD_INVALID_SURFACE) {
        live_draw_csv_emit(prim, n_tri, "drop_surface");
        g_ld_stats.group_drop_surface++;
        return;
    }
    /* Debug-only texture suppression. LD_SKIP_SAMPLING sets a fixed hex
     * offset; LD_SKIP_SAMPLING_FILE overrides it live so a probe can use an
     * address measured in this run. Missing/invalid files and "off" disable
     * suppression. Polling is amortized across draws, outside the normal path. */
    { static int64_t skip = -2;
      static const char* skip_file = (const char*)-1;
      static u32 skip_poll;
      if (skip == -2) { const char* e = getenv("LD_SKIP_SAMPLING"); skip = e ? (int64_t)strtoul(e, 0, 16) : -1; }
      if (skip_file == (const char*)-1) skip_file = getenv("LD_SKIP_SAMPLING_FILE");
      if (skip_file && (skip_poll++ & 511u) == 0) {
          int64_t next = -1;
          FILE* probe = fopen(skip_file, "r");
          if (probe) {
              unsigned long long offset;
              char trailing;
              if (fscanf(probe, "%llx %c", &offset, &trailing) == 1 &&
                  offset <= UINT32_MAX)
                  next = (int64_t)offset;
              fclose(probe);
          }
          if (next != skip) {
              skip = next;
              fprintf(stderr, "[live-probe] skip sampling offset=%lld frame=%u\n",
                      (long long)skip, g_ld_frames);
              fflush(stderr);
          }
      }
      if (skip >= 0)
          for (u32 u = 0; u < 16; u++) {
              rsx_dsp_texture st; rsx_dsp_get_texture(&g.rsx, u, &st);
              if (st.enabled && st.offset == (u32)skip) {
                  live_draw_csv_emit(prim, n_tri, "probe_skip_sampling");
                  g_ld_stats.groups_probe_skipped++;
                  return;
              }
          } }
    /* LD_TRACE_PSO=<hex key>: raw vertex attributes + unit-0 texels of the
     * first three draws with that CSV pso_key. LD_TRACE_SOURCE_VERTS=<decimal>
     * selects a source occurrence count instead, useful before a mesh's PSO
     * is known. Both selectors honor LD_TRACE_SURFACE_GATE. */
    { static u64 tk = 1; static int tn;
      static u32 trace_surf = ~0u;
      static u32 trace_source_verts = ~0u;
      if (trace_surf == ~0u) { const char* e = getenv("LD_TRACE_SURFACE");
          trace_surf = e ? (u32)strtoul(e, 0, 16) : 0; }
      if (trace_source_verts == ~0u) { const char* e = getenv("LD_TRACE_SOURCE_VERTS");
          trace_source_verts = e ? (u32)strtoul(e, 0, 10) : 0; }
      if (tk == 1) { const char* e = getenv("LD_TRACE_PSO"); tk = e ? _strtoui64(e, 0, 16) : 0; }
      const int trace_match =
          (tk && live_legacy_pso_key() == tk) ||
          (trace_surf && target < g.n_surfaces && g.surfaces[target].offset == trace_surf) ||
          (trace_source_verts &&
           (dc.n_source_refs ? dc.n_source_refs : dc.n_verts) == trace_source_verts);
      if (tk && live_legacy_pso_key() == tk && tn >= 3) {
          static u32 every;
          if (dc.inl && (++every % 60) == 0)
              fprintf(stderr, "[pso-trace] frame=%u col=%02X%02X%02X%02X\n", g_ld_frames,
                      dc.inl[16], dc.inl[17], dc.inl[18], dc.inl[19]);
      }
      /* LD_TRACE_PSO_FROM=<frame>: the first three draws at or after that
       * frame -- a PSO's first uses can predate the data it later draws. */
      static long tfrom = -1;
      if (tfrom < 0) { const char* e = getenv("LD_TRACE_PSO_FROM"); tfrom = e ? atol(e) : 0; }
      static const char* trace_gate = (const char*)-1;
      if (trace_gate == (const char*)-1) trace_gate = getenv("LD_TRACE_SURFACE_GATE");
      int trace_open = 1;
      if (trace_gate && tn < 3 && trace_match) {
          FILE* gate = fopen(trace_gate, "rb"); trace_open = gate != NULL;
          if (gate) fclose(gate);
      }
      if (tn < 3 && trace_open && (long)g_ld_frames >= tfrom && trace_match) {
          tn++;
          fprintf(stderr, "[pso-trace] frame=%u surface=%08X key=%016llX decoded=%u\n",
                  g_ld_frames, g.surfaces[target].offset,
                  (unsigned long long)live_legacy_pso_key(), dc.n_verts);
          const char* trace_dir = getenv("LD_HLSL_DUMP");
          if (trace_dir) {
              char path[MAX_PATH * 2], source[131072];
              u32 start = rsx_dsp_vp_start(&g.rsx);
              const u8* uc = (const u8*)(g.rsx.vp + start * 4);
              u32 instructions = rsx_vp_program_size_instrs(uc, (RSX_DSP_VP_INSTR - start) * 16);
              rsx_vp_set_branch_base(start);
              if (rsx_vp_decompile_ex(uc, instructions * 16, vertex_texture_mask(), source, sizeof source) > 0) {
                  snprintf(path, sizeof path, "%s/trace_%u.vs.txt", trace_dir, tn);
                  FILE* f = fopen(path, "wb"); if (f) { fputs(source, f); fclose(f); }
              }
              const u8* fp = guest_ptr(g_ld_current_pso.fp_location,
                                      g_ld_current_pso.fp_offset, g_ld_current_pso.fp_size);
              if (fp) {
                  snprintf(path, sizeof path, "%s/trace_%u.fp.bin", trace_dir, tn);
                  FILE* f = fopen(path, "wb");
                  if (f) { fwrite(fp, 1, g_ld_current_pso.fp_size, f); fclose(f); }
                  if (rsx_fp_decompile_buffered_ex(fp, g_ld_current_pso.fp_size,
                          g_ld_current_pso.fp_control, g_ld_current_pso.cube_mask,
                          source, sizeof source, NULL) > 0) {
                      snprintf(path, sizeof path, "%s/trace_%u.ps.txt", trace_dir, tn);
                      f = fopen(path, "wb"); if (f) { fputs(source, f); fclose(f); }
                  }
                  snprintf(path, sizeof path, "%s/trace_%u.fp_constants.bin", trace_dir, tn);
                  f = fopen(path, "wb"); if (f) {
                      fwrite(g.fp_constants.values, 16, g.fp_constants.count, f);
                      float alpha[4] = {g.fp_alpha_ref, 0, 0, 0};
                      fwrite(alpha, 1, sizeof alpha, f); fclose(f);
                  }
              }
              u32 vertices = dc.n_verts < 65535 ? dc.n_verts : 65535;
              float (*inputs)[16][4] = malloc((size_t)vertices * sizeof(*inputs));
              for (u32 vi = 0; inputs && vi < vertices; ++vi)
                  for (u32 ai = 0; ai < 16; ++ai) {
                      float fallback[4];
                      const float* a = dc_vertex_attr(vi < dc.n_verts ? vi : 0, ai, fallback);
                      memcpy(inputs[vi][ai], a, sizeof inputs[vi][ai]);
                  }
              snprintf(path, sizeof path, "%s/trace_%u.inputs.bin", trace_dir, tn);
              FILE* f = inputs ? fopen(path, "wb") : NULL;
              if (f) { fwrite(inputs, sizeof(*inputs), vertices, f); fclose(f); }
              free(inputs);
              rsx_dsp_surface trace_sf; rsx_dsp_get_surface(&g.rsx, &trace_sf);
              rsx_dsp_viewport trace_vp; rsx_dsp_get_viewport(&g.rsx, &trace_vp);
              const float w = trace_sf.clip_w ? (float)trace_sf.clip_w : (float)g.width;
              const float h = trace_sf.clip_h ? (float)trace_sf.clip_h : (float)g.height;
              float xf[8] = {1,1,1,0,0,0,0,0};
              if (trace_vp.scale[0] != 0 || trace_vp.translate[0] != 0) {
                  xf[0] = trace_vp.scale[0] / (w * .5f); xf[1] = -trace_vp.scale[1] / (h * .5f);
                  xf[2] = trace_vp.scale[2]; xf[4] = (trace_vp.translate[0] - w * .5f) / (w * .5f);
                  xf[5] = -(trace_vp.translate[1] - h * .5f) / (h * .5f); xf[6] = trace_vp.translate[2];
              }
              snprintf(path, sizeof path, "%s/trace_%u.constants.bin", trace_dir, tn);
              f = fopen(path, "wb"); if (f) {
                  fwrite(g.rsx.constants, 1, sizeof g.rsx.constants, f);
                  fwrite(xf, 1, sizeof xf, f); fclose(f);
              }
          }
          for (u32 vi = 0; vi < dc.n_verts && vi < 4; ++vi)
              for (u32 ai = 0; ai < 16; ++ai) {
                  if (!((dc.layout.mask >> ai) & 1u)) continue;
                  float fallback[4]; const float* a = dc_vertex_attr(vi, ai, fallback);
                  fprintf(stderr, "[pso-decoded] vertex=%u attr=%u %.9g %.9g %.9g %.9g\n",
                          vi, ai, a[0], a[1], a[2], a[3]);
              }
          if (dc.inl) {
              fprintf(stderr, "[pso-trace] inline stride=%u bytes=%u:", dc.inl_stride, dc.inl_bytes);
              for (u32 k = 0; k < dc.inl_bytes && k < 6 * dc.inl_stride; k++)
                  fprintf(stderr, "%s%02X", (k % dc.inl_stride) ? "" : " |", dc.inl[k]);
              fprintf(stderr, "\n");
          }
          for (u32 ai = 0; ai < 16; ai++) {
              rsx_dsp_vertex_attr va; rsx_dsp_get_vertex_attr(&g.rsx, ai, &va);
              if (!va.type) continue;
              fprintf(stderr, "[pso-trace] attr%u type=%u size=%u stride=%u loc=%u off=0x%X:",
                      ai, va.type, va.size, va.stride, va.location, va.offset);
              for (u32 vi = 0; vi < 6; vi++) {
                  const u8* p = guest_ptr(va.location, va.offset + vi * va.stride, 16);
                  if (!p) break;
                  fprintf(stderr, " |");
                  for (u32 k = 0; k < (va.type == RSX_VTX_TYPE_FLOAT ? 4u * va.size : 4u) && k < 16; k++)
                      fprintf(stderr, "%02X", p[k]);
              }
              fprintf(stderr, "\n");
          }
          /* The raw array registers and base (the attrN lines above print the
           * decoded offset only), and the constant colour a disabled attr3
           * feeds -- the two things a draw that vanishes is usually missing. */
          fprintf(stderr, "[pso-trace] vdata base_offset=0x%X base_index=%u raw attr0 off=0x%08X fmt=0x%08X\n",
                  rsx_dsp_vertex_data_base_offset(&g.rsx), rsx_dsp_vertex_data_base_index(&g.rsx),
                  rsx_dsp_reg(&g.rsx, 0x1680), rsx_dsp_reg(&g.rsx, 0x1740));
          { float d3[4]; rsx_dsp_vertex_default(&g.rsx, 3, d3);
            fprintf(stderr, "[pso-trace] attr3 const=%g %g %g %g\n", d3[0], d3[1], d3[2], d3[3]); }
          /* Every non-zero transform constant (raw words), so the VS can be
           * evaluated offline against exactly what this draw saw. */
          for (u32 q = 0; q < 512; q++) {
              const u32* w = g.rsx.constants[q];
              if (!(w[0] | w[1] | w[2] | w[3])) continue;
              fprintf(stderr, "[pso-const] %u %08X %08X %08X %08X\n", q, w[0], w[1], w[2], w[3]);
          }
          for (u32 ai = 0; ai < 16; ai++) {   /* the constant value each attribute falls back to */
              float d[4]; rsx_dsp_vertex_default(&g.rsx, ai, d);
              fprintf(stderr, "[pso-vdef] %u %g %g %g %g\n", ai, d[0], d[1], d[2], d[3]);
          }
          { u32 fl = 0; const u32 fo = rsx_dsp_fragment_program(&g.rsx, &fl);
            const u8* fp = guest_ptr(fl, fo, 16 * 16);
            if (fp) { fprintf(stderr, "[pso-trace] fp %u:0x%X:", fl, fo);
                      for (u32 k = 0; k < 16 * 16; k++) fprintf(stderr, "%s%02X", (k & 15) ? "" : " ", fp[k]);
                      fprintf(stderr, "\n"); } }
          rsx_dsp_texture t0; rsx_dsp_get_texture(&g.rsx, 0, &t0);
          const u8* tp = guest_ptr(t0.location, t0.offset, 32);
          if (tp) { { rsx_dsp_texture t1; rsx_dsp_get_texture(&g.rsx, 1, &t1); fprintf(stderr, "[pso-trace] outmask=0x%X inmask=0x%X tex0 fmt=0x%X remap=0x%X wrap=0x%X border=0x%08X filter=0x%X tex1 remap=0x%X wrap=0x%X:", rsx_dsp_reg(&g.rsx, 0x1FF4), rsx_dsp_reg(&g.rsx, 0x1FF0), t0.format, t0.remap, t0.wrap, rsx_dsp_reg(&g.rsx, 0x1A1C), t0.filter, t1.remap, t1.wrap); }
                    for (u32 k = 0; k < 32; k++) fprintf(stderr, "%02X", tp[k]);
                    fprintf(stderr, "\n"); }
      } }
    /* LD_FORCE_VA=1: debug -- inline draws whose UB4 vertex colour (attr 3)
     * has alpha 0 everywhere get alpha 255, to see what a faded-out element is. */
    { static int fva = -1; if (fva < 0) fva = getenv("LD_FORCE_VA") ? 1 : 0;
      if (fva && dc.inl && dc.inl_stride) {
          rsx_dsp_vertex_attr va; rsx_dsp_get_vertex_attr(&g.rsx, 3, &va);
          if (va.type == RSX_VTX_TYPE_UNORM8 && va.size == 4) {
              u32 amax = 0;
              for (u32 o = dc.inl_off[3] + 3; o < dc.inl_bytes; o += dc.inl_stride)
                  if (dc.inl[o] > amax) amax = dc.inl[o];
              if (!amax)
                  for (u32 o = dc.inl_off[3] + 3; o < dc.inl_bytes; o += dc.inl_stride)
                      ((u8*)dc.inl)[o] = 255;
          } } }
    /* LD_SKIP_PSO=<hex key>: drop draws with that CSV pso_key. Debug only. */
    { static u64 skipk = 1;
      if (skipk == 1) { const char* e = getenv("LD_SKIP_PSO"); skipk = e ? _strtoui64(e, 0, 16) : 0; }
      if (skipk && live_legacy_pso_key() == skipk) return; }
    /* MRT: colour targets B..D, resolved (and created) here, before any of
     * this draw's commands are recorded. They share A's format and clip. */
    u32 mrt[4] = { target, 0, 0, 0 };
    u32 n_mrt = 1;
    {
        rsx_dsp_surface msf;
        rsx_dsp_get_surface(&g.rsx, &msf);
        const u32 want = ld_rt_count(msf.color_target);
        for (u32 r = 1; r < want; r++) {
            const DXGI_FORMAT mrt_format =
                msf.color_format == RSX_SURFACE_FMT_F_W16Z16Y16X16
                    ? DXGI_FORMAT_R16G16B16A16_FLOAT
                    : DXGI_FORMAT_R8G8B8A8_UNORM;
            const u32 s = slow_draw && slow_draw->active
                ? surface_get_slow_draw(slow_draw,
                    msf.color_location[r], msf.color_offset[r],
                    msf.clip_w, msf.clip_h, mrt_format)
                : surface_get(msf.color_location[r], msf.color_offset[r],
                    msf.clip_w, msf.clip_h, mrt_format);
            if (s == LD_INVALID_SURFACE || s == target) break;
            mrt[n_mrt++] = s;
        }
    }
    live_draw_csv_emit(prim, n_tri, "execute");
    if (rsx_live_draw_a010_probe_active() && target < 64)
        g_ld_a010_probe_touched |= 1ull << target;
    { static u32 last_target = LD_INVALID_SURFACE;
      if (target != last_target) { ld_trace_target("draw", target, 0); last_target = target; } }
    rsx_dsp_surface sf;
    rsx_dsp_viewport vp;
    rsx_dsp_get_surface(&g.rsx, &sf);
    rsx_dsp_get_viewport(&g.rsx, &vp);
    const u32 current_zslot = g.depth
        ? zdepth_get(sf.zeta_location, sf.zeta_offset, sf.clip_w, sf.clip_h)
        : 0;
#if defined(YZ_PERF_PROFILE)
    if (slow_draw && slow_draw->active)
        slow_draw->event.zslot = current_zslot;
#endif
    u32 slots[SRV_TABLE_SIZE], smp_slots[SMP_TABLE_SIZE];
    u32 surf_used[SRV_TABLE_SIZE], n_surf_used = 0;
    u32 zdepth_used[SRV_TABLE_SIZE], n_zdepth_used = 0;
    u32 texture_mask = 0;
    for (u32 u = 0; u < SRV_TABLE_SIZE; u++) slots[u] = SRV_WHITE;
    for (u32 u = 0; u < SMP_TABLE_SIZE; u++) smp_slots[u] = SMP_DEFAULT;
    /* LD_UNITS=1: every enabled texture unit of every draw that samples PS1
     * VRAM, once per distinct combination.
     *
     * ps1_netemu's display composite is a Cg program picked from seven
     * (CG_fp_gradient / orientation / mofix / smart / upscale / upscale_smart /
     * sharpen) and its uniforms are texture0, texture1 and hwidth -- TWO
     * textures. Every probe here so far has looked at unit 0 only, so "the
     * renderer reads the right bytes" was never actually tested for the second
     * one. This lists them. */
    { static int lu = -1; static u32 seen[8]; static int ns;
      if (lu < 0) lu = getenv("LD_UNITS") ? 1 : 0;
      if (lu) {
          u32 key = 0; int ps1 = 0;
          for (u32 q = 0; q < SRV_TABLE_SIZE; q++) {
              rsx_dsp_texture tq; rsx_dsp_get_texture(&g.rsx, q, &tq);
              if (!tq.enabled) continue;
              key = key * 31u + (tq.offset ^ (tq.format << 8) ^ (q << 24));
              if (tq.location == 1u && tq.offset >= 0x400000u &&
                  tq.offset < 0x480000u) ps1 = 1;
          }
          if (ps1) {
              int fresh = 1;
              for (int z = 0; z < ns; z++) if (seen[z] == key) fresh = 0;
              if (fresh && ns < 8) {
                  seen[ns++] = key;
                  fprintf(stderr, "[units] draw sampling PS1 VRAM:");
                  for (u32 q = 0; q < SRV_TABLE_SIZE; q++) {
                      rsx_dsp_texture tq; rsx_dsp_get_texture(&g.rsx, q, &tq);
                      if (!tq.enabled) continue;
                      fprintf(stderr, " u%u[%u:0x%08X fmt=0x%02X %ux%u p=%u]",
                              q, tq.location, tq.offset, tq.format,
                              tq.width, tq.height, tq.pitch);
                  }
                  fprintf(stderr, "\n");
              }
          }
      } }
    for (u32 u = 0; u < SRV_TABLE_SIZE; u++) {
        if (!g.ready) return;
        rsx_dsp_texture t; rsx_dsp_get_texture(&g.rsx, u, &t);
        /* LD_PS1_BUF0=1 -- DIAGNOSTIC, not a fix. Force a 24-bit PS1 VRAM
         * bind at buffer 1 (offset 0x4003C0) to sample buffer 0 (0x400000).
         *
         * After the intro FMV both the driven and undriven paths end on a blank
         * screen, and during it every bind is 0x4003C0 while the content that
         * exists -- the decoded FMV frame -- sits in buffer 0. That is the shape
         * of a display flip parked on the buffer the game is not drawing into.
         * If forcing buffer 0 puts a picture back on screen the flip is the bug;
         * if the screen stays blank it is not. Nothing else distinguishes those
         * two, and the override is one line. */
        { static int fb0 = -1;
          if (fb0 < 0) fb0 = getenv("LD_PS1_BUF0") ? 1 : 0;
          if (fb0 && t.location == 1u && t.offset == 0x4003C0u)
              t.offset = 0x400000u; }
        if (!t.enabled) continue;
        texture_mask |= 1u << u;
        smp_slots[u] = sampler_slot(&t, sampler_key(&t));
        /* Pick WHICH surface at this offset to sample.
         *
         * Matching on (location, offset) alone was fine when only one surface
         * could exist per offset. Now that surfaces are keyed on size too --
         * they have to be, or the two passes destroy each other's contents --
         * several can, and taking the first match by offset takes an arbitrary
         * one. ps1_netemu composites the PS1 framebuffer into a 720x512 surface
         * at offset 0x0 and then upscales into a 1280x720 output; the upscale
         * pass samples offset 0x0 and was getting the EMPTY 1280x720 surface
         * that happens to sit earlier in the table.
         *
         * Prefer the surface whose dimensions match what the texture
         * descriptor actually declares; failing that, the most recently drawn
         * one, which is the only other defensible answer. */
        int sampled = -1;
        { u32 best_gen = 0;
          for (u32 i = 0; i < g.n_surfaces; i++) {
              const surface_t* sf_i = &g.surfaces[i];
              if (sf_i->location != t.location || sf_i->offset != t.offset ||
                  i == target)
                  continue;
              if (sf_i->guest_w == t.width && sf_i->guest_h == t.height) { sampled = (int)i; break; }
              if (sampled < 0 || sf_i->last_draw_generation > best_gen) {
                  sampled = (int)i;
                  best_gen = sf_i->last_draw_generation;
              }
          } }
        /* LD_UVDBG=1: the texture coordinates of the draw that samples the PS1
         * framebuffer. Placed here rather than in fetch_batches because that
         * function is not on this draw's path -- probing it printed nothing at
         * all, which is how that was established.
         *
         * This is the last unmeasured link: the PS3 side binds all 1024x512 of
         * PS1 VRAM as ONE texture, so which part reaches the screen is decided
         * entirely by these UVs, and every pixel the PS1 draws lives at
         * x >= 640 while columns 0..639 are black. */
        { static int uvd = -1;
          if (uvd < 0) uvd = getenv("LD_UVDBG") ? 1 : 0;
          if (uvd && t.location == 1u && t.offset == 0x400000u) {
              static unsigned long n = 0;
              if (n++ < 4) {
                  const u32 vbase = rsx_dsp_vertex_data_base_offset(&g.rsx);
                  fprintf(stderr, "[uvdbg] unit=%u ps1fb %ux%u pitch=%u fmt=0x%02X"
                                  " base=0x%X target=%u\n",
                          u, t.width, t.height, t.pitch, t.format,
                          vbase, target);
                  /* The GPU state that can silently discard a draw. Clears are
                   * visible on these surfaces and the draws are not, so one of
                   * these is throwing the fragments away. */
                  { const u32 sch = rsx_dsp_reg(&g.rsx, M_SCISSOR_HORIZONTAL);
                    const u32 scv = rsx_dsp_reg(&g.rsx, M_SCISSOR_VERTICAL);
                    fprintf(stderr, "[uvdbg]   vp=(%u,%u %ux%u) scale=(%.2f %.2f)"
                                    " xlate=(%.2f %.2f) scissor=(%u+%u, %u+%u)"
                                    " depth_test=%u zwrite=%u zfunc=0x%X"
                                    " colmask=0x%08X blend=%u cull=%u/%u"
                                    " surf=%ux%u\n",
                            vp.x, vp.y, vp.w, vp.h,
                            vp.scale[0], vp.scale[1],
                            vp.translate[0], vp.translate[1],
                            sch & 0xFFFFu, sch >> 16, scv & 0xFFFFu, scv >> 16,
                            rsx_dsp_reg(&g.rsx, M_DEPTH_TEST_ENABLE) & 1u,
                            rsx_dsp_reg(&g.rsx, 0x0A78) & 1u,
                            rsx_dsp_reg(&g.rsx, 0x0A7C),
                            rsx_dsp_reg(&g.rsx, M_COLOR_MASK),
                            rsx_dsp_reg(&g.rsx, M_BLEND_ENABLE) & 1u,
                            rsx_dsp_reg(&g.rsx, 0x1918) & 1u,
                            rsx_dsp_reg(&g.rsx, 0x090C),
                            sf.clip_w, sf.clip_h);
                    /* The PS1 framebuffer's fragment program unpacks the
                     * sampled value arithmetically (NV40 has no integer ops):
                     *
                     *   r0 = sample(tex0, tc0 * (1/1024, 1/512))
                     *   r0 = r0 * fp_constants[0].x + fp_constants[0].y
                     *   r0 = floor(r0) / 8.0
                     *   r0 = sign-preserving truncate
                     *   r0 = r0 * fp_constants[1].x + fp_constants[1].y
                     *
                     * So the output depends entirely on those two constants.
                     * Wrong or absent, it produces exactly the repeating stripe
                     * pattern the composite currently shows. */
                    fprintf(stderr, "[uvdbg]   fp_const count=%u mode=%c"
                                    " c0=(%.6f %.6f %.6f %.6f)"
                                    " c1=(%.6f %.6f %.6f %.6f)\n",
                            g.fp_constants.count, g.fp_constant_mode,
                            ld_c2f(g.fp_constants.count > 0u ? g.fp_constants.values[0][0] : 0u),
                            ld_c2f(g.fp_constants.count > 0u ? g.fp_constants.values[0][1] : 0u),
                            ld_c2f(g.fp_constants.count > 0u ? g.fp_constants.values[0][2] : 0u),
                            ld_c2f(g.fp_constants.count > 0u ? g.fp_constants.values[0][3] : 0u),
                            ld_c2f(g.fp_constants.count > 1u ? g.fp_constants.values[1][0] : 0u),
                            ld_c2f(g.fp_constants.count > 1u ? g.fp_constants.values[1][1] : 0u),
                            ld_c2f(g.fp_constants.count > 1u ? g.fp_constants.values[1][2] : 0u),
                            ld_c2f(g.fp_constants.count > 1u ? g.fp_constants.values[1][3] : 0u));
                  }
                  for (u32 vi = 0; vi < 4; vi++) {
                      float pos[4] = {0,0,0,1}, tc[4] = {0,0,0,1};
                      const int okp = fetch_attr(0, vbase, vi, 0, pos);
                      const int okt = fetch_attr(8, vbase, vi, 0, tc);
                      fprintf(stderr, "[uvdbg]   v%u pos%s(%.1f %.1f) tc%s(%.4f %.4f)\n",
                              vi, okp ? "" : "!", pos[0], pos[1],
                              okt ? "" : "!", tc[0], tc[1]);
                  }
              }
          } }
        if (sampled < 0 && LD_DIAG_ENABLED("LD_ALIAS_DBG")) {
            static u32 n_dbg = 0;
            if (n_dbg++ < 24) {
                fprintf(stderr, "[alias-miss] tex %u:0x%08X fmt=0x%02X %ux%u target=%u surf:",
                        t.location, t.offset, t.format, t.width, t.height, target);
                for (u32 i = 0; i < g.n_surfaces; i++)
                    fprintf(stderr, " [%u]%u:0x%08X %ux%u", i, g.surfaces[i].location,
                            g.surfaces[i].offset, g.surfaces[i].w, g.surfaces[i].h);
                fprintf(stderr, "\n");
            }
        }
        if (sampled < 0 && g.surfaces[target].location == t.location &&
            g.surfaces[target].offset == t.offset) {
            /* Reads its own render target: sample a copy of it. */
            slots[u] = surface_feedback_srv(target);
            g_ld_bind_surf++;
        } else if (sampled >= 0) {
            /* LD_ALIAS_DBG also reports the HIT. A texture that aliases a render
             * surface when it should not is exactly as interesting as one that
             * fails to alias when it should, and only the miss was visible --
             * so a title whose every bind resolves to a surface (binds[real=0
             * surf=N] in the frame stats) had no way to show WHY. Guitar Hero
             * III does that: every bind lands on a surface and not one real
             * texture is ever created, so the screen stays black. */
            static int alias_dbg = -1;
            if (alias_dbg < 0) alias_dbg = getenv("LD_ALIAS_DBG") != NULL;
            if (alias_dbg) {
                static u32 n_hit = 0;
                if (n_hit++ < 24)
                    fprintf(stderr, "[alias-hit] tex %u:0x%08X fmt=0x%02X %ux%u "
                            "-> surface[%d] %u:0x%08X %ux%u" "\n",
                            t.location, t.offset, t.format, t.width, t.height,
                            sampled, g.surfaces[sampled].location,
                            g.surfaces[sampled].offset,
                            g.surfaces[sampled].w, g.surfaces[sampled].h);
            }
            slots[u] = SRV_SURFACE_BASE + sampled;
            /* Inspect the actual GPU source of a selected draw, rather than
             * stale guest VRAM at the same address. Inert without a key. */
            { static u64 inspect_key = UINT64_MAX;
              static u32 captures[SRV_TABLE_SIZE];
              if (inspect_key == UINT64_MAX) {
                  const char* e = getenv("LD_TRACE_TEXTURES");
                  inspect_key = e ? _strtoui64(e, NULL, 16) : 0;
              }
              if (inspect_key && captures[u] < 3 &&
                  inspect_key == live_legacy_pso_key()) {
                  const char* gate_path = getenv("LD_TRACE_SURFACE_GATE");
                  struct stat gate_stat;
                  const char* dir = getenv("LD_HLSL_DUMP");
                  if (dir && (!gate_path || stat(gate_path, &gate_stat) == 0)) {
                      char path[MAX_PATH * 2];
                      snprintf(path, sizeof(path), "%s/texture_%u_%u_%08X.ppm",
                               dir, u, ++captures[u], g.surfaces[sampled].offset);
                      fprintf(stderr, "[texture-trace] frame=%u unit=%u declared=%ux%u "
                              "surface=%d actual=%ux%u generation=%llu\n", g_ld_frames,
                              u, t.width, t.height, sampled, g.surfaces[sampled].w,
                              g.surfaces[sampled].h,
                              (unsigned long long)g.surfaces[sampled].last_draw_generation);
                      ld_dump_surface_ppm(path, &g.surfaces[sampled]);
                  }
              }
            }
            g_ld_bind_surf++;
            int seen = 0;
            for (u32 k = 0; k < n_surf_used; k++) if (surf_used[k] == (u32)sampled) seen = 1;
            if (!seen && n_surf_used < SRV_TABLE_SIZE) surf_used[n_surf_used++] = (u32)sampled;
        } else {
            int sampled_depth = -1;
            const u32 texture_base_fmt =
                t.format & TEX_FMT_BASE_MASK & ~(u32)TEX_FMT_UNNORM;
            /* Mirror the replay-proven depth-RT contract: address and format
             * must match, and the pass must have executed a depth-writing draw.
             * Clear-only zetas intentionally fall through to guest VRAM. */
            if (texture_base_fmt == TEX_FMT_DEPTH24_D8 ||
                texture_base_fmt == TEX_FMT_DEPTH24_D8_FLOAT ||
                texture_base_fmt == TEX_FMT_DEPTH16 ||
                texture_base_fmt == TEX_FMT_DEPTH16_FLOAT)
                for (u32 i = 0; i < g.n_zdepths; i++)
                    if (g.zdepths[i].location == t.location &&
                        g.zdepths[i].offset == t.offset &&
                        current_zslot != 1 + i) {
                        int snapshot_ok;
                        if (slow_draw && slow_draw->active) {
                            const u64 resource_begin = ld_slow_resource_begin(slow_draw);
                            snapshot_ok = zdepth_snapshot(1 + i);
                            ld_slow_resource_finish(slow_draw, LD_SLOW_RESOURCE_DEPTH,
                                resource_begin, g.zdepths[i].location,
                                g.zdepths[i].offset, 0, g.zdepths[i].snapshot_w,
                                g.zdepths[i].snapshot_h, 1 + i);
                        } else {
                            snapshot_ok = zdepth_snapshot(1 + i);
                        }
                        if (snapshot_ok)
                            sampled_depth = (int)i;
                        else {
                            g_ld_zdepth_srv_reject_no_write++;
                            if (!g.zdepths[i].reject_logged &&
                                rsx_live_draw_a010_probe_active()) {
                                g.zdepths[i].reject_logged = 1;
                                fprintf(stderr,
                                    "[zetatrack] a010 reject #%u %u:0x%X "
                                    "draws=%llu dtest=%llu dwrite=%llu "
                                    "both=%llu snapshot=%d\n",
                                    i, g.zdepths[i].location,
                                    g.zdepths[i].offset,
                                    (unsigned long long)g.zdepths[i].draws,
                                    (unsigned long long)
                                        g.zdepths[i].depth_test_draws,
                                    (unsigned long long)
                                        g.zdepths[i].depth_write_draws,
                                    (unsigned long long)
                                        g.zdepths[i].depth_both_draws,
                                    g.zdepths[i].snapshot_valid);
                            }
                        }
                        break;
                    }
            if (sampled_depth >= 0) {
                /* Bounded diagnostics for camera-dependent shadow errors:
                 * retain the guest's raw compare/address/filter state and the
                 * logical snapshot dimensions actually exposed to the shader. */
                {
                    static int trace=-1;
                    static u32 seen[64][14], count;
                    if (trace<0) trace=getenv("RSX_DEPTH_TRACE")!=NULL;
                    if (trace && count<64u) {
                        const zdepth_t* z=&g.zdepths[sampled_depth];
                        const u32 state[14]={u,t.location,t.offset,t.format,t.width,t.height,
                            t.wrap,t.filter,t.remap,t.control0,z->snapshot_w,z->snapshot_h,
                            (u32)g_ld_current_pso.key,(u32)(g_ld_current_pso.key>>32)};
                        u32 index;
                        for (index=0;index<count;++index)
                            if (!memcmp(state,seen[index],sizeof(state))) break;
                        if (index==count) {
                            memcpy(seen[count++],state,sizeof(state));
                            fprintf(stderr,"[depth-sample] frame=%u unit=%u loc=%u off=%08X "
                                "fmt=%X declared=%ux%u snapshot=%ux%u wrap=%08X filter=%08X "
                                "remap=%08X control0=%08X\n",g_ld_frames,u,t.location,t.offset,
                                t.format,t.width,t.height,z->snapshot_w,z->snapshot_h,
                                t.wrap,t.filter,t.remap,t.control0);
                            if (g_ld_current_pso.valid) {
                                const ld_pso_metadata* p=&g_ld_current_pso;
                                const u8* bytes=guest_ptr(p->fp_location,p->fp_offset,p->fp_size);
                                char path[80];
                                snprintf(path,sizeof(path),"depth_shader_%016llX.bin",
                                    (unsigned long long)p->key);
                                FILE* file=bytes ? fopen(path,"wb") : NULL;
                                if (file) { fwrite(bytes,1,p->fp_size,file); fclose(file); }
                            }
                        }
                    }
                }
                slots[u] = SRV_ZDEPTH_BASE + sampled_depth;
                g_ld_zdepth_srv_binds++;
                int seen = 0;
                for (u32 k = 0; k < n_zdepth_used; k++)
                    if (zdepth_used[k] == (u32)sampled_depth) seen = 1;
                if (!seen && n_zdepth_used < SRV_TABLE_SIZE)
                    zdepth_used[n_zdepth_used++] = (u32)sampled_depth;
            } else {
                int packed_depth = -1;
                if (texture_base_fmt == RSX_TEX_FMT_A8R8G8B8 && (t.format & TEX_FMT_LINEAR))
                    for (u32 i = 0; i < g.n_zdepths; ++i)
                        if (g.zdepths[i].location == t.location &&
                            g.zdepths[i].offset == t.offset && g.zdepths[i].pitch == t.pitch &&
                            current_zslot != 1 + i &&
                            zdepth_pack(i, t.width, t.height)) { packed_depth = (int)i; break; }
                if (packed_depth >= 0) {
                    slots[u] = SRV_PACKED_DEPTH_BASE + packed_depth;
                } else if (slow_draw && slow_draw->active) {
                    const u64 resource_begin = ld_slow_resource_begin(slow_draw);
                    ld_slow_texture_detail texture_detail;
                    memset(&texture_detail, 0, sizeof(texture_detail));
                    slots[u] = texture_srv_slot_scoped(&t, slow_draw, &texture_detail);
                    ld_slow_texture_resource_finish(slow_draw, resource_begin,
                        &t, u, &texture_detail);
                } else {
                    slots[u] = texture_srv_slot(&t);
                }
                if (slots[u] == SRV_WHITE) g_ld_bind_white++; else g_ld_bind_real++;
            }
        }
    }

    const u32 vtex_mask = vertex_texture_mask();
    if (slow_draw && slow_draw->active) {
        slow_draw->event.target = target;
        slow_draw->event.texture_mask = texture_mask;
        slow_draw->event.vertex_texture_mask = vtex_mask;
    }
    /* Diagnostic unit mask: isolate texture-dependent fragment calculations. */
    { static u32 white_units = ~0u;
      static u32 white_surface, white_attributes;
      if (white_units == ~0u) { const char* e = getenv("LD_WHITE_UNITS");
          white_units = e ? (u32)strtoul(e, NULL, 16) & 0xFFFFu : 0;
          e = getenv("LD_WHITE_SURFACE"); white_surface = e ? (u32)strtoul(e, NULL, 16) : 0;
          e = getenv("LD_WHITE_ATTRIBUTES"); white_attributes = e ? (u32)strtoul(e, NULL, 16) & 0xFFFFu : 0; }
      for (u32 u = 0; u < SRV_TABLE_SIZE; ++u)
          if ((white_units & (1u << u)) &&
              (!white_attributes || (used_layout.mask & white_attributes) == white_attributes) &&
              (!white_surface || g.surfaces[target].offset == white_surface)) slots[u] = SRV_WHITE;
    }
    u32 vtex_slots[SRV_TABLE_SIZE];
    for (u32 u = 0; u < SRV_TABLE_SIZE; u++)
        vtex_slots[u] = SRV_WHITE;
    /* Resolve and upload every vertex texture before recording this draw's
     * graphics state.  Cache refresh can retire a texture and flush the open
     * command list; doing that after SetPipelineState/root bindings silently
     * loses those bindings on the replacement list. */
    for (u32 u = 0; u < RSX_DSP_NUM_VERTEX_TEXTURES; u++) {
        if (!g.ready) return;
        if (!((vtex_mask >> u) & 1u)) continue;
        rsx_dsp_vertex_texture vt;
        rsx_dsp_get_vertex_texture(&g.rsx, u, &vt);
        if (slow_draw && slow_draw->active) {
            const u64 resource_begin = ld_slow_resource_begin(slow_draw);
            vtex_slots[u] = vertex_texture_srv_slot(&vt);
            ld_slow_resource_finish(slow_draw, LD_SLOW_RESOURCE_VERTEX_TEXTURE,
                resource_begin, vt.location, vt.offset, vt.format,
                vt.width, vt.height, u);
        } else {
            vtex_slots[u] = vertex_texture_srv_slot(&vt);
        }
        if (vtex_slots[u] != SRV_WHITE)
            g_ld_vtex_binds++;
        else
            g_ld_vtex_unsupported++;
    }
    if (!g.ready) return;
    const u32 required_srv_tables = 1u + (vtex_mask != 0);
    const int srv_full = g.srv_ring_used + required_srv_tables > SRV_RING_TABLES;
    const int sampler_full = sampler_table_needs_flush(smp_slots);
    if (srv_full) ++g_ld_sampler_pages.srv_exhaustions;
    if (sampler_full) ++g_ld_sampler_pages.sampler_exhaustions;
    if (srv_full || (sampler_full && !ld_sampler_pages_advance())) {
        /* Every descriptor referenced by the old command list is consumed
         * before recycling its shader-visible heap entries. Texture upload
         * commands recorded while resolving slots are also completed here;
         * no render-state command for this draw has been recorded yet. */
        if (!srv_full) ++g_ld_sampler_pages.budget_flushes;
        ld_flush(srv_full ? LD_FLUSH_DESCRIPTOR_RING : LD_FLUSH_SAMPLER_PAGE_BUDGET);
        if (!g.ready) return;
        g.srv_ring_used = 0;
        g.smp_ring_used = 0;
    }

    ld_slow_draw_advance(slow_draw, LD_SLOW_DRAW_COMMAND_RECORDING);
    D3D12_RESOURCE_BARRIER bar = {0};
    bar.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    bar.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    for (u32 k = 0; k < n_surf_used; k++) {
        bar.Transition.pResource = g.surfaces[surf_used[k]].tex;
        bar.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        bar.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &bar);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(LD_SWAP_BUFFERS + target);
    D3D12_CPU_DESCRIPTOR_HANDLE dsv; int have_dsv = 0;
    if (g.depth) {
        dsv = dsv_handle(current_zslot);
        have_dsv = 1;
        if (current_zslot) {
            zdepth_t* z = &g.zdepths[current_zslot - 1];
            if (!z->cleared) {
                g.list->lpVtbl->ClearDepthStencilView(
                    g.list, dsv,
                    D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL,
                    1.0f, 0, 0, NULL);
                z->cleared = 1;
                z->had_write = 0;
                g_ld_stats.implicit_depth_clears++;
            }
        } else if (!g.depth_cleared) {
            g.list->lpVtbl->ClearDepthStencilView(g.list, dsv,
                D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0f, 0, 0, NULL);
            g.depth_cleared = 1;
            g_ld_stats.implicit_depth_clears++;
        }
    }
    {
        D3D12_CPU_DESCRIPTOR_HANDLE rtvs[4];
        rtvs[0] = rtv;
        for (u32 r = 1; r < n_mrt; r++)
            rtvs[r] = rtv_handle(LD_SWAP_BUFFERS + mrt[r]);
        g.list->lpVtbl->OMSetRenderTargets(g.list, n_mrt, rtvs, FALSE,
                                           have_dsv ? &dsv : NULL);
    }
    ID3D12DescriptorHeap* heaps[] = {g.srv_heap, g.smp_heap};
    g.list->lpVtbl->SetDescriptorHeaps(g.list, 2, heaps);
    const D3D12_GPU_DESCRIPTOR_HANDLE table = srv_table(slots);
    const D3D12_GPU_DESCRIPTOR_HANDLE stbl = sampler_table(smp_slots);
    D3D12_GPU_DESCRIPTOR_HANDLE vtex_table = {0};
    if (vtex_mask)
        vtex_table = srv_table(vtex_slots);
    u64 descriptor_signature =
        ld_key_hash(slots, sizeof(slots), 1469598103934665603ull);
    descriptor_signature =
        ld_key_hash(smp_slots, sizeof(smp_slots), descriptor_signature);
    if (vtex_mask)
        descriptor_signature =
            ld_key_hash(vtex_slots, sizeof(vtex_slots), descriptor_signature);

    const float W = sf.clip_w ? (float)sf.clip_w : (float)g.width;
    const float H = sf.clip_h ? (float)sf.clip_h : (float)g.height;
    float xf[8] = {1, 1, 1, 0, 0, 0, 0, 0};
    if (vp.scale[0] != 0.0f || vp.translate[0] != 0.0f) {
        xf[0] = vp.scale[0] / (W * 0.5f);
        xf[1] = -(vp.scale[1] / (H * 0.5f));
        xf[2] = vp.scale[2];
        xf[4] = (vp.translate[0] - W * 0.5f) / (W * 0.5f);
        xf[5] = -((vp.translate[1] - H * 0.5f) / (H * 0.5f));
        xf[6] = vp.translate[2];
        LONG near_bits = g_ld_near_layer_scale; float near_scale;
        memcpy(&near_scale, &near_bits, sizeof near_scale);
        rsx_near_layer_apply(xf, vp.scale[2], vp.translate[2], near_scale);
    }
    u8* cbdst = g.cb_mapped + g.cb_used;
    memcpy(cbdst, g.rsx.constants, RSX_DSP_NUM_CONSTANTS * 16);
    memcpy(cbdst + 512 * 16, xf, sizeof(xf));

    g.list->lpVtbl->SetPipelineState(g.list, pso);
    if (g_ld_bias_list) {
        float factor=0, units=0;
        if (rsx_dsp_reg(&g.rsx,0x0A68)&1) {
            u32 bits=rsx_dsp_reg(&g.rsx,0x0A78); memcpy(&factor,&bits,4);
            bits=rsx_dsp_reg(&g.rsx,0x0A7C); memcpy(&units,&bits,4);
        }
        g_ld_bias_list->lpVtbl->RSSetDepthBias(g_ld_bias_list,
            isfinite(units)?units:0,0,isfinite(factor)?factor:0);
    }
    g.list->lpVtbl->SetGraphicsRootSignature(g.list, g.rootsig_x);
    if (g_ld_pull_active)
        g.list->lpVtbl->SetGraphicsRootShaderResourceView(g.list,5,
            g.vb->lpVtbl->GetGPUVirtualAddress(g.vb)+g.vb_used);
    g.list->lpVtbl->SetGraphicsRootConstantBufferView(
        g.list, 0, g.cb->lpVtbl->GetGPUVirtualAddress(g.cb) + g.cb_used);
    if (ld_fp_constants_buffered())
        g.list->lpVtbl->SetGraphicsRootConstantBufferView(
            g.list, 4,
            g.ps_cb->lpVtbl->GetGPUVirtualAddress(g.ps_cb) +
                ps_cb_offset);
    g.list->lpVtbl->SetGraphicsRootDescriptorTable(g.list, 1, table);
    g.list->lpVtbl->SetGraphicsRootDescriptorTable(g.list, 2, stbl);
    if (vtex_mask)
        g.list->lpVtbl->SetGraphicsRootDescriptorTable(
            g.list, 3, vtex_table);
    g.cb_used += CB_BLOCK_ALIGNED;

    D3D12_VIEWPORT dvp = {0, 0, (float)g.surfaces[target].w, (float)g.surfaces[target].h, 0.0f, 1.0f};
    D3D12_RECT sc = {
        0, 0,
        (LONG)(g.surfaces[target].guest_w ? g.surfaces[target].guest_w : g.width),
        (LONG)(g.surfaces[target].guest_h ? g.surfaces[target].guest_h : g.height)
    };
    /* Guest scissor, intersected with the surface rect. The nv40 reset value
     * is a full-window 4096x4096; never-written regs read 0 here, so an
     * unwritten scissor means "no scissor". A WRITTEN zero width or height is
     * a real, empty scissor and must clip everything: GH3's gameplay venue
     * sits under a ViewportElement whose clip window is off-screen (scissor
     * x=1039 w=0), and drawing it full-screen painted its never-rendered
     * texture over the whole scene. */
    {
        const u32 sh = rsx_dsp_reg(&g.rsx, M_SCISSOR_HORIZONTAL);
        const u32 sv = rsx_dsp_reg(&g.rsx, M_SCISSOR_VERTICAL);
        const LONG sx = (LONG)(sh & 0xFFFFu), sw = (LONG)(sh >> 16);
        const LONG sy = (LONG)(sv & 0xFFFFu), svh = (LONG)(sv >> 16);
        const int written = g.rsx.seen[M_SCISSOR_HORIZONTAL >> 2] != 0 ||
                            g.rsx.seen[M_SCISSOR_VERTICAL >> 2] != 0;
        if (written) {
            if (sx > sc.left)            sc.left   = sx;
            if (sy > sc.top)             sc.top    = sy;
            if (sx + sw  < sc.right)     sc.right  = sx + sw;
            if (sy + svh < sc.bottom)    sc.bottom = sy + svh;
            if (sc.right  < sc.left)     sc.right  = sc.left;
            if (sc.bottom < sc.top)      sc.bottom = sc.top;
        }
    }
    sc.left = rsx_render_edge(sc.left, (u32)W, (u32)dvp.Width);
    sc.right = rsx_render_edge(sc.right, (u32)W, (u32)dvp.Width);
    sc.top = rsx_render_edge(sc.top, (u32)H, (u32)dvp.Height);
    sc.bottom = rsx_render_edge(sc.bottom, (u32)H, (u32)dvp.Height);
    g.list->lpVtbl->RSSetViewports(g.list, 1, &dvp);
    g.list->lpVtbl->RSSetScissorRects(g.list, 1, &sc);
    /* Dynamic stencil reference (kept out of the PSO key on purpose). */
    g.list->lpVtbl->OMSetStencilRef(
        g.list, rsx_dsp_reg(&g.rsx, M_STENCIL_FUNC_REF) & 0xFFu);

    D3D12_VERTEX_BUFFER_VIEW vbv;
    vbv.BufferLocation = g.vb->lpVtbl->GetGPUVirtualAddress(g.vb) + g.vb_used;
    vbv.StrideInBytes = vertex_stride;
    vbv.SizeInBytes = (u32)draw_vb_bytes;
    if (vertex_stride)
        g.list->lpVtbl->IASetVertexBuffers(g.list, 0, 1, &vbv);
    g.list->lpVtbl->IASetPrimitiveTopology(g.list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    {
        const u64 serial = ++g_ld_recent_draw_total;
        ld_recent_draw* draw =
            &g_ld_recent_draws[(serial - 1u) & (LD_RECENT_DRAW_CAP - 1u)];
        memset(draw, 0, sizeof(*draw));
        draw->serial = serial;
        draw->frame = g_ld_frames;
        draw->pso_key = g_ld_current_pso.key;
        draw->descriptor_signature = descriptor_signature;
        draw->vp_start = g_ld_current_pso.vp_start;
        draw->vp_instrs = g_ld_current_pso.vp_instrs;
        draw->fp_location = g_ld_current_pso.fp_location;
        draw->fp_offset = g_ld_current_pso.fp_offset;
        draw->fp_size = g_ld_current_pso.fp_size;
        draw->fp_control = g_ld_current_pso.fp_control;
        draw->cube_mask = g_ld_current_pso.cube_mask;
        draw->vtex_mask = g_ld_current_pso.vtex_mask;
        draw->txl_mask = g_ld_current_pso.txl_mask;
        draw->texture_mask = texture_mask;
        draw->primitive = prim;
        draw->vertices = n_tri;
        draw->target = target;
        draw->zslot = current_zslot;
        draw->clip_x = sf.clip_x;
        draw->clip_y = sf.clip_y;
        draw->clip_w = sf.clip_w;
        draw->clip_h = sf.clip_h;
        draw->srv_ring_used = g.srv_ring_used;
        draw->sampler_ring_used = g.smp_ring_used;
        draw->cb_used = g.cb_used;
        draw->vb_used = g.vb_used;
    }
    if (indexed) {
        D3D12_INDEX_BUFFER_VIEW ibv;
        ibv.BufferLocation =
            g.ib->lpVtbl->GetGPUVirtualAddress(g.ib) + g.ib_used;
        ibv.SizeInBytes = (u32)draw_ib_bytes;
        ibv.Format = DXGI_FORMAT_R32_UINT;
        g.list->lpVtbl->IASetIndexBuffer(g.list, &ibv);
        g.list->lpVtbl->DrawIndexedInstanced(
            g.list, n_tri, 1, 0, 0, 0);
    } else {
        g.list->lpVtbl->DrawInstanced(g.list, n_tri, 1, 0, 0);
    }
    ld_surface_note_write(target, LD_SURFACE_WRITE_DRAW);
    for (u32 r = 1; r < n_mrt; r++)
        ld_surface_note_write(mrt[r], LD_SURFACE_WRITE_DRAW);
    if (current_zslot) {
        render_state_t depth_state;
        decode_render_state(&depth_state);
        zdepth_t* z = &g.zdepths[current_zslot - 1];
        z->draws++;
        if (depth_state.depth_test) z->depth_test_draws++;
        if (depth_state.depth_write) z->depth_write_draws++;
        if (depth_state.depth_write || depth_state.stencil_enable) ++z->generation;
        if (depth_state.depth_test && depth_state.depth_write)
            z->depth_both_draws++;
        /* A write-enable bit alone does not prove that this draw produced a
         * usable depth map.  With depth testing disabled RSX does not execute
         * the depth pass represented by this tracked zeta. */
        if (depth_state.depth_test && depth_state.depth_write)
            z->had_write = 1;
    }
    g_ld_stats.groups_executed++;
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.input_vertices += dc.n_source_refs;
    g_ld_profile.total.expanded_vertices += n_tri;
    g_ld_profile.total.legacy_vertex_upload_bytes +=
        (u64)(prim == PRIM_TRIANGLES ? n_tri : dc.n_source_refs) *
        VERT_STRIDE;
    g_ld_profile.total.vertex_upload_bytes += draw_vb_bytes;
#endif

    for (u32 k = 0; k < n_surf_used; k++) {
        bar.Transition.pResource = g.surfaces[surf_used[k]].tex;
        bar.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        bar.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &bar);
    }
    /* A guest-side failure can occur before the next flip even though useful
     * orphanage draws have already reached internal world targets.  Preserve
     * a few progressively later surface snapshots directly from the draw
     * stream so presentation is not a prerequisite for visual diagnosis. */
    if (LD_DIAG_ENABLED("RSX_A010_EAGER_DUMP") &&
        InterlockedCompareExchange(&g_ld_a010_world_ready, 0, 0) != 0) {
        static u64 eager_origin = 0;
        static u32 eager_sample = 0;
        if (!eager_origin)
            eager_origin = g_ld_stats.groups_executed;
        if (eager_sample < 4u &&
            g_ld_stats.groups_executed >=
                eager_origin + (u64)eager_sample * 32u) {
            CreateDirectoryA("scratch\\a010_probe", NULL);
            for (u32 i = 0; i < g.n_surfaces; i++) {
                const u32 off = g.surfaces[i].offset;
                if (off != 0x00E40000u && off != 0x01800000u &&
                    off != 0x02D10000u && off != 0x02710000u &&
                    off != 0x01440000u)
                    continue;
                char path[256];
                snprintf(path, sizeof(path),
                         "scratch\\a010_probe\\eager_%03u_group_%08llu_"
                         "surface_%02u_off_%08X.ppm",
                         eager_sample,
                         (unsigned long long)g_ld_stats.groups_executed,
                         i, off);
                ld_dump_surface_ppm(path, &g.surfaces[i]);
            }
            fprintf(stderr,
                    "[a010-eager-dump] sample=%u groups=%llu surfaces=%u\n",
                    eager_sample,
                    (unsigned long long)g_ld_stats.groups_executed,
                    g.n_surfaces);
            eager_sample++;
            fflush(stderr);
        }
    }
    g.vb_used += (u32)draw_vb_bytes;
    g.ib_used += (u32)draw_ib_bytes;
    ld_profile_note_ring_highwater();
}

static void sink_end(void* user, const rsx_dispatch* r)
{
#if defined(YZ_PERF_PROFILE)
    const LONGLONG begin = ld_profile_qpc();
    if (!g_ld_profile.first_draw_qpc) g_ld_profile.first_draw_qpc=begin;
#endif
    ld_slow_draw_scope slow_draw;
    ld_slow_draw_scope* slow_draw_ptr = NULL;
    if (g_ld_slow_draw.enabled) {
        ld_slow_draw_begin(&slow_draw);
        slow_draw_ptr = &slow_draw;
    }
    sink_end_impl(user, r, slow_draw_ptr);
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.last_draw_qpc=ld_profile_qpc();
    g_ld_profile.total.sink_end_qpc +=
        (u64)(g_ld_profile.last_draw_qpc - begin);
#endif
    if (slow_draw_ptr) ld_slow_draw_finish(slow_draw_ptr);
}

static void sink_clear(void* user, const rsx_dispatch* r, u32 mask)
{
    (void)user; (void)r;
    if (g_ld_movie_mode && !ld_movie_composite_ui_enabled()) return;
    g_ld_stats.clears++;
    const u32 target = current_surface();
    if (target == LD_INVALID_SURFACE) { g_ld_stats.clear_drop_surface++; return; }
    if (rsx_live_draw_a010_probe_active() && target < 64)
        g_ld_a010_probe_touched |= 1ull << target;
    if (ld_target_trace_enabled()) {
        static u32 last_clear_target = LD_INVALID_SURFACE;
        const int changed = target != last_clear_target;
        if (changed) {
            ld_trace_target("clear-target", target, mask);
            last_clear_target = target;
        }
        /* A broken scene can issue tens of thousands of clears. Preserve the
         * opening sequence and a periodic heartbeat without turning tracing
         * itself into a scheduler perturbation. Target changes are always
         * emitted above. */
        if (g_ld_stats.clears <= 256 || (g_ld_stats.clears & 1023) == 0) {
            const u32 z = rsx_dsp_clear_zstencil(&g.rsx);
            fprintf(stderr,
                    "[rsx-clear] frame=%u n=%llu target=%u mask=0x%02X "
                    "argb=0x%08X z24=0x%06X stencil=0x%02X\n",
                    g_ld_frames, g_ld_stats.clears, target, mask,
                    rsx_dsp_clear_color(&g.rsx), z >> 8, z & 0xFF);
        }
    }
    if (s_csv_file && s_csv_gate_open) {
        fprintf(s_csv_file, "#clear,%u,0x%X,mask=0x%02X,scissor=0x%08X/0x%08X,cmask=0x%08X,argb=0x%08X\n",
                g_ld_frames, g.surfaces[target].offset, mask,
                rsx_dsp_reg(&g.rsx, M_SCISSOR_HORIZONTAL), rsx_dsp_reg(&g.rsx, M_SCISSOR_VERTICAL),
                rsx_dsp_reg(&g.rsx, M_COLOR_MASK), rsx_dsp_clear_color(&g.rsx));
        fflush(s_csv_file);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(LD_SWAP_BUFFERS + target);
    D3D12_RECT clear_rect = rsx_clear_rect(g.surfaces[target].guest_w, g.surfaces[target].guest_h,
        rsx_dsp_reg(&g.rsx, M_SCISSOR_HORIZONTAL), rsx_dsp_reg(&g.rsx, M_SCISSOR_VERTICAL),
        g.rsx.seen[M_SCISSOR_HORIZONTAL >> 2] || g.rsx.seen[M_SCISSOR_VERTICAL >> 2]);
    const surface_t* clear_surface = &g.surfaces[target];
    clear_rect.left = rsx_render_edge(clear_rect.left, clear_surface->guest_w, clear_surface->w);
    clear_rect.right = rsx_render_edge(clear_rect.right, clear_surface->guest_w, clear_surface->w);
    clear_rect.top = rsx_render_edge(clear_rect.top, clear_surface->guest_h, clear_surface->h);
    clear_rect.bottom = rsx_render_edge(clear_rect.bottom, clear_surface->guest_h, clear_surface->h);
    if (clear_rect.left >= clear_rect.right || clear_rect.top >= clear_rect.bottom) return;
    if (mask & (RSX_CLEAR_COLOR_R | RSX_CLEAR_COLOR_G | RSX_CLEAR_COLOR_B | RSX_CLEAR_COLOR_A)) {
        const u32 c = rsx_dsp_clear_color(&g.rsx);
        float col[4] = { ((c >> 16) & 0xFF) / 255.0f, ((c >> 8) & 0xFF) / 255.0f,
                         (c & 0xFF) / 255.0f, ((c >> 24) & 0xFF) / 255.0f };
        /* LD_CLEAR_TEST=1: clear to magenta instead of the guest's colour.
         *
         * This validates the MEASUREMENT, not the renderer. LD_SURF_DUMP
         * reports nonblack=0 for every surface, and every conclusion drawn from
         * that depends on the readback actually being able to see a non-black
         * pixel. If magenta clears still read back as 0, the readback is broken
         * and those conclusions are void. Establish that X would be visible
         * before concluding X never happens. */
        { static int ct = -1;
          if (ct < 0) ct = getenv("LD_CLEAR_TEST") ? 1 : 0;
          if (ct) { col[0] = 1.0f; col[1] = 0.0f; col[2] = 1.0f; col[3] = 1.0f; } }
        HRESULT clear_hr = rsx_color_clear_record(&g.color_clear, g.dev, g.list, rtv,
            g.surfaces[target].fmt, g.surfaces[target].w, g.surfaces[target].h,
            &clear_rect, (mask >> 4) & 15u, col);
        if (SUCCEEDED(clear_hr)) ld_surface_note_write(target, LD_SURFACE_WRITE_CLEAR);
        else fprintf(stderr, "[live-clear] failed mask=%02X hr=%08lX\n", mask, (unsigned long)clear_hr);
    }
    if ((mask & (RSX_CLEAR_DEPTH | RSX_CLEAR_STENCIL)) && g.depth) {
        rsx_dsp_surface sf;
        rsx_dsp_get_surface(&g.rsx, &sf);
        const u32 zslot = zdepth_get(sf.zeta_location, sf.zeta_offset,
                                     sf.clip_w, sf.clip_h);
        D3D12_CPU_DESCRIPTOR_HANDLE dsv = dsv_handle(zslot);
        D3D12_CLEAR_FLAGS clear_flags = (D3D12_CLEAR_FLAGS)0;
        if (mask & RSX_CLEAR_DEPTH)
            clear_flags = (D3D12_CLEAR_FLAGS)(clear_flags | D3D12_CLEAR_FLAG_DEPTH);
        if (mask & RSX_CLEAR_STENCIL)
            clear_flags = (D3D12_CLEAR_FLAGS)(clear_flags | D3D12_CLEAR_FLAG_STENCIL);
        /* Z16 stores depth in the low 16 bits; Z24S8 stores it above the
         * low stencil byte. Haze's shadow atlas uses Z16 with 0x0000FFFF:
         * treating it as Z24S8 clears to near zero instead of far depth. */
        {
            const u32 zs = rsx_dsp_reg(&g.rsx, M_ZSTENCIL_CLEAR);
            const float cd = g_ld_depth_clear && sf.depth_format == 1u
                ? (float)(zs & 0xFFFFu) / 65535.0f
                : (float)(zs >> 8) / 16777215.0f;
            g.list->lpVtbl->ClearDepthStencilView(g.list, dsv,
                clear_flags, cd, (UINT8)(zs & 0xFFu), 1, &clear_rect);
        }
        if (zslot) {
            ++g.zdepths[zslot - 1].generation;
            g.zdepths[zslot - 1].cleared = 1;
            if (mask & RSX_CLEAR_DEPTH) {
                g.zdepths[zslot - 1].had_write = 0;
                /* Each guest zeta owns a distinct live resource.  A clear
                 * invalidates its older published image; do not resolve it
                 * speculatively.  The first later texture consumer resolves
                 * the newly written pass exactly once. */
                g.zdepths[zslot - 1].snapshot_valid = 0;
            }
        } else {
            if (mask & RSX_CLEAR_DEPTH)
                g.depth_cleared = 1;
        }
    }
}

static void sink_flip(void* user, const rsx_dispatch* r, u32 arg)
{
    (void)user; (void)r;
    /* Bank finished background compiles in the memory and disk caches. */
    if (g_ld_compile_pool_state > 0)
        rsx_shader_compile_pool_drain(&g_ld_compile_pool, ld_compile_pool_store, NULL);
    const u32 buffer_id = arg & 7u;
    g_ld_flip_requested++;
    g_ld_last_requested_buffer = buffer_id;
    if (g_ld_movie_mode) {
        if (ld_movie_composite_ui_enabled()) ld_movie_capture_overlay();
        g_ld_flip_consumed++;
        g_ld_last_consumed_buffer = buffer_id;
        return;
    }
    rsx_live_draw_present(buffer_id);
    g_ld_flip_consumed++;
    g_ld_last_consumed_buffer = buffer_id;
}

/* ---------------------------------------------------------------------------
 * device / resource setup
 * -----------------------------------------------------------------------*/
static int make_root_signature(void)
{
    D3D12_DESCRIPTOR_RANGE xrange = {0};
    xrange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    xrange.NumDescriptors = SRV_TABLE_SIZE;
    D3D12_DESCRIPTOR_RANGE srange = {0};
    srange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
    srange.NumDescriptors = SMP_TABLE_SIZE;
    D3D12_DESCRIPTOR_RANGE vrange = {0};
    vrange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    vrange.NumDescriptors = RSX_DSP_NUM_VERTEX_TEXTURES;
    vrange.BaseShaderRegister = 16;
    D3D12_ROOT_PARAMETER xp[6] = {0};
    xp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    xp[0].Descriptor.ShaderRegister = 0;
    xp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    xp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    xp[1].DescriptorTable.NumDescriptorRanges = 1;
    xp[1].DescriptorTable.pDescriptorRanges = &xrange;
    xp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    xp[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    xp[2].DescriptorTable.NumDescriptorRanges = 1;
    xp[2].DescriptorTable.pDescriptorRanges = &srange;
    xp[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    xp[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    xp[3].DescriptorTable.NumDescriptorRanges = 1;
    xp[3].DescriptorTable.pDescriptorRanges = &vrange;
    xp[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    xp[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    xp[4].Descriptor.ShaderRegister = 1;
    xp[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    xp[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    xp[5].Descriptor.ShaderRegister = 20;
    xp[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    D3D12_STATIC_SAMPLER_DESC vsmp[RSX_DSP_NUM_VERTEX_TEXTURES] = {0};
    for (u32 i = 0; i < RSX_DSP_NUM_VERTEX_TEXTURES; i++) {
        vsmp[i].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
        vsmp[i].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        vsmp[i].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        vsmp[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        vsmp[i].MaxLOD = D3D12_FLOAT32_MAX;
        vsmp[i].ShaderRegister = i;
        vsmp[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    }
    D3D12_ROOT_SIGNATURE_DESC rsd = {0};
    rsd.NumParameters = 6; rsd.pParameters = xp;
    rsd.NumStaticSamplers = RSX_DSP_NUM_VERTEX_TEXTURES;
    rsd.pStaticSamplers = vsmp;
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ID3DBlob* sig = NULL; ID3DBlob* err = NULL;
    if (FAILED(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err))) {
        if (err) err->lpVtbl->Release(err); return -1;
    }
    HRESULT hr = g.dev->lpVtbl->CreateRootSignature(g.dev, 0, sig->lpVtbl->GetBufferPointer(sig),
                                                    sig->lpVtbl->GetBufferSize(sig),
                                                    &IID_ID3D12RootSignature, (void**)&g.rootsig_x);
    if (SUCCEEDED(hr))
        ld_pipeline_recipes_initialize(sig->lpVtbl->GetBufferPointer(sig),
                                       sig->lpVtbl->GetBufferSize(sig));
    sig->lpVtbl->Release(sig);
    return SUCCEEDED(hr) ? 0 : -1;
}

static int make_depth_copy_pipeline(int packed)
{
    static const char scalar_source[] =
        "Texture2D<float> depth_source : register(t0);\n"
        "RWTexture2D<float> depth_destination : register(u0);\n"
        "[numthreads(8, 8, 1)]\n"
        "void main(uint3 id : SV_DispatchThreadID) {\n"
        "    uint width, height;\n"
        "    depth_destination.GetDimensions(width, height);\n"
        "    if (id.x < width && id.y < height)\n"
        "        depth_destination[id.xy] = "
        "depth_source.Load(int3(id.xy, 0));\n"
        "}\n";
    static const char packed_source[] =
        "Texture2D<float> depths : register(t0);\n"
        "Texture2D<uint2> stencils : register(t1);\n"
        "RWTexture2D<float4> destination : register(u0);\n"
        "cbuffer Mapping : register(b0) { float2 source_scale; };\n"
        "[numthreads(8,8,1)] void main(uint3 id:SV_DispatchThreadID) {\n"
        " uint w,h,sw,sh; destination.GetDimensions(w,h); depths.GetDimensions(sw,sh);\n"
        " if (id.x>=w || id.y>=h) return;\n"
        " uint2 p=uint2((float2(id.xy)+0.5)*source_scale);\n"
        " float d=1; uint s=0;\n"
        " if (p.x<sw && p.y<sh) { d=depths.Load(int3(p,0)); s=stencils.Load(int3(p,0)).y; }\n"
        " uint z=(uint)round(saturate(d)*16777215.0);\n"
        " destination[id.xy]=float4((z>>8)&255,z&255,s&255,(z>>16)&255)/255.0;\n"
        "}\n";
    const char* source = packed ? packed_source : scalar_source;
    ID3DBlob* shader = NULL;
    ID3DBlob* errors = NULL;
    HRESULT hr = D3DCompile(
        source, strlen(source), "depth_snapshot_compute", NULL, NULL,
        "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
        &shader, &errors);
    if (FAILED(hr)) {
        fprintf(stderr,
                "[zetatrack] depth snapshot shader compile failed "
                "hr=0x%08lX: %s\n",
                (unsigned long)hr,
                errors ? (const char*)errors->lpVtbl->GetBufferPointer(errors)
                       : "<no diagnostics>");
        if (errors) errors->lpVtbl->Release(errors);
        return -1;
    }
    if (errors) errors->lpVtbl->Release(errors);

    D3D12_DESCRIPTOR_RANGE ranges[2] = {0};
    ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    ranges[0].NumDescriptors = packed ? 2 : 1;
    ranges[0].BaseShaderRegister = 0;
    ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    ranges[1].NumDescriptors = 1;
    ranges[1].BaseShaderRegister = 0;
    D3D12_ROOT_PARAMETER parameters[3] = {0};
    for (u32 i = 0; i < 2; ++i) {
        parameters[i].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        parameters[i].DescriptorTable.NumDescriptorRanges = 1;
        parameters[i].DescriptorTable.pDescriptorRanges = &ranges[i];
        parameters[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    }
    D3D12_ROOT_SIGNATURE_DESC description = {0};
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[2].Constants.Num32BitValues = 2;
    parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    description.NumParameters = packed ? 3 : 2;
    description.pParameters = parameters;
    ID3DBlob* serialized = NULL;
    ID3DBlob* signature_errors = NULL;
    hr = D3D12SerializeRootSignature(
        &description, D3D_ROOT_SIGNATURE_VERSION_1,
        &serialized, &signature_errors);
    if (FAILED(hr)) {
        fprintf(stderr,
                "[zetatrack] depth snapshot root signature failed "
                "hr=0x%08lX: %s\n",
                (unsigned long)hr,
                signature_errors
                    ? (const char*)signature_errors->lpVtbl->GetBufferPointer(
                          signature_errors)
                    : "<no diagnostics>");
        if (signature_errors)
            signature_errors->lpVtbl->Release(signature_errors);
        shader->lpVtbl->Release(shader);
        return -1;
    }
    if (signature_errors)
        signature_errors->lpVtbl->Release(signature_errors);
    hr = g.dev->lpVtbl->CreateRootSignature(
        g.dev, 0, serialized->lpVtbl->GetBufferPointer(serialized),
        serialized->lpVtbl->GetBufferSize(serialized),
        &IID_ID3D12RootSignature, (void**)(packed ? &g.depth_pack_rootsig : &g.depth_snapshot_rootsig));
    serialized->lpVtbl->Release(serialized);
    if (FAILED(hr)) {
        shader->lpVtbl->Release(shader);
        return -1;
    }

    D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {0};
    pipeline.pRootSignature = packed ? g.depth_pack_rootsig : g.depth_snapshot_rootsig;
    pipeline.CS.pShaderBytecode = shader->lpVtbl->GetBufferPointer(shader);
    pipeline.CS.BytecodeLength = shader->lpVtbl->GetBufferSize(shader);
    hr = g.dev->lpVtbl->CreateComputePipelineState(
        g.dev, &pipeline, &IID_ID3D12PipelineState,
        (void**)(packed ? &g.depth_pack_pso : &g.depth_snapshot_pso));
    shader->lpVtbl->Release(shader);
    return SUCCEEDED(hr) ? 0 : -1;
}

static int make_depth_snapshot_pipeline(void)
{
    return make_depth_copy_pipeline(0) || make_depth_copy_pipeline(1) ? -1 : 0;
}

/* Render GPU (RSX_GPU): see rsx_adapter_select.h for the policy. The list
 * and the choice are kept for the title's settings page. */
static rsx_adapter_entry g_ld_gpu_list[RSX_ADAPTER_MAX];
static LUID g_ld_gpu_luid[RSX_ADAPTER_MAX];
static char g_ld_gpu_labels[RSX_ADAPTER_MAX][RSX_ADAPTER_NAME_MAX + 8];
static unsigned g_ld_gpu_count;
static int g_ld_gpu_chosen = -1, g_ld_gpu_fallback_reason, g_ld_gpu_listed;

unsigned rsx_live_draw_gpu_count(void) { return g_ld_gpu_count; }
const char* rsx_live_draw_gpu_label(unsigned i)
{ return i < g_ld_gpu_count ? g_ld_gpu_labels[i] : NULL; }
const char* rsx_live_draw_gpu_selected(void)
{ return g_ld_gpu_chosen >= 0 ? g_ld_gpu_labels[g_ld_gpu_chosen] : NULL; }
int rsx_live_draw_gpu_fallback(void) { return g_ld_gpu_fallback_reason; }

static IDXGIAdapter1* ld_gpu_by_luid(IDXGIFactory4* factory, LUID luid)
{
    IDXGIAdapter1* adapter = NULL;
    if (FAILED(factory->lpVtbl->EnumAdapterByLuid(factory, luid, &IID_IDXGIAdapter1,
                                                  (void**)&adapter))) return NULL;
    return adapter;
}

/* Lists adapters in high-performance order and returns the chosen one
 * (a reference the caller releases), or NULL to keep the default adapter. */
static IDXGIAdapter1* ld_gpu_select(IDXGIFactory4* factory)
{
    IDXGIFactory6* f6 = NULL;
    factory->lpVtbl->QueryInterface(factory, &IID_IDXGIFactory6, (void**)&f6);
    g_ld_gpu_count = 0; g_ld_gpu_chosen = -1; g_ld_gpu_fallback_reason = 0;
    memset(g_ld_gpu_list, 0, sizeof(g_ld_gpu_list));
    for (UINT i = 0; g_ld_gpu_count < RSX_ADAPTER_MAX; ++i) {
        IDXGIAdapter1* adapter = NULL;
        HRESULT hr = f6 ? f6->lpVtbl->EnumAdapterByGpuPreference(f6, i,
                              DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, &IID_IDXGIAdapter1,
                              (void**)&adapter)
                        : factory->lpVtbl->EnumAdapters1(factory, i, &adapter);
        if (hr == DXGI_ERROR_NOT_FOUND || FAILED(hr)) break;
        DXGI_ADAPTER_DESC1 desc;
        if (SUCCEEDED(adapter->lpVtbl->GetDesc1(adapter, &desc))) {
            rsx_adapter_entry* e = &g_ld_gpu_list[g_ld_gpu_count];
            if (!WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, e->name,
                                     (int)sizeof(e->name), NULL, NULL) || !e->name[0])
                snprintf(e->name, sizeof(e->name), "GPU %04X:%04X",
                         (unsigned)desc.VendorId, (unsigned)desc.DeviceId);
            e->software = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
            e->supported = SUCCEEDED(D3D12CreateDevice((IUnknown*)adapter,
                D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, NULL));
            e->power_rank = g_ld_gpu_count;
            g_ld_gpu_luid[g_ld_gpu_count++] = desc.AdapterLuid;
        }
        adapter->lpVtbl->Release(adapter);
    }
    if (f6) {
        for (UINT i = 0;; ++i) {
            IDXGIAdapter1* adapter = NULL;
            if (FAILED(f6->lpVtbl->EnumAdapterByGpuPreference(f6, i,
                    DXGI_GPU_PREFERENCE_MINIMUM_POWER, &IID_IDXGIAdapter1, (void**)&adapter)))
                break;
            DXGI_ADAPTER_DESC1 desc;
            if (SUCCEEDED(adapter->lpVtbl->GetDesc1(adapter, &desc)))
                for (unsigned j = 0; j < g_ld_gpu_count; ++j)
                    if (!memcmp(&g_ld_gpu_luid[j], &desc.AdapterLuid, sizeof(LUID)))
                        g_ld_gpu_list[j].power_rank = i;
            adapter->lpVtbl->Release(adapter);
        }
        f6->lpVtbl->Release(f6);
    }
    for (unsigned i = 0; i < g_ld_gpu_count; ++i) {
        rsx_adapter_label(g_ld_gpu_list, i, g_ld_gpu_labels[i], sizeof(g_ld_gpu_labels[i]));
        if (!g_ld_gpu_listed) fprintf(stderr, "[gpu] adapter %u: %s%s%s\n", i + 1, g_ld_gpu_labels[i],
                g_ld_gpu_list[i].software ? " (software)" : "",
                g_ld_gpu_list[i].supported ? "" : " (no D3D12 feature level 11_0)");
    }
    g_ld_gpu_listed = 1;
    const char* policy = getenv("RSX_GPU");
    const int chosen = rsx_adapter_choose(g_ld_gpu_list, g_ld_gpu_count, policy,
                                          &g_ld_gpu_fallback_reason);
    if (g_ld_gpu_fallback_reason)
        fprintf(stderr, "[gpu] \"%s\" %s; using the automatic choice\n", policy,
                g_ld_gpu_fallback_reason == RSX_ADAPTER_FALLBACK_UNSUPPORTED ?
                    "cannot run Direct3D 12 feature level 11_0" : "is not an available GPU");
    if (chosen < 0) {
        fprintf(stderr, "[gpu] no eligible hardware GPU listed; using the default adapter\n");
        return NULL;
    }
    g_ld_gpu_chosen = chosen;
    return ld_gpu_by_luid(factory, g_ld_gpu_luid[chosen]);
}

/* GPU memory. RSX_GPU_BUDGET_MB (diagnostics) replaces the budget Windows
 * reports, in MB; 0 makes the budget unavailable. */
static IDXGIAdapter3* g_ld_gpu_memory_adapter;
static unsigned g_ld_gpu_memory_tick;
static volatile LONG g_ld_gpu_over_budget;
static unsigned long long g_ld_gpu_usage, g_ld_gpu_peak, g_ld_gpu_budget;

static int ld_gpu_budget_override(unsigned long long* budget)
{
    const char* value = getenv("RSX_GPU_BUDGET_MB");
    if (!value || !*value) return 0;
    *budget = strtoull(value, NULL, 10) << 20;
    return 1;
}

int rsx_live_draw_probe_gpu(unsigned long long* budget, char* label, size_t cap)
{
    *budget = 0;
    if (label && cap) label[0] = 0;
    IDXGIFactory4* factory = NULL;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory4, (void**)&factory))) return 0;
    IDXGIAdapter1* adapter = ld_gpu_select(factory);
    int ok = 0;
    if (adapter) {
        if (label && cap && g_ld_gpu_chosen >= 0)
            snprintf(label, cap, "%s", g_ld_gpu_labels[g_ld_gpu_chosen]);
        IDXGIAdapter3* a3 = NULL;
        if (SUCCEEDED(adapter->lpVtbl->QueryInterface(adapter, &IID_IDXGIAdapter3, (void**)&a3))) {
            DXGI_QUERY_VIDEO_MEMORY_INFO info;
            if (SUCCEEDED(a3->lpVtbl->QueryVideoMemoryInfo(a3, 0,
                    DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) {
                *budget = info.Budget; ok = 1;
            }
            a3->lpVtbl->Release(a3);
        }
        adapter->lpVtbl->Release(adapter);
    }
    factory->lpVtbl->Release(factory);
    unsigned long long forced;
    if (ld_gpu_budget_override(&forced)) { *budget = forced; ok = forced != 0; }
    return ok && *budget;
}

int rsx_live_draw_gpu_memory(unsigned long long* usage, unsigned long long* peak,
                             unsigned long long* budget)
{
    if (usage) *usage = g_ld_gpu_usage;
    if (peak) *peak = g_ld_gpu_peak;
    if (budget) *budget = g_ld_gpu_budget;
    return (int)InterlockedCompareExchange(&g_ld_gpu_over_budget, 0, 0);
}

/* Every 128 presents: this process's local GPU memory against its budget.
 * Over budget, Windows moves resources out of video memory and the frame
 * rate can drop; say so once. */
static void ld_gpu_memory_check(void)
{
    if (!g_ld_gpu_memory_adapter || (g_ld_gpu_memory_tick++ & 127u)) return;
    DXGI_QUERY_VIDEO_MEMORY_INFO info;
    if (FAILED(g_ld_gpu_memory_adapter->lpVtbl->QueryVideoMemoryInfo(
            g_ld_gpu_memory_adapter, 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) return;
    unsigned long long budget = info.Budget;
    ld_gpu_budget_override(&budget);
    g_ld_gpu_usage = info.CurrentUsage;
    g_ld_gpu_budget = budget;
    if (info.CurrentUsage > g_ld_gpu_peak) g_ld_gpu_peak = info.CurrentUsage;
    if (budget && info.CurrentUsage > budget &&
        !InterlockedCompareExchange(&g_ld_gpu_over_budget, 1, 0))
        fprintf(stderr, "[gpu-memory] using %llu MB of a %llu MB budget; lower render "
                        "resolution, render scale or shadow resolution if the frame rate drops\n",
                info.CurrentUsage >> 20, budget >> 20);
}

/* One line describing the device actually created, for support reports. */
static void ld_gpu_report(IDXGIFactory4* factory, HWND hwnd)
{
    LUID luid = {0};
    g.dev->lpVtbl->GetAdapterLuid(g.dev, &luid);
    IDXGIAdapter1* adapter = ld_gpu_by_luid(factory, luid);
    if (!adapter) return;
    DXGI_ADAPTER_DESC1 desc; memset(&desc, 0, sizeof(desc));
    adapter->lpVtbl->GetDesc1(adapter, &desc);
    char name[RSX_ADAPTER_NAME_MAX];
    if (!WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, (int)sizeof(name), NULL, NULL))
        name[0] = 0;
    char driver[48] = "unknown";
    LARGE_INTEGER umd;
    if (SUCCEEDED(adapter->lpVtbl->CheckInterfaceSupport(adapter, &IID_IDXGIDevice, &umd)))
        snprintf(driver, sizeof(driver), "%u.%u.%u.%u",
                 (unsigned)HIWORD(umd.HighPart), (unsigned)LOWORD(umd.HighPart),
                 (unsigned)HIWORD(umd.LowPart), (unsigned)LOWORD(umd.LowPart));
    static const D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_12_0,
        D3D_FEATURE_LEVEL_12_1, (D3D_FEATURE_LEVEL)0xc200 };
    D3D12_FEATURE_DATA_FEATURE_LEVELS fl = {0};
    fl.NumFeatureLevels = sizeof(levels) / sizeof(levels[0]);
    fl.pFeatureLevelsRequested = levels;
    unsigned level = 0;
    if (SUCCEEDED(g.dev->lpVtbl->CheckFeatureSupport(g.dev, D3D12_FEATURE_FEATURE_LEVELS,
                                                     &fl, sizeof(fl))))
        level = (unsigned)fl.MaxSupportedFeatureLevel;
    D3D12_FEATURE_DATA_SHADER_MODEL sm = {0};
    unsigned shader_model = 0;
    for (unsigned want = 0x69; want >= 0x60; --want) {
        sm.HighestShaderModel = (D3D_SHADER_MODEL)want;
        if (SUCCEEDED(g.dev->lpVtbl->CheckFeatureSupport(g.dev, D3D12_FEATURE_SHADER_MODEL,
                                                         &sm, sizeof(sm)))) {
            shader_model = (unsigned)sm.HighestShaderModel; break;
        }
    }
    unsigned long long budget = 0;
    IDXGIAdapter3* a3 = NULL;
    if (SUCCEEDED(adapter->lpVtbl->QueryInterface(adapter, &IID_IDXGIAdapter3, (void**)&a3))) {
        DXGI_QUERY_VIDEO_MEMORY_INFO info;
        if (SUCCEEDED(a3->lpVtbl->QueryVideoMemoryInfo(a3, 0,
                DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) budget = info.Budget;
        a3->lpVtbl->Release(a3);
    }
    BOOL tearing = FALSE;
    IDXGIFactory5* f5 = NULL;
    if (SUCCEEDED(factory->lpVtbl->QueryInterface(factory, &IID_IDXGIFactory5, (void**)&f5))) {
        if (FAILED(f5->lpVtbl->CheckFeatureSupport(f5, DXGI_FEATURE_PRESENT_ALLOW_TEARING,
                                                   &tearing, sizeof(tearing)))) tearing = FALSE;
        f5->lpVtbl->Release(f5);
    }
    fprintf(stderr,
        "[gpu] using %s: vendor %04X device %04X driver %s, feature level %u_%u, "
        "shader model %u.%u, %llu MB dedicated, %llu MB shared, %llu MB budget, "
        "%s, tearing %s\n",
        name, (unsigned)desc.VendorId, (unsigned)desc.DeviceId, driver,
        level >> 12, (level >> 8) & 15, shader_model >> 4, shader_model & 15,
        (unsigned long long)desc.DedicatedVideoMemory >> 20,
        (unsigned long long)desc.SharedSystemMemory >> 20, budget >> 20,
        (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) ? "software" : "hardware",
        tearing ? "supported" : "unsupported");
    /* Rendering on one GPU and displaying on a monitor another GPU drives
     * works, but Windows copies every frame across. */
    HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    int direct = 0;
    for (UINT i = 0; !direct; ++i) {
        IDXGIOutput* output = NULL;
        if (FAILED(adapter->lpVtbl->EnumOutputs(adapter, i, &output))) break;
        DXGI_OUTPUT_DESC od;
        if (SUCCEEDED(output->lpVtbl->GetDesc(output, &od)) && od.Monitor == monitor) direct = 1;
        output->lpVtbl->Release(output);
    }
    if (g_ld_gpu_memory_adapter) g_ld_gpu_memory_adapter->lpVtbl->Release(g_ld_gpu_memory_adapter);
    g_ld_gpu_memory_adapter = NULL; g_ld_gpu_memory_tick = 0;
    g_ld_gpu_usage = g_ld_gpu_peak = g_ld_gpu_budget = 0;
    InterlockedExchange(&g_ld_gpu_over_budget, 0);
    adapter->lpVtbl->QueryInterface(adapter, &IID_IDXGIAdapter3, (void**)&g_ld_gpu_memory_adapter);
    if (direct) fprintf(stderr, "[gpu] the game's display is connected to this GPU\n");
    else fprintf(stderr, "[gpu] the game's display is connected to another GPU; "
                         "Windows copies each frame across, which adds some latency\n");
    adapter->lpVtbl->Release(adapter);
}

int rsx_live_draw_init(void* hwnd, u32 width, u32 height,
                       rsx_live_guest_ptr_fn guest_fn, void* guest_user)
{
    if (!rsx_live_draw_enabled()) return 0;
    if (g.ready) return 0;
    memset(&g_ld_sampler_pages, 0, sizeof(g_ld_sampler_pages));
    rsx_profile_buffer_destroy(&g_ld_sampler_pages_csv);
    g_ld_sampler_pages_csv_initialized = 0;
    g_ld_sampler_pages_dumped = 0;
    free(g_shader_bundle_bytes);
    g_shader_bundle_bytes = NULL;
    memset(&g_shader_bundle, 0, sizeof(g_shader_bundle));
    InterlockedExchange(&g_shader_bundle_dump_state, 0);
    InterlockedExchange64(&g_shader_bundle_hits, 0);
    InterlockedExchange64(&g_shader_bundle_misses, 0);
    InterlockedExchange64(&g_shader_bundle_fallbacks, 0);
    InterlockedExchange64(&g_shader_bundle_saved_bytes, 0);
    InterlockedExchange(&g_shader_bundle_saved_entries, 0);
    for (unsigned i=0;i<sizeof(rsx_graphics_options)/sizeof(rsx_graphics_options[0]);++i) {
        const rsx_graphics_option* o=&rsx_graphics_options[i];
        const char* value=getenv(o->environment);
        if (value && *value && !rsx_graphics_valid(o,value)) {
            fprintf(stderr,"[graphics] invalid %s='%s'; expected %s\n",o->environment,value,o->allowed);
            return -1;
        }
    }
    const char* aa=getenv("RSX_ANTI_ALIASING");
    const char* af=getenv("RSX_ANISOTROPY");
    const char* bias=getenv("RSX_MIP_LOD_BIAS");
    const char* sharp=getenv("RSX_SHARPENING");
    const char* exposure=getenv("RSX_EXPOSURE");
    const char* vsync=getenv("RSX_VSYNC");
    g_ld_aa=aa && !strcmp(aa,"fxaa");
    g_ld_anisotropy=af && *af ? (unsigned)atoi(af) : 1;
    g_ld_mip_bias=bias ? (float)atof(bias) : 0;
    g_ld_sharpening=sharp ? (float)atof(sharp) : 0;
    g_ld_exposure=exposure ? (float)atof(exposure) : 0;
    g_ld_vsync=vsync && !strcmp(vsync,"on") ? 1 : vsync && !strcmp(vsync,"off") ? 0 : -1;
    const char* aspect=getenv("RSX_ASPECT_RATIO");
    InterlockedExchange(&g_ld_aspect_stretch,aspect && !strcmp(aspect,"stretch") ? 1 : 0);
    ld_present_measure_init();
#if defined(YZ_PERF_PROFILE)
    memset(&g_ld_profile, 0, sizeof(g_ld_profile));
    memset(&g_ld_slow_draw, 0, sizeof(g_ld_slow_draw));
    {
        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        g_ld_profile.qpc_frequency = frequency.QuadPart;
        g_ld_profile.previous_present_qpc = ld_profile_qpc();
    }
#endif
    g.width = width; g.height = height;
    const char* render_option = getenv("RSX_RENDER_RESOLUTION");
    if (rsx_render_resolution_parse(&g_ld_resolution, width, height, render_option) < 0) {
        fprintf(stderr, "[render-resolution] invalid RSX_RENDER_RESOLUTION='%s'; expected WIDTHxHEIGHT (1..8192)\n", render_option ? render_option : "");
        return -1;
    }
    if (g_ld_reference_w && g_ld_reference_h) {
        g_ld_resolution.reference_w = g_ld_reference_w;
        g_ld_resolution.reference_h = g_ld_reference_h;
    }
    const char* shadow=getenv("RSX_SHADOW_RESOLUTION");
    g_ld_resolution.shadow_guest=g_ld_shadow_reference;
    if (shadow && strcmp(shadow,"follow"))
        g_ld_resolution.shadow_host=!strcmp(shadow,"native") ? g_ld_shadow_reference : (u32)atoi(shadow);
    fprintf(stderr,"[graphics] AA=%s AF=%u bias=%g shadow=%u->%u sharpen=%g exposure=%g vsync=%s\n",
        g_ld_aa ? "fxaa":"off",g_ld_anisotropy,g_ld_mip_bias,g_ld_resolution.shadow_guest,
        g_ld_resolution.shadow_host,g_ld_sharpening,g_ld_exposure,vsync ? vsync:"auto");
    fprintf(stderr, "[render-resolution] guest=%ux%u scene=%ux%u host=%ux%u custom=%d\n", width, height,
        g_ld_resolution.reference_w, g_ld_resolution.reference_h,
        g_ld_resolution.host_w, g_ld_resolution.host_h, g_ld_resolution.custom);
    g.guest_ptr = guest_fn; g.guest_user = guest_user;
    {
        const char* requested = getenv("RSX_FP_CONSTANT_MODE");
        char mode = 'B';
        if (requested && requested[0]) {
            if ((requested[0] == 'L' || requested[0] == 'l') &&
                (!requested[1] ||
                 _stricmp(requested, "literal") == 0))
                mode = 'L';
            else if ((requested[0] == 'B' || requested[0] == 'b') &&
                     (!requested[1] ||
                      _stricmp(requested, "buffered") == 0))
                mode = 'B';
            else
                fprintf(
                    stderr,
                    "[rsx-fp-constants] unknown "
                    "RSX_FP_CONSTANT_MODE='%s'; using buffered\n",
                    requested);
        }
        g.fp_constant_mode = mode;
        fprintf(
            stderr,
            "[rsx-fp-constants] mode=%s (startup-selected) "
            "d3dcompile_flags1=0x0 d3dcompile_flags2=0x0\n",
            ld_fp_constant_mode_name());
    }
    {
        const char* requested = getenv("RSX_VERTEX_MODE");
        const char* old_path = getenv("RSX_VERTEX_PATH");
        char mode = 'C';
        if (requested && requested[0] && !requested[1]) {
            mode = (char)toupper((unsigned char)requested[0]);
        } else if (!requested && old_path) {
            mode = strcmp(old_path, "compact") == 0 ? 'C' : 'L';
        }
        switch (mode) {
        case 'L':
            g.vertex_features = 0;
            break;
        case 'H':
            g.vertex_features = LD_VERTEX_HOIST_FETCH;
            break;
        case 'M':
            g.vertex_features =
                LD_VERTEX_HOIST_FETCH | LD_VERTEX_MASK_SIGNATURE;
            break;
        case 'C':
            g.vertex_features =
                LD_VERTEX_HOIST_FETCH | LD_VERTEX_MASK_SIGNATURE |
                LD_VERTEX_COMPACT_PAYLOAD;
            break;
        default:
            fprintf(stderr,
                    "[rsx-vertex] unknown RSX_VERTEX_MODE='%s'; "
                    "using C\n",
                    requested ? requested : "");
            mode = 'C';
            g.vertex_features =
                LD_VERTEX_HOIST_FETCH | LD_VERTEX_MASK_SIGNATURE |
                LD_VERTEX_COMPACT_PAYLOAD;
            break;
        }
        g.vertex_mode = mode;
#if !defined(YZ_PERF_CLEAN)
        const char* diag_dir = getenv("RSX_VERTEX_DIAG_DIR");
        if (diag_dir && diag_dir[0]) {
            strncpy(
                g.vertex_diag_dir, diag_dir,
                sizeof(g.vertex_diag_dir) - 1u);
            g.vertex_diag_dir[sizeof(g.vertex_diag_dir) - 1u] = '\0';
        }
#endif
        fprintf(stderr,
                "[rsx-vertex] mode=%s features=0x%X "
                "(startup-selected)\n",
                ld_vertex_mode_name(), g.vertex_features);
    }
    g_ld_flip_requested = 0;
    g_ld_flip_consumed = 0;
    g_ld_last_requested_buffer = UINT32_MAX;
    g_ld_last_consumed_buffer = UINT32_MAX;
    g_ld_last_present_target = UINT32_MAX;
#if !defined(YZ_PERF_CLEAN)
    g_ld_surface_generation = 0;
    g_ld_surface_resource_serial = 0;
    g_ld_guest_blit_generation = 0;
    g_ld_present_copy_generation = 0;
    g_ld_vertex_constant_ring_recycles = 0;
    g_ld_frame_vertex_constant_ring_recycles = 0;
    g_ld_fifo_get = 0;
    g_ld_fifo_put = 0;
    InterlockedExchange(&g_ld_diag_post_movie_pending, 0);
    InterlockedExchange(&g_ld_diag_post_movie_presents, 0);
#endif
    g_ld_last_dump_fingerprint = 0;
    memset(g_ld_layout_cache, 0, sizeof(g_ld_layout_cache));
    g_ld_layout_cache_count = 0;

    ld_enable_debug_layer();
    ld_enable_dred();
    IDXGIFactory4* factory = NULL;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory4, (void**)&factory))) return -1;
    IDXGIAdapter1* gpu = ld_gpu_select(factory);
    HRESULT device_hr = D3D12CreateDevice((IUnknown*)gpu, D3D_FEATURE_LEVEL_11_0,
                                          &IID_ID3D12Device, (void**)&g.dev);
    if (FAILED(device_hr) && gpu) {
        fprintf(stderr, "[gpu] device creation on the chosen GPU failed hr=0x%08lX; "
                        "using the default adapter\n", (unsigned long)device_hr);
        g_ld_gpu_chosen = -1;
        device_hr = D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_11_0,
                                      &IID_ID3D12Device, (void**)&g.dev);
    }
    if (gpu) gpu->lpVtbl->Release(gpu);
    if (FAILED(device_hr)) {
        factory->lpVtbl->Release(factory); return -1;
    }
    ld_gpu_report(factory, (HWND)hwnd);
#if defined(YZ_PERF_PROFILE)
    {
        LUID luid = {0};
        g.dev->lpVtbl->GetAdapterLuid(g.dev, &luid);
        factory->lpVtbl->EnumAdapterByLuid(
            factory, luid, &IID_IDXGIAdapter3,
            (void**)&g_ld_profile.adapter);
    }
#endif
    ld_open_info_queue();
    D3D12_COMMAND_QUEUE_DESC qd = {0};
    g.dev->lpVtbl->CreateCommandQueue(g.dev, &qd, &IID_ID3D12CommandQueue, (void**)&g.queue);
    g.dev->lpVtbl->CreateCommandAllocator(g.dev, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                          &IID_ID3D12CommandAllocator, (void**)&g.alloc);
    g.dev->lpVtbl->CreateCommandList(g.dev, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, g.alloc, NULL,
                                     &IID_ID3D12GraphicsCommandList, (void**)&g.list);
    D3D12_FEATURE_DATA_D3D12_OPTIONS16 options16 = {0};
    if (SUCCEEDED(g.dev->lpVtbl->CheckFeatureSupport(g.dev,D3D12_FEATURE_D3D12_OPTIONS16,
            &options16,sizeof(options16))) && options16.DynamicDepthBiasSupported)
        g.list->lpVtbl->QueryInterface(g.list,&IID_ID3D12GraphicsCommandList9,(void**)&g_ld_bias_list);
    fprintf(stderr,"[live-draw] polygon offset: %s\n",
        g_ld_bias_list ? "dynamic depth bias" : "pipeline depth bias");
    if (g.queue) g.queue->lpVtbl->SetName(g.queue, L"rsx-live-queue");
    if (g.list) g.list->lpVtbl->SetName(g.list, L"rsx-live-list");
    g.dev->lpVtbl->CreateFence(g.dev, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void**)&g.fence);
    g.fence_event = CreateEventA(NULL, FALSE, FALSE, NULL);

    /* swap chain bound to the runtime's HWND, sized to its client area */
    DXGI_SWAP_CHAIN_DESC1 scd = {0};
    ld_scanout_size((HWND)hwnd, &g_ld_swap_w, &g_ld_swap_h);
    scd.Width = g_ld_swap_w; scd.Height = g_ld_swap_h; scd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    scd.SampleDesc.Count = 1; scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.BufferCount = LD_SWAP_BUFFERS; scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    {
        BOOL tearing = FALSE;
        IDXGIFactory5* f5 = NULL;
        if (SUCCEEDED(factory->lpVtbl->QueryInterface(factory, &IID_IDXGIFactory5, (void**)&f5))) {
            if (FAILED(f5->lpVtbl->CheckFeatureSupport(f5, DXGI_FEATURE_PRESENT_ALLOW_TEARING,
                                                       &tearing, sizeof(tearing)))) tearing = FALSE;
            f5->lpVtbl->Release(f5);
        }
        g_ld_tearing_supported = tearing != FALSE;
        const char* policy = getenv("RSX_TEARING");
        g_ld_tearing = policy && !strcmp(policy, "on") ? 1 : policy && !strcmp(policy, "off") ? 0 : -1;
        fprintf(stderr, "[display] tearing %s, policy %s\n",
                g_ld_tearing_supported ? "supported" : "unsupported",
                g_ld_tearing == 1 ? "on" : g_ld_tearing == 0 ? "off" : "auto");
        if (g_ld_tearing == 1 && !g_ld_tearing_supported)
            fprintf(stderr, "[display] tearing was requested but this system cannot present with it; "
                            "frames wait for composition instead\n");
    }
    scd.Flags = ld_swap_chain_flags();
    IDXGISwapChain1* sc1 = NULL;
    if (FAILED(factory->lpVtbl->CreateSwapChainForHwnd(factory, (IUnknown*)g.queue,
            (HWND)hwnd, &scd, NULL, NULL, &sc1))) {
        factory->lpVtbl->Release(factory); return -1;
    }
    sc1->lpVtbl->QueryInterface(sc1, &IID_IDXGISwapChain3, (void**)&g.swap);
    sc1->lpVtbl->Release(sc1);
    factory->lpVtbl->MakeWindowAssociation(factory,(HWND)hwnd,DXGI_MWA_NO_ALT_ENTER);
    factory->lpVtbl->Release(factory);
    const char* window_mode=getenv("RSX_WINDOW_MODE");
    g_ld_fullscreen_requested=window_mode && !strcmp(window_mode,"fullscreen");
    g_ld_fullscreen_state=FALSE;
    g_ld_display_hwnd=(HWND)hwnd;
    g_ld_display_focused=GetForegroundWindow()==(HWND)hwnd;
    if (g_ld_fullscreen_requested) {
        const HRESULT fullscreen_hr=g.swap->lpVtbl->SetFullscreenState(g.swap,TRUE,NULL);
        if (SUCCEEDED(fullscreen_hr)) {
            /* Flip-model D3D12 requires ResizeBuffers after the transition.
             * No backbuffer references have been acquired yet. Scanout
             * follows the display mode; the raster keeps its own size. */
            ld_scanout_size((HWND)hwnd, &g_ld_swap_w, &g_ld_swap_h);
            const HRESULT resize_hr=g.swap->lpVtbl->ResizeBuffers(g.swap,LD_SWAP_BUFFERS,
                g_ld_swap_w,g_ld_swap_h,scd.Format,scd.Flags);
            if (FAILED(resize_hr)) {
                g.swap->lpVtbl->SetFullscreenState(g.swap,FALSE,NULL);
                fprintf(stderr,"[display] fullscreen ResizeBuffers failed hr=0x%08lX\n",(unsigned long)resize_hr);
                return -1;
            }
            g.swap->lpVtbl->GetFullscreenState(g.swap,&g_ld_fullscreen_state,NULL);
            fprintf(stderr,"[display] DXGI fullscreen active=%u\n",(unsigned)g_ld_fullscreen_state);
        } else {
            fprintf(stderr,"[display] DXGI fullscreen unavailable hr=0x%08lX; using borderless\n",(unsigned long)fullscreen_hr);
        }
    }

    /* RTV heap: [0..1] backbuffers, [2..] surface cache */
    D3D12_DESCRIPTOR_HEAP_DESC hd = {0};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.NumDescriptors = LD_SWAP_BUFFERS + MAX_SURFACES;
    g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &hd, &IID_ID3D12DescriptorHeap, (void**)&g.rtv_heap);
    g.rtv_step = g.dev->lpVtbl->GetDescriptorHandleIncrementSize(g.dev, D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    for (u32 i = 0; i < LD_SWAP_BUFFERS; i++) {
        g.swap->lpVtbl->GetBuffer(g.swap, i, &IID_ID3D12Resource, (void**)&g.backbuf[i]);
        g.dev->lpVtbl->CreateRenderTargetView(g.dev, g.backbuf[i], NULL, rtv_handle(i));
    }

    /* upload arena */
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC bd = {0};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = UPLOAD_SIZE;
    bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
    bd.Format = DXGI_FORMAT_UNKNOWN; bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
        D3D12_RESOURCE_STATE_GENERIC_READ, NULL, &IID_ID3D12Resource, (void**)&g.upload);
    D3D12_RANGE rr = {0, 0};
    if (g.upload) g.upload->lpVtbl->Map(g.upload, 0, &rr, (void**)&g.upload_mapped);

    bd.Width = VERT_BUFFER_SIZE;
    g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
        D3D12_RESOURCE_STATE_GENERIC_READ, NULL, &IID_ID3D12Resource, (void**)&g.vb);
    if (g.vb) g.vb->lpVtbl->Map(g.vb, 0, &rr, (void**)&g.vb_mapped);

    bd.Width = INDEX_BUFFER_SIZE;
    g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
        D3D12_RESOURCE_STATE_GENERIC_READ, NULL, &IID_ID3D12Resource, (void**)&g.ib);
    if (g.ib) g.ib->lpVtbl->Map(g.ib, 0, &rr, (void**)&g.ib_mapped);

    bd.Width = CB_RING_BYTES;
    g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
        D3D12_RESOURCE_STATE_GENERIC_READ, NULL, &IID_ID3D12Resource, (void**)&g.cb);
    if (g.cb) g.cb->lpVtbl->Map(g.cb, 0, &rr, (void**)&g.cb_mapped);

    if (!g.upload || !g.vb || !g.ib || !g.cb || !g.upload_mapped || !g.vb_mapped ||
        !g.ib_mapped || !g.cb_mapped) {
        fprintf(stderr, "[gpu-memory] cannot allocate the renderer's buffers; close other "
                        "programs using the GPU or choose another GPU\n");
        return -1;
    }
    bd.Width = PS_CB_RING_BYTES;
    g.dev->lpVtbl->CreateCommittedResource(
        g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
        D3D12_RESOURCE_STATE_GENERIC_READ, NULL,
        &IID_ID3D12Resource, (void**)&g.ps_cb);
    if (g.ps_cb)
        g.ps_cb->lpVtbl->Map(
            g.ps_cb, 0, &rr, (void**)&g.ps_cb_mapped);

    /* SRV heaps */
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.NumDescriptors = SRV_CPU_HEAP_SLOTS; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &hd, &IID_ID3D12DescriptorHeap, (void**)&g.srv_cpu_heap);
    hd.NumDescriptors = SRV_RING_TABLES * SRV_TABLE_SIZE;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &hd, &IID_ID3D12DescriptorHeap, (void**)&g.srv_heap);
    g.srv_step = g.dev->lpVtbl->GetDescriptorHandleIncrementSize(g.dev, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    /* sampler heaps */
    D3D12_DESCRIPTOR_HEAP_DESC shd = {0};
    shd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
    shd.NumDescriptors = SMP_CACHE_SLOTS + 1; shd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &shd, &IID_ID3D12DescriptorHeap, (void**)&g.smp_cpu_heap);
    shd.NumDescriptors = SMP_RING_TABLES * SMP_TABLE_SIZE;
    shd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    g.smp_page = g.smp_page_count = 0;
    g.smp_upload_reclaim_pending = 0;
    for (u32 page = 0; page < LD_SAMPLER_HEAP_PAGES; ++page) {
        if (FAILED(g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &shd,
                &IID_ID3D12DescriptorHeap, (void**)&g.smp_pages[page])))
            break;
        ++g.smp_page_count;
    }
    g.smp_heap = g.smp_pages[0];
    g.smp_step = g.dev->lpVtbl->GetDescriptorHandleIncrementSize(g.dev, D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
    /* Fail init (fall back to null present) rather than crash later if any
     * shader-visible/CPU descriptor heap didn't create -- e.g. an over-limit
     * sampler heap would return NULL here and fault in sampler_table. */
    if (!g.srv_cpu_heap || !g.srv_heap || !g.smp_cpu_heap || !g.smp_heap) {
        fprintf(stderr, "[live-draw] descriptor heap alloc failed "
                "(srv_cpu=%p srv=%p smp_cpu=%p smp=%p)\n",
                (void*)g.srv_cpu_heap, (void*)g.srv_heap,
                (void*)g.smp_cpu_heap, (void*)g.smp_heap);
        return -1;
    }
    {
        D3D12_SAMPLER_DESC def = {0};
        def.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        def.AddressU = def.AddressV = def.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        def.MaxLOD = D3D12_FLOAT32_MAX; def.MaxAnisotropy = 1;
        g.dev->lpVtbl->CreateSampler(g.dev, &def, smp_cpu(SMP_DEFAULT));
    }

    /* depth */
    D3D12_DESCRIPTOR_HEAP_DESC dhd = {0};
    dhd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    dhd.NumDescriptors = 1 + MAX_SURFACES;
    g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &dhd, &IID_ID3D12DescriptorHeap, (void**)&g.dsv_heap);
    g.dsv_step = g.dev->lpVtbl->GetDescriptorHandleIncrementSize(
        g.dev, D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    {
        D3D12_HEAP_PROPERTIES dhp = {0}; dhp.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC drd = {0};
        drd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        drd.Width = g_ld_resolution.host_w; drd.Height = g_ld_resolution.host_h; drd.DepthOrArraySize = 1;
        drd.MipLevels = 1; drd.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT; drd.SampleDesc.Count = 1;
        drd.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        D3D12_CLEAR_VALUE dcv = {0}; dcv.Format = drd.Format; dcv.DepthStencil.Depth = 1.0f;
        if (SUCCEEDED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &dhp, D3D12_HEAP_FLAG_NONE, &drd,
                D3D12_RESOURCE_STATE_DEPTH_WRITE, &dcv, &IID_ID3D12Resource, (void**)&g.depth))) {
            D3D12_CPU_DESCRIPTOR_HANDLE dh;
            g.dsv_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g.dsv_heap, &dh);
            g.dev->lpVtbl->CreateDepthStencilView(g.dev, g.depth, NULL, dh);
        } else {
            g.depth = NULL;
        }
    }

    if (make_root_signature() != 0 ||
        make_depth_snapshot_pipeline() != 0)
        return -1;
    if ((g_ld_aa || g_ld_sharpening || g_ld_exposure) &&
        rsx_postprocess_init(&g_ld_postprocess,g.dev,
            g_ld_resolution.host_w,g_ld_resolution.host_h)!=0) return -1;

    static const u8 white[4] = {255, 255, 255, 255};
    g.white_tex = create_texture_rgba(white, 1, 1);
    if (g.white_tex) srv_write(SRV_WHITE, g.white_tex);

    /* dispatcher + sink */
    rsx_dispatch_sink sink = {0};
    sink.user = &g;
    sink.clear = sink_clear;
    sink.begin = sink_begin;
    sink.end = sink_end;
    sink.draw_arrays = sink_draw_arrays;
    sink.inline_array = sink_inline_array;
    sink.draw_index_array = sink_draw_index;
    sink.flip = sink_flip;
    rsx_dispatch_init(&g.rsx, &sink);

    ld_slow_draw_configure();
    shader_bundle_load_initial();
    ld_pipeline_recipes_prepare();
    g.ready = 1;
    g.enabled = 1;
    return 0;
}

void rsx_live_draw_seed_registers(const u32* regs, u32 count)
{
    if (g.ready) rsx_dispatch_seed_registers(&g.rsx, regs, count);
}
void rsx_live_draw_seed_transform_program(const u32* words, u32 count)
{
    if (g.ready) rsx_dispatch_seed_transform_program(&g.rsx, words, count);
}
void rsx_live_draw_seed_transform_constants(const u32* words, u32 count)
{
    if (g.ready) rsx_dispatch_seed_transform_constants(&g.rsx, words, count);
}

void rsx_live_draw_set_display_buffer(
    u32 buffer_id, u32 location, u32 offset, u32 pitch, u32 width, u32 height)
{
    if (buffer_id >= 8) return;
    display_buffer_t* display = &g.display_buffers[buffer_id];
    display->location = location;
    display->offset = offset;
    display->pitch = pitch;
    display->width = width;
    display->height = height;
    display->valid = width && height;
    display->resolve_src = 0;
    fprintf(stderr,
            "[live-draw] display buffer %u = loc%u:0x%08X pitch=%u %ux%u\n",
            buffer_id, location, offset, pitch, width, height);
}

/* Returns 1 while this thread holds the guest-active count with no host
 * waiting and movie mode off: a method may then dispatch directly. Returns 0
 * holding nothing; the caller takes the ordinary per-method path. */
static int ld_guest_hold(void)
{
    if (t_ld_guest_held) {
        if (!g_ld_movie_mode && !g_ld_host_waiting) return 1;
        t_ld_guest_held = 0;
        InterlockedDecrement(&g_ld_guest_active);
        return 0;
    }
    if (!t_ld_fifo_drain || g_ld_movie_mode || g_ld_host_waiting) return 0;
    /* The same handshake as one method: the locked increment orders the
     * count's store before the host_waiting load. */
    InterlockedIncrement(&g_ld_guest_active);
    if (!g_ld_movie_mode && !g_ld_host_waiting) {
        t_ld_guest_held = 1;
        return 1;
    }
    InterlockedDecrement(&g_ld_guest_active);
    return 0;
}

void rsx_live_draw_fifo_begin(void) { t_ld_fifo_drain = 1; }

void rsx_live_draw_fifo_end(void)
{
    t_ld_fifo_drain = 0;
    if (t_ld_guest_held) {
        t_ld_guest_held = 0;
        InterlockedDecrement(&g_ld_guest_active);
    }
}

void rsx_live_draw_method(u32 method, u32 arg)
{
    /* Bounded ingress trace for the a010 live-vs-capture comparison.  Keep the
     * raw method (including its FIFO subchannel bits) visible: if an SPU-built
     * command list binds NV4097 on a different subchannel, feeding the raw
     * 0x2xxx-shifted method into the canonical dispatcher silently stores the
     * state in the wrong register bank. */
    static int state_trace = -1;
    static u32 state_trace_lines = 0;
    if (state_trace < 0)
        state_trace = getenv("RSX_VERTEX_STATE_TRACE") ? 1 : 0;
    if (state_trace && state_trace_lines < 512) {
        const u32 canonical = method & 0x1FFCu;
        const int vertex_texture =
            canonical >= 0x0900u && canonical < 0x0980u;
        const int vertex_format =
            canonical >= 0x1740u && canonical < 0x1780u;
        const int frequency_divider = canonical == 0x1FC0u;
        if (vertex_texture || vertex_format || frequency_divider) {
            fprintf(stderr,
                    "[rsx-vstate] frame=%u raw=0x%04X sub=%u canonical=0x%04X "
                    "arg=0x%08X\n",
                    g_ld_frames, method & 0xFFFFu, (method >> 13) & 7u,
                    canonical, arg);
            fflush(stderr);
            state_trace_lines++;
        }
    }

    const int composite = ld_movie_composite_ui_enabled();
    const int serialized = composite || g_ld_debug_layer_enabled;
    if (serialized) {
        if (ld_guest_hold()) {
            if (g.ready)
                rsx_dispatch_method(&g.rsx, method, arg);
            return;
        }
        for (;;) {
            if (g_ld_movie_mode || g_ld_host_waiting) {
                while (g_ld_host_waiting)
                    SwitchToThread();
                AcquireSRWLockExclusive(&g_ld_access_lock);
                if (!g.ready) {
                    ReleaseSRWLockExclusive(&g_ld_access_lock);
                    return;
                }
                if (g_ld_movie_mode && !composite) {
                    if (g_ld_movie_track_rsx < 0)
                        g_ld_movie_track_rsx =
                            getenv("RSX_MOVIE_TRACK") ? 1 : 0;
                    if (!g_ld_movie_track_rsx) {
                        ReleaseSRWLockExclusive(&g_ld_access_lock);
                        return;
                    }
                }
                rsx_dispatch_method(&g.rsx, method, arg);
                ReleaseSRWLockExclusive(&g_ld_access_lock);
                return;
            }
            /* InterlockedIncrement is itself a full barrier (lock-prefixed on
             * x86/x64), so the store of guest_active is ordered before the
             * host_waiting load below. A separate MemoryBarrier() added an
             * mfence to every RSX method: ~25% of Haze's deck renderer. */
            InterlockedIncrement(&g_ld_guest_active);
            if (!g_ld_movie_mode && !g_ld_host_waiting) {
                if (g.ready)
                    rsx_dispatch_method(&g.rsx, method, arg);
                InterlockedDecrement(&g_ld_guest_active);
                return;
            }
            InterlockedDecrement(&g_ld_guest_active);
        }
    }

    if (!g.ready) return;
    if (g_ld_movie_mode) {
        if (g_ld_movie_track_rsx < 0)
            g_ld_movie_track_rsx = getenv("RSX_MOVIE_TRACK") ? 1 : 0;
        if (!g_ld_movie_track_rsx) return;
    }
    rsx_dispatch_method(&g.rsx, method, arg);
}

void rsx_live_draw_vp_burst_32(const u32 words[32])
{
    /* Preserve the per-method movie/debug serialization and movie suppression
     * paths. The ordinary ready path has no side effects between consecutive
     * VP instruction words, so it can update the 32-word burst in one call. */
    if (ld_movie_composite_ui_enabled() || g_ld_debug_layer_enabled ||
        g_ld_movie_mode) {
        /* Under a held drain count no host can interleave between words. */
        if ((ld_movie_composite_ui_enabled() || g_ld_debug_layer_enabled) &&
            ld_guest_hold()) {
            if (g.ready) rsx_vp_burst_dispatch_32(&g.rsx, 0, 0x0B80u, words);
            return;
        }
        for (u32 i = 0; i < 32; ++i)
            rsx_live_draw_method(0x0B80u + i * 4u, words[i]);
        return;
    }

    if (!g.ready) return;
    rsx_vp_burst_dispatch_32(&g.rsx, 0, 0x0B80u, words);
}

void rsx_live_draw_set_movie_mode(int on)
{
    static unsigned long long suppressed_at_start = 0;
    const int composite = ld_movie_composite_ui_enabled();
    const int serialized = composite || g_ld_debug_layer_enabled;
    if (on && rsx_live_draw_a010_probe_active()) {
        fprintf(stderr,
                "[a010-probe] END movie-mode live_frame=%u elapsed_frames=%u "
                "surfaces=%u samples=%u touched=0x%016llX\n",
                g_ld_frames, g_ld_frames - g_ld_a010_probe_start_frame,
                g.n_surfaces, g_ld_a010_probe_sample,
                (unsigned long long)g_ld_a010_probe_touched);
        fflush(stderr);
        InterlockedExchange(&g_ld_a010_probe_active, 0);
    }
    if (serialized) {
        InterlockedExchange(&g_ld_host_waiting, 1);
        if (on) InterlockedExchange((volatile LONG*)&g_ld_movie_mode, 1);
        while (InterlockedCompareExchange(&g_ld_guest_active, 0, 0) != 0)
            SwitchToThread();
        AcquireSRWLockExclusive(&g_ld_access_lock);
    }
    if (on) {
        suppressed_at_start = g_ld_stats.packets_movie;
        if (composite) ld_movie_overlay_begin();
        else g_ld_movie_mode = 1;
    } else {
        if (composite) {
            g.movie_overlay_valid = 0;
            /* Do not expose a partially rendered auth/fade surface between
             * the last host movie frame and the next clean guest scene. */
            ld_flush(LD_FLUSH_MOVIE);
            if (!g.ready) goto movie_mode_done;
            const float black[4] = {0, 0, 0, 1};
            for (u32 i = 0; i < g.n_surfaces; i++) {
                g.list->lpVtbl->ClearRenderTargetView(
                    g.list, rtv_handle(LD_SWAP_BUFFERS + i), black, 0, NULL);
                ld_surface_note_write(i, LD_SURFACE_WRITE_OTHER);
            }
            if (g.n_surfaces) ld_flush(LD_FLUSH_MOVIE);
            if (!g.ready) goto movie_mode_done;
            ld_movie_reset_rings();
            InterlockedExchange((volatile LONG*)&g_ld_movie_mode, 0);
            fprintf(stderr, "[movie-ui] compositor disarmed after %llu guest overlays\n",
                    (unsigned long long)g.movie_overlay_frames);
            fflush(stderr);
        } else {
            g_ld_movie_mode = 0;
        }
        if (!composite && g_ld_movie_track_rsx > 0) {
            fprintf(stderr,
                    "[live-draw] movie handoff: tracked RSX state, suppressed %llu guest draw packets\n",
                    g_ld_stats.packets_movie - suppressed_at_start);
            fflush(stderr);
        }
#if !defined(YZ_PERF_CLEAN)
        if (g.vertex_diag_dir[0]) {
            InterlockedExchange(&g_ld_diag_post_movie_presents, 0);
            InterlockedExchange(&g_ld_diag_post_movie_pending, 1);
        }
#endif
    }
    ld_vertex_diag_emit(on ? "movie-begin" : "movie-end", 0);
movie_mode_done:
    if (serialized) {
        ReleaseSRWLockExclusive(&g_ld_access_lock);
        InterlockedExchange(&g_ld_host_waiting, 0);
    }
}

u32 rsx_live_draw_get_frames(void) { return g_ld_frames; }

void rsx_live_draw_set_fifo_position(u32 get, u32 put)
{
#if defined(YZ_PERF_CLEAN)
    (void)get;
    (void)put;
#else
    g_ld_fifo_get = get;
    g_ld_fifo_put = put;
#endif
}

void rsx_live_draw_note_inline_transfer(u32 dma, u32 offset, u32 value)
{
#if defined(YZ_PERF_CLEAN)
    (void)dma;
    (void)offset;
    (void)value;
#else
    if (!g.ready || !yz_frontier_trace_is_armed())
        return;
    const u32 location = dma == 0xFEED0000u ? 0u :
                         dma == 0xFEED0001u ? 1u : UINT32_MAX;
    if (location == UINT32_MAX)
        return;
    for (u32 i = 0; i < g.n_surfaces; ++i) {
        surface_t* surface = &g.surfaces[i];
        const u64 begin = surface->offset;
        const u64 end = begin + (u64)surface->guest_w * surface->guest_h * 4u;
        if (surface->location != location || offset < begin || offset >= end)
            continue;
        surface->last_guest_blit_generation = ++g_ld_guest_blit_generation;
        yz_frontier_trace_emit(
            YZ_FT_PARITY_GUEST_BLIT, i, location,
            surface->last_guest_blit_generation, offset, value,
            g_ld_fifo_get, g_ld_fifo_put, surface->last_write_generation);
    }
#endif
}

void* rsx_live_draw_get_present_thread_handle(void)
{
#if defined(YZ_PPU_SAMPLE)
    return (void*)InterlockedCompareExchangePointer(
        (PVOID volatile*)&g_ld_present_thread_handle, NULL, NULL);
#else
    return NULL;
#endif
}

static u32 g_ld_last_frame_draws = 0;
/* Draws in the last COMPLETED frame (title-bar telemetry: distinguishes
 * "presenting fresh content" from "flipping a static image" -- the dead
 * journal-consumer limp state renders ~0 draws/frame while flips tick). */
u32 rsx_live_draw_get_last_draws(void) { return g_ld_last_frame_draws; }

double rsx_live_draw_get_present_fps(void)
{
    const u64 total = g_ld_present_total;
    if (total < 2u || g_ld_qpc_frequency <= 0)
        return 0.0;

    const u64 available =
        total < LD_PRESENT_RING_CAP ? total : LD_PRESENT_RING_CAP;
    const ld_present_sample* newest =
        &g_ld_present_ring[(total - 1u) & (LD_PRESENT_RING_CAP - 1u)];
    if (newest->present_id != total)
        return 0.0;

    const ld_present_sample* oldest = newest;
    u64 intervals = 0;
    for (u64 back = 1u; back < available; ++back) {
        const u64 present_id = total - back;
        const ld_present_sample* candidate =
            &g_ld_present_ring[(present_id - 1u) &
                               (LD_PRESENT_RING_CAP - 1u)];
        if (candidate->present_id != present_id)
            break;
        oldest = candidate;
        intervals = back;
        const double elapsed =
            (double)(newest->qpc - oldest->qpc) /
            (double)g_ld_qpc_frequency;
        /*
         * Show recent performance. A 15-second average carried fast menu
         * frames into gameplay and hid stalls behind a misleading FPS value.
         */
        if (elapsed >= 2.0 || (elapsed >= 1.0 && intervals >= 10u))
            break;
    }

    const LONGLONG ticks = newest->qpc - oldest->qpc;
    return intervals != 0u && ticks > 0
        ? (double)intervals * (double)g_ld_qpc_frequency / (double)ticks
        : 0.0;
}

static void ld_report_counters(void);

void rsx_live_draw_dump_present_samples(void)
{
    ld_sampler_pages_dump();
    /* Normal exit only: never add periodic logging to the draw path. Totals
     * include menus/loading and are not a timed-gameplay hit-rate claim. */
    const rsx_fp_program_cache_stats fp_stats =
        rsx_fp_program_cache_statistics(g_ld_fp_program_cache);
    fprintf(stderr, "[fp-plan] hits=%llu misses=%llu mutations=%llu "
        "evictions=%llu rejected=%llu\n",
        (unsigned long long)fp_stats.hits, (unsigned long long)fp_stats.misses,
        (unsigned long long)fp_stats.mutations, (unsigned long long)fp_stats.evictions,
        (unsigned long long)fp_stats.rejected);
    /* Haze exits after this diagnostic dump without renderer teardown. */
    if (g.ready) ld_report_counters();
    ld_texture_diag_dump();
    ld_slow_flush_dump();
    ld_texture_content_summary();
    ld_slow_draw_dump();
#if defined(YZ_PERF_PROFILE)
    ld_profile_buffers_dump();
#endif
    ld_pull_summary();
    ld_present_measure_dump();
    ld_texture_watch_summary();
    ld_geometry_cache_summary();
    ld_vertex_worker_summary();
}

/* Raster-sized copy target for movie frames that need scaling. Created in
 * COPY_DEST; the movie presenter fences before the next frame reuses it. */
static int ld_present_stage_ensure(u32 w, u32 h)
{
    if (g_ld_present_stage && g_ld_present_stage_w == w && g_ld_present_stage_h == h) return 1;
    if (g_ld_present_stage) { g_ld_present_stage->lpVtbl->Release(g_ld_present_stage); g_ld_present_stage = NULL; }
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {0}; rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = w; rd.Height = h; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rd.SampleDesc.Count = 1;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
            D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource, (void**)&g_ld_present_stage))) {
        g_ld_present_stage = NULL; g_ld_present_stage_w = g_ld_present_stage_h = 0;
        return 0;
    }
    g_ld_present_stage_w = w; g_ld_present_stage_h = h;
    return 1;
}

/* Present a host-decoded RGBA8 frame to the window: copy it straight into the
 * swap-chain backbuffer (both R8G8B8A8_UNORM at the swap size) and Present.
 * The frame is clamped to the backbuffer size. Call from a single thread with
 * movie mode on (so guest draws don't touch g.list). */
void rsx_live_draw_present_rgba(const uint8_t* rgba, u32 w, u32 h)
{
    const int composite = ld_movie_composite_ui_enabled();
    const int serialized = composite || g_ld_debug_layer_enabled;
    if (serialized) {
        InterlockedExchange(&g_ld_host_waiting, 1);
        AcquireSRWLockExclusive(&g_ld_access_lock);
    }
    if (!g.ready || !rgba || !ld_refresh_display_state()) {
        if (serialized) {
            ReleaseSRWLockExclusive(&g_ld_access_lock);
            InterlockedExchange(&g_ld_host_waiting, 0);
        }
        return;
    }
    if (composite && !ld_movie_overlay_ensure()) {
        ReleaseSRWLockExclusive(&g_ld_access_lock);
        InterlockedExchange(&g_ld_host_waiting, 0);
        return;
    }
    const u32 input_w = w, input_h = h;
    if (!input_w || !input_h) {
        if (serialized) {
            ReleaseSRWLockExclusive(&g_ld_access_lock);
            InterlockedExchange(&g_ld_host_waiting, 0);
        }
        return;
    }
    w = g_ld_resolution.host_w; h = g_ld_resolution.host_h;
    const u32 pitch = (w * 4 + 255) & ~255u;          /* D3D12 copy pitch align */
    if ((UINT64)pitch * h > UPLOAD_SIZE) {
        if (serialized) {
            ReleaseSRWLockExclusive(&g_ld_access_lock);
            InterlockedExchange(&g_ld_host_waiting, 0);
        }
        return;
    }

    u8* host_upload = composite ? g.movie_upload_mapped : g.upload_mapped;
    for (u32 y = 0; y < h; y++) {
        u8* dstrow = host_upload + (size_t)y * pitch;
        const u8* input_row = rgba + (size_t)((u64)y * input_h / h) * input_w * 4;
        if (w == input_w) memcpy(dstrow, input_row, (size_t)w * 4);
        else for (u32 x=0; x<w; ++x)
            memcpy(dstrow + (size_t)x*4, input_row + (size_t)((u64)x*input_w/w)*4, 4);
        if (composite && g.movie_overlay_valid && g.movie_overlay_rgba &&
            g.movie_overlay_mask) {
            const u8* ov = g.movie_overlay_rgba + (size_t)y * g_ld_resolution.host_w * 4;
            const u8* mask =
                g.movie_overlay_mask + (size_t)y * g_ld_resolution.host_w;
            for (u32 x = 0; x < w; x++, ov += 4) {
                const int coverage = mask[x];
                if (!coverage) continue;
                u8* out = dstrow + (size_t)x * 4;
                if (coverage == 1) {
                    out[0] = (u8)((out[0] * 64 + 127) / 255);
                    out[1] = (u8)((out[1] * 64 + 127) / 255);
                    out[2] = (u8)((out[2] * 64 + 127) / 255);
                    continue;
                }
                const int white = ov[0] > ov[1]
                    ? (ov[0] > ov[2] ? ov[0] : ov[2])
                    : (ov[1] > ov[2] ? ov[1] : ov[2]);
                for (int c = 0; c < 3; c++) {
                    const int v =
                        (white * coverage +
                         out[c] * (255 - coverage) + 127) / 255;
                    out[c] = (u8)v;
                }
                out[3] = 255;
            }
        }
    }

    const u32 bbi = g.swap->lpVtbl->GetCurrentBackBufferIndex(g.swap);
    ID3D12Resource* bb = g.backbuf[bbi];
    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = bb;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    D3D12_TEXTURE_COPY_LOCATION dst = {0}, src = {0};
    dst.pResource = bb; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; dst.SubresourceIndex = 0;
    src.pResource = composite ? g.movie_upload : g.upload;
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = 0;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    src.PlacedFootprint.Footprint.Width = w;
    src.PlacedFootprint.Footprint.Height = h;
    src.PlacedFootprint.Footprint.Depth = 1;
    src.PlacedFootprint.Footprint.RowPitch = pitch;
    u32 movie_rect[4];
    rsx_present_rect(g_ld_swap_w, g_ld_swap_h, g_ld_resolution.guest_w, g_ld_resolution.guest_h,
                     InterlockedCompareExchange(&g_ld_aspect_stretch, 0, 0) != 0, movie_rect);
    ID3D12Resource* movie_scaled = NULL;
    if ((w != g_ld_swap_w || h != g_ld_swap_h || movie_rect[2] != g_ld_swap_w || movie_rect[3] != g_ld_swap_h) &&
        ld_present_stage_ensure(w, h) &&
        rsx_present_scale_size(&g_ld_present_scale, g.dev, g_ld_swap_w, g_ld_swap_h) == 0) {
        D3D12_TEXTURE_COPY_LOCATION stage = dst;
        stage.pResource = g_ld_present_stage;
        g.list->lpVtbl->CopyTextureRegion(g.list, &stage, 0, 0, 0, &src, NULL);
        movie_scaled = rsx_present_scale_run(&g_ld_present_scale, g.dev, g.list, g_ld_present_stage,
                                             D3D12_RESOURCE_STATE_COPY_DEST, movie_rect);
    }
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
    if (movie_scaled) g.list->lpVtbl->CopyResource(g.list, bb, movie_scaled);
    else {
        if (w != g_ld_swap_w || h != g_ld_swap_h) {
            src.PlacedFootprint.Footprint.Width = w < g_ld_swap_w ? w : g_ld_swap_w;
            src.PlacedFootprint.Footprint.Height = h < g_ld_swap_h ? h : g_ld_swap_h;
        }
        g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, NULL);
    }
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);

    ld_flush(LD_FLUSH_MOVIE_PRESENT);
    if (!g.ready) goto movie_present_done;
    {
        g_ld_frame_limit_wait_ticks += rsx_frame_limiter_wait(&g_ld_frame_limiter);
        const UINT interval = ld_present_sync_interval();
        const HRESULT present_hr = g.swap->lpVtbl->Present(g.swap,
            interval, ld_present_flags(interval));
        if (SUCCEEDED(present_hr))
            ld_present_measure_record(g_ld_frames);
        else {
            fprintf(stderr,
                    "[d3d-fail] movie Present hr=0x%08lX frame=%u\n",
                    (unsigned long)present_hr, g_ld_frames);
            ld_dump_dred("MoviePresent", present_hr);
            g.ready = 0;
        }
    }
movie_present_done:
    if (serialized) {
        ReleaseSRWLockExclusive(&g_ld_access_lock);
        InterlockedExchange(&g_ld_host_waiting, 0);
    }
}

/* Env-gated (RSX_DUMP) framebuffer dump: read the current color surface back
 * and write a binary PPM. Self-contained -- creates + releases its own readback
 * buffer, so no init/struct changes. Uses g.list which ld_flush leaves open. */
/* Readback texel -> 8-bit RGB.  This title renders HDR into FP16 targets, so a
 * dump has to tone it down rather than reinterpret the bytes.  Reinhard keeps
 * the whole range visible without pretending to match the guest tonemapper. */
static void ld_dump_texel_rgb(const u8* p, int fp16, u8* out)
{
    if (!fp16) { out[0] = p[0]; out[1] = p[1]; out[2] = p[2]; return; }
    for (int c = 0; c < 3; c++) {
        const u16 h = (u16)(p[c * 2] | (p[c * 2 + 1] << 8));
        const int ex = (h >> 10) & 0x1F, ma = h & 0x3FF;
        float f;
        if (ex == 0)       f = (float)ma * (1.0f / 16384.0f) * (1.0f / 64.0f);
        else if (ex == 31) f = 65504.0f;
        else { f = 1.0f + (float)ma / 1024.0f;
               int k = ex - 15;
               while (k > 0) { f *= 2.0f; k--; }
               while (k < 0) { f *= 0.5f; k++; } }
        if (h & 0x8000) f = 0.0f;
        f = f / (1.0f + f);                          /* Reinhard */
        out[c] = (u8)(f * 255.0f + 0.5f);
    }
}

/* --record: when set, ld_dump_surface_ppm appends to this ffmpeg pipe instead
 * of opening `path`, and skips its per-dump diagnostics (every frame goes
 * through here while recording). */
static FILE* g_ld_record_to;

static u64 ld_dump_surface_ppm(const char* path, const surface_t* surface)
{
    if (!g.ready) return UINT64_MAX;
    ID3D12Resource* rt = surface ? surface->tex : NULL;
    if (!rt) return UINT64_MAX;
    const u32 width = surface->w;
    const u32 height = surface->h;
    if (!width || !height) return UINT64_MAX;
    const int fp16 = surface->fmt == DXGI_FORMAT_R16G16B16A16_FLOAT;
    const u32 texel = fp16 ? 8u : 4u;
    const u32 pitch = (width * texel + 255) & ~255u;             /* 256-align */
    const UINT64 rb_size = (UINT64)pitch * height;

    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC bd = {0};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = rb_size;
    bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
    bd.Format = DXGI_FORMAT_UNKNOWN; bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource* rb = NULL;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
            D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource, (void**)&rb)))
        return UINT64_MAX;

    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = rt;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);

    D3D12_TEXTURE_COPY_LOCATION src = {0}, dst = {0};
    src.pResource = rt; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; src.SubresourceIndex = 0;
    dst.pResource = rb; dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint.Footprint.Format = surface->fmt;
    dst.PlacedFootprint.Footprint.Width = width;
    dst.PlacedFootprint.Footprint.Height = height;
    dst.PlacedFootprint.Footprint.Depth = 1;
    dst.PlacedFootprint.Footprint.RowPitch = pitch;
    g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, NULL);

    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);

    ld_flush(LD_FLUSH_READBACK);                   /* copy completes on the GPU */
    /* On terminal failure rb may still be referenced by the GPU. Leave it
     * alive for process teardown instead of reading/releasing it early. */
    if (!g.ready) return UINT64_MAX;

    u64 nonblack = UINT64_MAX;
    u64 fingerprint = 1469598103934665603ull;
    u8* px = NULL; D3D12_RANGE rr = {0, (SIZE_T)rb_size};
    if (SUCCEEDED(rb->lpVtbl->Map(rb, 0, &rr, (void**)&px))) {
        nonblack = 0;
        /* Preserve alpha and exact FP16 values when diagnosing mask targets.
         * PPM deliberately displays RGB only; its preview cannot establish
         * whether the other channel contains valid lighting/depth data.
         * Files are tightly packed rows, in the surface's native host format.
         * This remains inert for recordings and ordinary play. */
        if (path && !g_ld_record_to && getenv("LD_DUMP_RAW")) {
            char raw_path[MAX_PATH * 2];
            snprintf(raw_path, sizeof(raw_path), "%s.%s", path,
                     fp16 ? "rgba16f" : "rgba8");
            FILE* raw = fopen(raw_path, "wb");
            if (raw) {
                for (u32 y = 0; y < height; ++y)
                    fwrite(px + (SIZE_T)y * pitch, texel, width, raw);
                fclose(raw);
            }
        }
        if (!g_ld_record_to) {   /* raw texels, to tell an FP16 target from 8-bit data read as one */
            const u8* r0 = px + (SIZE_T)(height / 4) * pitch + (width / 4) * texel;
            fprintf(stderr, "[dump-raw] %s fmt=%d texel=%u bytes:", path, (int)surface->fmt, texel);
            for (u32 bi = 0; bi < 16; bi++) fprintf(stderr, " %02X", r0[bi]);
            fprintf(stderr, "\n");
        }
        FILE* f = g_ld_record_to ? g_ld_record_to : fopen(path, "wb");
        if (f) {
            fprintf(f, "P6\n%u %u\n255\n", width, height);
            for (u32 y = 0; y < height; y++) {
                const u8* row = px + (SIZE_T)y * pitch;
                for (u32 x = 0; x < width; x++) {
                    const u8* pixel = row + x * texel;
                    u8 rgb[3]; ld_dump_texel_rgb(pixel, fp16, rgb);
                    if (rgb[0] || rgb[1] || rgb[2])
                        nonblack++;
                    fingerprint = fnv1a(rgb, 3, fingerprint);
                    fwrite(rgb, 1, 3, f);  /* RGBA->RGB */
                }
            }
            if (f != g_ld_record_to) {
                fclose(f);
                fprintf(stderr, "[live-draw] wrote %s\n", path);
            }
        } else {
            for (u32 y = 0; y < height; y++) {
                const u8* row = px + (SIZE_T)y * pitch;
                for (u32 x = 0; x < width; x++) {
                    const u8* pixel = row + x * texel;
                    u8 rgb[3]; ld_dump_texel_rgb(pixel, fp16, rgb);
                    if (rgb[0] || rgb[1] || rgb[2])
                        nonblack++;
                    fingerprint = fnv1a(rgb, 3, fingerprint);
                }
            }
        }
        D3D12_RANGE wr = {0, 0};
        rb->lpVtbl->Unmap(rb, 0, &wr);
        g_ld_last_dump_fingerprint = fingerprint;
    }
    rb->lpVtbl->Release(rb);
    return nonblack;
}

#if !defined(YZ_PERF_CLEAN)
static void ld_parity_capture_surface(
    const char* directory, const char* phase, u32 serial,
    u32 buffer_id, u32 target)
{
    if (!directory || !directory[0] || target >= g.n_surfaces)
        return;
    surface_t* surface = &g.surfaces[target];
    char path[MAX_PATH * 2];
    snprintf(
        path, sizeof(path),
        "%s\\%s_%03u_flip_%llu_buf_%u_surface_%u_write_%u_kind_%u.ppm",
        directory, phase, serial,
        (unsigned long long)g_ld_flip_requested,
        buffer_id, target, surface->last_write_generation,
        surface->last_write_kind);
    const u64 nonblack = ld_dump_surface_ppm(path, surface);
    fprintf(
        stderr,
        "[parity-capture] phase=%s serial=%u flip=%llu buffer=%u "
        "surface=%u resource=%u write=%u kind=%u draw=%u clear=%u "
        "copy=%u blit=%u resolve=%u other=%u guest_blit=%u "
        "present_copy=%u get=%08X put=%08X cb=%u vb=%u srv=%u "
        "groups=%llu drop_ring=%llu cb_recycles=%llu frame_cb_recycles=%u "
        "hash=%016llX nonblack=%s%llu path=%s\n",
        phase, serial, (unsigned long long)g_ld_flip_requested,
        buffer_id, target, surface->resource_serial,
        surface->last_write_generation, surface->last_write_kind,
        surface->last_draw_generation, surface->last_clear_generation,
        surface->last_copy_generation, surface->last_blit_generation,
        surface->last_resolve_generation, surface->last_other_generation,
        surface->last_guest_blit_generation,
        surface->last_present_copy_generation,
        g_ld_fifo_get, g_ld_fifo_put, g.cb_used, g.vb_used,
        g.srv_ring_used,
        (unsigned long long)g_ld_stats.groups_executed,
        (unsigned long long)g_ld_stats.group_drop_ring,
        (unsigned long long)g_ld_vertex_constant_ring_recycles,
        g_ld_frame_vertex_constant_ring_recycles,
        (unsigned long long)g_ld_last_dump_fingerprint,
        nonblack == UINT64_MAX ? "unknown:" : "",
        (unsigned long long)(nonblack == UINT64_MAX ? 0 : nonblack),
        path);
    fflush(stderr);
}
#endif

int rsx_live_draw_debug_dump_surface(
    u32 location, u32 offset, const char* path)
{
    if (!g.ready || !path || !path[0]) return -1;
    for (u32 i = 0; i < g.n_surfaces; i++) {
        const surface_t* surface = &g.surfaces[i];
        if (surface->location != location || surface->offset != offset)
            continue;
        const u64 nonblack = ld_dump_surface_ppm(path, surface);
        if (nonblack == UINT64_MAX) return -1;
        fprintf(stderr,
                "[live-replay-boundary] surface=%u:%08X index=%u "
                "size=%ux%u fmt=%d nonblack=%llu path=%s\n",
                location, offset, i, surface->w, surface->h, (int)surface->fmt,
                (unsigned long long)nonblack, path);
        fflush(stderr);
        return 0;
    }
    fprintf(stderr,
            "[live-replay-boundary] missing surface=%u:%08X path=%s\n",
            location, offset, path);
    return 1;
}

static void ld_vertex_diag_emit(const char* reason, int dump_surface)
{
    if (!g.ready || !g.vertex_diag_dir[0])
        return;
    rsx_dsp_surface state_surface;
    rsx_dsp_get_surface(&g.rsx, &state_surface);
    u32 current = LD_INVALID_SURFACE;
    for (u32 i = 0; i < g.n_surfaces; i++) {
        if (g.surfaces[i].location == state_surface.color_location[0] &&
            g.surfaces[i].offset == state_surface.color_offset[0]) {
            current = i;
            break;
        }
    }
    const u32 presented = g_ld_last_present_target;
    const surface_t* presented_surface =
        presented < g.n_surfaces ? &g.surfaces[presented] : NULL;
    char attrs[80];
    size_t used = 0;
    attrs[0] = '\0';
    for (u32 attr = 0; attr < 16; attr++) {
        if (!(g_ld_current_pso.input_mask & (1u << attr)))
            continue;
        const int written = snprintf(
            attrs + used, sizeof(attrs) - used,
            "%s%u", used ? "," : "", attr);
        if (written < 0 || (size_t)written >= sizeof(attrs) - used)
            break;
        used += (size_t)written;
    }
    const UINT64 d3d_messages = g_ld_info_queue
        ? g_ld_info_queue->lpVtbl->GetNumStoredMessages(g_ld_info_queue)
        : 0;
#if defined(YZ_PERF_PROFILE)
    const u64 pso_lookups = g_ld_profile.total.pso_lookups;
    const u64 pso_hits = g_ld_profile.total.pso_hits;
    const u64 pso_misses = g_ld_profile.total.pso_misses;
    const u64 pso_full = g_ld_profile.total.pso_full;
#else
    const u64 pso_lookups = 0, pso_hits = 0, pso_misses = 0, pso_full = 0;
#endif
    fprintf(stderr,
            "[rsx-vertex-state] reason=%s mode=%s frame=%u "
            "flip{requested=%llu last_req=%u consumed=%llu last_cons=%u} "
            "surface{present=%u off=0x%08X size=%ux%u current=%u} "
            "draw{packets=%llu groups=%llu exec=%llu "
            "drop_fetch=%llu drop_pso=%llu drop_ring=%llu} "
            "pso{look=%llu hit=%llu miss=%llu full=%llu "
            "cached=%u capacity=%u} "
            "vp{hash=%016llX start=%u instrs=%u mask=0x%04X "
            "attrs=[%s] stride=%u packed=%u} "
            "d3d{debug=%d queued_messages=%llu}\n",
            reason ? reason : "unknown", ld_vertex_mode_name(), g_ld_frames,
            (unsigned long long)g_ld_flip_requested,
            g_ld_last_requested_buffer,
            (unsigned long long)g_ld_flip_consumed,
            g_ld_last_consumed_buffer,
            presented,
            presented_surface ? presented_surface->offset : 0,
            presented_surface ? presented_surface->w : 0,
            presented_surface ? presented_surface->h : 0,
            current,
            (unsigned long long)g_ld_stats.packets_seen,
            (unsigned long long)g_ld_stats.groups_seen,
            (unsigned long long)g_ld_stats.groups_executed,
            (unsigned long long)g_ld_stats.group_drop_fetch,
            (unsigned long long)g_ld_stats.group_drop_pso,
            (unsigned long long)g_ld_stats.group_drop_ring,
            (unsigned long long)pso_lookups,
            (unsigned long long)pso_hits,
            (unsigned long long)pso_misses,
            (unsigned long long)pso_full,
            g.n_psos, MAX_PSOS,
            (unsigned long long)g_ld_current_pso.vp_hash,
            g_ld_current_pso.vp_start,
            g_ld_current_pso.vp_instrs,
            g_ld_current_pso.input_mask,
            attrs,
            g_ld_current_pso.input_stride,
            g_ld_current_pso.packed_offsets,
            g_ld_debug_layer_enabled,
            (unsigned long long)d3d_messages);
    if (dump_surface && presented_surface && g.vertex_diag_dir[0]) {
        char path[MAX_PATH * 2];
        snprintf(
            path, sizeof(path), "%s\\last_present_surface.ppm",
            g.vertex_diag_dir);
        const u64 nonblack =
            ld_dump_surface_ppm(path, presented_surface);
        fprintf(stderr,
                "[rsx-vertex-surface] mode=%s target=%u "
                "pixels=%llu nonblack=%s%llu path=%s\n",
                ld_vertex_mode_name(), presented,
                (unsigned long long)presented_surface->w *
                    presented_surface->h,
                nonblack == UINT64_MAX ? "unknown:" : "",
                (unsigned long long)(
                    nonblack == UINT64_MAX ? 0 : nonblack),
                path);
    }
    fflush(stderr);
}

/* Routine counters are emitted by exit dumps and shutdown. Renderer diagnostics
 * may also report during frames; ordinary presentation must not contend
 * on the shared CRT stderr lock for a periodic status line. */
static void ld_report_counters(void)
{
    fprintf(stderr,
            "[live-draw] frame %u packets[seen=%llu queued=%llu movie=%llu qfull=%llu] "
            "groups[seen=%llu exec=%llu empty=%llu drop{fetch=%llu degen=%llu prim=%llu "
            "alloc=%llu pso=%llu ring=%llu surface=%llu}] clears[guest=%llu badsurf=%llu implicitZ=%llu] "
            "textures[cached=%u/%u full=%llu decodefail=%llu depthSRV=%llu rejectZ=%llu] "
            "vtex[cached=%u enabled=%llu binds=%llu uploads=%llu refresh=%llu "
            "unsupported=%llu missingTXL=%llu] divider=%llu "
            "balance[p=%s g=%s] binds[white=%llu real=%llu surf=%llu] "
            "probe_skip_sampling=%llu (cumulative)\n",
            g_ld_frames,
            g_ld_stats.packets_seen, g_ld_stats.packets_queued,
            g_ld_stats.packets_movie, g_ld_stats.packets_queue_full,
            g_ld_stats.groups_seen, g_ld_stats.groups_executed,
            g_ld_stats.groups_empty, g_ld_stats.group_drop_fetch,
            g_ld_stats.group_drop_degenerate, g_ld_stats.group_drop_primitive,
            g_ld_stats.group_drop_alloc, g_ld_stats.group_drop_pso,
            g_ld_stats.group_drop_ring, g_ld_stats.group_drop_surface,
            g_ld_stats.clears, g_ld_stats.clear_drop_surface,
            g_ld_stats.implicit_depth_clears,
            g.n_textures, MAX_TEXTURES,
            (unsigned long long)g_ld_texture_cache_full,
            (unsigned long long)g_ld_texture_decode_fail,
            (unsigned long long)g_ld_zdepth_srv_binds,
            (unsigned long long)g_ld_zdepth_srv_reject_no_write,
            g.n_vtex,
            (unsigned long long)g_ld_vtex_enabled,
            (unsigned long long)g_ld_vtex_binds,
            (unsigned long long)g_ld_vtex_uploads,
            (unsigned long long)g_ld_vtex_refreshes,
            (unsigned long long)g_ld_vtex_unsupported,
            (unsigned long long)g_ld_vtex_missing_for_txl,
            (unsigned long long)g_ld_divider_fetches,
            g_ld_stats.packets_seen == g_ld_stats.packets_queued +
                g_ld_stats.packets_movie + g_ld_stats.packets_queue_full ? "ok" : "BAD",
            g_ld_stats.groups_seen == ld_groups_accounted() ? "ok" : "BAD",
            g_ld_bind_white, g_ld_bind_real, g_ld_bind_surf,
            g_ld_stats.groups_probe_skipped);
}

void rsx_live_draw_present(u32 buffer_id)
{
    if (!g.ready) return;
    ld_pull_update();
    ld_gpu_memory_check();
    if (!ld_refresh_display_state()) return;
    if (g_ld_frames%60==0) {
        static const char* clear_control=(const char*)-1;
        if (clear_control==(const char*)-1) clear_control=getenv("RSX_DEPTH_CLEAR_FILE");
        if (clear_control) {
            FILE* file=fopen(clear_control,"r"); unsigned enabled;
            if (file) {
                if (fscanf(file,"%u",&enabled)==1 && enabled<=1 && enabled!=g_ld_depth_clear) {
                    g_ld_depth_clear=enabled;
                    fprintf(stderr,"[depth-clear] frame=%u enabled=%u\n",g_ld_frames,enabled);
                }
                fclose(file);
            }
        }
        static const char* work_control=(const char*)-1;
        if (work_control==(const char*)-1) work_control=getenv("RSX_CPU_WORK_FILE");
        if (work_control) {
            FILE* file=fopen(work_control,"r"); unsigned flags;
            if (file) {
                if (fscanf(file,"%u",&flags)==1 && flags<=16383 && flags!=g_ld_cpu_work) {
                    g_ld_cpu_work=flags;
                    fprintf(stderr,"[cpu-work] frame=%u flags=%u\n",g_ld_frames,flags);
                }
                fclose(file);
            }
        }
        static const char* shadow_control=(const char*)-1;
        static const char* window_control=(const char*)-1;
        if (window_control==(const char*)-1) window_control=getenv("RSX_WINDOW_POSITION_FILE");
        if (window_control) {
            FILE* file=fopen(window_control,"r"); unsigned enabled;
            if (file) {
                if (fscanf(file,"%u",&enabled)==1 && enabled<=2 && enabled!=g_ld_window_position) {
                    g_ld_window_position=enabled;
                    fprintf(stderr,"[window-position] frame=%u enabled=%u\n",g_ld_frames,enabled);
                }
                fclose(file);
            }
        }
        static const char* export_control=(const char*)-1;
        if (export_control==(const char*)-1) export_control=getenv("RSX_DEPTH_EXPORT_FILE");
        if (export_control) {
            FILE* file=fopen(export_control,"r"); unsigned enabled;
            if (file) {
                if (fscanf(file,"%u",&enabled)==1 && enabled<=1 && enabled!=g_ld_depth_export) {
                    g_ld_depth_export=enabled;
                    fprintf(stderr,"[depth-export] frame=%u enabled=%u\n",g_ld_frames,enabled);
                }
                fclose(file);
            }
        }
        if (shadow_control==(const char*)-1) shadow_control=getenv("RSX_SHADOW_COMPARE_FILE");
        if (shadow_control) {
            FILE* file=fopen(shadow_control,"r"); unsigned enabled;
            if (file) {
                if (fscanf(file,"%u",&enabled)==1 && enabled<=1 &&
                    enabled!=g_ld_shadow_compare) {
                    g_ld_shadow_compare=enabled;
                    fprintf(stderr,"[shadow-compare] frame=%u enabled=%u\n",g_ld_frames,enabled);
                }
                fclose(file);
            }
        }
        static const char* bias_control=(const char*)-1;
        static const char* clip_control=(const char*)-1;
        if (clip_control==(const char*)-1) clip_control=getenv("RSX_DEPTH_CLIP_FILE");
        if (clip_control) {
            FILE* file=fopen(clip_control,"r"); int enabled;
            if (file) {
                if (fscanf(file,"%d",&enabled)==1 && enabled>=-1 && enabled<=1 &&
                    enabled!=g_ld_depth_clip_probe) {
                    g_ld_depth_clip_probe=enabled;
                    fprintf(stderr,"[depth-clip-probe] frame=%u enabled=%d\n",
                        g_ld_frames,enabled);
                }
                fclose(file);
            }
        }
        if (bias_control==(const char*)-1) bias_control=getenv("RSX_BIAS_FILE");
        if (bias_control) {
            FILE* file=fopen(bias_control,"r"); unsigned enabled;
            if (file) {
                if (fscanf(file,"%u",&enabled)==1 && enabled<=1 &&
                    g_ld_apply_polygon_bias!=(int)enabled) {
                    g_ld_apply_polygon_bias=(int)enabled;
                    fprintf(stderr,"[polygon-bias] frame=%u enabled=%u\n",g_ld_frames,enabled);
                }
                fclose(file);
            }
        }
        static const char* control=(const char*)-1;
        static const char* geometry_control=(const char*)-1;
        static const char* worker_control=(const char*)-1;
        if (worker_control==(const char*)-1) worker_control=getenv("RSX_VERTEX_WORKERS_FILE");
        if (worker_control) {
            FILE* file=fopen(worker_control,"r"); unsigned workers;
            if (file) {
                if (fscanf(file,"%u",&workers)==1 && workers<=3) g_ld_vertex_workers=(int)workers;
                fclose(file);
            }
        }
        if (geometry_control==(const char*)-1) geometry_control=getenv("RSX_GEOMETRY_CACHE_FILE");
        if (geometry_control) {
            FILE* file=fopen(geometry_control,"r"); unsigned enabled;
            if (file) {
                if (fscanf(file,"%u",&enabled)==1 && enabled<=1) g_ld_geometry_cache_enabled=(int)enabled;
                fclose(file);
            }
        }
        if (control==(const char*)-1) control=getenv("RSX_VERTEX_CACHE_FILE");
        if (control) {
            FILE* file=fopen(control,"r"); unsigned enabled;
            if (file) {
                if (fscanf(file,"%u",&enabled)==1 && enabled<=1)
                    g_ld_vertex_cache_enabled=(int)enabled;
                fclose(file);
            }
            fprintf(stderr,"[vertex-cache] frame=%u enabled=%d hits=%llu misses=%llu bypass=%llu storage_mb=%.3f compared_mb=%.3f\n",
                g_ld_frames,ld_vertex_cache_enabled(),g_ld_vertex_cache.hits,g_ld_vertex_cache.misses,
                g_ld_vertex_cache.bypasses,g_ld_vertex_cache.bytes/(1024.0*1024),
                g_ld_vertex_cache.compared_bytes/(1024.0*1024));
        }
    }

    /* LD_SURF_DUMP=<dir>: dump EVERY live surface once, with its non-black
     * count, at LD_SURF_DUMP_FRAME (default 1200).
     *
     * LD_FRAME_DUMP only reads back the presented surface, which answers "is
     * the screen black" (it is: nonblack=0 on every frame) but not WHERE the
     * pixels stop. ps1_netemu composites PS1 VRAM into a 720x512 surface and
     * then upscales into the presented 1280x720 one, so the interesting
     * question is which of those is already empty. */
    { static int done = 0; const char* sd = getenv("LD_SURF_DUMP");
      u32 at = 1200; { const char* fe = getenv("LD_SURF_DUMP_FRAME");
                       if (fe) at = (u32)strtoul(fe, 0, 0); }
      /* LD_SURF_DUMP_ON_VRAM=1 waits for PS1 VRAM to hold a drawn frame instead
       * of firing at a frame number. Needs PS1_PC=1, which is what samples it. */
      int gate;
      { static int onv = -1;
        if (onv < 0) onv = getenv("LD_SURF_DUMP_ON_VRAM") ? 1 : 0;
        gate = onv ? (g_ld_ps1_vram_ready != 0) : (g_ld_frames >= at);
        /* LD_SURF_DUMP_GATE=<file>: fire when <file> appears instead. */
        static const char* gf = (const char*)-1;
        if (gf == (const char*)-1) gf = getenv("LD_SURF_DUMP_GATE");
        /* Re-arms when the file goes away, so each appearance dumps once. */
        if (gf && sd) { FILE* f = fopen(gf, "rb"); gate = f != NULL; if (f) fclose(f);
                        if (!gate) done = 0; } }
      if (sd && sd[0] && !done && gate) {
          done = 1;
          for (u32 i = 0; i < g.n_surfaces; i++) {
              char path[MAX_PATH * 2];
              snprintf(path, sizeof(path), "%s\\f%06u_surf_%02u_%08X_%ux%u.ppm",
                       sd, g_ld_frames, i, g.surfaces[i].offset,
                       g.surfaces[i].w, g.surfaces[i].h);
              const u64 nb = ld_dump_surface_ppm(path, &g.surfaces[i]);
              fprintf(stderr, "[surf-dump] slot=%u %u:0x%08X %ux%u nonblack=%llu"
                              " draw_gen=%u clear_gen=%u\n",
                      i, g.surfaces[i].location, g.surfaces[i].offset,
                      g.surfaces[i].w, g.surfaces[i].h,
                      (unsigned long long)(nb == UINT64_MAX ? 0 : nb),
                      g.surfaces[i].last_draw_generation,
                      g.surfaces[i].last_clear_generation);
          }
      } }
    /* LD_FRAME_DUMP=<dir> [+ LD_FRAME_DUMP_EVERY=<n>, default 300]: write the
     * PRESENTED surface to a .ppm every n flips. The engine could already dump
     * a surface, but only at shutdown or behind the parity harness -- neither
     * reachable when a title is simply left running, which is exactly when you
     * want to see what is on screen. PrintWindow and CopyFromScreen both come
     * back white for a D3D12 swapchain, so a readback here is the only way to
     * answer "what is it actually drawing?". */
    /* The dump itself runs once the presented surface is known (below): a
     * title that scans out through cellResc never matches a registered display
     * buffer and presents the fallback surface, so matching here dumped nothing. */
    static int dump_every = -1; static const char* dump_dir; static unsigned dump_n;
    static unsigned dump_written, dump_limit;
    if (dump_every < 0) { dump_dir = getenv("LD_FRAME_DUMP");
                          const char* e = getenv("LD_FRAME_DUMP_EVERY");
                          dump_every = (dump_dir && dump_dir[0]) ? (e ? atoi(e) : 300) : 0;
                          if (dump_every <= 0 && dump_dir && dump_dir[0]) dump_every = 300;
                          const char* count = getenv("LD_FRAME_DUMP_COUNT");
                          dump_limit = count ? (unsigned)strtoul(count, NULL, 10) : 0; }
    /* LD_FRAME_DUMP_FROM=<frame>: start dumping there (dense captures of a
     * late scene, e.g. frames for a GIF, without thousands of early files). */
    static long dump_from = -1;
    if (dump_from < 0) { const char* e = getenv("LD_FRAME_DUMP_FROM"); dump_from = e ? atol(e) : 0; }
    const int dump_now = dump_every > 0 && (!dump_limit || dump_written < dump_limit) &&
                         (long)g_ld_frames >= dump_from &&
                         (dump_n++ % (unsigned)dump_every) == 0;
    /* A closed-loop driver can request one additional frame after navigating
     * a menu. Explicit requests remain available after periodic capture ends. */
    static const char* dump_trigger; static int trigger_initialized;
    if (!trigger_initialized) {
        dump_trigger = getenv("LD_FRAME_DUMP_TRIGGER"); trigger_initialized = 1;
    }
    int dump_requested = dump_dir && dump_dir[0] && dump_trigger && dump_trigger[0] &&
                         GetFileAttributesA(dump_trigger) != INVALID_FILE_ATTRIBUTES;
    /* A flip names a registered display buffer. The current color target may
     * be an offscreen shadow/postprocess surface at that instant; copying it
     * caused a010 to present black despite executing the scene's draws. */
    u32 target = LD_INVALID_SURFACE;
    if (buffer_id < 8 && g.display_buffers[buffer_id].valid) {
        const display_buffer_t* display = &g.display_buffers[buffer_id];
        for (u32 i = 0; i < g.n_surfaces; i++) {
            if (g.surfaces[i].location == display->location &&
                g.surfaces[i].offset == display->offset) {
                target = i;
                break;
            }
        }
    }
    if (target == LD_INVALID_SURFACE && buffer_id < 8 &&
        g.display_buffers[buffer_id].valid && g.display_buffers[buffer_id].resolve_src > 0 &&
        (u32)g.display_buffers[buffer_id].resolve_src <= g.n_surfaces)
        target = (u32)g.display_buffers[buffer_id].resolve_src - 1;   /* see note_resolve */
    if (target == LD_INVALID_SURFACE) {
        target = current_surface();
        static u32 fallback_logs = 0;
        if (fallback_logs++ < 32)
            fprintf(stderr,
                    "[live-draw] flip %u has no registered/rendered scanout; "
                    "falling back to current surface %u\n",
                    buffer_id, target);
    }
    if (target == LD_INVALID_SURFACE) {
        fprintf(stderr, "[live-draw] frame present skipped: no color surface\n");
        return;
    }
    g_ld_last_present_target = target;
    surface_t display_image=g.surfaces[target];
    if (g_ld_postprocess.output) {
        display_image.tex=rsx_postprocess_run(&g_ld_postprocess,g.dev,g.list,
            display_image.tex,g_ld_aa,g_ld_sharpening,g_ld_exposure);
        display_image.w=g_ld_postprocess.width; display_image.h=g_ld_postprocess.height;
        display_image.fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
    }
    if (dump_requested && !DeleteFileA(dump_trigger)) dump_requested = 0;
    if (dump_now || dump_requested) {
        if (dump_now) dump_written++;
        char path[MAX_PATH * 2];
        if (dump_requested)
            snprintf(path, sizeof(path), "%s\\requested_%06u.ppm", dump_dir, g_ld_frames);
        else
            snprintf(path, sizeof(path), "%s\\frame_%06u.ppm", dump_dir, dump_n - 1u);
        const u64 nb = ld_dump_surface_ppm(path, &display_image);
        fprintf(stderr, "[frame-dump] %s %ux%u nonblack=%llu\n", path,
                g.surfaces[target].w, g.surfaces[target].h,
                (unsigned long long)(nb == UINT64_MAX ? 0 : nb));
        fflush(stderr);
    }
    /* LD_FRAME_DUMP_SCANOUT=1: dumps also write the presented backbuffer
     * (window-sized, after aspect fit/stretch), which window capture APIs
     * cannot read from this swap chain. */
    static int dump_scanout = -1;
    if (dump_scanout < 0) dump_scanout = getenv("LD_FRAME_DUMP_SCANOUT") != NULL;
    const int scanout_dump = dump_scanout && (dump_now || dump_requested);
    /* LD_RECORD=<out.mp4> (boot_main's --record): every presented frame, as
     * PPM, into an ffmpeg pipe -- ffmpeg's image2pipe reads concatenated PPMs
     * as a stream. Fragmented MP4 so a run that is killed rather than exiting
     * still leaves a playable file. Frames are stamped at a fixed 30 fps, so
     * playback speed is only right when the title presents at 30.
     * ponytail: one blocking GPU readback per frame; a ring of readback
     * buffers if recording ever has to run at full speed. */
    { static FILE* rec = (FILE*)-1;
      if (rec == (FILE*)-1) {
          const char* out = getenv("LD_RECORD");
          rec = NULL;
          if (out && out[0]) {
              char cmd[MAX_PATH * 2];
              snprintf(cmd, sizeof(cmd),
                       "ffmpeg -loglevel error -y -f image2pipe -framerate 30 -c:v ppm -i - "
                       "-vf \"scale=trunc(iw/2)*2:trunc(ih/2)*2\" -pix_fmt yuv420p "
                       "-movflags frag_keyframe+empty_moov \"%s\"", out);
              rec = _popen(cmd, "wb");
              fprintf(stderr, "[record] %s -> %s\n", rec ? "ffmpeg" : "FAILED to start ffmpeg", out);
          }
      }
      if (rec) {
          g_ld_record_to = rec;
          ld_dump_surface_ppm(NULL, &display_image);
          g_ld_record_to = NULL;
          fflush(rec);
      } }
    if (!g.ready) return;
    const u32 current = current_surface();
    surface_t* presented_surface = &g.surfaces[target];
    /* LD_PRESENT_DBG=1: is this surface actually finished? A surface whose last
     * clear is NEWER than its last draw has been wiped and not redrawn -- that
     * presents as a black frame. Counting them separates "we present the wrong
     * buffer" from "we present the right buffer too early". */
    { static int dbg = -1;
      if (dbg < 0) dbg = getenv("LD_PRESENT_DBG") ? 1 : 0;
      if (dbg) {
          static unsigned long long n = 0, blank = 0;
          n++;
          if (presented_surface->last_draw_generation <
              presented_surface->last_clear_generation) blank++;
          if ((n % 256) == 0)
              /* Also say WHICH surface. Surfaces are now keyed on size as well
               * as offset, so several exist at once and "we present the wrong
               * one" is a live possibility -- the PS1 composite is 720x512 and
               * the PS3 output 1280x720. */
              fprintf(stderr,
                      "[present] %llu/%llu presents showed a surface cleared "
                      "after its last draw (%.1f%%); target=%u %u:0x%X %ux%u"
                      " draw_gen=%u clear_gen=%u\n",
                      (unsigned long long)blank, (unsigned long long)n,
                      100.0 * (double)blank / (double)n,
                      target, presented_surface->location,
                      presented_surface->offset,
                      presented_surface->w, presented_surface->h,
                      presented_surface->last_draw_generation,
                      presented_surface->last_clear_generation);
      } }
#if !defined(YZ_PERF_CLEAN)
    presented_surface->last_present_copy_generation =
        ++g_ld_present_copy_generation;
    yz_frontier_trace_emit(
        YZ_FT_PARITY_FLIP, buffer_id, target,
        (u32)g_ld_flip_requested,
        presented_surface->last_draw_generation,
        presented_surface->last_clear_generation,
        g_ld_fifo_get, g_ld_fifo_put, current);
    yz_frontier_trace_emit(
        YZ_FT_PARITY_SURFACE, target, presented_surface->last_write_kind,
        presented_surface->last_write_generation,
        presented_surface->last_draw_generation,
        presented_surface->last_clear_generation,
        presented_surface->last_copy_generation,
        presented_surface->last_blit_generation,
        presented_surface->last_resolve_generation);
    yz_frontier_trace_emit(
        YZ_FT_PARITY_SURFACE_AUX, target,
        presented_surface->resource_serial,
        presented_surface->last_create_generation,
        presented_surface->last_other_generation,
        presented_surface->last_guest_blit_generation,
        presented_surface->offset, presented_surface->location,
        presented_surface->last_present_copy_generation);
    yz_frontier_trace_emit(
        YZ_FT_PARITY_RENDER, target, current,
        (u32)g_ld_stats.groups_executed,
        (u32)g_ld_stats.group_drop_ring,
        g.cb_used, g.vb_used, g.srv_ring_used,
        presented_surface->last_present_copy_generation);
#endif
    { static u32 last_present_target = LD_INVALID_SURFACE;
      if (target != last_present_target) {
          ld_trace_target("present", target, buffer_id);
          last_present_target = target;
      } }
    ID3D12Resource* srcimg = display_image.tex;
    const u32 bbi = g.swap->lpVtbl->GetCurrentBackBufferIndex(g.swap);
    ID3D12Resource* bb = g.backbuf[bbi];

    D3D12_RESOURCE_BARRIER bar[2] = {0};
    bar[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    bar[0].Transition.pResource = srcimg;
    bar[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    bar[0].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    bar[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    bar[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    bar[1].Transition.pResource = bb;
    bar[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    bar[1].Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    bar[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    u32 present_rect[4];
    rsx_present_rect(g_ld_swap_w, g_ld_swap_h, g_ld_resolution.guest_w, g_ld_resolution.guest_h,
                     InterlockedCompareExchange(&g_ld_aspect_stretch, 0, 0) != 0, present_rect);
    const int present_direct = display_image.w == g_ld_swap_w && display_image.h == g_ld_swap_h &&
        present_rect[2] == g_ld_swap_w && present_rect[3] == g_ld_swap_h;
    ID3D12Resource* present_scaled = NULL;
    if (!present_direct &&
        rsx_present_scale_size(&g_ld_present_scale, g.dev, g_ld_swap_w, g_ld_swap_h) == 0)
        present_scaled = rsx_present_scale_run(&g_ld_present_scale, g.dev, g.list, srcimg,
                                               D3D12_RESOURCE_STATE_RENDER_TARGET, present_rect);
    if (present_scaled) {
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &bar[1]);
        g.list->lpVtbl->CopyResource(g.list, bb, present_scaled);
        bar[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        bar[1].Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &bar[1]);
    } else {
        g.list->lpVtbl->ResourceBarrier(g.list, 2, bar);
        if (present_direct) g.list->lpVtbl->CopyResource(g.list, bb, srcimg);
        else {
            /* Scaling unavailable: show the overlapping corner rather than
             * attempt a CopyResource between different sizes. */
            D3D12_TEXTURE_COPY_LOCATION to = {0}, from = {0};
            to.pResource = bb; to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            from.pResource = srcimg; from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            const D3D12_BOX box = {0, 0, 0,
                display_image.w < g_ld_swap_w ? display_image.w : g_ld_swap_w,
                display_image.h < g_ld_swap_h ? display_image.h : g_ld_swap_h, 1};
            g.list->lpVtbl->CopyTextureRegion(g.list, &to, 0, 0, 0, &from, &box);
        }
        bar[0].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
        bar[0].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        bar[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        bar[1].Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
        g.list->lpVtbl->ResourceBarrier(g.list, 2, bar);
    }
    if (scanout_dump) {
        surface_t scanout = {0};
        scanout.tex = bb; scanout.w = g_ld_swap_w; scanout.h = g_ld_swap_h;
        scanout.fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
        D3D12_RESOURCE_BARRIER to = {0};
        to.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        to.Transition.pResource = bb;
        to.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        to.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
        to.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &to);
        char scanout_path[MAX_PATH * 2];
        snprintf(scanout_path, sizeof(scanout_path), "%s\\scanout_%06u.ppm", dump_dir, g_ld_frames);
        const u64 lit = ld_dump_surface_ppm(scanout_path, &scanout);
        to.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        to.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &to);
        fprintf(stderr, "[frame-dump] %s %ux%u rect=%u,%u %ux%u nonblack=%llu\n", scanout_path,
                g_ld_swap_w, g_ld_swap_h, present_rect[0], present_rect[1], present_rect[2], present_rect[3],
                (unsigned long long)(lit == UINT64_MAX ? 0 : lit));
        fflush(stderr);
    }

    ld_flush(LD_FLUSH_PRESENT);
    if (!g.ready) return;
    {
        g_ld_frame_limit_wait_ticks += rsx_frame_limiter_wait(&g_ld_frame_limiter);
        const UINT interval = ld_present_sync_interval();
        const HRESULT present_hr = g.swap->lpVtbl->Present(g.swap,
            interval, ld_present_flags(interval));
        if (SUCCEEDED(present_hr)) {
            ld_present_measure_record(g_ld_frames + 1u);
            ld_sampler_pages_record(g_ld_frames + 1u);
        }
        else {
            fprintf(stderr,
                    "[d3d-fail] Present hr=0x%08lX frame=%u "
                    "target=%u size=%ux%u window=%ux%u\n",
                    (unsigned long)present_hr, g_ld_frames,
                    target, g.surfaces[target].w, g.surfaces[target].h,
                    g.width, g.height);
            ld_dump_dred("Present", present_hr);
            g.ready = 0;
        }
    }
#if !defined(YZ_PERF_CLEAN)
    if (InterlockedCompareExchange(
            &g_ld_diag_post_movie_pending, 0, 0) != 0) {
        const LONG post_movie_present =
            InterlockedIncrement(&g_ld_diag_post_movie_presents);
        if (post_movie_present == 32 &&
            InterlockedCompareExchange(
                &g_ld_diag_post_movie_pending, 0, 1) == 1) {
            char path[MAX_PATH * 2];
            snprintf(
                path, sizeof(path),
                "%s\\semantic_checkpoint_surface.ppm",
                g.vertex_diag_dir);
            const u64 nonblack =
                ld_dump_surface_ppm(path, &g.surfaces[target]);
            fprintf(stderr,
                    "[rsx-vertex-surface] reason=post-movie-32 "
                    "mode=%s target=%u pixels=%llu "
                    "nonblack=%s%llu path=%s\n",
                    ld_vertex_mode_name(), target,
                    (unsigned long long)g.surfaces[target].w *
                        g.surfaces[target].h,
                    nonblack == UINT64_MAX ? "unknown:" : "",
                    (unsigned long long)(
                        nonblack == UINT64_MAX ? 0 : nonblack),
                    path);
            fflush(stderr);
        }
    }
#endif

    { static unsigned long long packets_at_last_frame = 0;
      g_ld_last_frame_draws = (u32)(g_ld_stats.packets_seen - packets_at_last_frame);
      packets_at_last_frame = g_ld_stats.packets_seen; }
    g_ld_frames++;
#if defined(YZ_PERF_PROFILE)
    ld_profile_present(g_ld_frames);
#endif
#if !defined(YZ_PERF_CLEAN)
    /* Autonomous parity capture.  Scalar records remain circular and cheap.
     * Readback begins only after two alternating display surfaces stop
     * receiving writes while FIFO progress continues, and again for the first
     * 16 held-movement presentations.  The latter continues counting to 120
     * without readback so validation does not materially alter movement. */
    {
        static int parity_enabled = -1;
        static char parity_dir[MAX_PATH * 2];
        static u32 observed_write[MAX_SURFACES];
        static u8 observed_valid[MAX_SURFACES];
        static u32 prior_target = LD_INVALID_SURFACE;
        static u32 prior_get;
        static u32 prior_put;
        static u32 dialogue_stable;
        static u64 dialogue_targets;
        static int dialogue_armed;
        static u32 dialogue_captures;
        static u32 movement_frames;
        static u32 movement_captures;
        if (parity_enabled < 0) {
            const char* enabled = getenv("RSX_PARITY_DIAG");
            const char* directory = getenv("RSX_VALIDATION_DIR");
            parity_enabled = enabled && *enabled && directory && *directory;
            if (parity_enabled) {
                strncpy(parity_dir, directory, sizeof(parity_dir) - 1u);
                parity_dir[sizeof(parity_dir) - 1u] = '\0';
            }
        }
        if (parity_enabled) {
            const LONG movement_phase = InterlockedCompareExchange(
                &g_yz_movement_proof_phase, 0, 0);
            const u64 elapsed = g_yz_auto_start_tick
                ? GetTickCount64() - g_yz_auto_start_tick : 0;
            surface_t* surface = &g.surfaces[target];
            const int fifo_progress =
                g_ld_fifo_get != prior_get || g_ld_fifo_put != prior_put;
            const int alternating =
                prior_target != LD_INVALID_SURFACE && prior_target != target;
            const int unchanged = observed_valid[target] &&
                observed_write[target] == surface->last_write_generation;

            if (!dialogue_armed && !dialogue_captures &&
                movement_phase == 0 &&
                ((g_ld_frame_vertex_constant_ring_recycles != 0 &&
                  elapsed >= 300000ull) || elapsed >= 420000ull)) {
                if (g_ld_frame_vertex_constant_ring_recycles != 0) {
                    dialogue_armed = 1;
                    fprintf(
                        stderr,
                        "[parity-diag] DIALOGUE HIGH-DRAW TRIGGER "
                        "elapsed_ms=%llu frame_recycles=%u total_recycles=%llu "
                        "drop_ring=%llu frame=%u flip=%llu\n",
                        (unsigned long long)elapsed,
                        g_ld_frame_vertex_constant_ring_recycles,
                        (unsigned long long)
                            g_ld_vertex_constant_ring_recycles,
                        (unsigned long long)g_ld_stats.group_drop_ring,
                        g_ld_frames,
                        (unsigned long long)g_ld_flip_requested);
                    fflush(stderr);
                } else if (fifo_progress && alternating && unchanged) {
                    dialogue_stable++;
                    if (target < 64u)
                        dialogue_targets |= 1ull << target;
                } else if (fifo_progress) {
                    dialogue_stable = 0;
                    dialogue_targets = target < 64u ? 1ull << target : 0;
                }
                if (dialogue_stable >= 12u &&
                    dialogue_targets &&
                    (dialogue_targets & (dialogue_targets - 1u)) != 0) {
                    dialogue_armed = 1;
                    fprintf(
                        stderr,
                        "[parity-diag] DIALOGUE TRIGGER elapsed_ms=%llu "
                        "stable=%u targets=%016llX drop_ring=%llu "
                        "frame=%u flip=%llu\n",
                        (unsigned long long)elapsed, dialogue_stable,
                        (unsigned long long)dialogue_targets,
                        (unsigned long long)g_ld_stats.group_drop_ring,
                        g_ld_frames,
                        (unsigned long long)g_ld_flip_requested);
                    fflush(stderr);
                }
            }
            if (dialogue_armed && dialogue_captures < 16u) {
                const u32 capture = ++dialogue_captures;
                ld_parity_capture_surface(
                    parity_dir, "dialogue", capture, buffer_id, target);
                if (capture == 16u) {
                    dialogue_armed = 0;
                    yz_frontier_trace_dump(5u);
                    fprintf(
                        stderr,
                        "[parity-diag] DIALOGUE COMPLETE captures=16 "
                        "frame=%u flip=%llu\n",
                        g_ld_frames,
                        (unsigned long long)g_ld_flip_requested);
                    fflush(stderr);
                }
            }

            if (movement_phase == 4) {
                movement_frames++;
                if (movement_captures < 16u) {
                    const u32 capture = ++movement_captures;
                    ld_parity_capture_surface(
                        parity_dir, "movement", capture, buffer_id, target);
                    if (capture == 16u)
                        yz_frontier_trace_dump(6u);
                }
                if (movement_frames == 120u) {
                    yz_frontier_trace_dump(7u);
                    fprintf(
                        stderr,
                        "[parity-diag] MOVEMENT 120 COMPLETE "
                        "captures=16 frame=%u flip=%llu groups=%llu "
                        "drop_ring=%llu\n",
                        g_ld_frames,
                        (unsigned long long)g_ld_flip_requested,
                        (unsigned long long)g_ld_stats.groups_executed,
                        (unsigned long long)g_ld_stats.group_drop_ring);
                    fflush(stderr);
                }
            }

            observed_write[target] = surface->last_write_generation;
            observed_valid[target] = 1;
            prior_target = target;
            prior_get = g_ld_fifo_get;
            prior_put = g_ld_fifo_put;
        }
    }
    /* Capture the actual presented surface at acknowledged input boundaries.
     * This is independent of desktop visibility/focus and is inert unless the
     * promotion controller explicitly enables RSX_MOVEMENT_PROOF. */
    {
        static int movement_capture = -1;
        static char movement_dir[MAX_PATH * 2];
        if (movement_capture < 0) {
            const char* enabled = getenv("RSX_MOVEMENT_PROOF");
            const char* directory = getenv("RSX_VALIDATION_DIR");
            movement_capture = enabled && directory && *directory;
            if (movement_capture) {
                strncpy(movement_dir, directory,
                        sizeof(movement_dir) - 1u);
                movement_dir[sizeof(movement_dir) - 1u] = '\0';
            }
        }
        if (movement_capture) {
            const LONG phase = InterlockedCompareExchange(
                &g_yz_movement_proof_phase, 0, 0);
            static u64 next_probe_tick;
            static u32 probe_serial;
            static u64 probe_delay_ms;
            static u64 probe_interval_ms;
            static int probe_configured;

            if (!probe_configured) {
                const char* delay = getenv("RSX_MOVEMENT_PROOF_DELAY_MS");
                const char* interval = getenv("RSX_MOVEMENT_PROBE_INTERVAL_MS");
                probe_delay_ms = delay && *delay
                    ? _strtoui64(delay, NULL, 10) : 780000ull;
                probe_interval_ms = interval && *interval
                    ? _strtoui64(interval, NULL, 10) : 0ull;
                if (probe_interval_ms && probe_interval_ms < 30000ull)
                    probe_interval_ms = 30000ull;
                probe_configured = 1;
            }

            /* A time threshold alone cannot distinguish authored camera work
             * from playable Akiyama.  In visual-arm mode, retain occasional
             * renderer-surface probes while dialogue input continues.  The
             * proof is armed only after one of these images visibly shows the
             * gameplay HUD, avoiding timing-dependent false positives. */
            if (phase == 0 && probe_interval_ms && g_yz_auto_start_tick) {
                const u64 now = GetTickCount64();
                const u64 elapsed = now - g_yz_auto_start_tick;
                if (elapsed >= probe_delay_ms &&
                    (!next_probe_tick || now >= next_probe_tick)) {
                    char path[MAX_PATH * 2];
                    const u32 serial = ++probe_serial;
                    snprintf(path, sizeof(path),
                             "%s\\frontier_probe_%03u.ppm",
                             movement_dir, serial);
                    {
                        const u64 nonblack =
                            ld_dump_surface_ppm(path, &g.surfaces[target]);
                        fprintf(stderr,
                                "[movement-proof] frontier-probe serial=%u "
                                "elapsed_ms=%llu frame=%u nonblack=%s%llu "
                                "path=%s\n",
                                serial, (unsigned long long)elapsed,
                                g_ld_frames,
                                nonblack == UINT64_MAX ? "unknown:" : "",
                                (unsigned long long)(
                                    nonblack == UINT64_MAX ? 0 : nonblack),
                                path);
                        fflush(stderr);
                    }
                    next_probe_tick = now + probe_interval_ms;
                }
            }
            const char* name = NULL;
            LONG next_phase = phase;
            if (phase == 1) {
                name = "movement_before.ppm";
                next_phase = 2;
            } else if (phase == 3) {
                name = "camera_after.ppm";
                next_phase = 4;
            } else if (phase == 5) {
                name = "movement_after_60s.ppm";
                next_phase = 6;
            }
            if (name) {
                char path[MAX_PATH * 2];
                snprintf(path, sizeof(path), "%s\\%s", movement_dir, name);
                ld_movement_camera_snapshot(phase);
                {
                    const u64 nonblack =
                        ld_dump_surface_ppm(path, &g.surfaces[target]);
                    fprintf(stderr,
                            "[movement-proof] capture phase=%ld frame=%u "
                            "flip=%llu nonblack=%s%llu path=%s\n",
                            phase, g_ld_frames,
                            (unsigned long long)g_ld_flip_requested,
                            nonblack == UINT64_MAX ? "unknown:" : "",
                            (unsigned long long)(
                                nonblack == UINT64_MAX ? 0 : nonblack),
                            path);
                    fflush(stderr);
                }
                InterlockedCompareExchange(
                    &g_yz_movement_proof_phase, next_phase, phase);
                if (next_phase == 6) {
                    fprintf(stderr,
                            "[movement-proof] COMPLETE sustained_ms=60000 "
                            "camera_ms=5000 frame=%u\n", g_ld_frames);
                    fflush(stderr);
                }
            }
        }
    }
    /* Narrow validation readback for the four user-visible orphanage shots.
     * This captures the renderer's actual presented surface and therefore is
     * independent of desktop focus, window visibility, and screenshot APIs.
     * It is inert unless the validation controller supplies both variables. */
    {
        static int validation_capture = -1;
        static u32 validation_dumped = 0;
        static u64 validation_origin = UINT64_MAX;
        static char validation_dir[MAX_PATH * 2];
        if (validation_capture < 0) {
            const char* enabled = getenv("RSX_VALIDATION_CAPTURE");
            const char* directory = getenv("RSX_VALIDATION_DIR");
            validation_capture = enabled && directory && *directory;
            if (validation_capture) {
                strncpy(validation_dir, directory,
                        sizeof(validation_dir) - 1u);
                validation_dir[sizeof(validation_dir) - 1u] = '\0';
            }
        }
        /* The a010 file-lifetime gate is the authoritative scene boundary in
         * clean production builds.  The older exact-mesh gate was useful for
         * a geometry experiment but is not guaranteed to occur in every
         * authored camera block, so using it for validation can miss the
         * entire scene even while valid draws are being presented. */
        if (validation_capture && validation_origin == UINT64_MAX &&
            InterlockedCompareExchange(&g_yz_a010_root_active, 0, 0) != 0) {
            validation_origin = g_ld_flip_requested;
            fprintf(stderr,
                    "[validation-capture] a010 origin flip=%llu frame=%u\n",
                    (unsigned long long)validation_origin, g_ld_frames);
        }
        if (validation_capture && validation_origin != UINT64_MAX) {
            /* Scene-open itself is a 43-flip black/fade interval.  Preserve
             * the original four-shot spacing after that measured lead-in so
             * the promotion run lands on the outdoor ground, children,
             * over-shoulder hair, and face close-up rather than the fade,
             * sink, and pre-pickup phone shots. */
            static const u64 offsets[] = {43, 128, 302, 316};
            static const char* labels[] = {
                "background-ground", "children-eyes", "hair", "face-eyes"
            };
            for (u32 i = 0; i < sizeof(offsets) / sizeof(offsets[0]); ++i) {
                const u64 requested = validation_origin + offsets[i];
                if (!(validation_dumped & (1u << i)) &&
                    g_ld_flip_requested >= requested) {
                    char path[MAX_PATH * 2];
                    snprintf(path, sizeof(path),
                             "%s\\orphanage_gpu_%s_flip_%llu.ppm",
                             validation_dir, labels[i],
                             (unsigned long long)requested);
                    const u64 nonblack =
                        ld_dump_surface_ppm(path, &g.surfaces[target]);
                    fprintf(stderr,
                            "[validation-capture] label=%s requested_flip=%llu "
                            "actual_flip=%llu frame=%u target=%u "
                            "nonblack=%s%llu path=%s\n",
                            labels[i], (unsigned long long)requested,
                            (unsigned long long)g_ld_flip_requested,
                            g_ld_frames, target,
                            nonblack == UINT64_MAX ? "unknown:" : "",
                            (unsigned long long)(
                                nonblack == UINT64_MAX ? 0 : nonblack),
                            path);
                    validation_dumped |= 1u << i;
                }
            }
        }
    }
#endif
    if (LD_DIAG_ENABLED("RSX_LIVE_FEED_DBG") &&
        (g_ld_frames <= 32 || (g_ld_frames & 31) == 0))
        ld_report_counters();
    /* [fps] heartbeat: direct frame-rate logging, one line per ~5s wall.
     * Exists because pace repeatedly had to be inferred from frame-counter
     * arithmetic and log ordering, and two such inferences were wrong in one
     * night (s42). Volume-bounded per LESSONS #6c. */
    { static ULONGLONG fps_t0 = 0; static u32 fps_f0 = 0;
      ULONGLONG now = GetTickCount64();
      if (fps_t0 == 0) { fps_t0 = now; fps_f0 = g_ld_frames; }
      else if (now - fps_t0 >= 5000) {
          /* PS1_PC=1: the R3000 state block (0x76C080) on the same heartbeat.
           *
           * READ +0x124 (instructions retired), NOT +0x108. The interpreter
           * loads PC from +0x108 on entry (lwz r26, 0x108(r23) at 0x001066CC)
           * and writes it back only in its epilogue (stw r26, 0x108(r23) at
           * 0x00106964) -- and it has not returned, because it is entered once
           * and loops internally. So +0x108 is stale from boot: 280,000 reads
           * across 14 samples gave 0xBFC00000 every time while +0x124 climbed
           * past a billion. Reading that as "stuck at the reset vector" would
           * be wrong twice over -- the epilogue does `ori r26, r26, 0x80`
           * first, so a real exit there could not even write 0xBFC00000.
           *
           * +0x124 is updated from inside the loop and is the honest progress
           * signal. Finding the LIVE pc needs the interpreter's register, not
           * this field. */
          { static int pc_on = -1;
            if (pc_on < 0) pc_on = getenv("PS1_PC") ? 1 : 0;
            if (pc_on) {
                extern uint32_t vm_read32(uint64_t);
                /* One read of +0x108 cannot tell a reset loop from a field that
                 * is simply not live between interpreter entries -- both look
                 * like a constant 0xBFC00000. So sample it hard: 20000 reads,
                 * and report how many DISTINCT values appear plus the lowest
                 * and highest. A live PC sweeps; a dead field does not. */
                uint32_t lo = 0xFFFFFFFFu, hi = 0, prev = 0, chg = 0;
                for (int k = 0; k < 20000; k++) {
                    uint32_t v = vm_read32(0x76C080u + 0x108u);
                    if (v < lo) lo = v;
                    if (v > hi) hi = v;
                    if (k && v != prev) chg++;
                    prev = v;
                }
                /* The PS1 GPU command ring. func_0010F658 pushes one 0x100-byte
                 * packet per GP0 batch (header 3 at +0, payload from +0x10) and
                 * advances a write offset; the four GPU SPUs consume it. If this
                 * offset never moves, the R3000 is not producing draw commands
                 * at all, and no amount of SPU-side work will help.
                 *
                 *   ring_off_ptr = *(TOC-0x794C)   (TOC = 0x1C3D30)
                 *   ring_base    = *(TOC-0x7918)
                 * from func_0010F658's first two instructions. */
                uint32_t roff_p = vm_read32(0x1BC3E4u);
                uint32_t rbase  = vm_read32(0x1BC418u);
                uint32_t roff   = roff_p ? vm_read32(roff_p) : 0xFFFFFFFFu;
                /* Each GPU SPU polls its OWN local store at 0x15010 for that
                 * offset (it reports that address to the PPU through its
                 * outbound mailbox during init), and a raw SPU's local store is
                 * aliased into guest memory at 0xE0000000 + n*0x100000 -- so
                 * these four reads see exactly what the SPU sees. If they match
                 * `off`, the kick landed and the SPUs are simply not reacting;
                 * if they do not, the kick is being lost. Opposite problems. */
                /* +0x15010 is the offset the PPU publishes to this SPU;
                 * +0x15020 is how far the SPU has actually CONSUMED (its work
                 * loop at 0x3158 advances it by 0x100 per packet under the same
                 * 0x007FFFFF mask the PPU uses, and stores it back). The pair
                 * separates "the SPUs are not being told" from "the SPUs are
                 * told and not working" from "both are fine and the problem is
                 * downstream in compositing". */
                uint32_t ls[4], cons[4];
                for (int n = 0; n < 4; n++) {
                    uint32_t w = 0xE0000000u + (uint32_t)n * 0x100000u;
                    ls[n]   = vm_read32(w + 0x15010u);
                    cons[n] = vm_read32(w + 0x15020u);
                }
                /* The scheduler's own state. func_00105FA8 hands the
                 * interpreter a budget at +0x120; when that is permanently zero
                 * the interpreter spins without executing. These are the fields
                 * it works from, so a frozen run says WHICH state it froze in
                 * rather than just that it froze. */
                fprintf(stderr, "[ps1] pc=0x%08X(chg=%u) exited=%u total=%u"
                                " cost=%u budget=%d reason=%d evhead=0x%08X"
                                " ring[off=0x%08X] pub[%06X %06X %06X %06X]"
                                " done[%06X %06X %06X %06X]\n",

                        lo, chg,
                        vm_read32(0x76C080u + 0x110u),
                        vm_read32(0x76C080u + 0x124u),
                        vm_read32(0x76C080u + 0x114u),
                        (int32_t)vm_read32(0x76C080u + 0x120u),
                        (int32_t)vm_read32(0x76C080u + 0x138u),
                        vm_read32(0x76C080u + 0x540u),
                        roff, ls[0], ls[1], ls[2], ls[3],
                        cons[0], cons[1], cons[2], cons[3]);
                /* Does PS1 VRAM actually have pixels in it?
                 *
                 * The texture the PS3 side binds for the PS1 framebuffer is
                 * location 1 (RSX local), offset 0x400000, 1024x512 fmt 0xE2 --
                 * exactly PS1 VRAM. Everything upstream of here is now known
                 * good (the four GPU SPUs consume every packet the R3000
                 * produces), so this is the first place the picture can go
                 * missing: either the SPUs are not writing pixels, or they are
                 * and our compositing drops them. Count non-zero words rather
                 * than guessing from a window capture -- PrintWindow on a D3D12
                 * swapchain cannot tell "black" from "capture failed". */
                { const u8* fb = guest_ptr(1u, 0x400000u, 1024u * 512u * 2u);
                  /* The guest EA of PS1 VRAM, once. Watching 0xC0400000 --
                   * derived from cellGcmSys's localAddress -- caught no writes
                   * at all from either the PPU store path or SPU DMA, which is
                   * either a real finding or a wrong address. This says which,
                   * instead of assuming. */
                  { static int shown = 0;
                    extern uint8_t* vm_base;
                    if (!shown && fb && vm_base) { shown = 1;
                        fprintf(stderr, "[ps1] VRAM guest EA = 0x%08X\n",
                                (u32)(size_t)(fb - vm_base)); } }
                  if (!fb) fprintf(stderr, "[ps1] vram: not mapped\n");
                  else {
                      u32 nz = 0, first = 0xFFFFFFFFu, n = 1024u * 512u / 2u;
                      const u32* w32 = (const u32*)fb;
                      for (u32 i = 0; i < n; i++)
                          if (w32[i]) { nz++; if (first == 0xFFFFFFFFu) first = i * 4u; }
                      fprintf(stderr, "[ps1] vram nonzero=%u/%u first=+0x%X\n",
                              nz, n, first == 0xFFFFFFFFu ? 0u : first);
                      /* PS1_EVENTS=1: the three kernel events the BIOS polls.
                       *
                       * The BIOS parks at 0xBFC53840 calling TestEvent
                       * (B-table 0x0B, trampoline 0xBFC58B60) on three
                       * descriptors loaded from PS1 kernel RAM 0x0000B21C,
                       * 0x0000B224 and 0x0000B228. Reading their event CLASS
                       * says what it is waiting for; the PS1 CD class is
                       * 0xF0000003.
                       *
                       * PS1 RAM base is *(TOC-0x79D4) = 0x00770780, and the
                       * interpreter reads PS1 memory with lwbrx -- PS1 RAM is
                       * stored LITTLE-endian in guest memory, so every read
                       * here has to be byte-swapped. Reading it big-endian
                       * would produce plausible-looking nonsense. */
                      { static int ev = -1; static int ev_done = 0;
                        if (ev < 0) ev = getenv("PS1_EVENTS") ? 1 : 0;
                        static int ev_beats = 0;
                        if (ev && !ev_done && ++ev_beats >= 3) {
                            ev_done = 1;
                            const u32 ram = vm_read32(0x001BC35Cu);
                            #define PS1LE(a) __builtin_bswap32(vm_read32((ram) + (u32)(a)))
                            const u32 tot_evcb = PS1LE(0x0120);
                            const u32 tot_size = PS1LE(0x0124);
                            fprintf(stderr, "[ps1ev] ram=0x%08X  EvCB tbl=0x%08X size=%u\n",
                                    ram, tot_evcb, tot_size);
                            /* All FIVE slots CdInit fills, not just the three
                             * the poll loop reads: -0x4de8/-0x4de4/-0x4de0/
                             * -0x4ddc/-0x4dd8 = 0xB218..0xB228. All zero means
                             * CdInit never ran; a mix means it ran partway. */
                            static const u32 slot[5] = { 0xB218u, 0xB21Cu, 0xB220u,
                                                         0xB224u, 0xB228u };
                            for (int k = 0; k < 5; k++) {
                                const u32 h = PS1LE(slot[k]);
                                fprintf(stderr, "[ps1ev]   slot 0x%04X handle=0x%08X",
                                        slot[k], h);
                                if ((h >> 24) == 0xF1u && tot_evcb) {
                                    const u32 idx = h & 0xFFFFu;
                                    const u32 cb  = (tot_evcb & 0x1FFFFFu) + idx * 0x1Cu;
                                    fprintf(stderr, "  idx=%u class=0x%08X status=0x%08X"
                                                    " spec=0x%08X mode=0x%08X",
                                            idx, PS1LE(cb + 0), PS1LE(cb + 4),
                                            PS1LE(cb + 8), PS1LE(cb + 12));
                                }
                                fprintf(stderr, "\n");
                            }
                            /* Dump the whole EvCB table. The table pointer
                             * itself is valid (0xA000E028, 448 bytes = 16
                             * entries of 0x1C), so the PS1 kernel IS up and
                             * events CAN be opened. Whether any ARE distinguishes
                             * "CdInit specifically never ran" from "nothing ever
                             * opens an event", which are very different faults.
                             * EvCB layout: class +0, status +4, spec +8,
                             * mode +0xC, func +0x10. */
                            { const u32 tb = tot_evcb & 0x1FFFFFu;
                              const u32 n = tot_size / 0x1Cu;
                              u32 live = 0;
                              for (u32 i = 0; i < n && i < 32; i++) {
                                  const u32 cb = tb + i * 0x1Cu;
                                  const u32 cls = PS1LE(cb + 0);
                                  const u32 st  = PS1LE(cb + 4);
                                  if (!cls && !st) continue;
                                  live++;
                                  fprintf(stderr, "[ps1ev]   EvCB[%2u] class=0x%08X"
                                                  " status=0x%08X spec=0x%08X"
                                                  " mode=0x%08X func=0x%08X\n",
                                          i, cls, st, PS1LE(cb + 8),
                                          PS1LE(cb + 12), PS1LE(cb + 16));
                              }
                              fprintf(stderr, "[ps1ev]   %u of %u EvCB entries in use\n",
                                      live, n); }
                            #undef PS1LE
                        } }
                      /* PS1_GP0HIST=1: which GP0 PRIMITIVES the ring actually
                       * carries, as a histogram over the last 64 packets.
                       *
                       * "The menu draws but nothing 3D does" is a statement
                       * about primitive TYPES, and no counter here reported
                       * those -- packets, groups and VRAM pixels all count the
                       * same whether the PS1 is drawing a textured rectangle or
                       * a gouraud triangle. GP0 opcodes: 0x20-0x3F polygons,
                       * 0x40-0x5F lines, 0x60-0x7F rectangles, 0x80+ transfers,
                       * 0x00-0x1F misc/state. If the 3D is missing because the
                       * polygons never reach the ring, that is upstream in the
                       * R3000; if they reach it, it is the rasteriser or the
                       * composite. Opposite halves of the pipeline. */
                      { static int gh = -1;
                        if (gh < 0) gh = getenv("PS1_GP0HIST") ? 1 : 0;
                        if (gh && rbase && roff >= 0x4000u) {
                            unsigned cls[8] = {0}; unsigned pk_types[8] = {0};
                            for (u32 k = 1; k <= 64u; k++) {
                                const u32 pk = rbase + ((roff - k * 0x100u) & 0x007FFFFFu);
                                pk_types[vm_read32(pk) & 7u]++;
                                for (u32 q = 0; q < 60u; q++) {
                                    const u32 w = vm_read32(pk + 0x10u + q * 4u);
                                    if (!w) continue;
                                    cls[(w >> 24) >> 5]++;   /* opcode/0x20 */
                                }
                            }
                            /* PS1 VRAM comes out solid 0x83E0 -- R=0, G=31,
                             * B=0, mask bit set -- across the full 640-pixel
                             * display width, fully written (207 DMA writes per
                             * 64-byte block). Something paints the screen
                             * green. GP0 0x02 is Fill Rectangle and its colour
                             * word is right here in the ring, so print the
                             * fills: if the guest asks for green, the bug is
                             * upstream in the R3000; if it asks for something
                             * else, our SPU rasteriser is packing the colour
                             * wrong. Opposite halves of the pipeline. */
                            for (u32 k = 1; k <= 64u; k++) {
                                const u32 pk = rbase + ((roff - k * 0x100u) & 0x007FFFFFu);
                                for (u32 q = 0; q < 58u; q++) {
                                    const u32 w = vm_read32(pk + 0x10u + q * 4u);
                                    if ((w >> 24) != 0x02u) continue;
                                    fprintf(stderr, "[gp0fill] pkt+0x%X"
                                                    " cmd=%08X xy=%08X wh=%08X\n",
                                            0x10u + q * 4u, w,
                                            vm_read32(pk + 0x14u + q * 4u),
                                            vm_read32(pk + 0x18u + q * 4u));
                                    break;
                                }
                            }
                            fprintf(stderr, "[gp0hist] last 64 pkts types[");
                            for (int q = 0; q < 8; q++) fprintf(stderr, "%u ", pk_types[q]);
                            fprintf(stderr, "] words: misc=%u POLY=%u line=%u"
                                            " rect=%u xfer=%u %u %u %u\n",
                                    cls[0], cls[1], cls[2], cls[3],
                                    cls[4], cls[5], cls[6], cls[7]);
                        } }
                      /* PS1_RINGDUMP=1: the last few GP0 command packets.
                       *
                       * func_0010F658 writes one 0x100-byte packet per batch:
                       * a type word at +0 (it writes 3 in one variant and 2 in
                       * another) and the payload from +0x10. The four GPU SPUs
                       * consume every packet and never DMA a pixel to VRAM, so
                       * the question is what these packets actually contain --
                       * PS1 GP0 drawing commands, or only state and sync. */
                      { static int rd2 = -1; static int shown = 0;
                        if (rd2 < 0) rd2 = getenv("PS1_RINGDUMP") ? 1 : 0;
                        if (rd2 && shown < 3 && rbase && roff >= 0x300u) {
                            shown++;
                            for (int k = 3; k >= 1; k--) {
                                const u32 pk = rbase + ((roff - (u32)k * 0x100u) & 0x007FFFFFu);
                                fprintf(stderr, "[ring] pkt@0x%08X type=%u:", pk,
                                        vm_read32(pk));
                                for (u32 q = 0; q < 12; q++)
                                    fprintf(stderr, " %08X", vm_read32(pk + 0x10u + q * 4u));
                                fprintf(stderr, "\n");
                            }
                        } }
                      { static u32 rdy = 0;
                        if (!rdy) { const char* re = getenv("PS1_VRAM_READY");
                                    rdy = re ? (u32)strtoul(re, 0, 0) : 20000u; }
                        if (nz >= rdy) g_ld_ps1_vram_ready = 1; }
                      /* PS1_FBDUMP=<path>: write PS1 VRAM out as a PPM.
                       *
                       * This exists because "the window is black" was an
                       * ASSUMPTION for a long stretch of this port: PrintWindow
                       * on a D3D12 swapchain returns black whether the page is
                       * black or the capture simply failed, so every screenshot
                       * was unfalsifiable. This reads the pixels the PS1 itself
                       * produced, straight out of guest memory, with no D3D and
                       * no window involved. 1024x512, 16-bit 1-5-5-5, pitch
                       * 2048 -- the format the [tex-refresh] line reports. */
                      /* ONE dump, taken once the framebuffer has at least
                       * PS1_FBDUMP_MIN non-zero words (default 20000).
                       *
                       * It used to write a 1.5 MB PPM on every heartbeat, and
                       * that instrumentation was itself most of the
                       * "nondeterminism" this port was chasing: runs carrying
                       * the periodic dump reached 0-7,127 non-zero words, while
                       * clean runs reach 75,527 every time. Measuring the thing
                       * was changing it. One dump, gated on content. */
                      { const char* dp = getenv("PS1_FBDUMP");
                        static int dumped = 0;
                        u32 want = 20000;
                        { const char* mn = getenv("PS1_FBDUMP_MIN");
                          if (mn) want = (u32)strtoul(mn, 0, 0); }
                        if (dp && !dumped && nz >= want) {
                            dumped = 1;
                            char path[512];
                            snprintf(path, sizeof path, "%s", dp);
                            FILE* f = fopen(path, "wb");
                            if (f) {
                                fprintf(f, "P6\n1024 512\n255\n");
                                for (u32 y = 0; y < 512; y++) {
                                    const u8* row = fb + (size_t)y * 2048u;
                                    for (u32 x = 0; x < 1024; x++) {
                                        u16 p = (u16)(row[x * 2] | (row[x * 2 + 1] << 8));
                                        u8 rgb[3];
                                        rgb[0] = (u8)(((p >> 10) & 0x1F) * 255 / 31);
                                        rgb[1] = (u8)(((p >> 5)  & 0x1F) * 255 / 31);
                                        rgb[2] = (u8)(( p        & 0x1F) * 255 / 31);
                                        fwrite(rgb, 1, 3, f);
                                    }
                                }
                                fclose(f);
                            }
                        } }
                  } }
                (void)hi; (void)rbase;
            } }
          if (LD_DIAG_ENABLED("RSX_LIVE_FEED_DBG"))
          fprintf(stderr, "[fps] %.1f (frames %u..%u over %.1fs)\n",
                  (g_ld_frames - fps_f0) * 1000.0 / (double)(now - fps_t0),
                  fps_f0, g_ld_frames, (now - fps_t0) / 1000.0);
          fps_t0 = now; fps_f0 = g_ld_frames;
      } }
    /* RSX_DUMP_EVERY=N: also dump every Nth frame, not just the first 8 --
     * a title whose content starts after the boot clears is invisible otherwise. */
    static int ld_dump_every = -1;
    if (ld_dump_every < 0) { const char* e = getenv("RSX_DUMP_EVERY"); ld_dump_every = e ? atoi(e) : 0; }
    if (LD_DIAG_ENABLED("RSX_DUMP") &&
        (g_ld_frames <= 8 || (ld_dump_every > 0 && (g_ld_frames % (u32)ld_dump_every) == 0))) {
        /* Dump the presented color surface (RENDER_TARGET state -> safe). */
        const u32 cur = current_surface();
        if (cur != LD_INVALID_SURFACE) {
            char path[256];
            snprintf(path, sizeof(path), "scratch\\ld_frame_%02u.ppm", g_ld_frames);
            ld_dump_surface_ppm(path, &g.surfaces[cur]);
        }
    }
#if !defined(YZ_PERF_CLEAN)
    if (rsx_live_draw_a010_probe_active()) {
        const u32 elapsed = g_ld_frames - g_ld_a010_probe_start_frame;
        const int targeted = getenv("RSX_A010_SURFACE_DUMP") != NULL;
        u32 sample_every = 16u;
        const char *sample_every_env = getenv("RSX_A010_SURFACE_EVERY");
        if (sample_every_env) {
            const int parsed = atoi(sample_every_env);
            if (parsed > 0 && parsed <= 64)
                sample_every = (u32)parsed;
        }
        /* Loading consumes roughly 150 fast flips before a010. Sampling every
         * 16 frames spans the load and complete AUTH window while keeping the
         * synchronous readbacks from becoming the scene's clock. */
        const int world_ready =
            InterlockedCompareExchange(&g_ld_a010_world_ready, 0, 0) != 0;
        /* Targeted readbacks are intentionally expensive: each surface dump
         * submits and fences the open D3D12 list.  Do not perturb the producer
         * while it is still assembling the first a010 world command chain;
         * begin targeted capture only after a real scene mesh was observed. */
        const int capture_once =
            targeted && getenv("RSX_A010_CAPTURE_ONCE") != NULL;
        const int explicit_probe_fallback =
            capture_once && getenv("RSX_A010_PROBE") != NULL &&
            elapsed >= 192u;
        /* The exact healthy-mesh tuple is the strongest capture gate, but a
         * broken natural scene may never produce it. An explicitly requested
         * one-shot probe therefore gets one bounded fallback after 192 scene
         * flips, late enough to be past a010's loading/transition frames. */
        if ((!targeted || world_ready || explicit_probe_fallback) &&
            (elapsed % sample_every) == 0 &&
            (!targeted || elapsed <= 208u ||
             (capture_once && g_ld_a010_probe_sample == 0u))) {
            u64 mask = g_ld_a010_probe_touched;
            const u32 cur = current_surface();
            if (targeted) {
                mask = 0;
                for (u32 i = 0; i < g.n_surfaces && i < 64; i++) {
                    const u32 off = g.surfaces[i].offset;
                    /* Working a010 replay: 0xE40000 and 0x1800000 carry
                     * 1,481/1,727 scene draws; 0x2D10000 and 0x2710000 are
                     * the two depth-derived color passes; 0x1440000 is the
                     * final seven-draw composite. */
                    if (off == 0x00E40000u || off == 0x01800000u ||
                        off == 0x02D10000u || off == 0x02710000u ||
                        off == 0x01440000u ||
                        i == target)
                        mask |= 1ull << i;
                }
            } else if (cur < 64) {
                mask |= 1ull << cur;
            }
            fprintf(stderr,
                    "[a010-probe] SAMPLE n=%u live_frame=%u elapsed=%u "
                    "present=%u current=%u buffer=%u touched=0x%016llX "
                    "surfaces=%u targeted=%d\n",
                    g_ld_a010_probe_sample, g_ld_frames, elapsed, target, cur,
                    buffer_id, (unsigned long long)mask, g.n_surfaces,
                    targeted);
            for (u32 i = 0; i < g.n_surfaces && i < 64; i++) {
                if (!(mask & (1ull << i))) continue;
                char path[256];
                snprintf(path, sizeof(path),
                         "scratch\\a010_probe\\sample_%03u_frame_%05u_"
                         "surface_%02u_off_%08X.ppm",
                         g_ld_a010_probe_sample, g_ld_frames, i,
                         g.surfaces[i].offset);
                ld_dump_surface_ppm(path, &g.surfaces[i]);
                fprintf(stderr,
                        "[a010-probe] SURFACE sample=%u index=%u location=%u "
                        "offset=0x%08X size=%ux%u role=%s\n",
                        g_ld_a010_probe_sample, i, g.surfaces[i].location,
                        g.surfaces[i].offset, g.surfaces[i].w,
                        g.surfaces[i].h,
                        i == target ? "present" : "offscreen");
            }
            g_ld_a010_probe_touched = 0;
            g_ld_a010_probe_sample++;
            fflush(stderr);
            if (capture_once) {
                FILE* acceptance =
                    fopen("scratch\\a010_acceptance.txt", "a");
                if (acceptance) {
                    fprintf(acceptance,
                            "surface-capture sample=%u frame=%u mask=%016llX\n",
                            g_ld_a010_probe_sample - 1u, g_ld_frames,
                            (unsigned long long)mask);
                    fclose(acceptance);
                }
                InterlockedExchange(&g_ld_a010_probe_active, 0);
            }
        }
        if (elapsed >= 640 &&
            (!capture_once || g_ld_a010_probe_sample != 0u)) {
            fprintf(stderr,
                    "[a010-probe] END frame-cap live_frame=%u samples=%u\n",
                    g_ld_frames, g_ld_a010_probe_sample);
            fflush(stderr);
            InterlockedExchange(&g_ld_a010_probe_active, 0);
        }
    }
#endif

    /* new frame: reset per-frame ring cursors */
    g.vb_used = 0; g.ib_used = 0; g.cb_used = 0; g.ps_cb_used = 0;
    g.srv_ring_used = 0; g.smp_ring_used = 0;
#if !defined(YZ_PERF_CLEAN)
    g_ld_frame_vertex_constant_ring_recycles = 0;
#endif
    g.depth_cleared = 0;
    /* Per-zeta resources model persistent RSX memory.  Do not mark them
     * uncleared at a host-frame boundary: the implicit-clear branch would
     * erase depth rendered in an earlier frame and demote had_write before a
     * later pass can sample that zeta.  Only an actual guest depth clear may
     * clear/demote a tracked zeta (sink_clear does that above). */
}

void rsx_live_draw_shutdown(void)
{
    ld_compile_pool_finish();
    ld_sampler_pages_dump();
    rsx_live_draw_finish_pipeline_recipes(2000);
    rsx_fp_program_cache_destroy(g_ld_fp_program_cache);
    g_ld_fp_program_cache = NULL;
    if (!g.ready) {
        ld_texture_diag_dump();
        ld_slow_flush_dump();
        ld_slow_draw_dump();
        free(g_ld_slow_draw.events);
        memset(&g_ld_slow_draw, 0, sizeof(g_ld_slow_draw));
        ld_texture_content_clear();
        free(g_shader_bundle_bytes);
        g_shader_bundle_bytes = NULL;
        memset(&g_shader_bundle, 0, sizeof(g_shader_bundle));
        return;
    }
    ld_report_counters();
    ld_texture_diag_dump();
    ld_slow_flush_dump();
    ld_slow_draw_dump();
#if defined(YZ_PERF_PROFILE)
    ld_profile_buffers_dump();
    rsx_profile_buffer_destroy(&g_ld_profile_csv);
    rsx_profile_buffer_destroy(&g_ld_geometry_csv);
    rsx_profile_buffer_destroy(&g_ld_texture_misses_csv);
    rsx_profile_buffer_destroy(&g_ld_texture_content_csv);
#endif
    free(g_ld_slow_draw.events);
    memset(&g_ld_slow_draw, 0, sizeof(g_ld_slow_draw));
    ld_vertex_worker_summary();
    ld_vertex_workers_clear();
    ld_geometry_cache_summary();
    ld_geometry_cache_clear();
    if (g_texture_watch.base) {
        ld_texture_watch_summary();
        rsx_texture_write_watch_destroy(&g_texture_watch);
    }
    rsx_vertex_payload_cache_clear(&g_ld_vertex_cache);
    ld_vertex_diag_emit("shutdown", 1);
    ld_pull_summary();
    free(g_ld_pull_payload.data);
    memset(&g_ld_pull_payload,0,sizeof g_ld_pull_payload);
    g_ld_pull_active=0;
    ld_present_measure_dump();
    /* let the GPU drain, then release. (Best-effort; process teardown also
     * reclaims.) */
    ld_flush(LD_FLUSH_SHUTDOWN);
    if (!g.ready) {
        return;
    }
    rsx_live_draw_dump_shader_cache();
    ld_texture_content_summary();
    ld_texture_content_clear();
    rsx_frame_limiter_destroy(&g_ld_frame_limiter);
#if defined(YZ_PERF_PROFILE)
    fprintf(stderr,
            "[rsx-perf-summary] frames=%u "
            "pso{look=%llu hit=%llu miss=%llu probes=%llu full=%llu "
            "cached=%u capacity=%u mem_kb=%.1f} "
            "reject{requests=%llu unique=%u "
            "world=%llu/%u character=%llu/%u "
            "ui=%llu/%u other=%llu/%u} "
            "hlsl{vs_lookup=%llu vs_hit=%llu vs_compile=%llu vs_unique=%u "
            "ps_lookup=%llu ps_hit=%llu ps_compile=%llu ps_unique=%u} "
            "time_ms{decompile=%.3f vs_compile=%.3f ps_compile=%.3f "
            "create_pso=%.3f flush=%.3f fence=%.3f draw_cpu=%.3f} "
            "vertex{path=%s used_avg=%.3f used_max=%u "
            "legacy_mb=%.3f actual_mb=%.3f fetch_pack_ms=%.3f} "
            "vb_sync{flushes=%llu flush_ms=%.3f wait_ms=%.3f} "
            "frame{count=%llu avg_ms=%.3f compile_free=%llu "
            "compile_free_avg_ms=%.3f} "
            "draw{input_v=%llu expanded_v=%llu vb_mb=%.3f} "
            "tex{cached=%u evictions=%llu upload_mb=%.3f "
            "decode=%llu decode_ms=%.3f} "
            "high{upload_mb=%.3f vb_mb=%.3f retired=%u}\n",
            g_ld_frames,
            (unsigned long long)g_ld_profile.total.pso_lookups,
            (unsigned long long)g_ld_profile.total.pso_hits,
            (unsigned long long)g_ld_profile.total.pso_misses,
            (unsigned long long)g_ld_profile.total.pso_probes,
            (unsigned long long)g_ld_profile.total.pso_full,
            g.n_psos,
            MAX_PSOS,
            (double)sizeof(g.psos) / 1024.0,
            (unsigned long long)g_ld_profile.total.pso_full,
            g_ld_profile.n_rejected_pso_keys,
            (unsigned long long)
                g_ld_profile.rejected_pso_requests[LD_REJECT_WORLD],
            g_ld_profile.rejected_pso_unique[LD_REJECT_WORLD],
            (unsigned long long)
                g_ld_profile.rejected_pso_requests[LD_REJECT_CHARACTER],
            g_ld_profile.rejected_pso_unique[LD_REJECT_CHARACTER],
            (unsigned long long)
                g_ld_profile.rejected_pso_requests[LD_REJECT_UI],
            g_ld_profile.rejected_pso_unique[LD_REJECT_UI],
            (unsigned long long)
                g_ld_profile.rejected_pso_requests[LD_REJECT_OTHER],
            g_ld_profile.rejected_pso_unique[LD_REJECT_OTHER],
            (unsigned long long)g_ld_profile.total.vs_blob_lookups,
            (unsigned long long)g_ld_profile.total.vs_blob_hits,
            (unsigned long long)g_ld_profile.total.vs_compile_calls,
            g_ld_profile.n_vs_hashes,
            (unsigned long long)g_ld_profile.total.ps_blob_lookups,
            (unsigned long long)g_ld_profile.total.ps_blob_hits,
            (unsigned long long)g_ld_profile.total.ps_compile_calls,
            g_ld_profile.n_ps_hashes,
            ld_profile_ticks_ms(g_ld_profile.total.decompile_qpc),
            ld_profile_ticks_ms(g_ld_profile.total.vs_compile_qpc),
            ld_profile_ticks_ms(g_ld_profile.total.ps_compile_qpc),
            ld_profile_ticks_ms(g_ld_profile.total.create_pso_qpc),
            ld_profile_ticks_ms(g_ld_profile.total.flush_qpc),
            ld_profile_ticks_ms(g_ld_profile.total.fence_wait_qpc),
            ld_profile_ticks_ms(g_ld_profile.total.sink_end_qpc),
            ld_vertex_mode_name(),
            g_ld_profile.total.used_attribute_draws
                ? (double)g_ld_profile.total.used_attribute_sum /
                      (double)g_ld_profile.total.used_attribute_draws
                : 0.0,
            g_ld_profile.total_used_attribute_max,
            (double)g_ld_profile.total.legacy_vertex_upload_bytes /
                (1024.0 * 1024.0),
            (double)g_ld_profile.total.vertex_upload_bytes /
                (1024.0 * 1024.0),
            ld_profile_ticks_ms(
                g_ld_profile.total.vertex_fetch_pack_qpc),
            (unsigned long long)
                g_ld_profile.total.flush_reason[LD_FLUSH_VERTEX_RING],
            ld_profile_ticks_ms(
                g_ld_profile.total
                    .flush_reason_qpc[LD_FLUSH_VERTEX_RING]),
            ld_profile_ticks_ms(
                g_ld_profile.total
                    .fence_reason_qpc[LD_FLUSH_VERTEX_RING]),
            (unsigned long long)g_ld_profile.measured_frames,
            g_ld_profile.measured_frames
                ? g_ld_profile.total_frame_ms /
                      (double)g_ld_profile.measured_frames
                : 0.0,
            (unsigned long long)g_ld_profile.compile_free_frames,
            g_ld_profile.compile_free_frames
                ? g_ld_profile.compile_free_frame_ms /
                      (double)g_ld_profile.compile_free_frames
                : 0.0,
            (unsigned long long)g_ld_profile.total.input_vertices,
            (unsigned long long)g_ld_profile.total.expanded_vertices,
            (double)g_ld_profile.total.vertex_upload_bytes /
                (1024.0 * 1024.0),
            g.n_textures,
            (unsigned long long)g_ld_texture_cache_evictions,
            (double)g_ld_profile.total.texture_upload_bytes /
                (1024.0 * 1024.0),
            (unsigned long long)
                g_ld_profile.total.texture_decode_calls,
            ld_profile_ticks_ms(
                g_ld_profile.total.texture_decode_qpc),
            (double)g_ld_profile.total_upload_high / (1024.0 * 1024.0),
            (double)g_ld_profile.total_vb_high / (1024.0 * 1024.0),
            g_ld_profile.total_retired_high);
    fprintf(stderr,
            "[shader-cache-summary] "
            "vs{count=%u capacity=%u lookups=%llu hits=%llu "
            "misses=%llu inserts=%llu full_rejects=%llu "
            "compile_calls=%llu lookup_ms=%.3f compile_ms=%.3f "
            "post2048_distinct=%llu post2048_repeats=%llu "
            "source_bytes=%llu blob_bytes=%llu} "
            "ps{count=%u capacity=%u lookups=%llu hits=%llu "
            "misses=%llu inserts=%llu full_rejects=%llu "
            "compile_calls=%llu lookup_ms=%.3f compile_ms=%.3f "
            "post2048_distinct=%llu post2048_repeats=%llu "
            "source_bytes=%llu blob_bytes=%llu}\n",
            g.vs_blobs.count, MAX_SHADER_BLOBS,
            (unsigned long long)g_ld_profile.total.vs_blob_lookups,
            (unsigned long long)g_ld_profile.total.vs_blob_hits,
            (unsigned long long)g_ld_profile.total.vs_blob_misses,
            (unsigned long long)g_ld_profile.total.vs_blob_inserts,
            (unsigned long long)g_ld_profile.total.vs_blob_full_rejects,
            (unsigned long long)g_ld_profile.total.vs_compile_calls,
            ld_profile_ticks_ms(g_ld_profile.total.vs_blob_lookup_qpc),
            ld_profile_ticks_ms(g_ld_profile.total.vs_compile_qpc),
            (unsigned long long)
                g_ld_profile.total.vs_post_boundary_distinct,
            (unsigned long long)
                g_ld_profile.total.vs_post_boundary_repeats,
            (unsigned long long)g.vs_blobs.retained_source_bytes,
            (unsigned long long)g.vs_blobs.retained_blob_bytes,
            g.ps_blobs.count, MAX_SHADER_BLOBS,
            (unsigned long long)g_ld_profile.total.ps_blob_lookups,
            (unsigned long long)g_ld_profile.total.ps_blob_hits,
            (unsigned long long)g_ld_profile.total.ps_blob_misses,
            (unsigned long long)g_ld_profile.total.ps_blob_inserts,
            (unsigned long long)g_ld_profile.total.ps_blob_full_rejects,
            (unsigned long long)g_ld_profile.total.ps_compile_calls,
            ld_profile_ticks_ms(g_ld_profile.total.ps_blob_lookup_qpc),
            ld_profile_ticks_ms(g_ld_profile.total.ps_compile_qpc),
            (unsigned long long)
                g_ld_profile.total.ps_post_boundary_distinct,
            (unsigned long long)
                g_ld_profile.total.ps_post_boundary_repeats,
            (unsigned long long)g.ps_blobs.retained_source_bytes,
            (unsigned long long)g.ps_blobs.retained_blob_bytes);
    fprintf(
        stderr,
        "[fp-constant-summary] mode=%s "
        "variants{exact_source=%u constant_specialized=%u canonical=%u "
        "collapsed_constants=%u collapsed_alpha=%u "
        "tracking_overflow=%llu} "
        "cb{allocations=%llu upload_bytes=%llu upload_ms=%.3f "
        "ring_capacity=%u capacity_failures=%llu "
        "flushes=%llu flush_ms=%.3f wait_ms=%.3f}\n",
        ld_fp_constant_mode_name(),
        g_ld_profile.n_ps_exact_source_hashes,
        g_ld_profile.n_ps_constant_specialized_hashes,
        g_ld_profile.n_ps_canonical_hashes,
        g_ld_profile.n_ps_constant_specialized_hashes >=
                g_ld_profile.n_ps_canonical_hashes
            ? g_ld_profile.n_ps_constant_specialized_hashes -
                  g_ld_profile.n_ps_canonical_hashes
            : 0,
        g_ld_profile.n_ps_exact_source_hashes >=
                g_ld_profile.n_ps_constant_specialized_hashes
            ? g_ld_profile.n_ps_exact_source_hashes -
                  g_ld_profile.n_ps_constant_specialized_hashes
            : 0,
        (unsigned long long)
            g_ld_profile.ps_variant_tracking_overflow,
        (unsigned long long)
            g_ld_profile.total.ps_constant_allocations,
        (unsigned long long)
            g_ld_profile.total.ps_constant_upload_bytes,
        ld_profile_ticks_ms(
            g_ld_profile.total.ps_constant_upload_qpc),
        PS_CB_RING_BYTES,
        (unsigned long long)
            g_ld_profile.total.ps_constant_capacity_failures,
        (unsigned long long)g_ld_profile.total.flush_reason[
            LD_FLUSH_PIXEL_CONSTANT_RING],
        ld_profile_ticks_ms(g_ld_profile.total.flush_reason_qpc[
            LD_FLUSH_PIXEL_CONSTANT_RING]),
        ld_profile_ticks_ms(g_ld_profile.total.fence_reason_qpc[
            LD_FLUSH_PIXEL_CONSTANT_RING]));
    fflush(stderr);
#endif
    if (g_ld_shader_disk_ready > 0) {
        fprintf(stderr,
                "[shader-disk-cache-summary] hits{vs=%llu ps=%llu} "
                "misses{vs=%llu ps=%llu} writes{vs=%llu ps=%llu} "
                "rejects=%llu\n",
                (unsigned long long)g_ld_shader_disk_hits[0],
                (unsigned long long)g_ld_shader_disk_hits[1],
                (unsigned long long)g_ld_shader_disk_misses[0],
                (unsigned long long)g_ld_shader_disk_misses[1],
                (unsigned long long)g_ld_shader_disk_writes[0],
                (unsigned long long)g_ld_shader_disk_writes[1],
                (unsigned long long)g_ld_shader_disk_rejects);
    }
    for (u32 i = 0; i < g.n_psos; i++) if (g.psos[i].pso) g.psos[i].pso->lpVtbl->Release(g.psos[i].pso);
    shader_blob_cache_release(&g.vs_blobs);
    shader_blob_cache_release(&g.ps_blobs);
    free(g_shader_bundle_bytes);
    g_shader_bundle_bytes = NULL;
    memset(&g_shader_bundle, 0, sizeof(g_shader_bundle));
    for (u32 i = 0; i < g.n_textures; i++) if (g.textures[i].tex) g.textures[i].tex->lpVtbl->Release(g.textures[i].tex);
    for (u32 i = 0; i < g.n_vtex; i++) if (g.vtex[i].tex) g.vtex[i].tex->lpVtbl->Release(g.vtex[i].tex);
    for (u32 i = 0; i < g.n_surfaces; i++) if (g.surfaces[i].tex) g.surfaces[i].tex->lpVtbl->Release(g.surfaces[i].tex);
    for (u32 i = 0; i < g.n_zdepths; i++) {
        if (g.zdepths[i].tex)
            g.zdepths[i].tex->lpVtbl->Release(g.zdepths[i].tex);
        if (g.zdepths[i].snapshot)
            g.zdepths[i].snapshot->lpVtbl->Release(
                g.zdepths[i].snapshot);
        if (g.zdepths[i].packed) g.zdepths[i].packed->lpVtbl->Release(g.zdepths[i].packed);
    }
    if (g.movie_upload) g.movie_upload->lpVtbl->Release(g.movie_upload);
    if (g.movie_overlay_readback) g.movie_overlay_readback->lpVtbl->Release(g.movie_overlay_readback);
    if (g.movie_overlay_rgba) free(g.movie_overlay_rgba);
    if (g.movie_overlay_mask) free(g.movie_overlay_mask);
    if (g.white_tex) g.white_tex->lpVtbl->Release(g.white_tex);
    if (g.depth) g.depth->lpVtbl->Release(g.depth);
    if (g.ps_cb) g.ps_cb->lpVtbl->Release(g.ps_cb);
    if (g.depth_snapshot_pso)
        g.depth_snapshot_pso->lpVtbl->Release(g.depth_snapshot_pso);
    if (g.depth_pack_pso) g.depth_pack_pso->lpVtbl->Release(g.depth_pack_pso);
    if (g.depth_pack_rootsig) g.depth_pack_rootsig->lpVtbl->Release(g.depth_pack_rootsig);
    if (g.depth_snapshot_rootsig)
        g.depth_snapshot_rootsig->lpVtbl->Release(
            g.depth_snapshot_rootsig);
    if (g.rootsig_x) g.rootsig_x->lpVtbl->Release(g.rootsig_x);
    rsx_color_clear_release(&g.color_clear);
    rsx_postprocess_destroy(&g_ld_postprocess);
    rsx_present_scale_destroy(&g_ld_present_scale);
    if (g_ld_present_stage) g_ld_present_stage->lpVtbl->Release(g_ld_present_stage);
    g_ld_present_stage=NULL; g_ld_present_stage_w=g_ld_present_stage_h=0;
    if (g.swap) {
        g.swap->lpVtbl->SetFullscreenState(g.swap,FALSE,NULL);
        g.swap->lpVtbl->Release(g.swap);
    }
    if (g_ld_info_queue) {
        g_ld_info_queue->lpVtbl->Release(g_ld_info_queue);
        g_ld_info_queue = NULL;
    }
#if defined(YZ_PERF_PROFILE)
    if (g_ld_profile.adapter) {
        g_ld_profile.adapter->lpVtbl->Release(g_ld_profile.adapter);
        g_ld_profile.adapter = NULL;
    }
    if (g_ld_gpu_readback) {
        g_ld_gpu_readback->lpVtbl->Unmap(g_ld_gpu_readback,0,NULL);
        g_ld_gpu_readback->lpVtbl->Release(g_ld_gpu_readback);
        g_ld_gpu_readback=NULL; g_ld_gpu_results=NULL;
    }
    if (g_ld_gpu_queries) { g_ld_gpu_queries->lpVtbl->Release(g_ld_gpu_queries); g_ld_gpu_queries=NULL; }
    g_ld_gpu_frequency=0; g_ld_gpu_armed=0;
#endif
    if (g_ld_bias_list) { g_ld_bias_list->lpVtbl->Release(g_ld_bias_list); g_ld_bias_list=NULL; }
    for (u32 page = 0; page < g.smp_page_count; ++page)
        g.smp_pages[page]->lpVtbl->Release(g.smp_pages[page]);
    if (g_ld_gpu_memory_adapter) g_ld_gpu_memory_adapter->lpVtbl->Release(g_ld_gpu_memory_adapter);
    g_ld_gpu_memory_adapter = NULL;
    if (g.dev) g.dev->lpVtbl->Release(g.dev);
    memset(&g, 0, sizeof(g));
    free(dc.arr); dc.arr = NULL; dc.n_arr = dc.cap_arr = 0;
    free(dc.idx); dc.idx = NULL; dc.n_idx = dc.cap_idx = 0;
    if (dc.verts) { free(dc.verts); dc.verts = NULL; dc.cap_verts = 0; }
    if (dc.refs) { free(dc.refs); dc.refs = NULL; dc.cap_refs = 0; }
    if (dc.compact_verts) {
        free(dc.compact_verts);
        dc.compact_verts = NULL;
        dc.compact_capacity = 0;
    }
    if (dc.cuts) { free(dc.cuts); dc.cuts = NULL; dc.cap_cuts = 0; }
}

#endif /* _WIN32 */
