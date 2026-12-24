// SPDX-License-Identifier: MIT
// The EE around the translated program: memory that is not main memory, interrupts, system calls, the system registers.
// The facts are in docs/clean-room/P2-ee-core.md.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <vector>

#include "hardware.h"
#include "ps2.h"
#include "workers.h"

using Clock = std::chrono::steady_clock;

FILE *g_hle_log = stderr;

// ---- memory
alignas(16384) u8 g_ram[BLOCK_SIZE + 64];
alignas(16384) u8 g_spr[SCRATCHPAD_SIZE + 64];
static u8 g_vu_memory[0x10000 + 64];
u32 g_ext_size;

bool ext_commit(u32 from, u32 bytes)
{
    const u64 end = ((u64)from + bytes + 0xFFFF) & ~0xFFFFull;
    if (!bytes || end > EXT_MAX) return false;
    g_ext_size = std::max(g_ext_size, (u32)end);
    return true;
}

u8 *host_far(u32 a)
{
    u32 physical;
    switch (a >> 28) {
    case 1: case 8: case 9: case 0xA: case 0xB: physical = a & 0x1FFFFFFF; break;      // itself, and the kernel's two views
    case 2: case 3:                                                                    // main memory uncached
        physical = a & 0x0FFFFFFF;
        if (physical - EXT_BASE >= g_ext_size) physical &= MAIN_SIZE - 1;
        break;
    default: return nullptr;
    }
    if (physical < MAIN_SIZE + g_ext_size) return g_ram + physical;
    if (physical - 0x11000000u < 0x10000u) return g_vu_memory + (physical - 0x11000000u);
    return nullptr;
}

// the first uses of a register nothing here answers for go to the log
static void unanswered(const char *what, u32 a, u64 v)
{
    static std::mutex lock;
    static std::vector<u32> told;
    std::lock_guard<std::mutex> hold(lock);
    if (std::find(told.begin(), told.end(), a) != told.end()) return;
    told.push_back(a);
    fprintf(g_hle_log, "ee: %s of register %08x (%llx): nothing there\n", what, a, (unsigned long long)v);
}

u64 load_far(u32 a, int bytes)
{
    u64 v = 0;
    if (const u8 *p = host_far(a)) memcpy(&v, p, (size_t)bytes);
    else if (!hardware_load(a, v)) unanswered("load", a, v = 0);
    return v;
}
void store_far(u32 a, u64 v, int bytes)
{
    if (u8 *p = host_far(a)) memcpy(p, &v, (size_t)bytes);
    else if (!hardware_store(a, v)) unanswered("store", a, v);
}
void store_far_quad(u32 a, u128 v)
{
    if (!hardware_store_quad(a, v)) unanswered("store", a, (u64)v);
}

void copy_to_guest(u32 to, const void *from, u32 size)
{
    for (u32 done = 0, part; done < size; done += part) {       // the places of a page lie together
        part = std::min(size - done, 4096 - ((to + done) & 4095));
        if (u8 *p = host(to + done)) memcpy(p, (const u8 *)from + done, part);
    }
}
void copy_from_guest(void *to, u32 from, u32 size)
{
    for (u32 done = 0, part; done < size; done += part) {
        part = std::min(size - done, 4096 - ((from + done) & 4095));
        if (const u8 *p = host(from + done)) memcpy((u8 *)to + done, p, part);
    }
}

// ---- functions
void ps2_fatal(const char *what, const Ctx &c, u32 pc)
{
    fprintf(stderr, "FATAL: %s (at %08x, called from %08x, stack %08x)\n", what, pc, c.r[31].w[0], c.r[29].w[0]);
    fflush(nullptr);
    exit(1);
}
void ps2_break(Ctx &c, u32 pc) { ps2_fatal("the game stopped itself", c, pc); }
void ps2_unimpl(Ctx &c, u32 pc, u32 word)
{
    char text[48];
    snprintf(text, sizeof text, "instruction %08x is not known", word);
    ps2_fatal(text, c, pc);
}

// A table with a place for every word from the first function to the last: a virtual call is one look.
void ps2_call(Ctx &c, u32 addr)
{
    static const u32 first = g_functable[0].addr, words = (g_functable[g_functable_size - 1].addr - first) / 4 + 1;
    static const std::vector<u16> place = [] {
        std::vector<u16> p(words);
        for (int i = 0; i < g_functable_size; i++) p[(g_functable[i].addr - first) / 4] = (u16)(i + 1);
        return p;
    }();
    const u32 word = (addr - first) / 4;
    const int at = word < words && !(addr & 3) ? place[word] : 0;
    if (!at) ps2_fatal("a call to an address where no function starts", c, addr);
    g_functable[at - 1].fn(c);
}

