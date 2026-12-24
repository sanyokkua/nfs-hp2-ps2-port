// The processor's cores, who runs where, and the pool of workers (cores.h).
#include "cores.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <vector>

#include "phase.h"

extern FILE *g_hle_log;
void ee_float_mode_here();              // the EE's rounding, for a thread that does the game's sums (ps2.cpp)

namespace {

// ---- the pool --------------------------------------------------------------------------------------
// A job is jobs_run's own, on its stack. A worker takes hold of it under the lock (users) and lets go when it finds no more pieces;
// jobs_run takes the job away under the lock and leaves when the pieces are done and no worker holds it. So a worker that wakes late
// finds no job, or the next one whole: never the next job's pieces by the last job's counter.
struct Job {
    void (*fn)(void *, int, int);
    void *ctx;
    int count;
    std::atomic<int> next{0};           // the next piece to take
    std::atomic<int> left{0};           // pieces not finished yet
    int users = 0;                      // workers holding the job (under the pool's lock)
};
struct Pool {
    std::mutex lock;
    std::condition_variable wake, done;
    Job *job = nullptr;
    unsigned generation = 0;            // counts the jobs: a worker that has seen this one sleeps till the next
    int workers = 0;
    std::atomic<bool> busy{false};      // a job is being run: jobs_run inside a piece does its pieces in place
} g_pool;

void take_pieces(Job &job, int slot)
{
    for (;;) {
        const int i = job.next.fetch_add(1, std::memory_order_relaxed);
        if (i >= job.count) return;
        job.fn(job.ctx, i, slot);
        job.left.fetch_sub(1, std::memory_order_acq_rel);
    }
}

void place_worker(int slot);

void worker(int slot)
{
    char name[24];
    snprintf(name, sizeof name, "worker %d", slot);
    phase_thread(name);
    place_worker(slot);
    ee_float_mode_here();
    unsigned seen = 0;
    for (;;) {
        Job *job;
        {
            std::unique_lock<std::mutex> hold(g_pool.lock);
            g_pool.wake.wait(hold, [&] { return g_pool.generation != seen; });
            seen = g_pool.generation;
            job = g_pool.job;
            if (!job) continue;         // over before this worker woke
            job->users++;
        }
        take_pieces(*job, slot);
        {
            std::lock_guard<std::mutex> hold(g_pool.lock);
            job->users--;
        }
        g_pool.done.notify_all();
    }
}

}   // namespace

int cores_workers() { return g_pool.workers; }

void jobs_run(int count, void (*fn)(void *ctx, int index, int slot), void *ctx)
{
    if (count <= 0) return;
    if (!g_pool.workers || count == 1 || g_pool.busy.exchange(true)) {
        for (int i = 0; i < count; i++) fn(ctx, i, 0);
        return;
    }
    Job job;
    job.fn = fn;
    job.ctx = ctx;
    job.count = count;
    job.left.store(count, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> hold(g_pool.lock);
        g_pool.job = &job;
        g_pool.generation++;
    }
    g_pool.wake.notify_all();
    take_pieces(job, 0);
    {
        std::unique_lock<std::mutex> hold(g_pool.lock);
        g_pool.job = nullptr;           // no worker takes hold of it from here on
        // the pieces a worker is still in, and the workers on their way out: short, so the wait is a look now and then, not a sleep
        while (job.left.load(std::memory_order_acquire) != 0 || job.users != 0) g_pool.done.wait_for(hold, std::chrono::microseconds(50));
    }
    g_pool.busy.store(false);
}

namespace {
void place_worker(int) {}
}
void cores_thread(CoreKind) {}
void cores_init()
{
    // Android (later): the cores' capacities are in /sys/devices/system/cpu/cpu<N>/cpu_capacity, the threads placed by sched_setaffinity
    int n = (int)std::thread::hardware_concurrency();
    g_pool.workers = n > 1 ? (n - 1 < 6 ? n - 1 : 6) : 0;
    for (int i = 1; i <= g_pool.workers; i++) std::thread(worker, i).detach();
}
