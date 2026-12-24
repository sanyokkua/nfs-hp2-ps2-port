// SPDX-License-Identifier: MIT
// The Mac's sound device, through SDL3: its stream asks for as many samples as the device needs next.
#include <SDL3/SDL.h>

#include <cstdio>

#include "sound_out.h"
#include "spu2.h"

static void SDLCALL give(void *fill, SDL_AudioStream *stream, int bytes, int)
{
    short part[512][2];
    for (int left = bytes / (int)sizeof part[0]; left > 0;) {
        const int frames = SDL_min(left, (int)SDL_arraysize(part));
        ((SoundFill)fill)(part[0], frames);
        SDL_PutAudioStreamData(stream, part, frames * (int)sizeof part[0]);
        left -= frames;
    }
}

bool sound_device_open(SoundFill fill)
{
    const SDL_AudioSpec format = {SDL_AUDIO_S16, 2, spu2::RATE};
    SDL_AudioStream *stream = nullptr;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &format, give, (void *)fill);
    if (!stream || !SDL_ResumeAudioStreamDevice(stream)) {
        fprintf(g_hle_log, "sound: no device: %s\n", SDL_GetError());
        return false;
    }
    return true;
}
