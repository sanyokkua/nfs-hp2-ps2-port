# Changelog

## 0.3.0 (unreleased)

- **Smoother races:** a race's clock was up to 8 % fast at 60 FPS and more, and by fits, so the car seemed to surge and fall back. Its
  steps are now even and add up to real time (lap times at 60 FPS are a little longer than in 0.2.0 for it, as at 30), and at 30 and
  60 FPS the pictures come at even times.
- **Faster with much smoke and fire:** drawing the scene costs the graphics chip a third to a half of what it did. The picture is the
  same but for a step of brightness here and there (of 255).
- **Drawn with Apple's Metal** instead of Vulkan through MoltenVK. With 4x MSAA a picture costs the graphics chip about a quarter of what
  it did, without anti-aliasing a little over half.
- **Our own code throughout:** the translator, the PS2 runtime, the renderer, the window and the controls replace nfshp2-port-win's and
  nfshp2-web's. The project is under the MIT license now. The five recorded demo races still replay bit-exact.
- **Fixed:** the line of the track on the map vanished with Anisotropic Filtering; the brake on the left trigger (layouts E to H) went to
  full at half the way and then back to nothing; the names of those layouts did not match their buttons; Chrome Cars
  did nothing; the main menu's Exit kept the old language until the next start.
- **Easter eggs** have a row each in Tweaks > Easter eggs, so the television lines ("Video Mode") can be switched off.
- **FPS meter** as in the other ports: pictures shown and the slowest, with a place and a size to choose.
- **With every effect at its maximum** a race that fell to 22 pictures a second on an M1 Pro shows about 90.
- **New icon.**
- **New settings menu**, the same as in the other ports: sections on the left, plain help beside each setting. Every setting of 0.2.0 is
  in it, and your `hp2.ini` is used as it is.
- **New installer**, the same as in the other ports: choose where things go, stop at any time (what was there before stays), Rebuild
  and Remove. It updates 0.2.0 and keeps settings and saves.

## 0.2.0 (2026-11-19)

- **The PS2's menus:** Options, Audio, Display, the Controller screens and the pause menu look and work as on the PS2 (nfshp2-port-win's
  PC menus are off). The main menu keeps its **Exit** row; saving to the memory card has no waits.
- **Settings overlay** over the game, as in the NFS Underground ports: **F1**, **Cmd+,** or **Back + Start**. Display, Graphics,
  Audio, Controls and Game pages with every setting the PC menus had, and Quit. In the menus, Circle (help) is now **Tab**.
- **Aspect ratio and resolution:** 4:3, your screen's shape, 16:10, 16:9 or 21:9 (black bars where the screen differs); the
  resolution list shows only sizes of that shape that fit your screen; Render Scale says how high the picture is drawn.
- **One memory card** as on a PS2 (`saves/save.dat`), no PC Profiles. 0.1.0's last profile's save becomes the card.
- **Player folder** as the other ports': `player/hp2.ini`, `saves/`, `logs/` (last five runs), `game/`; 0.1.0's files are moved.
- **Repository:** nfshp2-port-win is in `engine/` (no download at build time), scripts and layout as the NFS Underground ports'.

## 0.1.0 (2026-11-18)

The first release: *Need for Speed: Hot Pursuit 2* (PS2, USA SLUS-20362) on Apple Silicon Macs, built on
[nfshp2-port-win](https://github.com/ZloiKILLER/nfshp2-port-win) 0.14 by ZloiKILLER.

- **Installer:** the DMG holds no game code or data. It checks Apple's Command Line Tools, takes your disc image (SHA-1 checked),
  translates the game's program to C++ and compiles it on your Mac (under a minute on an M1 Pro), then puts
  *NFS Hot Pursuit 2* in Applications.
- **macOS host:** an SDL3 window with keyboard, mouse and gamepads (with rumble), SDL3 sound, Vulkan on MoltenVK (Metal),
  Cmd+Enter / Cmd+F full screen, Cmd+Q. Exit, Cmd+Q and closing the window save the profile first.
- **Files:** settings, profiles, logs and the game's files in `~/Library/Application Support/NFS Hot Pursuit 2`.
- **Checked:** the game's 5 recorded demo races replay with every world checksum matching on arm64.
