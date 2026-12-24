// SPDX-License-Identifier: MIT
// The sound chip's samples to the Mac's sound device.
#pragma once

// Starts the sound, once. `volume` (0 to 100) may change at any time.
// HP2_NOAUDIO: no device, the chip runs on in real time. HP2_WAVOUT=<file>: what is played, at full volume, as a WAV file too.
void sound_start(const int &volume);

// The device, by the program's host: calls `fill(stereo samples, frames)` at 48 kHz from a thread of its own. False: there is none.
typedef void (*SoundFill)(short *stereo, int frames);
bool sound_device_open(SoundFill fill);
