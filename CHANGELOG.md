# Changelog

## 0.3.1 (2026-12-26)

This update brings back a rule of the PlayStation 2 game: a car put back on the road during a chase counts as caught. A new setting gives you the rule of 0.3.0 instead.

### Game

- Fixed: a car put back on the road during a chase counts as caught, as on the PlayStation 2. In 0.3.0 this happened only with a police car near.

### Settings

- New: **Reset in a Chase**. **Caught (PS2)** is the PlayStation 2's rule, **Police near** is the rule of 0.3.0.

### Installer

- Fixed: if the new app cannot be copied completely, the unfinished copy is removed and the old app comes back.

### Technical

- Changed: the settings menu and the installer use newer shared code of the porting kit.

## 0.3.0 (2026-12-24)

Fixes:
- Races no longer run fast and unevenly at 60 FPS and more, so the car does not surge and fall back.
- The line of the track on the map stays with Anisotropic Filtering.
- The brake on the left trigger (layouts E to H) works over its whole way, and those layouts' names match their buttons.
- The question before loading a save speaks of the saved game, not of a Memory Card.
- Chrome Cars shows chrome cars.
- The main menu's Exit changes with the language at once.

Improvements:
- Much faster with smoke, fire and many effects: with every effect at its maximum about four times as many pictures a second.
- New settings menu: sections on the left, plain help beside each setting.
- A row for each easter egg, so the lines of Video Mode can be switched off.
- FPS meter with the slowest picture of each second, and a choice of corner and size.
- New installer: choose the folders, stop at any time, Rebuild and Remove.
- New icon.

Technical changes:
- Renderer: Apple's Metal in place of Vulkan and MoltenVK.
- Translator, PS2 runtime, renderer, window and controls are our own code; the project is under the MIT license.
  Versions 0.1.0 and 0.2.0 stay under GPL-3.0-or-later; their source, with its authors' notices, is at those tags.
- Settings menu, installer and build tools come from the porting kit.

Already installed? Open the new installer and choose **Rebuild**: it does not ask for the disc again. Your saves and settings stay.
Lap times at 60 FPS and more are a little longer than in 0.2.0, because the race now runs at the right speed.

## 0.2.0 (2026-11-19)

Fixes:
- Saving to the memory card has no waits.

Improvements:
- The PS2's menus: Options, Audio, Display, Controller and the pause menu look and work as on the PS2.
- A settings menu over the game: F1, Cmd+, or Back + Start. In the game's menus, Circle (help) is Tab.
- Aspect Ratio (4:3, your screen's shape, 16:10, 16:9, 21:9), a list of fitting resolutions, Render Scale.
- One memory card, `saves/save.dat`. The profile last used in 0.1.0 becomes the card.

Technical changes:
- Player folder with `player/hp2.ini`, `saves/`, `logs/` and `game/`; 0.1.0's files are moved.

## 0.1.0 (2026-11-18)

The first release: *Need for Speed: Hot Pursuit 2* (PS2, USA SLUS-20362) on Apple Silicon Macs.
- An installer that builds the game on your Mac from your own disc image.
- A Mac window with keyboard, mouse, gamepads and rumble; full screen; the progress is saved when you quit.
