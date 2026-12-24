// SPDX-License-Identifier: MIT
// The I/O processor's kernel, as much of it as the sound driver uses. One lock stands for the processor: who holds it runs it. That is
// its own thread as a rule, and the game's thread for the length of a call, so that a call costs no change of threads.
#include "iop.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <utility>

#include "disc.h"
#include "iop_pages.h"
#include "workers.h"

namespace iop {

u8 g_memory[MEMORY];

namespace {

#define NOTE(...) (fprintf(g_hle_log, "iop: " __VA_ARGS__), fflush(g_hle_log))

using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
using std::chrono::microseconds;

constexpr double TICKS_IN_US = 36.864;
constexpr microseconds SHORT_WAIT(300);         // waits up to this long are not slept through
constexpr int TURN = 20000;                     // instructions
enum Error : u32 { NO_THREAD = (u32)-407, NO_SEMAPHORE = (u32)-408, NO_TIMER = (u32)-151, ALREADY_OFF = (u32)-102, FAILED = (u32)-1 };

microseconds ticks(u32 n) { return microseconds((s64)(n / TICKS_IN_US)); }

// ---- running code ---------------------------------------------------------------------------------------------------------------

struct NamedService {
    std::string name;
    Service run;
};
std::map<std::string, Service> known;           // all the kernel has
std::vector<NamedService> linked;               // those a module's stubs lead to, by the number in the stub
constexpr u32 STUB = 0x3Fu << 26;               // no instruction of the processor's; the low bits are the number

bool turn_over;

u32 make_stub(const std::string &name, Service run)
{
    linked.push_back({name, run});
    return STUB | (u32)(linked.size() - 1);
}

void run(Registers &c, int budget)
{
    turn_over = false;
    while (budget > 0 && !turn_over) {
        const u32 offset = c.pc - CODE_START;
        if (offset < CODE_SIZE) {
            c.pc = code_pages[offset / PAGE_SIZE](c, c.pc, budget);
        } else {
            c.pc = kernel_call(c, c.pc);
            budget--;
        }
    }
}

// Return addresses that lead back into the kernel, below the modules' memory.
constexpr u32 THREAD_ENDS = 0x1000, HANDLER_ENDS = 0x1008, SERVICE_ENDS = 0x1010, HANDLER_STACK = 0x8000, FIRST_MODULE = 0x60000, MEMORY_TOP = 0x1F0000;

// ---- memory ---------------------------------------------------------------------------------------------------------------------

std::map<u32, u32> blocks;                      // where, how long
u32 memory_low = FIRST_MODULE;

struct Gap { u32 start, end; };
std::vector<Gap> gaps()
{
    std::vector<Gap> found;
    u32 from = memory_low;
    for (const auto &[start, size] : blocks) {
        if (start > from) found.push_back({from, start});
        from = std::max(from, start + size);
    }
    if (from < MEMORY_TOP) found.push_back({from, MEMORY_TOP});
    return found;
}

enum Where : u32 { LOWEST, HIGHEST, THERE };
u32 allocate(u32 where, u32 size, u32 there = 0)
{
    size = (size + 255) & ~255u;
    u32 place = 0;
    for (const Gap &g : gaps()) {
        if (g.end - g.start < size) continue;
        if (where == THERE) {
            if (there >= g.start && there <= g.end - size) place = there;
            continue;
        }
        place = where == HIGHEST ? g.end - size : g.start;
        if (where == LOWEST) break;
    }
    if (place) blocks[place] = size;
    return place;
}

// ---- threads --------------------------------------------------------------------------------------------------------------------

struct Start {                                  // a module that starts
    int result = FAILED;
    bool done = false;
};
struct Call {                                   // from the game
    u32 function, send, send_size, receive, receive_size;
    bool done = false;
};
struct Server {
    u32 function, buffer, queue;
    std::deque<Call *> calls;
};

enum class State { asleep, ready, waits_semaphore, waits_time, serves };
struct Thread {
    int id = 0, priority = 0;
    u32 entry = 0, stack_top = 0;
    Registers regs = {};
    State state = State::asleep;
    u64 since = 0;                              // its place among the ready ones
    u32 semaphore = 0;
    Time until;
    u32 queue = 0, queue_stack = 0;             // while it serves
    Server *answering = nullptr;
    Start *starting = nullptr;
};
std::deque<Thread> threads;                     // by id - 1; none ever goes
Thread *current;                                // null in an interrupt handler
u64 ready_count;
u32 module_gp;

struct Semaphore { u32 count, most; };
std::vector<Semaphore> semaphores;              // by id - 1

template <class List> auto *by_id(List &list, u32 id) { return id - 1 < list.size() ? &list[id - 1] : nullptr; }

void wake(Thread &t)
{
    t.state = State::ready;
    t.since = ++ready_count;
    if (current && t.priority < current->priority) turn_over = true;
}

void wait(State why)
{
    current->state = why;
    turn_over = true;
}

Thread &create_thread(u32 entry, u32 stack, int priority)
{
    Thread &t = threads.emplace_back();
    t.id = (int)threads.size();
    t.entry = entry;
    t.priority = priority;
    stack = (stack + 255) & ~255u;
    t.stack_top = allocate(HIGHEST, stack) + stack - 16;
    return t;
}

void start_thread(Thread &t, u32 argument)
{
    t.regs = {};
    t.regs.pc = t.entry;
    t.regs.r[4] = argument;
    t.regs.r[28] = module_gp;
    t.regs.r[29] = t.stack_top;
    t.regs.r[31] = THREAD_ENDS;
    wake(t);
}

Thread *next_thread()
{
    Thread *best = nullptr;
    for (Thread &t : threads) {
        if (t.state != State::ready) continue;
        if (!best || t.priority < best->priority) best = &t;
        else if (t.priority == best->priority && (&t == current || (best != current && t.since < best->since))) best = &t;
    }
    return best;
}

// ---- interrupts and timers ------------------------------------------------------------------------------------------------------

struct Interrupt { u32 handler, a0, a1; };
std::deque<Interrupt> interrupts;
bool interrupts_off;

struct Timer {
    u32 period = 0, handler = 0, argument = 0;
    bool runs = false;
    Time next;
};
std::vector<Timer> timers;                      // by id - 1

u32 run_handler(const Interrupt &i)
{
    Registers c = {};
    c.pc = i.handler;
    c.r[4] = i.a0;
    c.r[5] = i.a1;
    c.r[28] = module_gp;
    c.r[29] = HANDLER_STACK;
    c.r[31] = HANDLER_ENDS;
    Thread *const interrupted = current;
    current = nullptr;
    for (int turns = 0; c.pc; turns++) {        // HANDLER_ENDS goes on at 0
        if (turns == 1000) {
            NOTE("the handler %06x does not end\n", i.handler);
            break;
        }
        run(c, 100000);
    }
    current = interrupted;
    return c.r[2];
}

void run_interrupts(Time now)
{
    for (Timer &t : timers) {
        if (interrupts_off) return;
        if (!t.runs || t.next > now) continue;
        const u32 period = run_handler({t.handler, t.argument, 0});
        if (!period) {
            t.runs = false;
            continue;
        }
        t.period = period;
        t.next = std::max(t.next + ticks(period), now - microseconds(100000));      // too far behind: not all at once
    }
    while (!interrupts.empty() && !interrupts_off) {
        const Interrupt next = interrupts.front();
        interrupts.pop_front();
        run_handler(next);
    }
}

// ---- the processor's turns ------------------------------------------------------------------------------------------------------

std::mutex processor;
std::condition_variable something_new;          // a call came, a call is answered, the processor is free
std::atomic<int> visitors;                      // threads of the game that want it
std::map<u32, Server> servers;                  // by the server's number

void give_calls()
{
    for (auto &[number, server] : servers) {
        if (server.calls.empty()) continue;
        for (Thread &t : threads) {
            if (t.state != State::serves || t.queue != server.queue) continue;
            const Call &call = *server.calls.front();
            if (server.buffer) copy_in(server.buffer, call.send, call.send_size);
            t.regs.pc = server.function;
            t.regs.r[4] = call.function;
            t.regs.r[5] = server.buffer;
            t.regs.r[6] = call.send_size;
            t.regs.r[29] = t.queue_stack;
            t.regs.r[31] = SERVICE_ENDS;
            t.answering = &server;
            wake(t);
            break;
        }
    }
}

// False when there was nothing to do.
bool take_turn()
{
    const Time now = Clock::now();
    give_calls();
    run_interrupts(now);
    for (Thread &t : threads)
        if (t.state == State::waits_time && t.until <= now) wake(t);
    current = next_thread();
    if (!current) return false;
    run(current->regs, TURN);
    return true;
}

Time next_event(Time now)
{
    Time next = now + microseconds(100000);
    for (const Timer &t : timers)
        if (t.runs) next = std::min(next, t.next);
    for (const Thread &t : threads)
        if (t.state == State::waits_time) next = std::min(next, t.until);
    return next;
}

// Runs the processor until `done`, sleeping while it has nothing to do.
template <class Done> void run_until(std::unique_lock<std::mutex> &held, bool visitor, Done done)
{
    while (!done()) {
        if (!visitor && visitors) {
            something_new.wait(held, [] { return visitors == 0; });
            continue;
        }
        if (take_turn()) continue;
        const Time now = Clock::now(), next = next_event(now);
        if (next - now > SHORT_WAIT) something_new.wait_until(held, next);
        else while (Clock::now() < next) {}
    }
}

struct Visit {
    std::unique_lock<std::mutex> held;
    Visit() { visitors++; held = std::unique_lock(processor); }
    ~Visit() { visitors--; held.unlock(); something_new.notify_all(); }
};

// ---- the kernel's functions -----------------------------------------------------------------------------------------------------

u32 thread_ends(Registers &c)
{
    if (current->starting) {
        current->starting->result = (int)c.r[2];
        current->starting->done = true;
        current->starting = nullptr;
    }
    wait(State::asleep);
    return 0;
}

u32 handler_ends(Registers &c)
{
    c.pc = 0;
    turn_over = true;
    return c.r[2];
}

u32 service_ends(Registers &c)
{
    Server &server = *current->answering;
    Call &call = *server.calls.front();
    server.calls.pop_front();
    if (const u32 answer = c.r[2]; answer && call.receive)
        if (const u8 *from = at(answer); from && (size_t)(from - g_memory) + call.receive_size <= MEMORY) copy_to_guest(call.receive, from, call.receive_size);
    call.done = true;
    current->answering = nullptr;
    wait(State::serves);
    something_new.notify_all();
    return 0;
}

std::string formatted(Registers &c)
{
    const std::string format = text(c.r[4]);
    std::string out;
    int next = 1;
    for (size_t i = 0; i < format.size(); i++) {
        if (format[i] != '%') {
            out += format[i];
            continue;
        }
        std::string part = "%";
        while (++i < format.size() && strchr("-+ #0123456789.lh", format[i]))
            if (format[i] != 'l' && format[i] != 'h') part += format[i];
        if (i >= format.size()) break;
        const char kind = format[i];
        part += kind;
        char made[300] = "";
        if (kind == '%') strcpy(made, "%");
        else if (kind == 's') snprintf(made, sizeof made, part.c_str(), text(argument(c, next++)).c_str());
        else if (strchr("dicuxXop", kind)) {
            if (kind == 'p') part.back() = 'x';
            snprintf(made, sizeof made, part.c_str(), argument(c, next++));
        }
        out += made;
    }
    return out;
}

u32 copy_text(u32 to, const std::string &s)
{
    for (size_t i = 0; i <= s.size(); i++) sb(to + (u32)i, i < s.size() ? (u8)s[i] : 0);
    return to;
}

u32 signal_semaphore(Registers &c)
{
    Semaphore *s = by_id(semaphores, c.r[4]);
    if (!s) return NO_SEMAPHORE;
    Thread *first = nullptr;
    for (Thread &t : threads)
        if (t.state == State::waits_semaphore && t.semaphore == c.r[4] && (!first || t.priority < first->priority)) first = &t;
    if (first) wake(*first);
    else if (s->count < s->most) s->count++;
    return 0;
}

template <u32 VALUE> u32 always(Registers &) { return VALUE; }

const struct { const char *name; Service run; } services[] = {
    {"AllocSysMemory", [](Registers &c) { return allocate(c.r[4], c.r[5], c.r[6]); }},
    {"FreeSysMemory", [](Registers &c) { return blocks.erase(c.r[4]) ? 0 : (u32)FAILED; }},
    {"QueryMaxFreeMemSize", [](Registers &) {
        u32 most = 0;
        for (const Gap &g : gaps()) most = std::max(most, g.end - g.start);
        return most;
    }},
    {"CpuSuspendIntr", [](Registers &c) {
        if (c.r[4]) sw(c.r[4], interrupts_off);
        return std::exchange(interrupts_off, true) ? (u32)ALREADY_OFF : 0;
    }},
    {"CpuResumeIntr", [](Registers &c) {
        interrupts_off = c.r[4] != 0;
        return 0u;
    }},

    {"CreateThread", [](Registers &c) {
        const u32 p = c.r[4];
        return (u32)create_thread(lw(p + 8), lw(p + 12), (int)lw(p + 16)).id;
    }},
    {"StartThread", [](Registers &c) {
        Thread *t = by_id(threads, c.r[4]);
        if (!t) return (u32)NO_THREAD;
        start_thread(*t, c.r[5]);
        return 0u;
    }},
    {"GetThreadId", [](Registers &) { return current ? (u32)current->id : 0; }},
    {"DelayThread", [](Registers &c) {
        if (current) {
            current->until = Clock::now() + microseconds(c.r[4]);
            wait(State::waits_time);
        }
        return 0u;
    }},
    {"USec2SysClock", [](Registers &c) {
        const u64 n = (u64)(c.r[4] * TICKS_IN_US);
        sw(c.r[5], (u32)n);
        sw(c.r[5] + 4, (u32)(n >> 32));
        return 0u;
    }},
    {"CreateSema", [](Registers &c) {
        semaphores.push_back({lw(c.r[4] + 8), lw(c.r[4] + 12)});
        return (u32)semaphores.size();
    }},
    {"SignalSema", signal_semaphore},
    {"iSignalSema", signal_semaphore},
    {"WaitSema", [](Registers &c) {
        Semaphore *s = by_id(semaphores, c.r[4]);
        if (!s) return (u32)NO_SEMAPHORE;
        if (s->count) {
            s->count--;
        } else if (current) {
            current->semaphore = c.r[4];
            wait(State::waits_semaphore);
        }
        return 0u;
    }},

    {"AllocHardTimer", [](Registers &) {
        timers.emplace_back();
        return (u32)timers.size();
    }},
    {"SetTimerHandler", [](Registers &c) {
        Timer *t = by_id(timers, c.r[4]);
        if (!t) return (u32)NO_TIMER;
        t->period = c.r[5], t->handler = c.r[6], t->argument = c.r[7];
        return 0u;
    }},
    {"SetupHardTimer", always<0>},
    {"StartHardTimer", [](Registers &c) {
        Timer *t = by_id(timers, c.r[4]);
        if (!t) return (u32)NO_TIMER;
        t->runs = t->period != 0;
        t->next = Clock::now() + ticks(t->period);
        return 0u;
    }},

    {"sceSifInit", always<0>},
    {"sceSifCheckInit", always<1>},
    {"sceSifInitRpc", always<0>},
    {"sceSifSetRpcQueue", always<0>},
    {"sceSifRegisterRpc", [](Registers &c) {
        servers[c.r[5]] = {c.r[6], c.r[7], argument(c, 6), {}};
        return 0u;
    }},
    {"sceSifRpcLoop", [](Registers &c) {
        current->queue = c.r[4];
        current->queue_stack = c.r[29];
        wait(State::serves);
        return 0u;
    }},
    {"sceSifSetDma", [](Registers &c) {
        for (u32 i = 0; i < c.r[5]; i++) {
            const u32 d = c.r[4] + 16 * i, size = lw(d + 8);
            if (const u8 *from = at(lw(d)); from && (size_t)(from - g_memory) + size <= MEMORY) copy_to_guest(lw(d + 4), from, size);
        }
        return 1u;
    }},
    {"sceSifDmaStat", always<FAILED>},          // it is over

    {"sceCdInit", always<1>},
    {"sceCdMmode", always<1>},
    {"sceCdDiskReady", always<2>},
    {"sceCdSync", always<0>},
    {"sceCdGetError", always<0>},
    {"sceCdSearchFile", always<0>},             // the game gives the places
    {"sceCdCallback", nullptr},
    {"sceCdRead", nullptr},
    {"sceCdSeek", nullptr},

    {"open", always<FAILED>},                   // a developer's machine
    {"close", always<FAILED>},
    {"read", always<FAILED>},
    {"lseek", always<FAILED>},

    {"printf", [](Registers &c) {
        std::string s = formatted(c);
        const u32 length = (u32)s.size();
        while (!s.empty() && s.back() == '\n') s.pop_back();
        if (!s.empty()) NOTE("%s\n", s.c_str());
        return length;
    }},
    {"memcpy", [](Registers &c) {
        for (u32 i = 0; i < c.r[6]; i++) sb(c.r[4] + i, lb(c.r[5] + i));
        return c.r[4];
    }},
    {"memset", [](Registers &c) {
        for (u32 i = 0; i < c.r[6]; i++) sb(c.r[4] + i, (u8)c.r[5]);
        return c.r[4];
    }},
    {"strlen", [](Registers &c) { return (u32)text(c.r[4]).size(); }},
    {"strcpy", [](Registers &c) { return copy_text(c.r[4], text(c.r[5])); }},
    {"strcat", [](Registers &c) {
        copy_text(c.r[4] + (u32)text(c.r[4]).size(), text(c.r[5]));
        return c.r[4];
    }},
    {"strncmp", [](Registers &c) { return (u32)strncmp(text(c.r[4]).c_str(), text(c.r[5]).c_str(), c.r[6]); }},
    {"strstr", [](Registers &c) {
        const size_t place = text(c.r[4]).find(text(c.r[5]));
        return place == std::string::npos ? 0 : c.r[4] + (u32)place;
    }},
};

u32 disc_handler;
enum : u32 { READ_DONE = 1, SEEK_DONE = 4 };

void add_disc_services()
{
    add_service("sceCdCallback", [](Registers &c) { return std::exchange(disc_handler, c.r[4]); });
    add_service("sceCdRead", [](Registers &c) {
        const u32 sector = c.r[4], count = c.r[5];
        u8 *to = at(c.r[6]);
        const bool ok = to && (u64)(to - g_memory) + (u64)count * disc::SECTOR <= MEMORY && disc::read(sector, count, to);
        raise(disc_handler, READ_DONE, 0);
        return (u32)ok;
    });
    add_service("sceCdSeek", [](Registers &) {
        raise(disc_handler, SEEK_DONE, 0);
        return 1u;
    });
}

// ---- modules --------------------------------------------------------------------------------------------------------------------

struct File {
    const std::vector<u8> &bytes;
    template <class T> T get(size_t at) const
    {
        T v = 0;
        if (at + sizeof v <= bytes.size()) memcpy(&v, &bytes[at], sizeof v);
        return v;
    }
    u32 word(size_t at) const { return get<u32>(at); }
    std::string name(size_t at) const
    {
        const size_t end = std::find(bytes.begin() + (s64)std::min(at, bytes.size()), bytes.end(), 0) - bytes.begin();
        return at < end ? std::string((const char *)&bytes[at], end - at) : std::string();
    }
};

void relocate(const File &f, u32 table, u32 size, u32 base)
{
    std::vector<u32> high;
    for (u32 i = table; i < table + size; i += 8) {
        const u32 place = base + f.word(i), kind = f.word(i + 4) & 0xFF, w = lw(place);
        if (kind == 2) sw(place, w + base);
        else if (kind == 4) sw(place, (w & 0xFC000000) | ((w + base / 4) & 0x03FFFFFF));
        else if (kind == 5) high.push_back(place);
        else if (kind == 6) {
            for (const u32 h : high) {
                const u32 whole = (lw(h) << 16) + (u32)(s16)w + base;
                sw(h, (lw(h) & 0xFFFF0000) | (whole + 0x8000) >> 16);
            }
            high.clear();
            sw(place, (w & 0xFFFF0000) | ((w + base) & 0xFFFF));
        }
    }
}

// The stubs of the import tables become calls of the kernel's functions.
void link_imports(const std::map<u32, std::string> &symbols, u32 base, u32 code)
{
    constexpr u32 TABLE = 0x41E00000, RETURN = 0x03E00008;
    for (u32 a = base; a < base + code; a += 4) {
        if (lw(a) != TABLE) continue;
        for (u32 stub = a + 20; lw(stub) == RETURN; stub += 8) {
            const auto symbol = symbols.find(stub - base);
            const std::string name = symbol != symbols.end() ? symbol->second : text(a + 12).substr(0, 8) + " " + std::to_string(lw(stub + 4) & 0xFFFF);
            const auto service = known.find(name);
            if (service == known.end()) NOTE("there is no %s\n", name.c_str());
            sw(stub, make_stub(name, service != known.end() ? service->second : always<0>));
        }
    }
}

bool is_translated(u32 base, u32 code)
{
    u32 sum = 0x811C9DC5;
    for (u32 i = 0; i < code; i++) sum = (sum ^ g_memory[base + i]) * 0x01000193;
    return base == CODE_START && code == CODE_SIZE && sum == CODE_SUM;
}

// The module into memory; its entry, or 0.
u32 load_module(const std::string &name, const std::vector<u8> &bytes)
{
    const File f{bytes};
    if (f.word(0) != 0x464C457F || f.get<u16>(16) != 0xFF80) return 0;
    const u32 base = memory_low;
    u32 about = 0, size = 0;
    for (u32 i = 0, h = f.word(28); i < f.get<u16>(44); i++, h += 32) {
        const u32 kind = f.word(h), from = f.word(h + 4), to = base + f.word(h + 8), in_file = f.word(h + 16);
        if (kind == 0x70000080) about = from;
        if (kind != 1) continue;
        size = f.word(h + 20);
        if ((u64)from + in_file > bytes.size() || in_file > size || (u64)to + size > MEMORY_TOP) return 0;
        memset(g_memory + to, 0, size);
        memcpy(g_memory + to, &bytes[from], in_file);
    }
    if (!about || !size) return 0;

    std::map<u32, std::string> symbols;
    const u32 sections = f.word(32);
    for (u32 i = 0, h = sections; i < f.get<u16>(48); i++, h += 40) {
        const u32 kind = f.word(h + 4), from = f.word(h + 16), length = f.word(h + 20);
        if (kind == 9) relocate(f, from, length, base);
        if (kind != 2) continue;
        const u32 names = f.word(sections + 40 * f.word(h + 24) + 16);
        for (u32 s = from; s < from + length; s += 16)
            if (f.word(s)) symbols[f.word(s + 4)] = f.name(names + f.word(s));
    }
    const u32 code = f.word(about + 12);
    if (!is_translated(base, code)) {
        NOTE("%s is not the module this build was made with: no sound\n", name.c_str());
        return 0;
    }
    link_imports(symbols, base, code);
    module_gp = base + f.word(about + 8);
    memory_low = (base + size + 0xFFF) & ~0xFFFu;
    return base + f.word(about + 4);
}

void begin()
{
    for (const auto &s : services)
        if (s.run) add_service(s.name, s.run);
    add_disc_services();
    add_sound_services();
    sw(THREAD_ENDS, make_stub("the end of a thread", thread_ends));
    sw(HANDLER_ENDS, make_stub("the end of a handler", handler_ends));
    sw(SERVICE_ENDS, make_stub("the end of a service", service_ends));
    std::thread([] {
        thread_start("sound driver", ThreadIs::on_time);
        std::unique_lock held(processor);
        run_until(held, false, [] { return false; });
    }).detach();
}

}   // namespace

// ---- for the translated code ----------------------------------------------------------------------------------------------------

u32 kernel_call(Registers &c, u32 pc)
{
    const u32 word = lw(pc), number = word & ~STUB;
    if ((word & STUB) != STUB || number >= linked.size()) return no_code(pc, word);
    c.pc = c.r[31];
    c.r[2] = linked[number].run(c);
    return c.pc;
}

u32 no_code(u32 pc, u32 word)
{
    NOTE("%08x at %06x cannot be run\n", word, pc);
    turn_over = true;
    return pc + 4;
}

u32 unanswered(const char *what, u32 a)
{
    static int said;
    if (said++ < 20) NOTE("a %s at %08x\n", what, a);
    return 0;
}

std::string text(u32 a)
{
    std::string s;
    while (const char ch = a ? (char)lb(a++) : 0) {
        s += ch;
        if (s.size() == 1024) break;
    }
    return s;
}

void add_service(const char *name, Service service) { known[name] = service; }

void raise(u32 handler, u32 a0, u32 a1)
{
    if (handler) interrupts.push_back({handler, a0, a1});
}

// ---- for the game's side --------------------------------------------------------------------------------------------------------

int start_module(const std::string &name, const std::vector<u8> &file)
{
    static std::once_flag begun;
    std::call_once(begun, begin);
    Visit visit;
    const u32 entry = load_module(name, file);
    if (!entry) return FAILED;
    Start start;
    Thread &t = create_thread(entry, 0x4000, 8);
    t.starting = &start;
    start_thread(t, 0);
    run_until(visit.held, true, [&] { return start.done; });
    return start.result;
}

bool serves(u32 server)
{
    Visit visit;
    return servers.count(server);
}

bool call(u32 server, u32 function, u32 send, u32 send_size, u32 receive, u32 receive_size)
{
    Visit visit;
    const auto to = servers.find(server);
    if (to == servers.end()) return false;
    Call call{function, send, send_size, receive, receive_size};
    to->second.calls.push_back(&call);
    run_until(visit.held, true, [&] { return call.done; });
    return true;
}

void copy_in(u32 to, u32 from, u32 size)
{
    if (u8 *p = at(to); p && (size_t)(p - g_memory) + size <= MEMORY) copy_from_guest(p, from, size);
}

}   // namespace iop
