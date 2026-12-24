# P4 fact sheet: settings file, languages, menus, race timing and replays

Written 2026-12-24, before the code. One session wrote both this sheet and the code, which is weaker than two people doing it.
Tags: GAME = the disc's program forces it; PORT = files or behaviour players already have; DESIGN = our choice; DEAD = not carried over.
All addresses are of SLUS-20362. `gp` is the program's data pointer.

## 1. The settings file (`hp2.ini`)
- PORT: `HP2_INI` names it, else `hp2.ini` in the player folder. Lines are `key=value`; `;` starts a comment; `[section]` lines carry nothing.
  Unknown keys are ignored. A missing file is written with the defaults. Values out of range are pulled into it.
- PORT, keys with range and default:
  fullscreen 0..1 (0); window w,h (960,720); fullscreen_size w,h (0,0 = the screen's); render_scale 20..200 step 20 (100);
  aspect 0..4 (0): 4:3, screen, 16:10, 16:9, 21:9; aa_mode 0..2 (0): off, MSAA, SMAA; aa_level 2 or 4 (4); old `aa` 0/2/4/8 is MSAA;
  aniso 0,2,4,8,16 (0); dithering 0..1 (0); ambient_occlusion 0..1 (0), _reach 20..400 (150), _strength 10..300 (100);
  shadow_softness 25..200 (100); monitor 0..16 (0); brightness -50..50 (0); contrast 50..150 (100); gamma 50..200 (100);
  frame_rate 30, 60, or 61..1000 = 60 steps with more pictures (30); vsync (1); draw_distance 100..600 (200); show_fps (0);
  fps_corner 0..3 (0); fps_size 0..2 (1); max_detail (1); particles 0..1 (0); shadows 0..3 (0); reflections 0..2 (0); volume 0..100 (100);
  debug_menu (0); cheat_menu (0); cheats = list of numbers; log on/off (on); language (ENGLISH); deadzone 0..50 (24); steering 50..200 (100);
  icons 0..2 (0); player2 0..1 (0); key_<button>, key2_<button>, key_zone_freeze, key_zone_zoom and the key2_ pair: a key's code, 0 = none.
- PORT: key codes are the Windows virtual-key numbers, because existing files hold them. A file may hold two keys as `a,b`: the first counts,
  the second only if there is no first. One key belongs to one player: player 1 keeps it.
- DESIGN: one table of rows (name, range, field, help text) both reads and writes, so a key cannot be read and not written. The file is written
  whole beside the old one and renamed. One writer at a time.
- DEAD: `profile`, `gpu`, `pad_layout`, `controls`, a controls file per profile, the change of old default keys.

## 2. Calling the game and its lists
- GAME: arguments in r4..r8, floats from f12, result r2; a caller leaves room on the stack.
- GAME functions: bMalloc 0x2577C0 (size, name, line, flags), bFree 0x257850, string hash 0x2534A8, text object SetString 0x140E20,
  GrayMenuItem 0x16D198 (item, 1 shown / 2 hidden, screen), popup un-highlight 0x16B5F0 and highlight 0x16B618, find font 0x13FE18,
  font texture 0x1400F8, update all texts 0x141648, SetLanguage 0x21E0D0, translated string 0x21E560, highlight animation 0x2488D0,
  main menu highlight 0x216880 (menu, mask hash, text id), blurb text 0x249518.
- GAME menus ("Flailer"): projects in a ring at gp-22424 (tail gp-22420). Project: next, prev, hash +8, screens +12. Screen: hash +8, object count
  (16 bit) +28, objects +32. Object: hash +8, group +12, type (byte) +40 (1 text, 2 picture), visible +41, changed +43, cached strip +44, x +48,
  y +52, scale +56/+60; picture: texture +80; text: font +80, room +84, colour +92, text id +96, string +100. The word before an object is its size.
- GAME: 640 x 480 menu places are drawn at 0.8 and 448/480 of that in the 512 x 448 picture.
- GAME: what the menu bundle (project 0x255842FD) got from the heap has to go back when the bundle is unloaded, or a race's large blocks fail.

## 3. What is on the screen
- GAME: flow state gp-21420, 6 = race. Players gp-20920. Cop race: word 0x31AB0C not 0. Screen list gp-21324; +412 the node; its screens +8 (ring);
  a screen's menu +8; a menu is a ring of items, current +8, screen hash +20; item: state +8 (bit 0 = can be chosen), object hash +12.
  Node +16 is the screen's config, config +8 its name. Popups: list +392 and +396: active byte +0, buttons +4, screen hash +16, items +76, current +92;
  their objects are 0xE0105663 + n when the item has none.
- GAME: SetInputMode (0x1776B0; player +88 is its number): 0 none, 1 pause, 2 driving, 3 frozen zone, 4 demo, 5 before the race, 6 finish, 7 instant
  replay. Modes 5 and 6 wait for Cross. The mode may stay "driving" while a menu lies over the race. With two players each has a mode.
- GAME: a replay's flag (word at [gp-22440]) goes 1,0,1,0 from frame to frame: a replay is on until a quarter of a second passes without it.
- GAME: title screen object gp-21156, +12 == 2 while its film plays. "BootAutoload" is the first screen, "Pause Menu" the pause menu.

## 4. Menus of the port
- PORT: the PS2's own menus, plus: Exit as the main menu's fourth row (copies of row 3's text and mask, names MENUITEM_4, MENUITEM_4_GROUP, MI_4_MASK,
  text at 152,236, mask at y 238, the 16-pixel panel 0xAA5D7D3F moved to y 283 and 55 shorter, a bar of 10 left); it asks before leaving.
  GAME: the main menu's own event code knows rows 1 to 3 only (message 1 = chosen, 4 = highlighted, 21 = popup answered).
- PORT: the pause menu's hidden Debug row (0x52E039FA) is shown while debug_menu is on.
- PORT: cheats. GAME table at 0x31D7E8: +12 entries, +16 count (78 of 56 bytes): kind +32 (0 effect, 1 car, 2 cop car, 3 and 4 track), name id +44,
  entered +48. What is on is set again every menu frame while cheat_menu is on; off clears +48.
- PORT: the mouse points and clicks: rows, popup buttons, value arrows (LEFT_ARROW, RIGHT_ARROW), Help (text id 12000), the replay's bar; the wheel moves
  the selection. It presses buttons for the game, one at a time, two frames down and two up; the shorter way counts only rows that can be chosen;
  a row pointed at on a screen that has gone is forgotten; a walk gives up after rows + 2 presses.
- PORT: player names (screen 0x24D870's events) are typed on the keyboard, 7 characters, or on the game's letter grid with a gamepad; either device may
  set either name. Names at 0x2FC050 + 0x10D90 + player * 1744.
- PORT: memory card screens do not wait on their timers (+12 set 40000 ticks back on message 18), "Saved" shows as a small word, the messages 151001-151005
  and 151013 and the overwrite question 151020 do not show; errors do. Saver state 7 waits for the overwrite answer: 0x246B10 goes on.
- PORT: the save is also written when the game is left from its menus, once the main menu has been up. GAME: 0x114E0 bytes at 0x2FC050, first word the
  size, last word the sum of all words before it. Never during a race.
- PORT: work for the game's thread from another thread runs in the menu's next frame, in order.
- DEAD: the port's own option pages, profiles, letter grid on them, master volume row, back and delete hints, controller pictures, language question.

## 5. Texts, languages, button icons
- GAME: a language's table (chunk + 8): language +72, hashes +76, ids +80, pool size +84, hash table +88, id table +92, pool +96; table entries are
  {key, offset into the pool}; both tables lead to the same offset. The characters 0x80..0x8D are button icons.
- DEAD: the files `data/lang/<NAME>.txt`, and with them languages of a player's own. DESIGN: the port's few words are in `games/hp2/texts.cpp`, in our words.
- PORT: English texts that speak of a memory card or a PS2 controller are worded for a Mac. The title's line says which button to press.
- GAME: icons are glyphs of the font BUTTONSOUT (128 x 256, 4 bits, laid out as a 32-bit upload); glyph record: x +4, y +8, w +12, h +16, advance +20;
  icon number n is drawn by character n of the 30 characters at 0x2F09C0.
- PORT: the icons show the key or the gamepad button of the device in use; a PlayStation pad gets the disc's icons; so does the replay's bar.
- GAME: a joystick's layout word is at 0x2F9530 + port * 0xCC + 0xC8, read when a handler is connected (0x153C50). PORT: a player on the keyboard has layout
  0x1E; the pad's own layout comes back with the pad; after a change the port's handlers are connected again before the next events (0x153E48).

## 6. Time, loading, replays (these decide the simulation: exact)
- GAME: PrepareRealTimestep (f12 seconds; factor gp-29432, remainder gp-19584, result gp-19596). PORT: in a race the step is evened (`even_step.h`).
- GAME: GetTimestep spins on the clock until a replay's step is due: `while (difference * f22 < f20)`. PORT: sleep while more than 2.5 ms are left.
- GAME: loading does one piece a frame (0x199788; wanted files gp-19944, reads under way gp-14696 as a ring; a read is found done one call later).
  PORT: repeat it for up to 8 ms while something moves (give up after 3 calls without change); a queued file (0x1AD760, piece size +72) is read whole.
- GAME: replays check a byte of the world's checksum every step (0x14E300) and post message 11 when it differs. [gp-22440]: playing +0, recording +4,
  difference flag +12. Demos of the disc end then, as on a PS2; PORT: a player's own replay plays on, and the log says so once.
- GAME: a snapshot leaves out the road blocks' gaps (list [gp-15620]: count +316, blocks from +320, 120 bytes: place +68/+72, gap +92/+96), and the game
  restores each snapshot right after it took it. PORT: gaps and the racers' turn count are kept by the world's timer (gp-19576), up to 4096 snapshots.
  The disc's fourth demo at timer 1328074 needs the gap C35C400B, 451EFE57 for the block at -211.068, 2533.61.
- PORT: a demo that played out goes back to the main menu (0x2FC1D0: 1 becomes 2 when the flow changes to 7).
- Kept for tests: HP2_DEMOREPLAY, HP2_REPLAYNOWAIT, HP2_DEMOQUIT, HP2_DIAG's replay lines that `tools/demo_check.sh` reads, HP2_SHOTSTEPS.
- DEAD: heap log, memory pokes and dumps, checksum log, cycle counts, speech log, HP2_QUIETCORE, HP2_WATCH, HP2_RAWSTEP and the other "as it was" switches.

## Proof
Old `hp2.ini` files read the same and come back the same (test); five demos, 0 differ; pictures of the main menu, options, pause menu, title, names and a
race with keyboard and gamepad icons against the version before; the save written on leaving is byte-identical; language files give the same table.
