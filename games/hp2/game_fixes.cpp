// SPDX-License-Identifier: MIT
// Two places where the game stops itself on a machine that is not a PS2, and what is done about them.
#include <algorithm>
#include <chrono>
#include <string>
#include <thread>

#include "ps2.h"

// The game's assert (expression, file, line) tells nobody before it stops: the log gets it.
static std::string game_text(u32 at)
{
    std::string text;
    if (at >= MAIN_SIZE) return "?";
    for (char ch; text.size() < 100 && (ch = (char)LB(at + (u32)text.size())) >= ' ' && ch < 127;) text += ch;
    return text;
}
void HOOK_bAssertFail__FPCcT0i(Ctx &c, void (*orig)(Ctx &))
{
    fprintf(stderr, "the game's assert failed: %s, in %s line %d, called from %08x\n", game_text(c.r[4].w[0]).c_str(),
            game_text(c.r[5].w[0]).c_str(), (int)c.r[6].w[0], c.r[31].w[0]);
    fflush(stderr);
    orig(c);
}

// A sound that keeps its voices (an engine, a siren, music) asks bSnd_LockChannels for a run of the 48; bSample::LockVoice stops the game
// when there is none. A Mac loads a race seconds faster than a PS2, so the menu's last sounds may still hold theirs. They get up to half a
// second to end: the sound driver's state is read again and the question asked again.
void HOOK_bSnd_LockChannels__FUs(Ctx &c, void (*orig)(Ctx &))
{
    const u32 NONE = 0xFFFC, LOCK_VOICE = 0x273388, LOCK_VOICE_END = 0x273468, DRIVER_UPDATE = 0x25F418, KEPT = 0x322490;
    const u64 wanted = c.r[4].d[0], from = c.r[31].w[0];
    orig(c);
    const auto none = [&] { return (c.r[2].w[0] & 0xFFFF) == NONE; };
    if (!none() || from < LOCK_VOICE || from >= LOCK_VOICE_END) return;
    int waited = 0;
    for (; waited < 500 && none(); waited += 4) {
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
        const Ctx before = c;
        c.r[29].d[0] -= 0x200;
        ps2_call(c, DRIVER_UPDATE);
        c = before;
        c.r[4].d[0] = wanted;
        orig(c);
    }
    fprintf(stderr, "sound: %u voices in a row were %s after %d ms (%d of 48 kept)\n", (unsigned)wanted & 0xFFFF, none() ? "still taken" : "free", waited,
            (int)std::count_if(g_ram + KEPT, g_ram + KEPT + 48, [](u8 kept) { return kept != 0; }));
}
