/* Opt-in native arithmetic for the measured SPU float hotspot.
 * Ordinary lanes use hardware round-toward-zero with suppressed exceptions;
 * extended-range/overflow-risk lanes use the corrected integer arithmetic.
 * Two tiers give identical results: AVX-512 rounds toward zero per
 * instruction; AVX2/FMA (CPUs without AVX-512) computes round-to-nearest and
 * corrects it exactly (see the native2 kernels). */
#include "spu_helpers.h"
#include "spu_float_native.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#ifdef SPU_FLOAT_NATIVE_HOST
#include <windows.h>
#include <immintrin.h>
#include <intrin.h>
int g_spu_float_native;
static INIT_ONCE once=INIT_ONCE_STATIC_INIT;
static int supported,supported2,validate,failed,reported=-1;
static const char* control;
static ULONGLONG next_check;
static unsigned long long audits,failures;
__attribute__((target("xsave"))) static unsigned long long os_vector_state(void) { return _xgetbv(0); }
static BOOL CALLBACK initialize(PINIT_ONCE unused,PVOID param,PVOID* context) {
    (void)unused;(void)param;(void)context;
    int info[4]; __cpuidex(info,1,0);
    const int fma=(info[2]&(1<<12))!=0, avx=(info[2]&(1<<28))!=0;
    if (info[2]&(1<<27)) {
        const unsigned long long state=os_vector_state();
        int leaf7[4]; __cpuidex(leaf7,7,0);
        supported=(state&0xe6)==0xe6 && (leaf7[1]&(1<<16))!=0;
        supported2=(state&6)==6 && avx && fma && (leaf7[1]&(1<<5))!=0;
    }
    /* Tests and benchmarks select the AVX2/FMA tier on AVX-512 machines. */
    const char* isa=getenv("SPU_FLOAT_NATIVE_ISA");
    if (isa && !strcmp(isa,"avx2")) supported=0;
    else if (isa && !strcmp(isa,"scalar")) supported=supported2=0;
    control=getenv("SPU_FLOAT_NATIVE_FILE");
    const char* option=getenv("SPU_FLOAT_NATIVE_VALIDATE");
    validate=option && *option=='1';
    return TRUE;
}
/* 1: AVX-512 kernels, 2: AVX2/FMA kernels, 0: scalar reference only. */
int spu_float_native_available(void) {
    InitOnceExecuteOnce(&once,initialize,NULL,NULL); return supported ? 1 : supported2 ? 2 : 0;
}
int spu_float_native_set_mode(int requested) {
    int enabled=requested ? spu_float_native_available() : 0;
    int current=__atomic_load_n(&g_spu_float_native,__ATOMIC_RELAXED);
    while (current>=0 && !__atomic_compare_exchange_n(&g_spu_float_native,&current,enabled,0,__ATOMIC_RELEASE,__ATOMIC_RELAXED)) {}
    if (current<0) enabled=0;
    if (reported!=enabled) {
        LARGE_INTEGER now; QueryPerformanceCounter(&now);
        fprintf(stderr,"[spu-float-native-mode] enabled=%d qpc=%lld\n",enabled,now.QuadPart);
        reported=enabled;
    }
    return enabled;
}
void spu_float_native_update(void) {
    static int initialized;
    if (!initialized) {
        initialized=1;
        const char* option=getenv("SPU_FLOAT_NATIVE");
        if (control || option) spu_float_native_set_mode(option && *option=='1');
        else spu_float_native_available();
        /* available() initializes the control path, even without a mode env. */
        if (control && reported<0) spu_float_native_set_mode(0);
    }
    ULONGLONG now=GetTickCount64();
    if (control && now>=next_check) {
        next_check=now+100;
        FILE* file=fopen(control,"r");
        unsigned enabled;
        if (file) {
            if (fscanf(file,"%u",&enabled)==1 && enabled<=1)
                spu_float_native_set_mode((int)enabled);
            fclose(file);
        }
    }
}
void spu_float_native_summary(void) {
    fprintf(stderr,"[spu-float-native-summary] supported=%d enabled=%d validate=%d audits=%llu failures=%llu failed=%d\n",
        spu_float_native_available(),__atomic_load_n(&g_spu_float_native,__ATOMIC_RELAXED),validate,
        __atomic_load_n(&audits,__ATOMIC_RELAXED),
        __atomic_load_n(&failures,__ATOMIC_RELAXED),
        __atomic_load_n(&failed,__ATOMIC_RELAXED));
}
static u128 validate_result(u128 result,u128 a,u128 b,u128 c,unsigned op) {
    if (!validate) return result;
    u128 expected;
    for (unsigned i=0;i<4;++i)
        expected._u32[i]=op==0 ? spu_float_add(a._u32[i],b._u32[i]) :
            op==1 ? spu_float_mul(a._u32[i],b._u32[i]) : spu_float_madd(a._u32[i],b._u32[i],c._u32[i]);
    __atomic_fetch_add(&audits,1,__ATOMIC_RELAXED);
    if (memcmp(&result,&expected,sizeof(result))) {
        __atomic_fetch_add(&failures,1,__ATOMIC_RELAXED);
        if (!__atomic_exchange_n(&failed,1,__ATOMIC_RELAXED))
            fprintf(stderr,"[spu-float-native] output mismatch; disabling native arithmetic\n");
        __atomic_store_n(&g_spu_float_native,-1,__ATOMIC_RELEASE);
    }
    return expected;
}
/* RelWithDebInfo uses /Ob1: these small helpers otherwise become calls across
 * the target-specific kernel boundary, spilling vectors and vzeroupper-ing. */