// ---- interrupts
volatile u32 g_irq_pending, g_dmac_pending;
static const u32 DMAC = 1u << 31;

struct Handlers {
    struct One { u32 function, argument; };
    std::vector<One> of[16];
    u32 enabled = 0;
};
static Handlers g_intc_handlers, g_dmac_handlers;
static bool g_taking;
bool g_interrupts_off;

static std::mutex g_sleep_lock;
static std::condition_variable g_awake;
static std::atomic<bool> g_asleep;

static void raise(u32 bits)
{
    __atomic_fetch_or(&g_irq_pending, bits, __ATOMIC_SEQ_CST);
    if (!g_asleep.load()) return;
    std::lock_guard<std::mutex> hold(g_sleep_lock);
    g_awake.notify_one();
}
void raise_intc(int cause) { raise(1u << cause); }
void raise_dmac(int channel)
{
    __atomic_fetch_or(&g_dmac_pending, 1u << channel, __ATOMIC_SEQ_CST);
    raise(DMAC);
}

void ps2_idle(Ctx &c)
{
    if (!g_irq_pending) {
        std::unique_lock<std::mutex> hold(g_sleep_lock);
        g_asleep = true;
        // the loop looks at its variable again whatever ends the wait; the time is a net for what no interrupt tells of
        g_awake.wait_for(hold, std::chrono::milliseconds(20), [] { return g_irq_pending != 0; });
        g_asleep = false;
    }
    if (g_irq_pending) ps2_take_interrupts(c);
}

static void run_handlers(Ctx &c, const Handlers &h, u32 pending)
{
    for (u32 cause = 0; cause < 16; cause++) {
        if (!(pending & h.enabled & 1u << cause)) continue;
        for (size_t i = 0; i < h.of[cause].size(); i++) {
            const Handlers::One one = h.of[cause][i];
            const Ctx saved = c;
            const bool off = g_interrupts_off;
            c.r[4].d[0] = cause;
            c.r[5].d[0] = sx32(one.argument);
            // Its frames go some way below the game's own: a function of the game reads words it left under its stack pointer
            // (elSetupLightContext's light directions).
            c.r[29].d[0] -= 0x400;
            ps2_call(c, one.function);
            c = saved;
            g_interrupts_off = off;
        }
    }
}
void ps2_take_interrupts(Ctx &c)
{
    if (g_taking || g_interrupts_off) return;
    g_taking = true;
    const u32 pending = __atomic_exchange_n(&g_irq_pending, 0u, __ATOMIC_SEQ_CST);
    run_handlers(c, g_intc_handlers, pending & 0xFFFF);
    if (pending & DMAC) run_handlers(c, g_dmac_handlers, __atomic_exchange_n(&g_dmac_pending, 0u, __ATOMIC_SEQ_CST));
    g_taking = false;
}
void ps2_interrupts_on(Ctx &c)
{
    g_interrupts_off = false;
    if (g_irq_pending) ps2_take_interrupts(c);
}
void ps2_interrupts_off() { g_interrupts_off = true; }

void ps2_start_vblank()
{
    std::thread([] {
        thread_start("vertical blank", ThreadIs::on_time);
        const char *asked = getenv("HP2_VBLANKUS");
        const auto period = asked ? std::chrono::nanoseconds(atoll(asked) * 1000) : std::chrono::nanoseconds(16683350);     // 1001/60000 s
        for (auto next = Clock::now() + period;; next += period) {
            std::this_thread::sleep_until(next);
            hardware_vblank();
            raise(1u << INTC_VBLANK_START | 1u << INTC_VBLANK_END);
        }
    }).detach();
}

// ---- system calls
static u32 add_handler(Handlers &h, u32 cause, u32 function, u32 argument)
{
    std::vector<Handlers::One> &list = h.of[cause & 15];
    list.push_back({function, argument});
    return (u32)list.size();
}

