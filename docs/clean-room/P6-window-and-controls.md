# P6: the window, the keyboard, the mouse, the gamepads

What the program has to do between SDL3 and the game's pad library. Written before the code that replaces `window_host.cpp`, `pad_host.cpp`,
`host_sdl.cpp` and the headers of the web version (2026-12-24; one session read the old code, wrote this and the new code).

## 1. What the game asks
`scePadRead` for port 0 and 1: a word of buttons, 0 is down, bits: select 0, R3 2, start 3, up 4, right 5, down 6, left 7, L2 8, R2 9, L1 10, R1 11, triangle 12, circle 13, cross 14,
square 15; sticks right x, right y, left x, left y (0x80 the middle, up 0); 12 pressures: right, left, up, down, triangle, circle, cross, square, L1, R1, L2, R2.
Rumble: a small motor on/off, a large one 0..255, per port.

## 2. Keyboard
- Keys are kept as Windows' virtual-key numbers, as existing hp2.ini files have them.
- Driving: a key is an action of settings.keys; steering is the D-pad's buttons alone (the game's own digital steering). Enter is Cross only where the game waits for it.
- Menus: fixed keys (menu_key); directions also push the left stick to its end. Esc: Start in a race unless a menu other than the pause menu is up; Triangle when not driving. Triangle's and Start's menu keys are not
  taken from the list (Esc does them). Enter with Alt or Cmd is the window's.
- Two players, one gamepad or none, the second player on the second pad (settings.second_player 0): the keyboard is shared. In a race player 2 has settings.keys[1], and none of those keys is player 1's; on a screen where both
  choose at once (game::two_choose) each has menu_key_shared.
- Zone cameras: Triangle is held, from the third read L2 (freeze) or R2 (zoom) with it. A cop gets six reads of it at most: there the same buttons call for help, and a longer press also changes the camera.
- A replay has the car's controls and a bar for the pointer: the mouse's buttons (pointer_buttons) count there too.
- While the game's window is not in front, nothing is pressed.

## 3. Gamepad
- Two at most; which one player 1 has: settings.second_player. South A, east B, west X, north Y; triggers count as pressed above 30 of 255 and give their pressure.
- Dead zones: right stick 8689 of 32768; left stick settings.dead_zone percent. Steering curve while driving: t^(100/settings.steering) on the left stick's x.
- The motors: the player's own; with one player only while the gamepad is the device in use; still while the window is not in front or the program ends. SDL stops a rumble by itself, so it is told again within its time.
- Button pictures: settings.icons, else by the gamepad's kind (PS3, PS4, PS5); the layouts' screen shows PlayStation's without a gamepad.

## 4. The device in use
The keyboard after a new key press, a click or the wheel; a gamepad after a new button or a stick pushed past half its way (not one held). A gamepad that is there at the first read is the device. When it is gone, the keyboard.

## 5. Mouse
Position in the picture's box (4:3 by the race's shape), as the game's 512 x 444; on a wide picture x reaches past both sides. The pointer shows where a screen takes it (game::wants_pointer) for 3 s after the mouse was used; a key or a
gamepad's button hides it. Wheel: one notch at a time, 4 kept at most.

## 6. Typing a name
Letters by the key, not by the layout; Shift and Caps Lock for capitals; digits, `.`, space, `!` and `#` (Shift+1, Shift+3), the number pad. 8 Backspace, 127 Delete, 1 to 4 left, right, home, end, 13 Enter, 27 Esc.
Enter and Esc count after they were let go once, as the Enter that opened the field is still down. The game sees no buttons while typing, and after it not till everything is let go. While the letter grid is used with a gamepad, a
letter typed is kept: it is the first of the name once the keyboard has it again.

## 7. The settings menu
It has all input while it is open and until every key and button is up after it: the game's keys go up as it opens. Cmd+Enter, Cmd+F: fullscreen. Cmd+Q, closing the window, Exit Game: the profile is saved, then the program ends.

## 8. Tests
`HP2_KEYSCRIPT`: lines `<read or +n> <key, hex> [reads held, 6]`; 0xFF: as if a gamepad were in use, 0xFE: a PlayStation's. The scripts run whether or not the window is in front. So they work in the headless build too.
Everything else the old code read from the environment (HP2_AUTOPRESS, HP2_HOLD, HP2_MOUSESCRIPT, HP2_VPADS, HP2_SPEEDLOG, HP2_KEYTIME, HP2_CURSORSTART) was for its author's own tests and goes.
