# Licenses

One license text per dependency, named `<License>-<Project>.txt`. The installer copies this folder into the kit
(`Contents/Resources/kit/licenses/`), so whoever has the installer has every text. When a dependency is added, add its text
here and a row to `THIRD_PARTY_NOTICES.md`; when one is removed, remove both.

| File | For | Used by |
|---|---|---|
| `MIT-imgui.txt` | Dear ImGui by Omar Cornut | the settings menu (`overlay/third_party/imgui`) |
| `MIT-stb.txt` | stb by Sean Barrett, inside Dear ImGui | the settings menu (`overlay/third_party/imgui`) |
| `MIT-proggy.txt` | the fonts ProggyClean and ProggyForever by Tristan Grimmer and Disco Hello, inside Dear ImGui | the settings menu (`overlay/third_party/imgui`) |
| `Apache-2.0-Roboto.txt` | Roboto Medium, the build shipped in Dear ImGui's [`misc/fonts`](https://github.com/ocornut/imgui/tree/master/misc/fonts) (Apache License 2.0; `overlay/fonts/LICENSE-Apache-2.0.txt` is the same text) | the settings menu's font |
| `MIT-SMAA.txt` | SMAA by Jorge Jimenez and others | one of the choices for smoother edges, `engine/ps2/metal/smaa` |
| `MIT.txt` | the porting kit's own code (MIT) | `installer/`, `overlay/` and the other files listed in `kit.lock`. This port's own code has the `LICENSE` file at the top |

The installer also ships the license text of SDL3 (Zlib). `tools/deps.sh` puts it into the build folder, and `tools/make_dmg.sh` copies it.