void ps2_syscall(Ctx &c, u32 pc)
{
    static u32 own[256];                                        // calls the program answers itself
    static u32 heap_end, stack_bottom = MAIN_SIZE - 0x4000;
    const u32 KERNEL_TABLE = 0x80010000;                        // where the library finds the kernel's table when it looks for it

    const s32 number = (s32)c.r[3].w[0];
    const u32 call = (u32)(number < 0 ? -number : number) & 255;
    const u32 a0 = c.r[4].w[0], a1 = c.r[5].w[0], a2 = c.r[6].w[0], a3 = c.r[7].w[0];
    if (own[call] && own[call] < 0x80000000u) return ps2_call(c, own[call]);

    u32 result = 0;
    switch (call) {
    case 0x10: result = add_handler(g_intc_handlers, a0, a1, a3); break;
    case 0x12: result = add_handler(g_dmac_handlers, a0, a1, a3); break;
    case 0x14: case 0x1A: g_intc_handlers.enabled |= 1u << (a0 & 15); result = 1; break;
    case 0x15: case 0x1B: g_intc_handlers.enabled &= ~(1u << (a0 & 15)); result = 1; break;
    case 0x16: case 0x1C: g_dmac_handlers.enabled |= 1u << (a0 & 15); result = 1; break;
    case 0x17: case 0x1D: g_dmac_handlers.enabled &= ~(1u << (a0 & 15)); result = 1; break;
    case 0x2F: result = 1; break;                               // the thread's number
    case 0x3C: {                                                // the main thread's stack: -1 is "at the end of memory"
        const u32 top = a1 == ~0u ? MAIN_SIZE : a1 + a2;
        stack_bottom = top - a2;
        result = top - 16;
        break;
    }
    case 0x3D: heap_end = a1 == ~0u ? stack_bottom : a0 + a1; result = a0; break;
    case 0x3E: result = heap_end; break;
    case 0x64: case 0x68: break;                                // caches
    case 0x74: own[a0 & 255] = a1; SW(KERNEL_TABLE + (a0 & 255) * 4, a1); break;
    case 0x79: break;
    case 0x7A: result = a0 == 4 ? 0x70000 : 0; break;           // the I/O processor is up
    case 0x7C: result = ~0u; break;                             // no debugger
    default:                                                    // interrupts, threads and semaphores the libraries set up and never need
        if (static u64 told[2]; !(told[number >> 6 & 1] >> (number & 63) & 1)) {
            told[number >> 6 & 1] |= 1ull << (number & 63);
            fprintf(g_hle_log, "ee: system call %02x at %08x is not known\n", number, pc);
        }
    }
    c.r[2].d[0] = sx32(result);
}

// ---- system registers
u32 ps2_mfc0(int reg)
{
    static const auto start = Clock::now();
    switch (reg) {
    case 9: return (u32)(std::chrono::nanoseconds(Clock::now() - start).count() * 294912 / 1000000);     // 294.912 MHz
    case 12: return g_interrupts_off ? 0 : 1u << 16;
    case 15: return 0x2E20;
    }
    return 0;
}

static u32 g_vu_start;
u32 ps2_cfc2(const Ctx &c, int reg)
{
    if (reg < 16) return c.vi[reg];
    switch (reg) {
    case 16: return c.vstatus;
    case 18: return c.vclip;
    case 21: return ee::bits(c.vi_i);
    case 22: return ee::bits(c.vq);
    case 27: return g_vu_start;
    }
    return 0;                                                   // 29: both vector units are idle
}
void ps2_ctc2(Ctx &c, int reg, u32 v)
{
    if (reg > 0 && reg < 16) c.vi[reg] = (u16)v;
    switch (reg) {
    case 16: c.vstatus = v; break;
    case 18: c.vclip = v & 0xFFFFFF; break;
    case 21: c.vi_i = ee::number(v); break;
    case 22: c.vq = ee::number(v); break;
    case 27: g_vu_start = v; break;
    }
}

// ---- the start
u32 ps2_load_elf(const u8 *file, size_t size)
{
    struct Header { u8 magic[16]; u16 type, machine; u32 version, entry, segments, sections, flags; u16 size, segment_size, segment_count; } h;
    struct Segment { u32 type, from, at, physical, in_file, in_memory, flags, align; } s;
    if (size < sizeof h) return 0;
    memcpy(&h, file, sizeof h);
    if (memcmp(h.magic, "\177ELF\1\1", 6)) return 0;
    for (u32 i = 0; i < h.segment_count; i++) {
        const u64 from = h.segments + (u64)i * h.segment_size;
        if (from + sizeof s > size) return 0;
        memcpy(&s, file + from, sizeof s);
        if (s.type != 1) continue;
        if ((u64)s.from + s.in_file > size || s.in_file > s.in_memory || (u64)s.at + s.in_memory > MAIN_SIZE) return 0;
        memcpy(g_ram + s.at, file + s.from, s.in_file);
        memset(g_ram + s.at + s.in_file, 0, s.in_memory - s.in_file);
    }
    return h.entry;
}

void ps2_reset(Ctx &c)
{
    memset(&c, 0, sizeof c);
    c.r[29].d[0] = MAIN_SIZE - 0x100;
    c.vf[0].f[3] = 1.0f;
}
