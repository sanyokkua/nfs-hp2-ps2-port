// SPDX-License-Identifier: MIT
#include "sound_out.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>

#include "spu2.h"
#include "workers.h"

namespace {

const int *volume_now;
FILE *recording;
u32 recorded;                                   // bytes

void write_header()
{
    constexpr u32 rate = spu2::RATE;
    const u32 header[11] = {0x46464952, 36 + recorded, 0x45564157, 0x20746D66, 16, 1 | 2 << 16, rate, rate * 4, 4 | 16 << 16, 0x61746164, recorded};
    rewind(recording);
    fwrite(header, sizeof header, 1, recording);
    fseek(recording, 0, SEEK_END);
}

void record(const s16 *stereo, int frames)
{
    constexpr u32 second = spu2::RATE * 4;
    fwrite(stereo, 4, (size_t)frames, recording);
    const u32 before = recorded;
    recorded += (u32)frames * 4;
    if (before / second != recorded / second) write_header();      // a file that can be played whenever the program ends
}

void fill(s16 *stereo, int frames)
{
    spu2::render(stereo, frames);
    if (recording) record(stereo, frames);
    if (const int volume = *volume_now; volume < 100)
        for (int i = 0; i < frames * 2; i++) stereo[i] = (s16)(stereo[i] * volume / 100);
}

void run_unheard()
{
    thread_start("sound", ThreadIs::on_time);
    constexpr int frames = spu2::RATE / 100;
    s16 unheard[frames * 2];
    for (auto next = std::chrono::steady_clock::now();; std::this_thread::sleep_until(next)) {
        fill(unheard, frames);
        next += std::chrono::milliseconds(10);
    }
}

}   // namespace

void sound_start(const int &volume)
{
    static std::once_flag once;
    std::call_once(once, [&] {
        volume_now = &volume;
        if (const char *file = getenv("HP2_WAVOUT"); file && (recording = fopen(file, "wb"))) write_header();
        if (getenv("HP2_NOAUDIO") || !sound_device_open(fill)) std::thread(run_unheard).detach();
    });
}
