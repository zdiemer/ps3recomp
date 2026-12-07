/*
 * ps3recomp - Track B live NV4097 draw path (LAYER 2 -> live backend)
 *
 * The offline capture-replay harness (libs/video/tests/replay_main.c) proved a
 * full NV4097 -> D3D12 draw pipeline: the rsx_dispatch register-file model
 * feeds an NV40 VP/FP -> HLSL decompiler and a PSO/sampler/texture engine that
 * renders real geometry into a color surface. This module lifts that engine out
 * of the harness so the LIVE FIFO consumer (yakuza/import_overrides.cpp
 * yz_rsx_method) can drive it with the game's own method stream, rendering into
 * a D3D12 present surface.
 *
 * Data flow (live):
 *   game (t1) writes NV methods to the FIFO ring
 *     -> yz_rsx_method(method, arg)                         [existing hook]
 *        -> rsx_live_draw_method(method, arg)               [this module]
 *           -> rsx_dispatch_method(...)  (register file + BEGIN/END/DRAW/FLIP)
 *              -> sink callbacks -> D3D12 PSO + draw into the flip surface
 *   flip method (0xE944) -> rsx_live_draw_present(buffer_id) -> Present()
 *
 * The whole path is gated by the RSX_DRAW env flag (see docs/FLAGS.md): when
 * unset/"0" the live draw engine is inert and the runtime keeps its existing
 * (null / clear-color) present, so this is a pure add-on with a kill switch.
 *
 * Clean-room: method numbers/semantics from envytools rnndb + Mesa nv30 +
 * psdevwiki; RPCS3 consulted only as a read-only fact oracle. No GPL code.
 *
 * Windows/D3D12 only; a no-op stub compiles elsewhere.
 */

#ifndef PS3RECOMP_RSX_LIVE_DRAW_H
#define PS3RECOMP_RSX_LIVE_DRAW_H

#include "ps3emu/ps3types.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Guest-memory resolver: given an RSX location (0 = RSX local VRAM,
 * 1 = main/IO memory) and a byte offset, return a host pointer to at least
 * `min_bytes` of readable guest memory, or NULL if the region is invalid.
 * The runtime supplies this (it owns the vm_base map + the gcm local carve).
 * The replay harness supplies its own arena-backed version. */
typedef const u8* (*rsx_live_guest_ptr_fn)(void* user, u32 location, u32 offset,
                                           u32 min_bytes);

/* Whether the live draw path is enabled this run (reads RSX_DRAW once).
 * Cheap; safe to call from the hot method hook. */
int  rsx_live_draw_enabled(void);

/* Optional title-owned main scene size (before its final scanout upscale).
 * Call before init. Custom RSX_RENDER_RESOLUTION scales this scene to the
 * requested size; an unset option preserves all native dimensions. */
void rsx_live_draw_set_render_reference(u32 width, u32 height);
/* Optional square shadow atlas size. Independent shadow scaling applies to
 * all raster attachments of this exact guest extent. Call before init. */
void rsx_live_draw_set_shadow_reference(u32 size);
/* Presentation aspect policy (live): 0 keeps the game's aspect ratio inside
 * the window with black bars, 1 stretches the image to the whole window. */
void rsx_live_draw_set_aspect_stretch(int stretch);
/* Clip x/y multiplier for draws in the near depth layer (rsx_near_layer.h);
 * 1.0 (the default) leaves them alone. Takes effect on the next draw. */
void rsx_live_draw_set_near_layer_scale(float scale);
/* The window area (x, y, width, height) the game image occupies in an
 * out_w x out_h client area under the current policy. */
void rsx_live_draw_content_rect(u32 out_w, u32 out_h, u32 rect[4]);
/* Title-owned CPU preparation flags (0..16383). Call before init and before
 * registering texture write-watch, which additionally enables bit 4096.
 * Returns zero for unsupported bits. RSX_CPU_WORK_FILE remains an optional
 * live diagnostic override; ordinary launches need no control file. */
int rsx_live_draw_set_cpu_work(u32 flags);
/* Experimental: explicitly register a MEM_WRITE_WATCH reservation before init.
 * The renderer is its sole reset/query owner. CPU-work bit 4096 selects reuse;
 * RSX_TEXTURE_WRITE_WATCH_VALIDATE=1 checks proposed skips against full hashes. */
int rsx_live_draw_set_texture_write_watch(void* base, size_t bytes);

/* Optional title-owned replacement for non-cubemap, single-level color
 * textures. Register before init. Both callbacks run on the render consumer.
 * revision must be cheap; changing it refreshes a cached resource even when
 * guest bytes are unchanged. Return zero for descriptors of no interest.
 * pixels receives bounded original source bytes and returns canonical RGBA8
 * at the original extent, or NULL to retain the guest texture. The returned
 * memory must remain valid until the callback's caller returns. Guest channel
 * remapping is preserved. Render-target/depth aliases bypass this path. */