static inline __attribute__((always_inline)) __m128i canonical(__m128i x) {
    __m128i exponent=_mm_and_si128(x,_mm_set1_epi32(0x7f800000));
    return _mm_andnot_si128(_mm_cmpeq_epi32(exponent,_mm_setzero_si128()),x);
}
static inline __attribute__((always_inline)) __m128i flush(__m128i x) { return canonical(x); }
#define NATIVE __attribute__((target("avx512f")))
#define ROUND (_MM_FROUND_TO_ZERO|_MM_FROUND_NO_EXC)
/* Extended-range lanes and validation are rare. Keep the ordinary path in
 * registers and spill to memory only for them; the inputs reaching the scalar
 * reference are the original (uncanonicalized) operands, as before. */
static __attribute__((noinline)) __m128 __vectorcall finish(__m128 av,__m128 bv,__m128 cv,
                                                           __m128 fast,int slow,unsigned op) {
    u128 a,b,c,r;
    _mm_storeu_ps(a._f32,av); _mm_storeu_ps(b._f32,bv); _mm_storeu_ps(c._f32,cv); _mm_storeu_ps(r._f32,fast);
    for (int i=0;i<4;++i) if (slow&(1<<i))
        r._u32[i]=op==0 ? spu_float_add(a._u32[i],b._u32[i]) :
            op==1 ? spu_float_mul(a._u32[i],b._u32[i]) : spu_float_madd(a._u32[i],b._u32[i],c._u32[i]);
    if (validate) r=validate_result(r,a,b,op==2 ? c : (u128){0},op);
    return _mm_loadu_ps(r._f32);
}
NATIVE __m128 __vectorcall spu_float_native_add_ps(__m128 av,__m128 bv) {
    const __m128i aa=canonical(_mm_castps_si128(av)),bb=canonical(_mm_castps_si128(bv));
    const __m128i em=_mm_set1_epi32(0x7f800000),limit=_mm_set1_epi32(0x7e800000);
    const int slow=_mm_movemask_ps(_mm_castsi128_ps(_mm_or_si128(
        _mm_cmpgt_epi32(_mm_and_si128(aa,em),limit),
        _mm_cmpgt_epi32(_mm_and_si128(bb,em),limit))));
    __m512 result=_mm512_maskz_add_round_ps(15,_mm512_castps128_ps512(_mm_castsi128_ps(aa)),
        _mm512_castps128_ps512(_mm_castsi128_ps(bb)),ROUND);
    const __m128 fast=_mm_castsi128_ps(flush(_mm_castps_si128(_mm512_castps512_ps128(result))));
    if (__builtin_expect(!(slow|validate),1)) return fast;
    return finish(av,bv,_mm_setzero_ps(),fast,slow,0);
}
NATIVE __m128 __vectorcall spu_float_native_mul_ps(__m128 av,__m128 bv) {
    const __m128i aa=canonical(_mm_castps_si128(av)),bb=canonical(_mm_castps_si128(bv));
    const __m128i em=_mm_set1_epi32(0xff);
    __m128i ea=_mm_and_si128(_mm_srli_epi32(aa,23),em);
    __m128i eb=_mm_and_si128(_mm_srli_epi32(bb,23),em);
    __m128i unsafe=_mm_or_si128(_mm_cmpeq_epi32(ea,em),_mm_cmpeq_epi32(eb,em));
    unsafe=_mm_or_si128(unsafe,_mm_cmpgt_epi32(_mm_add_epi32(ea,eb),_mm_set1_epi32(379)));
    const int slow=_mm_movemask_ps(_mm_castsi128_ps(unsafe));
    __m512 result=_mm512_maskz_mul_round_ps(15,_mm512_castps128_ps512(_mm_castsi128_ps(aa)),
        _mm512_castps128_ps512(_mm_castsi128_ps(bb)),ROUND);
    const __m128 fast=_mm_castsi128_ps(flush(_mm_castps_si128(_mm512_castps512_ps128(result))));
    if (__builtin_expect(!(slow|validate),1)) return fast;
    return finish(av,bv,_mm_setzero_ps(),fast,slow,1);
}
NATIVE __m128 __vectorcall spu_float_native_madd_ps(__m128 av,__m128 bv,__m128 cv) {
    const __m128i aa=canonical(_mm_castps_si128(av)),bb=canonical(_mm_castps_si128(bv)),cc=canonical(_mm_castps_si128(cv));
    const __m128i em=_mm_set1_epi32(0xff);
    __m128i ea=_mm_and_si128(_mm_srli_epi32(aa,23),em);
    __m128i eb=_mm_and_si128(_mm_srli_epi32(bb,23),em);
    __m128i ec=_mm_and_si128(_mm_srli_epi32(cc,23),em);
    __m128i unsafe=_mm_or_si128(_mm_cmpeq_epi32(ea,em),_mm_cmpeq_epi32(eb,em));
    unsafe=_mm_or_si128(unsafe,_mm_cmpgt_epi32(ec,_mm_set1_epi32(253)));
    unsafe=_mm_or_si128(unsafe,_mm_cmpgt_epi32(_mm_add_epi32(ea,eb),_mm_set1_epi32(379)));
    const int slow=_mm_movemask_ps(_mm_castsi128_ps(unsafe));
    __m512 result=_mm512_maskz_fmadd_round_ps(15,_mm512_castps128_ps512(_mm_castsi128_ps(aa)),
        _mm512_castps128_ps512(_mm_castsi128_ps(bb)),_mm512_castps128_ps512(_mm_castsi128_ps(cc)),ROUND);
    const __m128 fast=_mm_castsi128_ps(flush(_mm_castps_si128(_mm512_castps512_ps128(result))));
    if (__builtin_expect(!(slow|validate),1)) return fast;
    return finish(av,bv,cv,fast,slow,2);
}
/* csflt: signed integer -> float scaled by 2^scale, truncating. A truncating
 * conversion is exact spu_float_pack rounding, and the power-of-two scale only
 * moves the exponent: biased <= 0 flushes to zero and > 255 saturates to the
 * largest SPU magnitude, as spu_float_pack does. No lane needs the scalar path. */
