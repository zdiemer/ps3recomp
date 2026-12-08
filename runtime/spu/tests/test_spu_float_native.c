#include "../spu_float_native.c"
#include <xmmintrin.h>
#include <windows.h>
#include <assert.h>
#include <stdio.h>
static uint32_t seed=0x631df028;
static uint32_t random_word(void) { seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed; }
static unsigned long long checks;
static void verify(u128 a,u128 b,u128 c) {
    const unsigned before=_mm_getcsr();
    u128 actual[9]={spu_float_native_add(a,b),spu_float_native_mul(a,b),spu_float_native_madd(a,b,c),
        spu_fa(a,b),spu_fs(a,b),spu_fm(a,b),spu_fma(a,b,c),spu_fms(a,b,c),spu_fnms(a,b,c)};
    /* The AVX-512 tier suppresses exceptions, so MXCSR is untouched. The
     * AVX2/FMA tier may set the sticky exception flags (bits 0-5), as any host
     * float arithmetic does; nothing reads them. Its control bits must hold. */
    const unsigned flags=spu_float_native_active() ? 0u : 0x3fu;
    assert((_mm_getcsr()&~flags)==(before&~flags));
    for (unsigned i=0;i<4;++i) {
        const uint32_t av=a._u32[i],bv=b._u32[i],cv=c._u32[i];
        uint32_t want[]={spu_float_add(av,bv),spu_float_mul(av,bv),spu_float_madd(av,bv,cv),
            spu_float_add(av,bv),spu_float_add(av,bv^0x80000000u),spu_float_mul(av,bv),
            spu_float_madd(av,bv,cv),spu_float_madd(av,bv,cv^0x80000000u),spu_float_madd(av^0x80000000u,bv,cv)};
        for(unsigned op=0;op<9;++op) {
            if (want[op]!=actual[op]._u32[i]) {
                fprintf(stderr,"FAIL op=%u a=%08x b=%08x c=%08x expected=%08x actual=%08x mxcsr=%x\n",op,a._u32[i],b._u32[i],c._u32[i],want[op],actual[op]._u32[i],before);
                abort();
            }
            ++checks;
        }
    }
}
static void verify_fi(void) {
    static const uint32_t edges[]={0,1,0x3ff,0x7ffff,0x00800000u,0x00800001u,0x008003ffu,0x00fffc00u,
        0x00ffffffu,0x7f7fffffu,0x7f800000u,0x7fffffffu,0x80800000u,0xffffffffu,0x80000000u,0x017ffc00u};
    for (unsigned n=0;n<2000000;++n) {
        u128 a,b; for (unsigned l=0;l<4;++l) {
            a._u32[l]=n<64 ? edges[(n+l)&15] : random_word();
            b._u32[l]=n<64 ? edges[(n>>2)&15] : random_word();
        }
        const u128 actual=spu_fi(a,b),want=spu_fi_ref(a,b);
        for (unsigned l=0;l<4;++l) {
            if (want._u32[l]!=actual._u32[l]) {
                fprintf(stderr,"FAIL fi a=%08x b=%08x expected=%08x actual=%08x\n",a._u32[l],b._u32[l],want._u32[l],actual._u32[l]);
                abort();
            }
            ++checks;
        }
    }
}
static void verify_csflt(void) {
    static const uint32_t edges[]={0,1,0xffffffffu,0x7fffffffu,0x80000000u,0x00ffffffu,0x01000001u,0xff000001u};
    for (int i8=0;i8<256;++i8) for (unsigned n=0;n<64;++n) {
        u128 a; for (unsigned l=0;l<4;++l) a._u32[l]=n<2 ? edges[(n*4+l)&7] : random_word()>>(random_word()&31);
        const u128 actual=spu_csflt(a,i8);
        for (unsigned l=0;l<4;++l) {
            const uint32_t v=a._u32[l],sign=v&0x80000000u,want=spu_float_pack(sign ? 0u-v : v,i8-155,sign);
            if (want!=actual._u32[l]) {
                fprintf(stderr,"FAIL csflt i8=%d v=%08x expected=%08x actual=%08x\n",i8,v,want,actual._u32[l]);
                abort();
            }
            ++checks;
        }
    }
}
static uint64_t cycles(void) { ULONG64 n; assert(QueryThreadCycleTime(GetCurrentThread(),&n));return n; }
static volatile uint32_t sink;
/* Operands whose exact result sits next to a float: b near -a for add, c
 * near -a*b for madd, and products near the normal range's lower edge. These
 * are where a toward-zero correction is off by one; random words rarely are. */