typedef u64 (*rsx_live_texture_revision_fn)(u32 format, u32 width, u32 height, void* user);
typedef const u8* (*rsx_live_texture_pixels_fn)(u32 format, u32 width, u32 height,
    const u8* source, size_t source_bytes, void* user);
void rsx_live_draw_set_texture_override(rsx_live_texture_revision_fn revision,
    rsx_live_texture_pixels_fn pixels, void* user);

/* Bring up the D3D12 device + swap chain bound to an existing HWND (the
 * runtime already opens the present window). Returns 0 on success. Safe to
 * call when disabled (returns 0 and stays inert). `hwnd` is an HWND cast to
 * void* to keep this header windows.h-free. */
int  rsx_live_draw_init(void* hwnd, u32 width, u32 height,
                        rsx_live_guest_ptr_fn guest_ptr, void* guest_user);

/* Seed the dispatcher's register file / transform program from a captured or
 * live initial context (optional; the live path can also just stream). */
void rsx_live_draw_seed_registers(const u32* regs, u32 count);
void rsx_live_draw_seed_transform_program(const u32* words, u32 count);
void rsx_live_draw_seed_transform_constants(const u32* words, u32 count);

/* Register a scanout buffer from sys_rsx_context_attribute(0x104). A flip's
 * argument indexes this table; it is not necessarily the current render
 * target when the frame is submitted. */
void rsx_live_draw_set_display_buffer(u32 buffer_id, u32 location, u32 offset,
                                      u32 pitch, u32 width, u32 height);

/* Feed one NV method write. No-op when disabled or uninitialized. */
void rsx_live_draw_method(u32 method, u32 arg);

/* Bracket one FIFO drain on its consumer thread. Inside it the consumer may
 * keep the movie/host handshake's guest-active count between methods; the
 * end releases it, so call both around every drain. */
void rsx_live_draw_fifo_begin(void);
void rsx_live_draw_fifo_end(void);
/* The FIFO owner (cellGcmSys) registers a read-only view of published
 * commands for the shader prefetch: the current PUT, and a walk ahead of the
 * consumer that delivers 3D methods. Without it the prefetch stays idle. */
typedef u32 (*rsx_live_draw_fifo_put_fn)(void);
typedef u32 (*rsx_live_draw_fifo_lookahead_fn)(
    void (*method)(void* user, u32 raw_method, u32 arg), void* user,
    u32 max_words, u32* put_out);
void rsx_live_draw_set_fifo_source(rsx_live_draw_fifo_put_fn put,
                                   rsx_live_draw_fifo_lookahead_fn lookahead);

/* Render GPU. RSX_GPU (read at init) is "auto" (the high-performance
 * hardware GPU), "power-saving", or one of the labels below: adapter names,
 * with " (2)", " (3)"... on identical names. Valid after init. */
unsigned rsx_live_draw_gpu_count(void);
const char* rsx_live_draw_gpu_label(unsigned index);
/* Label of the GPU in use, or NULL when the default adapter was used. */
const char* rsx_live_draw_gpu_selected(void);
/* Nonzero when RSX_GPU named a GPU that is missing (1) or cannot run the
 * renderer (2), and the automatic choice was used instead. */
int rsx_live_draw_gpu_fallback(void);
/* Before init: run the RSX_GPU choice and report that GPU's label and local
 * memory budget in bytes. Returns 0 when the budget is unavailable.
 * RSX_GPU_BUDGET_MB (diagnostics) replaces the reported budget; 0 makes it
 * unavailable. */
int rsx_live_draw_probe_gpu(unsigned long long* budget, char* label, size_t cap);
/* This process's local GPU memory use, its peak and the budget, sampled every
 * 128 presents; nonzero once use has exceeded the budget. */
int rsx_live_draw_gpu_memory(unsigned long long* usage, unsigned long long* peak,
                             unsigned long long* budget);

/* Feed a complete 32-word NV4097 transform-program upload burst. */
void rsx_live_draw_vp_burst_32(const u32 words[32]);

/* Publish the FIFO bounds associated with the next flip method.  The live
 * consumer calls this only for driver-queue methods; ordinary method traffic
 * pays no extra synchronization cost. */
void rsx_live_draw_set_fifo_position(u32 get, u32 put);

/* Record an NV308A inline-to-memory write that overlaps a registered color
 * surface.  Guest memory changes are deliberately tracked separately from
 * actual D3D render-target mutations. */
void rsx_live_draw_note_inline_transfer(u32 dma, u32 offset, u32 value);
/* 1:1 NV3089 blit whose source is a live GPU surface: copy it on the GPU.
 * Addresses are location-relative byte offsets of the rect's top-left.
 * Returns 1 when handled (the guest-memory copy still runs regardless). */
int  rsx_live_draw_blit(u32 src_loc, u32 src_abs, u32 src_pitch,
                        u32 dst_loc, u32 dst_abs, u32 dst_pitch, u32 w, u32 h);