NATIVE __m128 __vectorcall spu_float_native_csflt_ps(__m128 av,int scale) {
    const __m128i bits=_mm_castps_si128(_mm512_castps512_ps128(
        _mm512_cvt_roundepi32_ps(_mm512_castsi128_si512(_mm_castps_si128(av)),ROUND)));
    if (!scale) return _mm_castsi128_ps(bits);
    const __m128i e=_mm_and_si128(_mm_srli_epi32(bits,23),_mm_set1_epi32(255));
    const __m128i ne=_mm_add_epi32(e,_mm_set1_epi32(scale));
    const __m128i zero=_mm_or_si128(_mm_cmpeq_epi32(e,_mm_setzero_si128()),
        _mm_cmpgt_epi32(_mm_set1_epi32(1),ne));
    const __m128i over=_mm_cmpgt_epi32(ne,_mm_set1_epi32(255));
    const __m128i scaled=_mm_add_epi32(bits,_mm_set1_epi32((int)((uint32_t)scale<<23)));
    const __m128i saturated=_mm_or_si128(_mm_and_si128(bits,_mm_set1_epi32((int)0x80000000u)),
        _mm_set1_epi32(0x7fffffff));
    return _mm_castsi128_ps(_mm_andnot_si128(zero,_mm_blendv_epi8(scaled,saturated,over)));
}

