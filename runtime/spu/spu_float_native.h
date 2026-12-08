#ifndef SPU_FLOAT_NATIVE_H
#define SPU_FLOAT_NATIVE_H
#include "../../include/ps3emu/ps3types.h"
#ifdef __cplusplus
extern "C" {
#endif
/* AVX-512 and AVX2/FMA are confined to target-specific functions. Other
 * compiled code keeps its normal ISA; CPUs/OS vector state without either
 * retain scalar arithmetic. g_spu_float_native is 1 for the AVX-512 kernels,
 * 2 for the AVX2/FMA kernels (same results, for CPUs without AVX-512), 0 for
 * the scalar reference and -1 after a validation failure. */
#if defined(SPU_FLOAT_NATIVE_RUNTIME) && defined(_WIN32) && defined(__clang__) && defined(_M_X64)
#define SPU_FLOAT_NATIVE_HOST 1
extern int g_spu_float_native;
/* AVX-512 kernels only: host code written with AVX-512 intrinsics checks this. */
static inline int spu_float_native_active(void) {
    return __atomic_load_n(&g_spu_float_native,__ATOMIC_ACQUIRE)==1;
}
/* Either native tier; spu_float_native_add() etc. pick the matching kernels. */
static inline int spu_float_native_enabled(void) {
    return __atomic_load_n(&g_spu_float_native,__ATOMIC_ACQUIRE)>0;
}
#else
/* A constant, not a function: unoptimized builds then drop every native
 * branch instead of referencing kernels that only spu_float_native.c defines. */
#define spu_float_native_active() 0
#define spu_float_native_enabled() 0
#endif
int spu_float_native_available(void);
int spu_float_native_set_mode(int requested);
void spu_float_native_update(void);
void spu_float_native_summary(void);
#ifdef SPU_FLOAT_NATIVE_HOST
#include <xmmintrin.h>
/* Keep the four lanes in vector registers across the Windows ABI boundary.
 * Returning/passing u128 unions through an out-of-line C call spills every
 * operand to memory, which is costly in the realtime audio DSP loops. */
__m128 __vectorcall spu_float_native_add_ps(__m128 a,__m128 b);
__m128 __vectorcall spu_float_native_mul_ps(__m128 a,__m128 b);
__m128 __vectorcall spu_float_native_madd_ps(__m128 a,__m128 b,__m128 c);
__m128 __vectorcall spu_float_native_csflt_ps(__m128 a,int scale);
/* The AVX2/FMA tier: identical results without AVX-512 embedded rounding. */
__m128 __vectorcall spu_float_native2_add_ps(__m128 a,__m128 b);
__m128 __vectorcall spu_float_native2_mul_ps(__m128 a,__m128 b);
__m128 __vectorcall spu_float_native2_madd_ps(__m128 a,__m128 b,__m128 c);
__m128 __vectorcall spu_float_native2_csflt_ps(__m128 a,int scale);
static inline int spu_float_native_tier2(void) {
    return __atomic_load_n(&g_spu_float_native,__ATOMIC_RELAXED)==2;
}
/* The AVX-512 kernels only while that tier is active, the AVX2/FMA kernels
 * otherwise. A caller can still be mid-operation after the mode drops to 0
 * (runtime control, validation latch) or call these directly; every CPU that
 * enabled a tier has AVX2/FMA, while an AVX2-only CPU must never reach the
 * AVX-512 kernels. */
static inline u128 spu_float_native_add(u128 a,u128 b) {
    const __m128 x=_mm_loadu_ps(a._f32),y=_mm_loadu_ps(b._f32);
    u128 r; _mm_storeu_ps(r._f32,spu_float_native_active() ? spu_float_native_add_ps(x,y) : spu_float_native2_add_ps(x,y)); return r;
}
static inline u128 spu_float_native_mul(u128 a,u128 b) {
    const __m128 x=_mm_loadu_ps(a._f32),y=_mm_loadu_ps(b._f32);
    u128 r; _mm_storeu_ps(r._f32,spu_float_native_active() ? spu_float_native_mul_ps(x,y) : spu_float_native2_mul_ps(x,y)); return r;
}
static inline u128 spu_float_native_madd(u128 a,u128 b,u128 c) {
    const __m128 x=_mm_loadu_ps(a._f32),y=_mm_loadu_ps(b._f32),z=_mm_loadu_ps(c._f32);
    u128 r; _mm_storeu_ps(r._f32,spu_float_native_active() ? spu_float_native_madd_ps(x,y,z) : spu_float_native2_madd_ps(x,y,z)); return r;
}
static inline u128 spu_float_native_csflt(u128 a,int scale) {
    const __m128 x=_mm_loadu_ps(a._f32);
    u128 r; _mm_storeu_ps(r._f32,spu_float_native_active() ? spu_float_native_csflt_ps(x,scale) : spu_float_native2_csflt_ps(x,scale)); return r;
}
#else
u128 spu_float_native_add(u128 a,u128 b);
u128 spu_float_native_mul(u128 a,u128 b);
u128 spu_float_native_madd(u128 a,u128 b,u128 c);
u128 spu_float_native_csflt(u128 a,int scale);
#endif
#ifdef __cplusplus
}
#endif
#endif
