# Third-party notices

NFS Hot Pursuit 2 for Mac (MIT, `LICENSE`) uses the work below. The installer ships each one's licence text in
`Contents/Resources/kit/licenses/`.

| Project | What it gives | Where | Licence |
|---|---|---|---|
| [SDL3](https://github.com/libsdl-org/SDL) 3.4.16 | window, input, gamepads, sound | `libSDL3.0.dylib`, headers | Zlib |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.92.9 by Omar Cornut | draws the settings menu | `overlay/third_party/imgui/` | MIT |
| [Roboto](https://fonts.google.com/specimen/Roboto) Medium by Google | the settings menu's font | `overlay/fonts/` | Apache-2.0 |
| [SMAA](https://github.com/iryoku/smaa) by Jorge Jimenez et al. | one of the anti-aliasing choices, and its two tables | `engine/ps2/metal/smaa/` | MIT |

## Ideas only

Nothing of these is copied here, so there is no licence text to ship for them.

| Project | What we owe it |
|---|---|
| [PCSX2](https://github.com/PCSX2/pcsx2) | public descriptions of how the PS2's floats differ from IEEE's |
| "Trigger control mappings" by Silent, a PCSX2 patch | the four gamepad layouts with throttle and brake on the triggers (our own table, `games/hp2/layouts.cpp`) |
