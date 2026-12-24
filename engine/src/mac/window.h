// SPDX-License-Identifier: MIT
// The program's window (window.cpp; no_picture.cpp has none). From any thread.
#pragma once

void *window_metal_layer();                 // a CAMetalLayer, null: no window yet
void window_pixels(int &w, int &h);         // what is drawn on; 0, 0: minimized, or no window
void screen_pixels(int &w, int &h);         // the whole screen the window is on; 0, 0: not known
int screen_hz();                            // 0: not known
[[noreturn]] void window_quit();            // the profile is saved, the program ends