/* Scaled NV3089 blit from a live surface onto a display buffer's origin: the
 * flip presents that surface when the buffer has none of its own. */
void rsx_live_draw_note_resolve(u32 src_loc, u32 src_abs, u32 dst_loc, u32 dst_abs);
/* Scaled NV3089 resolve from a live surface into a display buffer, copied on
 * the GPU (1:1 in host pixels). Returns 1 when copied. */
int rsx_live_draw_resolve_blit(u32 src_loc, u32 src_abs, u32 src_pitch, u32 ds, u32 dt,
                               u32 dst_loc, u32 dst_abs, u32 dst_pitch,
                               u32 out_x, u32 out_y, u32 out_w, u32 out_h);

/* Block until the GPU finishes all queued draws (RSX SET_REFERENCE / sync
 * fence). Mirrors RPCS3 nv406e::set_reference's sync() so REF advances only
 * after the GPU has really caught up. */
void rsx_live_draw_flush(void);

/* Present the given display buffer id (called from the flip path). */
void rsx_live_draw_present(u32 buffer_id);

/* Movie playback: while on, the guest method stream is ignored so a host-decoded
 * movie can own the window without the guest's draws racing g.list. */
void rsx_live_draw_set_movie_mode(int on);

/* Present a host-decoded RGBA8 frame (w*h*4, row pitch w*4) straight to the
 * swap-chain backbuffer. Call from one thread with movie mode on. */
void rsx_live_draw_present_rgba(const uint8_t* rgba, u32 w, u32 h);

/* Count of REAL game frames the live-draw engine has presented (the game's own
 * 0xE944 flips carrying accumulated draws) -- distinct from the null backend's
 * per-vblank "flips" present count, which keeps ticking even when t1 has stalled
 * and stopped producing. Cheap; safe to poll from the title path. */
u32  rsx_live_draw_get_frames(void);

/* Profile-only access to the host thread that consumes the live FIFO and
 * presents game frames. Returns NULL outside the instrumented sampler build.
 * The opaque handle keeps windows.h out of this public header. */
void* rsx_live_draw_get_present_thread_handle(void);

/* Draws in the last completed frame (title-bar telemetry). */
u32  rsx_live_draw_get_last_draws(void);

/* Informational rolling presented FPS for the window title. The benchmark
 * recomputes its selected interval from the preserved raw QPC samples. */
double rsx_live_draw_get_present_fps(void);

/* End-only persistence hook used by the window-close path. Safe to call more
 * than once; it writes the fixed QPC ring at most once per renderer run. */
void rsx_live_draw_dump_present_samples(void);
/* End-only persistence hook: call after draws stop, before orderly exit. */
void rsx_live_draw_dump_shader_cache(void);
/* Terminal renderer-owner operation, after the last draw and before ready is
 * cleared: detach cached shader sources/blobs and persist their merged bundle
 * with a bounded worker wait. Rendering may NOT resume after this call.
 * Returns 1 if saved/already saved or caching unavailable. A timeout/failure
 * returns 0; a timed-out worker owns its data and may finish later. The SDK
 * module must remain loaded until it finishes or the process exits. */
int rsx_live_draw_finish_shader_bundle(unsigned timeout_ms);
/* Terminal renderer-owner recipe persistence. Zero timeout starts/polls the
 * owned writer without waiting; a later call can join it within a shared exit
 * budget. The writer owns the detached cache and COM references. Never resume
 * drawing afterwards; keep the SDK loaded until it finishes/process exits. */
int rsx_live_draw_finish_pipeline_recipes(unsigned timeout_ms);

/* Bounded live AUTH diagnostic. The null-backend window starts it from a
 * private WM_APP message immediately before New Game is confirmed. */
#define RSX_LIVE_DRAW_WM_A010_PROBE (0x8000u + 0x2A0u)
void rsx_live_draw_a010_probe_begin(void);

/* Supply/clear a010's reconstructed view-projection matrix. The live backend
 * uses it only when a draw's c108..c111 rows are NaNs, preserving finite
 * constant uploads and all rendering outside the scoped AUTH repair. */
void rsx_live_draw_set_a010_camera_matrix(const float* matrix16);
int  rsx_live_draw_a010_probe_active(void);
/* Becomes true after the first real orphanage character mesh has reached the
 * live draw sink. AUTH playback uses this to avoid outrunning asynchronous
 * model submission while the scene is still visually empty. */
int  rsx_live_draw_a010_world_ready(void);

/* Offline differential-test hook.  Dumps one tracked render surface without
 * changing its state/lifetime contract.  The production title never calls
 * this; capture replay uses it to compare the live backend against the
 * independent replay renderer at the same guest surface boundary. */
int  rsx_live_draw_debug_dump_surface(u32 location, u32 offset,
                                      const char* path);

/* Release all D3D12 resources. */
void rsx_live_draw_shutdown(void);

#ifdef __cplusplus
}
#endif
#endif /* PS3RECOMP_RSX_LIVE_DRAW_H */
