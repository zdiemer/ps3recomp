/*
 * ps3recomp - background HLSL compile pool for the live D3D12 renderer.
 *
 * FXC is single-threaded per call and a scene entry can need dozens of new
 * shaders in one frame (Haze deck: 91 compiles, 5.5 s, in three frames). The
 * renderer queues the shaders it predicts a frame will need; workers compile
 * them concurrently and the renderer takes each result when its draw arrives.
 *
 * Every compile, queued or inline, goes through rsx_shader_compile_stage, so
 * the bytecode is identical to the former synchronous path. The pool only
 * owns sources and results; caches and disk storage stay with the caller's
 * thread. Windows only (D3DCompile).
 */
#ifndef RSX_SHADER_COMPILE_POOL_H
#define RSX_SHADER_COMPILE_POOL_H

#include <windows.h>
#include <d3dcompiler.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define RSX_SHADER_COMPILE_POOL_MAX_THREADS 16u
#define RSX_SHADER_COMPILE_POOL_MAX_JOBS 1024u

/* stage is 'V' (vs_5_0) or 'P' (ps_5_0). Same names and flags as always. */
static HRESULT rsx_shader_compile_stage(uint32_t stage, const char* source, uint32_t length,
                                        ID3DBlob** code, ID3DBlob** errors)
{
    *code = NULL;
    if (errors) *errors = NULL;
    return D3DCompile(source, length, stage == 'V' ? "xvs" : "xps", NULL, NULL, "main",
                      stage == 'V' ? "vs_5_0" : "ps_5_0", 0, 0, code, errors);
}

typedef enum {
    RSX_COMPILE_QUEUED = 0,
    RSX_COMPILE_RUNNING,
    RSX_COMPILE_DONE
} rsx_compile_job_state;

typedef struct rsx_compile_job {
    struct rsx_compile_job* next;       /* every job the pool owns */
    struct rsx_compile_job* next_queued;
    uint32_t stage, length;
    uint64_t hash;
    char* source;
    rsx_compile_job_state state;
    HRESULT hr;
    ID3DBlob* code;
    ID3DBlob* errors;
} rsx_compile_job;

typedef struct rsx_shader_compile_pool_stats {
    uint64_t submitted, duplicates, rejected;
    uint64_t taken_done, taken_waited, taken_stolen;
    uint64_t drained, worker_compiles;
} rsx_shader_compile_pool_stats;

typedef struct rsx_shader_compile_pool {
    SRWLOCK lock;
    CONDITION_VARIABLE work, done;
    rsx_compile_job* jobs;
    rsx_compile_job *queue_head, *queue_tail;
    uint32_t job_count;
    HANDLE threads[RSX_SHADER_COMPILE_POOL_MAX_THREADS];
    uint32_t thread_count;
    int stopping;
    rsx_shader_compile_pool_stats stats;
} rsx_shader_compile_pool;

static rsx_compile_job* rsx_compile_pool_find_locked(rsx_shader_compile_pool* pool, uint32_t stage,
                                                     const char* source, uint32_t length,
                                                     uint64_t hash, rsx_compile_job*** link)
{
    rsx_compile_job** at = &pool->jobs;
    for (rsx_compile_job* job = pool->jobs; job; at = &job->next, job = job->next) {
        if (job->stage == stage && job->hash == hash && job->length == length &&
            memcmp(job->source, source, length) == 0) {
            if (link) *link = at;
            return job;
        }
    }
    return NULL;
}

static void rsx_compile_job_free(rsx_compile_job* job)
{
    if (job->code) job->code->lpVtbl->Release(job->code);
    if (job->errors) job->errors->lpVtbl->Release(job->errors);
    free(job->source);
    free(job);
}

static void rsx_compile_pool_unqueue_locked(rsx_shader_compile_pool* pool, rsx_compile_job* job)
{
    rsx_compile_job* previous = NULL;
    for (rsx_compile_job* q = pool->queue_head; q; previous = q, q = q->next_queued) {
        if (q != job) continue;
        if (previous) previous->next_queued = q->next_queued;
        else pool->queue_head = q->next_queued;
        if (pool->queue_tail == q) pool->queue_tail = previous;
        q->next_queued = NULL;
        return;
    }
}

