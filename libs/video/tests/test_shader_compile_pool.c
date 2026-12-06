/* Background HLSL compile pool: results must be byte-identical to the
 * synchronous compile, ownership must transfer exactly once, and stopping
 * with queued or running work must neither leak nor crash.
 *
 * clang-cl /W0 /O1 test_shader_compile_pool.c /link d3dcompiler.lib */
#include "../rsx_shader_compile_pool.h"
#include <stdio.h>

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; \
    fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

#define SHADERS 24
static char sources[SHADERS][512];
static uint32_t stages[SHADERS];

static uint64_t hash_of(const char* s, uint32_t n)
{
    uint64_t h = 1469598103934665603ull;
    for (uint32_t i = 0; i < n; i++) { h ^= (unsigned char)s[i]; h *= 1099511628211ull; }
    return h;
}

static void make_sources(void)
{
    for (int i = 0; i < SHADERS; i++) {
        stages[i] = (i & 1) ? 'P' : 'V';
        if (stages[i] == 'V')
            snprintf(sources[i], sizeof sources[i],
                "cbuffer C:register(b0){float4 c[8];};"
                "float4 main(float4 p:ATTR0,uint id:SV_VertexID):SV_Position{"
                "float4 r=p;[loop]for(uint k=0;k<%d;k++)r=r*c[k&7]+sin(r+k);"
                "return r+float4(%d,0,0,1);}", 4 + i, i);
        else
            snprintf(sources[i], sizeof sources[i],
                "Texture2D t:register(t0);SamplerState s:register(s0);"
                "float4 main(float4 p:SV_Position,float4 u:TEXCOORD0):SV_Target{"
                "float4 r=t.Sample(s,u.xy);[unroll]for(int k=0;k<%d;k++)r=r*r+%d.0;"
                "return r;}", 2 + i % 5, i);
    }
}

static int same(ID3DBlob* a, ID3DBlob* b)
{
    return a && b && a->lpVtbl->GetBufferSize(a) == b->lpVtbl->GetBufferSize(b) &&
        memcmp(a->lpVtbl->GetBufferPointer(a), b->lpVtbl->GetBufferPointer(b),
               a->lpVtbl->GetBufferSize(a)) == 0;
}

static ID3DBlob* reference[SHADERS];
static int stored[SHADERS], stored_failures;
static const char broken[] = "float4 main():SV_Target{return undefined_name;}";

static void store(void* user, uint32_t stage, const char* source, uint32_t length,
                  uint64_t hash, HRESULT hr, ID3DBlob* code)
{
    (void)user; (void)hash;
    for (int i = 0; i < SHADERS; i++) {
        if (stages[i] != stage || strlen(sources[i]) != length ||
            memcmp(sources[i], source, length)) continue;
        CHECK(SUCCEEDED(hr) && same(code, reference[i]), "drained result %d differs", i);
        stored[i]++;
        return;
    }
    if (length == sizeof broken - 1 && !memcmp(source, broken, length)) {
        CHECK(FAILED(hr) && !code, "failed compile drained with code");
        stored_failures++;
        return;
    }
    CHECK(0, "drained an unknown source");
}

static void wait_for_workers(rsx_shader_compile_pool* pool, uint64_t compiles)
{
    for (int spin = 0; spin < 20000; spin++) {
        AcquireSRWLockShared(&pool->lock);
        const uint64_t done = pool->stats.worker_compiles;
        ReleaseSRWLockShared(&pool->lock);
        if (done >= compiles) return;
        Sleep(1);
    }
    CHECK(0, "workers did not finish %llu compiles", (unsigned long long)compiles);
}