/* AVX2/FMA tier. Same lane classification and fallbacks as the AVX-512
 * kernels above; only the rounding of ordinary lanes differs in method:
 * - add: round-to-nearest sum plus its exact error (TwoSum). Toward zero is
 *   the nearest sum, or the next value toward zero when the error points the
 *   other way.
 * - mul: the product of two floats is exact in double precision; clearing
 *   the 29 low mantissa bits truncates it to float, and the conversion of a
 *   value that is already a float is exact in any rounding mode.
 * - madd: the exact double product plus c with TwoSum, truncated as for mul
 *   and stepped toward zero when the sum sits on a float and its error points
 *   the other way.
 * Results below the normal range flush to zero, as the AVX-512 kernels'
 * canonicalization does. add and madd rely on round-to-nearest without
 * FTZ/DAZ; another MXCSR mode sends the whole vector to the reference. */
#define NATIVE2 __attribute__((target("avx2,fma")))
static inline __attribute__((always_inline)) int nearest_mode(void) {
    return (_mm_getcsr()&0xe040u)==0;   /* RC, FTZ, DAZ clear */
}
/* Step lanes toward zero where e is nonzero and opposite in sign to s. */
static inline __attribute__((always_inline)) __m128i toward_zero(__m128i s,__m128i e) {
    const __m128i opposite=_mm_srai_epi32(_mm_xor_si128(s,e),31);
    const __m128i nonzero=_mm_xor_si128(_mm_cmpeq_epi32(_mm_slli_epi32(e,1),_mm_setzero_si128()),
        _mm_set1_epi32(-1));
    return _mm_add_epi32(s,_mm_and_si128(opposite,nonzero));
}
/* A double that holds an exact value, truncated toward zero to float. Values
 * below the float normal range become zero. */