static uint32_t near_word(void) {
    const uint32_t e=96+random_word()%64;   /* exponents near 1.0 */
    return (random_word()&0x80000000u)|e<<23|(random_word()&0x7fffffu);
}
static void verify_near(void) {
    for (unsigned n=0;n<400000;++n) {
        u128 a,b,c;
        for (unsigned l=0;l<4;++l) {
            const uint32_t x=near_word(),y=near_word();
            const int jitter=(int)(random_word()%9)-4;
            float fx,fy; memcpy(&fx,&x,4); memcpy(&fy,&y,4);
            const float product=fx*fy;
            uint32_t p; memcpy(&p,&product,4);
            a._u32[l]=x;
            switch (n%4) {
            case 0: b._u32[l]=(x^0x80000000u)+jitter; c._u32[l]=near_word(); break;   /* add cancels */
            case 1: b._u32[l]=y; c._u32[l]=(p^0x80000000u)+jitter; break;            /* madd cancels */
            case 2: b._u32[l]=y; c._u32[l]=p+jitter; break;                          /* madd doubles */
            default: /* products near 2^-126, plus small addends */
                b._u32[l]=(random_word()&0x80000000u)|(254-((x>>23)&255)-(random_word()%3))<<23|(random_word()&0x7fffffu);
                c._u32[l]=(random_word()&0x80000000u)|(1+random_word()%3)<<23|(random_word()&0x7fffffu);
            }
        }
        verify(a,b,c);
    }
}
static void verify_tier(void) {
    const uint32_t edge[]={0,1,0x007fffff,0x00800000,0x00800001,0x3f7fffff,0x3f800000,0x3f800001,0x7effffff,0x7f000000,0x7f7fffff,0x7f800000,0x7fffffff,0x80000000,0x80000001,0xbf800000,0xff800000,0xffffffff};
    const unsigned saved=_mm_getcsr();
    for (unsigned mode=0;mode<8;++mode) {
        _mm_setcsr((saved&~(0x6000u|0x8040u))|((mode&3)<<13)|(mode&4?0x8040u:0));
        for (unsigned i=0;i<18;++i) for (unsigned j=0;j<18;++j) for(unsigned k=0;k<18;++k) {
            u128 a,b,c; for(unsigned l=0;l<4;++l) { a._u32[l]=edge[i];b._u32[l]=edge[j];c._u32[l]=edge[k]; } verify(a,b,c);
        }
        for (unsigned i=0;i<250000;++i) {
            u128 a,b,c;for(unsigned l=0;l<4;++l) { a._u32[l]=random_word();b._u32[l]=random_word();c._u32[l]=random_word(); }
            verify(a,b,c);
        }
        if (mode==0 || mode==4) verify_near();
        verify_csflt();
    }
    _mm_setcsr(saved);
}
int main(void) {
    const int tier=spu_float_native_available();
    printf("Native float tier=%d (AVX-512F=%d, AVX2/FMA=%d)\n",tier,supported,supported2); if (!tier) {
        assert(!spu_float_native_set_mode(1) && !spu_float_native_enabled());
        puts("Native float: unsupported CPU/OS retains scalar fallback; hardware oracle skipped");return 0;
    }
    if (supported) {
        assert(spu_float_native_set_mode(1)==1 && spu_float_native_active());
        verify_tier();
        printf("AVX-512 tier: %llu lane comparisons passed\n",checks);
    }
    if (supported2) {
        const int avx512=supported; supported=0;
        assert(spu_float_native_set_mode(1)==2 && spu_float_native_enabled() && !spu_float_native_active());
        const unsigned long long before=checks;
        verify_tier();
        printf("AVX2/FMA tier: %llu lane comparisons passed\n",checks-before);
        supported=avx512;
    }
    const unsigned saved=_mm_getcsr();
    assert(!spu_float_native_set_mode(0));
    verify_csflt();
    verify_fi();
    u128 zero={0};verify(zero,zero,zero);
    assert(spu_float_native_set_mode(1));
    _mm_setcsr(saved); printf("%llu independent hardware/reference lane comparisons passed\n",checks);
    u128 a,b,c;for (unsigned l=0;l<4;++l) { a._u32[l]=0x3f800000+l*173;b._u32[l]=0x3c23d70a+l*37;c._u32[l]=0x3f000000+l*17; }
    u128 factors[256],offsets[256];
    for(unsigned n=0;n<256;++n) for(unsigned lane=0;lane<4;++lane) {
        factors[n]._u32[lane]=0x3d000000|(random_word()&0x7fffff);
        offsets[n]._u32[lane]=0x3f000000|(random_word()&0x7fffff);
    }
    /* mode 0: scalar reference, 1: best native tier, 2: AVX2/FMA tier. */
    for (unsigned run=0;run<4;++run) for(unsigned mode=0;mode<3;++mode) {
        if (mode==2 && !supported2) continue;
        const int avx512=supported;
        if (mode==2) supported=0;
        if (mode) spu_float_native_set_mode(1);
        const unsigned repeats=2000000;uint64_t begin=cycles();
        for(unsigned i=0;i<repeats;++i) {
            if (mode) a=spu_float_native_madd(a,factors[i&255],offsets[i&255]); else for(unsigned l=0;l<4;++l) a._u32[l]=spu_float_madd(a._u32[l],factors[i&255]._u32[l],offsets[i&255]._u32[l]);
        }
        sink=a._u32[0]^a._u32[1]^a._u32[2]^a._u32[3]; printf("run=%u mode=%u cycles/vector=%.3f\n",run,mode,(double)(cycles()-begin)/repeats);
        supported=avx512; spu_float_native_set_mode(1);
    }
    // Deliberate corruption must publish the scalar result and latch failure.
#ifdef SPU_FLOAT_NATIVE_HOST
    validate=1; u128 bad={0};bad._u32[0]=1;
    u128 corrected=validate_result(bad,zero,zero,zero,0);
    assert(!memcmp(&corrected,&zero,sizeof(zero)) && failures==1 && audits==1);
    assert(!spu_float_native_active() && !spu_float_native_set_mode(1));
    puts("Native float audit: corruption replaced with scalar output; failure cannot be re-enabled");
#endif
}
