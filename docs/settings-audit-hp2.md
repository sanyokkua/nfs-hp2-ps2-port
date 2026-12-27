# Settings: what each does and how it was checked

Version 0.3.1, checked on an M1 Pro (120 Hz screen, macOS 27.2). "Same frames" compares pictures of the same simulation steps of the
game's own demos with one setting changed: mean difference of 255 (two runs of one setup differ by 0.05 at most). "Race" is a scripted race.

## Graphics

| Setting | Result | Evidence |
|---|---|---|
| Window | works | race: 2560x1920 window to 3456x2168 fullscreen and back. Beside a notch macOS keeps a strip of the screen |
| Aspect Ratio | works | drawn 2560x1938 (4:3), 3072x1938 (16:10), 4550x1938 (21:9); menus stay 4:3 |
| Resolution | works | 16:9 fullscreen at 1366x768, scaled to the screen. With Aspect Ratio on Screen its only choice is Screen |
| Render Scale | works | 40 % 1024x775, 100 % 2560x1938, 200 % 5120x3875 |
| VSync | works | see Frame rates; tearing itself cannot be seen in a saved picture |
| Frame Rate | works | see Frame rates |
| Show FPS, FPS Corner, FPS Size | work | race: all four corners, three sizes. Bottom right covers part of the speed |
| Draw Distance | works | 100 % to 200 %: 0.64 in an open view (0.8 % of the pixels by more than 32). 200 % to 600 %: nearly nothing in the views checked |
| Level of Detail | works, small | 0.006 to 0.06, single pixels up to 180: distant parts only |
| Reflections | High works | High 0.05 to 0.13. Advanced renews them every frame, which a still picture cannot show |
| Shadows | works | 0.13 to 0.87 |
| Particles | works | 0.28 to 0.84 |
| Anti-aliasing | works | MSAA 0.11 to 0.22, SMAA 0.08 to 0.20, on edges only |
| Anisotropic Filtering | works | 0.12 to 0.28; the map's line stays |
| Ambient Occlusion | works | 0.60 to 0.84 |
| Dithering | works, very small | at most 3 to 9 steps of 255; pixels in flat bands of 8 or more fall from 8.8-25.6 % to 1.4-3.4 % |
| Brightness, Contrast, Gamma | work | +20: 50.9; 120 %: about 9; 1.20: 6.8 to 8.5 |
| Picture defaults | works | unit test |

### Frame rates
Pictures shown each second in a race, 1280x960 window:

| Chosen | VSync on | VSync off |
|---|---|---|
| 30, 60 | 30, 60 | 30, 60 |
| 120 | 119-121 | 120 |
| 144, 180 | 117-120 (144) | 144, 180 |
| 240, 300 | 120 (240) | 218-237, about 281 |
| 360, 500 | not run | about 288, about 289 |
| Unlimited | 120 | 262-288 |

About 290 is what this Mac can draw of that scene. The menus run at 60.

Everything at its maximum (MSAA 4x, Ultra shadows, 600 %, 120 FPS, 1500x1000 window): 90.8 pictures a second, 61 in the worst second.

Full screen, 3456x2168, 60 FPS, VSync on, MSAA 4x, Anisotropic 16x, Ambient Occlusion, Shadows High, Reflections Advanced; Hot Pursuit race of
about 2.5 minutes on an M1 Pro (`HP2_PRESENTTRACE`, `tools/motion_report.py`). The route is chosen by chance:

| Render Scale | Driving | Car stuck, dust over the whole screen | Average | Went back |
|---|---|---|---|---|
| 60 % (about 3 times the PS2's lines) | 60, single seconds 53 to 59 | 36 to 44 | 57.8 | 0 times |
| 100 % (almost 5 times) | 54 to 61 in most seconds, 41 to 49 in a few | 29 to 35 | 52.2 | 0 times |

## Sound, controls

| Setting | Result | Evidence |
|---|---|---|
| Master Volume | by reading | the samples are multiplied by it as they are played; not measured |
| Stick Dead Zone, Steering, Player 2 | unit tests | two players on one keyboard: menus, split screen and driving both cars seen; a gamepad with rumble played for 15 minutes without problems; each choice of these rows not checked by hand |
| Button Icons | works | the layout screens and hints show the chosen gamepad's |
| Keys, the two resets | work | unit tests, scripted keys in menus and races |

## Tweaks, other

| Setting | Result | Evidence |
|---|---|---|
| Debug Menu | works | the item is in the pause menu and its page opens. From the keyboard no key was found that leaves the page: F1 > Exit Game does |
| Reset in a Chase | works | reset in a chase with no police car within 10 m (a test build pressed the button): Caught (PS2): caught at once, in two chases; Police near: the car goes back on the road and the chase goes on, in one chase |
| Cars | works | "Cars Unlocked" 7/49 to 49/49 |
| Cop Cars | works | the locked Corvette can be chosen; 5/5 |
| Tracks | not seen | set as the game's own code would be; no locked track was found to compare |
| Championship, Ultimate Racer Bonus | by reading | the game opens event 31 by them; the event was not reached |
| Motion Blur | works | strong at the edges, weak in the middle. |
| Black & White, Heavy Fog, Video Mode, R/C Car, Pet Helicopter | work | race |
| Chrome Cars | works | race. The renderer has to read the game's blend for reflections |
| Language | works | menus in French, German and back at once, the port's own Exit too. Speech not checked |

The game shows one of Motion Blur, Black & White, Heavy Fog, R/C Car, Video Mode and Chrome Cars at a time, in that order.

## Not settled
- How bright the picture is next to a real PS2. Tracks have sunny, overcast and
  sunset versions, and Quick Race takes one at random.