static inline __attribute__((always_inline)) NATIVE2 __m256d truncate_float(__m256d x) {
    const __m256d low=_mm256_castsi256_pd(_mm256_set1_epi64x(~0x1fffffffll));
    const __m256d magnitude=_mm256_castsi256_pd(_mm256_set1_epi64x(0x7fffffffffffffffll));
    const __m256d tiny=_mm256_cmp_pd(_mm256_and_pd(x,magnitude),_mm256_set1_pd(0x1p-126),_CMP_LT_OQ);
    return _mm256_andnot_pd(tiny,_mm256_and_pd(x,low));
}
static inline __attribute__((always_inline)) __m128i lane_mask(int bits) {
    const __m128i select=_mm_setr_epi32(1,2,4,8);
    return _mm_cmpeq_epi32(_mm_and_si128(_mm_set1_epi32(bits),select),select);
}
NATIVE2 __m128 __vectorcall spu_float_native2_add_ps(__m128 av,__m128 bv) {
    const __m128i aa=canonical(_mm_castps_si128(av)),bb=canonical(_mm_castps_si128(bv));
    const __m128i em=_mm_set1_epi32(0x7f800000),limit=_mm_set1_epi32(0x7e800000);
    int slow=_mm_movemask_ps(_mm_castsi128_ps(_mm_or_si128(
        _mm_cmpgt_epi32(_mm_and_si128(aa,em),limit),
        _mm_cmpgt_epi32(_mm_and_si128(bb,em),limit))));
    if (__builtin_expect(!nearest_mode(),0)) slow=15;
    const __m128 a=_mm_castsi128_ps(aa),b=_mm_castsi128_ps(bb);
    const __m128 s=_mm_add_ps(a,b),bp=_mm_sub_ps(s,a);
    const __m128 e=_mm_add_ps(_mm_sub_ps(a,_mm_sub_ps(s,bp)),_mm_sub_ps(b,bp));
    const __m128 fast=_mm_castsi128_ps(flush(toward_zero(_mm_castps_si128(s),_mm_castps_si128(e))));
    if (__builtin_expect(!(slow|validate),1)) return fast;
    return finish(av,bv,_mm_setzero_ps(),fast,slow,0);
}
NATIVE2 __m128 __vectorcall spu_float_native2_mul_ps(__m128 av,__m128 bv) {
    const __m128i aa=canonical(_mm_castps_si128(av)),bb=canonical(_mm_castps_si128(bv));
    const __m128i em=_mm_set1_epi32(0xff);
    __m128i ea=_mm_and_si128(_mm_srli_epi32(aa,23),em);
    __m128i eb=_mm_and_si128(_mm_srli_epi32(bb,23),em);
    __m128i unsafe=_mm_or_si128(_mm_cmpeq_epi32(ea,em),_mm_cmpeq_epi32(eb,em));
    unsafe=_mm_or_si128(unsafe,_mm_cmpgt_epi32(_mm_add_epi32(ea,eb),_mm_set1_epi32(379)));
    const int slow=_mm_movemask_ps(_mm_castsi128_ps(unsafe));
    const __m256d p=_mm256_mul_pd(_mm256_cvtps_pd(_mm_castsi128_ps(aa)),_mm256_cvtps_pd(_mm_castsi128_ps(bb)));
    const __m128 fast=_mm_castsi128_ps(flush(_mm_castps_si128(_mm256_cvtpd_ps(truncate_float(p)))));
    if (__builtin_expect(!(slow|validate),1)) return fast;
    return finish(av,bv,_mm_setzero_ps(),fast,slow,1);
}
NATIVE2 __m128 __vectorcall spu_float_native2_madd_ps(__m128 av,__m128 bv,__m128 cv) {
    const __m128i aa=canonical(_mm_castps_si128(av)),bb=canonical(_mm_castps_si128(bv)),cc=canonical(_mm_castps_si128(cv));
    const __m128i em=_mm_set1_epi32(0xff);
    __m128i ea=_mm_and_si128(_mm_srli_epi32(aa,23),em);
    __m128i eb=_mm_and_si128(_mm_srli_epi32(bb,23),em);
    __m128i ec=_mm_and_si128(_mm_srli_epi32(cc,23),em);
    __m128i unsafe=_mm_or_si128(_mm_cmpeq_epi32(ea,em),_mm_cmpeq_epi32(eb,em));
    unsafe=_mm_or_si128(unsafe,_mm_cmpgt_epi32(ec,_mm_set1_epi32(253)));
    unsafe=_mm_or_si128(unsafe,_mm_cmpgt_epi32(_mm_add_epi32(ea,eb),_mm_set1_epi32(379)));
    int slow=_mm_movemask_ps(_mm_castsi128_ps(unsafe));
    if (__builtin_expect(!nearest_mode(),0)) slow=15;
    const __m256d p=_mm256_mul_pd(_mm256_cvtps_pd(_mm_castsi128_ps(aa)),_mm256_cvtps_pd(_mm_castsi128_ps(bb)));
    const __m256d c=_mm256_cvtps_pd(_mm_castsi128_ps(cc));
    const __m256d s=_mm256_add_pd(p,c),cp=_mm256_sub_pd(s,p);
    const __m256d e=_mm256_add_pd(_mm256_sub_pd(p,_mm256_sub_pd(s,cp)),_mm256_sub_pd(c,cp));
    const __m256d t=truncate_float(s);
    /* t == s: the sum is already a float, so a nonzero error of the other
     * sign moves the exact value below it in magnitude. */
    const int on_float=_mm256_movemask_pd(_mm256_cmp_pd(t,s,_CMP_EQ_OQ));
    const int nonzero=_mm256_movemask_pd(_mm256_cmp_pd(e,_mm256_setzero_pd(),_CMP_NEQ_OQ));
    const int opposite=_mm256_movemask_pd(_mm256_xor_pd(s,e));
    const int step=on_float&nonzero&opposite;
    __m128i bits=_mm_castps_si128(_mm256_cvtpd_ps(t));
    if (__builtin_expect(step,0)) bits=_mm_add_epi32(bits,lane_mask(step));
    const __m128 fast=_mm_castsi128_ps(flush(bits));
    if (__builtin_expect(!(slow|validate),1)) return fast;
    return finish(av,bv,cv,fast,slow,2);
}
/* As spu_float_native_csflt_ps: an int32 is exact in double precision and
 * truncation to float is spu_float_pack's rounding. */
