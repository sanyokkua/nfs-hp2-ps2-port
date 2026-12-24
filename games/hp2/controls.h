// SPDX-License-Identifier: MIT
// What the player does, for the menus (controls.cpp; the game reads its pads through engine/ps2/pads.h). The game's thread.
#pragma once

bool gamepad_in_use();                      // the device used last; from any thread
void controls_frame();                      // once a picture: what happened since, and whether the pointer shows

bool mouse_on_picture(float &x, float &y, bool &down);      // in the game's 512 x 444; false: not over it
int wheel_notch();                          // 1 up, -1 down, one at a time

// Typing a name: the game sees no buttons meanwhile. A character, or one of these; 0: nothing yet
enum Typed { TYPED_LEFT = 1, TYPED_RIGHT, TYPED_HOME, TYPED_END, TYPED_BACKSPACE = 8, TYPED_ENTER = 13, TYPED_ESCAPE = 27, TYPED_DELETE = 127 };
void typing_listen(bool on);                // letters are kept for a typing that they begin
void typing_begin(bool with_kept = false);
void typing_end();
int typing_next();
