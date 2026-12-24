// HP2_PHASES=1 (phase.h): the game's thread by what it is doing, each thread of the process by what it costs.
#include "phase.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

#include "ps2.h"

bool g_phases_on = getenv("HP2_PHASES") != nullptr;

void phase_enter(int) {}
void phase_leave() {}
void phase_view(int) {}
void phase_frame() {}
void phase_thread(const char *) {}

// ---- the game's functions that are phases as they are ----------------------------------------------
#define PHASE_HOOK(name, phase) \
    void HOOK_##name(Ctx &c, void (*orig)(Ctx &)) \
    { \
        Phase timed(phase); \
        orig(c); \
    }
PHASE_HOOK(Think__3Carf, PH_AI)
PHASE_HOOK(GlobalCopThink__Ff, PH_AI)
PHASE_HOOK(DoWheelForces__3Car, PH_PHYSICS)
PHASE_HOOK(Drive__3Carf, PH_PHYSICS)
PHASE_HOOK(BeginMovement__3Carf, PH_PHYSICS)
PHASE_HOOK(DoTimestepMove__5Worldf, PH_PHYSICS)
PHASE_HOOK(FinishMovement__3Carf, PH_PHYSICS)
PHASE_HOOK(DoTimestepCollisions__5Worldf, PH_COLLISIONS)
void native_particles_step(Ctx &c, void (*orig)(Ctx &));
void HOOK_DoTimeStep__16AcidEffectSystemf(Ctx &c, void (*orig)(Ctx &))
{
    Phase timed(PH_PARTICLES);
    native_particles_step(c, orig);         // and the clock of the port's own particles (native.cpp, Particles: High)
}
PHASE_HOOK(emProcessAllEvents__Fv, PH_SOUND)
PHASE_HOOK(FakeEngineTask__3Car, PH_SOUND)
PHASE_HOOK(Update__5soundv, PH_SOUND)
PHASE_HOOK(ServiceQueuedFiles__Fv, PH_FILEQ)
PHASE_HOOK(LoadResourceIfFileTransferFinished__12ResourceFile, PH_LOADING)
PHASE_HOOK(WaitUntilVSync__Fv, PH_WAIT_VSYNC)
PHASE_HOOK(eWaitUntilRenderingDone__Fv, PH_WAIT_VSYNC)
PHASE_HOOK(MenuSystemTick__Fv, PH_MENU)
PHASE_HOOK(ServiceGameFlow__Fv, PH_GAMEFLOW)
PHASE_HOOK(DoCulling__20GrandSceneryCullInfo, PH_CULL)
PHASE_HOOK(RenderCars__FP5eView, PH_CARS)
PHASE_HOOK(RenderPlayers__6PlayerP5eView, PH_CARS)
PHASE_HOOK(RenderWorldObjects__FP5eView, PH_WORLD_OBJECTS)
// the particles' sprites: what this call puts into the frame's memory is theirs (native.cpp, mid_particles)
uint32_t native_particles_begin(Ctx &c);
void native_particles_end(Ctx &c, uint32_t from);
bool native_particles_draw(Ctx &c);
void HOOK_RenderEffects__16AcidEffectSystemP5eView(Ctx &c, void (*orig)(Ctx &))
{
    Phase timed(PH_EFFECTS);
    if (native_particles_draw(c)) return;       // Particles: Advanced or High: the port makes the sprites (native.cpp)
    const uint32_t from = native_particles_begin(c);
    orig(c);
    native_particles_end(c, from);
}
PHASE_HOOK(AttachSolidPolys__FP9eDmaChainT0, PH_POLYS)
PHASE_HOOK(AttachAlphaPolys__FP9eDmaChainT0, PH_POLYS)

// the picture the game builds from here on: the render target's first word is its number
void HOOK_eSetCurrentRenderTarget__FP13eRenderTarget(Ctx &c, void (*orig)(Ctx &))
{
    if (g_phases_on) phase_view(c.r[4].w[0] ? (int)LW(c.r[4].w[0]) : -1);
    orig(c);
}