NATIVE2 __m128 __vectorcall spu_float_native2_csflt_ps(__m128 av,int scale) {
    const __m256d low=_mm256_castsi256_pd(_mm256_set1_epi64x(~0x1fffffffll));
    const __m128i bits=_mm_castps_si128(_mm256_cvtpd_ps(_mm256_and_pd(
        _mm256_cvtepi32_pd(_mm_castps_si128(av)),low)));
    if (!scale) return _mm_castsi128_ps(bits);
    const __m128i e=_mm_and_si128(_mm_srli_epi32(bits,23),_mm_set1_epi32(255));
    const __m128i ne=_mm_add_epi32(e,_mm_set1_epi32(scale));
    const __m128i zero=_mm_or_si128(_mm_cmpeq_epi32(e,_mm_setzero_si128()),
        _mm_cmpgt_epi32(_mm_set1_epi32(1),ne));
    const __m128i over=_mm_cmpgt_epi32(ne,_mm_set1_epi32(255));
    const __m128i scaled=_mm_add_epi32(bits,_mm_set1_epi32((int)((uint32_t)scale<<23)));
    const __m128i saturated=_mm_or_si128(_mm_and_si128(bits,_mm_set1_epi32((int)0x80000000u)),
        _mm_set1_epi32(0x7fffffff));
    return _mm_castsi128_ps(_mm_andnot_si128(zero,_mm_blendv_epi8(scaled,saturated,over)));
}

#else
int spu_float_native_available(void) { return 0; }
int spu_float_native_set_mode(int requested) { (void)requested; return 0; }
void spu_float_native_update(void) {}
void spu_float_native_summary(void) {}
u128 spu_float_native_add(u128 a,u128 b) { u128 r; for(int i=0;i<4;++i) r._u32[i]=spu_float_add(a._u32[i],b._u32[i]); return r; }
u128 spu_float_native_mul(u128 a,u128 b) { u128 r; for(int i=0;i<4;++i) r._u32[i]=spu_float_mul(a._u32[i],b._u32[i]); return r; }
u128 spu_float_native_madd(u128 a,u128 b,u128 c) { u128 r; for(int i=0;i<4;++i) r._u32[i]=spu_float_madd(a._u32[i],b._u32[i],c._u32[i]); return r; }
u128 spu_float_native_csflt(u128 a,int scale) { u128 r; for(int i=0;i<4;++i) { uint32_t v=a._u32[i],sign=v&0x80000000u; r._u32[i]=spu_float_pack(sign ? 0u-v : v,scale,sign); } return r; }
#endif