static DWORD WINAPI rsx_compile_pool_worker(LPVOID parameter)
{
    rsx_shader_compile_pool* pool = (rsx_shader_compile_pool*)parameter;
    AcquireSRWLockExclusive(&pool->lock);
    for (;;) {
        while (!pool->stopping && !pool->queue_head)
            SleepConditionVariableSRW(&pool->work, &pool->lock, INFINITE, 0);
        if (pool->stopping) break;
        rsx_compile_job* job = pool->queue_head;
        pool->queue_head = job->next_queued;
        if (!pool->queue_head) pool->queue_tail = NULL;
        job->next_queued = NULL;
        job->state = RSX_COMPILE_RUNNING;
        ReleaseSRWLockExclusive(&pool->lock);
        ID3DBlob *code = NULL, *errors = NULL;
        const HRESULT hr = rsx_shader_compile_stage(job->stage, job->source, job->length,
                                                    &code, &errors);
        AcquireSRWLockExclusive(&pool->lock);
        job->hr = hr;
        job->code = code;
        job->errors = errors;
        job->state = RSX_COMPILE_DONE;
        pool->stats.worker_compiles++;
        WakeAllConditionVariable(&pool->done);
    }
    ReleaseSRWLockExclusive(&pool->lock);
    return 0;
}

/* Returns the number of workers started; 0 leaves the pool inert, and every
 * call below then reports "not queued" so callers compile inline. */
static uint32_t rsx_shader_compile_pool_start(rsx_shader_compile_pool* pool, uint32_t threads)
{
    memset(pool, 0, sizeof(*pool));
    InitializeSRWLock(&pool->lock);
    InitializeConditionVariable(&pool->work);
    InitializeConditionVariable(&pool->done);
    if (threads > RSX_SHADER_COMPILE_POOL_MAX_THREADS) threads = RSX_SHADER_COMPILE_POOL_MAX_THREADS;
    for (uint32_t i = 0; i < threads; i++) {
        HANDLE thread = CreateThread(NULL, 0, rsx_compile_pool_worker, pool, 0, NULL);
        if (!thread) break;
        pool->threads[pool->thread_count++] = thread;
    }
    return pool->thread_count;
}

/* Queues one compile unless the same source is already owned. Returns 1 when
 * the source is now owned by the pool (new or duplicate), 0 otherwise. */
static int rsx_shader_compile_pool_submit(rsx_shader_compile_pool* pool, uint32_t stage,
                                          const char* source, uint32_t length, uint64_t hash)
{
    if (!pool->thread_count) return 0;
    AcquireSRWLockExclusive(&pool->lock);
    if (rsx_compile_pool_find_locked(pool, stage, source, length, hash, NULL)) {
        pool->stats.duplicates++;
        ReleaseSRWLockExclusive(&pool->lock);
        return 1;
    }
    rsx_compile_job* job = NULL;
    if (pool->job_count < RSX_SHADER_COMPILE_POOL_MAX_JOBS)
        job = (rsx_compile_job*)calloc(1, sizeof(*job));
    if (job) job->source = (char*)malloc(length ? length : 1u);
    if (!job || !job->source) {
        if (job) free(job);
        pool->stats.rejected++;
        ReleaseSRWLockExclusive(&pool->lock);
        return 0;
    }
    memcpy(job->source, source, length);
    job->stage = stage;
    job->length = length;
    job->hash = hash;
    job->state = RSX_COMPILE_QUEUED;
    job->next = pool->jobs;
    pool->jobs = job;
    pool->job_count++;
    if (pool->queue_tail) pool->queue_tail->next_queued = job;
    else pool->queue_head = job;
    pool->queue_tail = job;
    pool->stats.submitted++;
    WakeConditionVariable(&pool->work);
    ReleaseSRWLockExclusive(&pool->lock);
    return 1;
}

/* Takes ownership of the result for this exact source. A job still queued is
 * compiled on the calling thread at once rather than waiting its turn; a
 * running one is waited for. Returns 0 when the pool does not own the source. */