int main(void)
{
    make_sources();
    for (int i = 0; i < SHADERS; i++) {
        ID3DBlob* errors = NULL;
        const HRESULT hr = rsx_shader_compile_stage(stages[i], sources[i],
            (uint32_t)strlen(sources[i]), &reference[i], &errors);
        CHECK(SUCCEEDED(hr), "reference compile %d failed: %s", i,
              errors ? (const char*)errors->lpVtbl->GetBufferPointer(errors) : "?");
        if (errors) errors->lpVtbl->Release(errors);
    }

    /* An inert pool owns nothing; callers then compile inline. */
    {
        rsx_shader_compile_pool pool;
        CHECK(rsx_shader_compile_pool_start(&pool, 0) == 0, "zero-thread pool started workers");
        CHECK(!rsx_shader_compile_pool_submit(&pool, 'V', sources[0],
              (uint32_t)strlen(sources[0]), 1), "inert pool accepted work");
        ID3DBlob* code = NULL; HRESULT hr = S_OK;
        CHECK(!rsx_shader_compile_pool_take(&pool, 'V', sources[0],
              (uint32_t)strlen(sources[0]), 1, &code, NULL, &hr), "inert pool owned work");
    }

    /* Submit everything, take in reverse: queued jobs are stolen and compiled
     * inline, running ones waited for, done ones handed over; all identical. */
    {
        rsx_shader_compile_pool pool;
        CHECK(rsx_shader_compile_pool_start(&pool, 4) == 4, "pool did not start 4 workers");
        for (int i = 0; i < SHADERS; i++) {
            const uint32_t n = (uint32_t)strlen(sources[i]);
            CHECK(rsx_shader_compile_pool_submit(&pool, stages[i], sources[i], n, hash_of(sources[i], n)),
                  "submit %d refused", i);
        }
        const uint32_t n0 = (uint32_t)strlen(sources[0]);
        CHECK(rsx_shader_compile_pool_submit(&pool, stages[0], sources[0], n0, hash_of(sources[0], n0)),
              "duplicate submit refused");
        CHECK(pool.job_count == SHADERS && pool.stats.duplicates == 1, "duplicate created a job");
        /* Same text, other stage: a distinct job. */
        CHECK(!rsx_shader_compile_pool_take(&pool, 'P', sources[0], n0, hash_of(sources[0], n0),
              &(ID3DBlob*){NULL}, NULL, &(HRESULT){S_OK}), "stage was not part of identity");
        for (int i = SHADERS - 1; i >= 0; i--) {
            const uint32_t n = (uint32_t)strlen(sources[i]);
            ID3DBlob *code = NULL, *errors = NULL; HRESULT hr = E_FAIL;
            CHECK(rsx_shader_compile_pool_take(&pool, stages[i], sources[i], n, hash_of(sources[i], n),
                  &code, &errors, &hr), "take %d not owned", i);
            CHECK(SUCCEEDED(hr) && same(code, reference[i]), "pool result %d differs", i);
            if (code) code->lpVtbl->Release(code);
            if (errors) errors->lpVtbl->Release(errors);
            CHECK(!rsx_shader_compile_pool_take(&pool, stages[i], sources[i], n, hash_of(sources[i], n),
                  &code, NULL, &hr), "take %d owned twice", i);
        }
        CHECK(pool.job_count == 0 && !pool.jobs, "jobs left after taking all");
        const rsx_shader_compile_pool_stats* st = &pool.stats;
        CHECK(st->taken_done + st->taken_waited + st->taken_stolen == SHADERS,
              "take accounting %llu+%llu+%llu", (unsigned long long)st->taken_done,
              (unsigned long long)st->taken_waited, (unsigned long long)st->taken_stolen);
        rsx_shader_compile_pool_stop(&pool);
        rsx_shader_compile_pool_release(&pool);
    }

    /* Untaken results drain to the store with identical bytecode; failures
     * drain with no code; a failing take reports the compiler diagnostic. */
    {
        rsx_shader_compile_pool pool;
        rsx_shader_compile_pool_start(&pool, 3);
        for (int i = 0; i < SHADERS; i++) {
            const uint32_t n = (uint32_t)strlen(sources[i]);
            rsx_shader_compile_pool_submit(&pool, stages[i], sources[i], n, hash_of(sources[i], n));
        }
        rsx_shader_compile_pool_submit(&pool, 'P', broken, sizeof broken - 1, 7);
        wait_for_workers(&pool, SHADERS + 1);
        memset(stored, 0, sizeof stored);
        CHECK(rsx_shader_compile_pool_drain(&pool, store, NULL) == SHADERS + 1, "drain count");
        for (int i = 0; i < SHADERS; i++) CHECK(stored[i] == 1, "result %d drained %d times", i, stored[i]);
        CHECK(stored_failures == 1, "failed compile drained %d times", stored_failures);
        CHECK(rsx_shader_compile_pool_drain(&pool, store, NULL) == 0, "second drain found jobs");

        rsx_shader_compile_pool_submit(&pool, 'P', broken, sizeof broken - 1, 7);
        ID3DBlob *code = NULL, *errors = NULL; HRESULT hr = S_OK;
        CHECK(rsx_shader_compile_pool_take(&pool, 'P', broken, sizeof broken - 1, 7, &code, &errors, &hr),
              "broken take not owned");
        CHECK(FAILED(hr) && !code && errors, "broken shader did not fail with diagnostics");
        if (errors) errors->lpVtbl->Release(errors);
        rsx_shader_compile_pool_stop(&pool);
        rsx_shader_compile_pool_release(&pool);
    }

    /* Stop with work queued and running: queued work is dropped, finished
     * work stays drainable, and nothing is owned afterwards. */
    {
        rsx_shader_compile_pool pool;
        rsx_shader_compile_pool_start(&pool, 2);
        for (int round = 0; round < 4; round++)
            for (int i = 0; i < SHADERS; i++) {
                char variant[600];
                const int n = snprintf(variant, sizeof variant, "%s//%d", sources[i], round);
                rsx_shader_compile_pool_submit(&pool, stages[i], variant, (uint32_t)n, round * 100 + i);
            }
        rsx_shader_compile_pool_stop(&pool);
        CHECK(!pool.queue_head && pool.thread_count == 0, "stop left a queue or workers");
        for (rsx_compile_job* job = pool.jobs; job; job = job->next)
            CHECK(job->state == RSX_COMPILE_DONE, "stop kept an unfinished job");
        const uint32_t n0 = (uint32_t)strlen(sources[0]);
        CHECK(!rsx_shader_compile_pool_submit(&pool, 'V', sources[0], n0, 1), "stopped pool accepted work");
        rsx_shader_compile_pool_drain(&pool, NULL, NULL);
        CHECK(!pool.jobs && pool.job_count == 0, "drain after stop left jobs");
        rsx_shader_compile_pool_release(&pool);
    }

    for (int i = 0; i < SHADERS; i++) if (reference[i]) reference[i]->lpVtbl->Release(reference[i]);
    if (failures) { fprintf(stderr, "test_shader_compile_pool: %d failure(s)\n", failures); return 1; }
    printf("test_shader_compile_pool: ok\n");
    return 0;
}
