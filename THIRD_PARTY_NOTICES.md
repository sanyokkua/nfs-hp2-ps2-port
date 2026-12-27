# Third-party notices

NFS Hot Pursuit 2 for Mac (MIT, `LICENSE`) is built on the work below. The installer ships each one's license text in
`Contents/Resources/kit/licenses/`. One license text per dependency is in `LICENSES/` (see `LICENSES/README.md`).

| Project | What it gives | Where | License |
|---|---|---|---|
| [Dear ImGui](https://github.com/ocornut/imgui) 1.92.9 by Omar Cornut | the overlay's drawing layer: draw list, font atlas, Metal backend. It holds [stb](https://github.com/nothings/stb) by Sean Barrett and the Proggy fonts by Tristan Grimmer and Disco Hello (MIT) | `overlay/third_party/imgui` | MIT (`LICENSES/MIT-imgui.txt`, `LICENSES/MIT-stb.txt`, `LICENSES/MIT-proggy.txt`) |
| [Roboto](https://fonts.google.com/specimen/Roboto) Medium, the copy shipped in Dear ImGui's [`misc/fonts`](https://github.com/ocornut/imgui/tree/master/misc/fonts) (byte-identical) | the settings menu's font, compiled in | `overlay/fonts` | Apache-2.0 (`LICENSES/Apache-2.0-Roboto.txt`) |
| [SMAA](https://github.com/iryoku/smaa) by Jorge Jimenez and others | one of the choices for smoother edges, and its two tables | `engine/ps2/metal/smaa` | MIT (`LICENSES/MIT-SMAA.txt`) |
| [SDL3](https://github.com/libsdl-org/SDL) 3.4.16 | window, input, gamepads, sound | `tools/deps.sh` builds it; `libSDL3.0.dylib` in the app | Zlib (`licenses/SDL3/LICENSE.txt` in the installer's kit) |
