// SPDX-License-Identifier: MIT
#include "workers.h"

#include <dispatch/dispatch.h>
#include <pthread.h>
#include <sys/sysctl.h>

#include <algorithm>
#include <atomic>

#include "ee_float.h"

void thread_start(const char *name, ThreadIs kind, bool sums)
{
    pthread_setname_np(name);
    pthread_set_qos_class_self_np(kind == ThreadIs::on_time ? QOS_CLASS_USER_INTERACTIVE : QOS_CLASS_UTILITY, 0);
    if (sums) ee::host_mode();
}

int run_slots()
{
    static const int slots = [] {
        int fast = 0;
        size_t size = sizeof fast;
        if (sysctlbyname("hw.perflevel0.logicalcpu", &fast, &size, nullptr, 0)) fast = 4;
        return std::clamp(fast, 1, 8);
    }();
    return slots;
}

void run_pieces(int count, void (*work)(void *, int, int), void *what)
{
    const int slots = std::min(count, run_slots());
    if (slots < 2) {
        for (int i = 0; i < count; i++) work(what, i, 0);
        return;
    }
    struct Job {
        void (*work)(void *, int, int);
        void *what;
        int count;
        std::atomic<int> next{0};
    } job{work, what, count};
    dispatch_apply_f((size_t)slots, DISPATCH_APPLY_AUTO, &job, [](void *p, size_t slot) {
        Job &j = *(Job *)p;
        const uint64_t before = ee::host_mode();        // a thread of the system's: it gets its own float mode back
        for (int i; (i = j.next.fetch_add(1, std::memory_order_relaxed)) < j.count;) j.work(j.what, i, (int)slot);
        ee::restore_mode(before);
    });
}