static int rsx_shader_compile_pool_take(rsx_shader_compile_pool* pool, uint32_t stage,
                                        const char* source, uint32_t length, uint64_t hash,
                                        ID3DBlob** code, ID3DBlob** errors, HRESULT* hr)
{
    if (!pool->thread_count) return 0;
    AcquireSRWLockExclusive(&pool->lock);
    rsx_compile_job** link = NULL;
    rsx_compile_job* job = rsx_compile_pool_find_locked(pool, stage, source, length, hash, &link);
    if (!job) {
        ReleaseSRWLockExclusive(&pool->lock);
        return 0;
    }
    if (job->state == RSX_COMPILE_QUEUED) {
        rsx_compile_pool_unqueue_locked(pool, job);
        *link = job->next;
        pool->job_count--;
        pool->stats.taken_stolen++;
        ReleaseSRWLockExclusive(&pool->lock);
        *hr = rsx_shader_compile_stage(stage, source, length, code, errors);
        free(job->source);
        free(job);
        return 1;
    }
    if (job->state == RSX_COMPILE_RUNNING) {
        pool->stats.taken_waited++;
        while (job->state != RSX_COMPILE_DONE)
            SleepConditionVariableSRW(&pool->done, &pool->lock, INFINITE, 0);
        /* Other takers never remove a job they did not find, and drains only
         * remove DONE jobs on the owning thread, so the link is re-found. */
        job = rsx_compile_pool_find_locked(pool, stage, source, length, hash, &link);
        if (!job) {
            ReleaseSRWLockExclusive(&pool->lock);
            return 0;
        }
    } else {
        pool->stats.taken_done++;
    }
    *link = job->next;
    pool->job_count--;
    ReleaseSRWLockExclusive(&pool->lock);
    *hr = job->hr;
    *code = job->code;
    if (errors) *errors = job->errors;
    else if (job->errors) job->errors->lpVtbl->Release(job->errors);
    job->code = job->errors = NULL;
    rsx_compile_job_free(job);
    return 1;
}

/* Hands every finished, untaken result to `store` (bytecode NULL on failure;
 * the callee does not take ownership) and frees it. Returns jobs drained. */
typedef void (*rsx_shader_compile_pool_store_fn)(void* user, uint32_t stage, const char* source,
                                                 uint32_t length, uint64_t hash, HRESULT hr,
                                                 ID3DBlob* code);
static uint32_t rsx_shader_compile_pool_drain(rsx_shader_compile_pool* pool,
                                              rsx_shader_compile_pool_store_fn store, void* user)
{
    if (!pool->jobs) return 0;
    rsx_compile_job* finished = NULL;
    AcquireSRWLockExclusive(&pool->lock);
    rsx_compile_job** at = &pool->jobs;
    while (*at) {
        rsx_compile_job* job = *at;
        if (job->state != RSX_COMPILE_DONE) { at = &job->next; continue; }
        *at = job->next;
        job->next = finished;
        finished = job;
        pool->job_count--;
    }
    ReleaseSRWLockExclusive(&pool->lock);
    uint32_t count = 0;
    while (finished) {
        rsx_compile_job* job = finished;
        finished = job->next;
        if (store) store(user, job->stage, job->source, job->length, job->hash, job->hr,
                         SUCCEEDED(job->hr) ? job->code : NULL);
        rsx_compile_job_free(job);
        count++;
    }
    AcquireSRWLockExclusive(&pool->lock);
    pool->stats.drained += count;
    ReleaseSRWLockExclusive(&pool->lock);
    return count;
}

/* Stops the workers: queued work is abandoned, running compiles finish and
 * their results stay drainable. Submit and take report "not owned" after. */
static void rsx_shader_compile_pool_stop(rsx_shader_compile_pool* pool)
{
    if (!pool->thread_count) return;
    AcquireSRWLockExclusive(&pool->lock);
    pool->stopping = 1;
    WakeAllConditionVariable(&pool->work);
    ReleaseSRWLockExclusive(&pool->lock);
    WaitForMultipleObjects(pool->thread_count, pool->threads, TRUE, INFINITE);
    for (uint32_t i = 0; i < pool->thread_count; i++) CloseHandle(pool->threads[i]);
    pool->thread_count = 0;
    rsx_compile_job** at = &pool->jobs;
    while (*at) {
        rsx_compile_job* job = *at;
        if (job->state == RSX_COMPILE_DONE) { at = &job->next; continue; }
        *at = job->next;
        rsx_compile_job_free(job);
        pool->job_count--;
    }
    pool->queue_head = pool->queue_tail = NULL;
}

/* Frees every remaining result. Call after stop. */
static void rsx_shader_compile_pool_release(rsx_shader_compile_pool* pool)
{
    while (pool->jobs) {
        rsx_compile_job* job = pool->jobs;
        pool->jobs = job->next;
        rsx_compile_job_free(job);
    }
    pool->job_count = 0;
}

#endif
