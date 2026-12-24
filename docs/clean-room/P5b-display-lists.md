# P5b: from the game's draw lists to the frame

What the port has to do to turn the game's lists (its engine calls itself "Ecstasy") into the frame the renderer draws (`native.h`).
Facts only: addresses, formats, sums, behaviour a player sees. The code is written from this sheet. Names in capitals are ours.

Not taken over: the decoder of the films, the unpacker, the copies (the game's translated code does them; measured 2026-12-24: 1.4 ms a
film frame, no cost in a race), texture replacement files, statistics for a study that is over.

## 1. Textures
TextureInfo, by offset: name +8 (24 characters), width +0x24, height +0x26 (halves), bits a texel +0x28 (4, 8, 32), palette entries +0x2a,
image size +0x38, palette size +0x3c, log2 of the GS size +0x48 and +0x49, tiling +0x4c (bit 0 s, bit 1 t), TFX +0x4e, per level from
+0x52 four bytes (+2 the buffer width in 64s, +3 is 1 when "swizzled"), levels after the base +0x6e, magnifying +0x6f (0 nearest),
minifying +0x70 (GS: 0 nearest, 1 linear, 2 nearest mip nearest, 3 nearest mip linear, 4 linear mip nearest, 5 linear mip linear), LOD L
+0x71, ALPHA_1's low byte +0x76, its FIX +0x77, scroll type +0x79, scroll speeds +0x7c and +0x80 (floats), step +0x84, image +0x90, palette +0x94.
- Texels keep the GS's bytes: alpha 0x80 is one. The levels follow one another in the image, each side halved, at least 1.
- The picture (w x h) lies in the corner of a GS texture of 2^a x 2^b; the rest is filled with the last column and row.
- Palettes of 256: stored in CSM1's order (entries 8-15 and 16-23 of each 32 change places). 4 bits: the low nibble first.
- A swizzled level was sent as PSMCT32, half as wide and half (8 bits) or a quarter (4 bits) as high, and is read as PSMT8 / PSMT4: public GS
  layout (GS User's Manual, chapter 8). The buffer width in the level's bytes counts for the read; half of it for the write.
- Levels only when the minifying filter is 2 or more; never more than the GS size has.
- A texture is known by image and palette address. It can change in place (films, streamed screens): each frame it is used in, the whole
  palette and a sample of the image are summed; a texture named MOVIE_* is summed whole. The sample's step must not be a multiple of the width.
- The renderer may drop a texture it has not drawn for 900 frames; the frame number of the last use and "is on the GPU" are read and
  written under one lock (`g_native_tex_mutex`).
- BUTTONSOUT and REPLAYBOTTOM_NEW hold the pictures of the pad's buttons: they are decoded again when the button icons change
  (`button_icons_version`); REPLAYBOTTOM_NEW (640 x 62 and up) is painted over (`replay_bar_icons`).
- TRACKnn_MAP is asked for with the nearest texel and shown several times larger: filtered.
- A texture named FONT_* keeps its alpha on this side, for the glyphs' edges (4).
- Scroll: t = game timer (word at gp-19576, as int) x its scale (float at gp-32704); type 2 with a step: t = int(t / step); s and t move by the fraction of t x speed.

## 2. The strips
A strip is a VIF packet for VU1: unpacked into a copy of VU memory (128 quads are enough), ending at MSCAL, MSCALF or MSCNT. Unpack formats
per the VU User's Manual; only V-n with mask off are used, S-n fills the quad, V4-5 is RGBA 5551 (each x 8, alpha 0x80).
- Places in VU memory: quad 0 the header (number of loops), 1 the seeds, 2.. XYZ, four vertices packed in three quads, 32.. ST, 52.. colour, 92.. normals.
- Which vertices draw no triangle (ADC): bit 15 of a 23-bit register R, stepped before each vertex by R = R << 1 | (R bit 22 xor R bit 4).
  Quad 1 seeds it: x before calls 0, z before call 4, w before call 8, of 12 calls of four vertices; a strip runs the last loops + 1 calls,
  and its first covers seven vertices (the program looks ahead).

## 3. State of a draw
- Target: eRenderTarget, by offset: name +4, left, top, width, height +0x14 .. +0x20 (ints), depth test +0x44 (1: always), Z's top +0x74 (float),
  its modes' register blocks +0x7c.. (four pointers).
- Mode bits (EDMA_SETTARGET): 1 no alpha test, 2 writes depth. Alpha test: greater than 0x30.
- ALPHA_1's low byte is A, B, C, D by two bits: (A - B) C + D; A, B, D: 0 source, 1 target, 2 zero; C: 0 source alpha, 1 target alpha, 2 FIX / 128.
  Used: D target with A = B (keeps the colour), source - target (alpha, by C 1 "lerp by the target"), source - 0 (add, by C 1 "by the
  target's alpha"), 0 - source (subtract). Everything else is drawn opaque.
- The texture that is the mirror's target, and the one that is the last frame's screen buffer, are read from the renderer's pictures.
- Matrices: the pack is four quads (columns) and two quads: scale q and offset. Clip = pack x local; then each column c with W = c.w:
  x' = q0 c.x, y' = q1 c.y, z' = q2 c.z + q6 W, w' = q3 W + q7 W. x'/w' and y'/w' are GS pixels from the target's middle; Z/W lies in [2, 4)
  and its bits are the GS's Z: Z = (Z/W - 2) x 2^18, over 2^24 for the depth buffer. 16-bit targets (Z's top 65535: mirror, reflections) use the whole range.
- Light: context (18 quads) and material (4 quads) go along as they are.

## 4. 2D
- A font's cell is cut a column too wide: a lone dark column beside the glyph, with nothing between, is cut off (1.5 texels, at either side).
- The mirror's quad stops two of its target's columns short of the right edge: those columns are not clean.

### The wide picture
Any shape above 4:3 (aspect x 10000 > 13334): the 3D is widened by the game's own view; 2D is narrowed by f = (4/3) / aspect. `HP2_NATIVEEXACT` turns it off.
- Not touched: targets 7 and above, target 7 itself; in the player's views the radial blur (TextureInfo at gp-25124) and the last frame's picture;
  pieces 400 pixels wide or more that have no texture or one at most 64 wide; on the 2D layer (targets 0 and 3) pieces from 0 to 512.
- In a view (sun, spark): each quad narrowed about its own middle.
- On the 2D layer: a piece is placed by the middle m of the line of text it belongs to. With the HUD up: m < 150 keeps to the left edge
  (m f), m > 352 to the right (512 - (512 - m) f), between to the middle (256 + (m - 256) f); without the HUD always the middle. A line in
  motion blends between the places over 64 pixels (118..182, 320..384) and counts as moving for as long as it is there.
- A line: quads at most 64 x 64, on the same row (4 pixels of play), the gap under 0.9 of the larger height, at least 32. Lines are known
  from frame to frame by the first letter (texture and corner), their number of letters and their row (64 pixels); moving: middle off by more than 0.25.
- A piece alone goes by its strip's span, as the game's objects have it (Flailer, see the hooks).

## 5. GIF packets
PACKED and REGLIST tags; registers PRIM, RGBAQ, ST, UV, XYZF2, XYZ2, A+D (ALPHA_1 0x42 and the drawing registers 0-5); IMAGE is skipped; ends at EOP.
- In REGLIST the Q comes with RGBAQ, XYZF2's Z is 24 bits; PACKED XYZF2's Z is above four bits. Z / 2^24 is the depth.
- Places are 12.4 GS pixels in the frame. XYOFFSET is in the target's register block for the mode (register 0x18 of 13 pairs); the target's own corner comes off (second player's view). Without a block: 2048 less half the size.
- PRIM: 3 triangles, 4 strip, 5 fan, 6 sprite (two corners, the second one's Z and colour, half a GS pixel right and down against triangles). Bit 3 smooth (else the last vertex's colour), bit 4 texture, bit 6 blending by ALPHA_1.
- ST by Q; a vertex carries 1/Q. UV has 4 bits of fraction. A render target's picture is the target alone: ST times GS size / target size.
- XETT_GRAVEL* on target 7 is left out (stones the player would see fly backwards).

## 6. A car's nodes
What CarRenderInfo::Render adds lies between the frame allocator's place (word gp-19388, its end gp-19384) before and after the call. The car's
place is its orientation matrix (argument 4) with the position (argument 3) in the last column. The Car is the first word of CarRenderInfo.

## 7. Pictures between two frames (rates above 60 with 30/60 made)
Only while a frame is to be drawn twice. Each draw gets a second matrix: the mean of this frame's clip matrix and one from the camera of the
frame before and the thing's place then.
- A view's pack is known by target and turn (at most 4) from one frame to the next; a change of more than a quarter of its size is a cut: no halfway picture.
- A car's nodes: moved by place before x inverse(place now), if under 8 m apart. Other strips: found by first strip, target and place.
- Packets tested against the depth in targets 1-4: screen -> world (inverse of the view now) -> mean of the views, in doubles. A sheet at the lens
  (depth above 0.25) stays, except textures SUN*: they turn with the camera as something infinitely far, at their own depth.
- Particles: every sprite by its particle (address, place +16, life +8; group's car +16, list +20; system's groups at +0): under 3 m from its place the frame before, else with its car, else as it is.

## 8. Particles: Advanced
The sprites are made here by the game's rules (RenderEffects 0x128da0) without cutting to whole pixels, and drawn with soft edges. The game's particle code runs untouched. For each group a view shows, an empty packet (one GIF tag, no loops, EOP) is attached
(eAttachDirectData 0x110378: texture, mean depth as key, data, 1 quad) so that the game sorts it; its node is where the sprites are drawn.
- Group: Car +16, EmitterData +8. EmitterData: texture +20, sheet's powers +25, +26, life +56, place on the car +88, far limit +128, most pixels +140 (0: 512), colour curve +256, size and spin curve +320 (4 x 4, by t^3, t^2, t, 1).
- Shown on a car if the car's word +1300 has the view's bit; by the table of 26 at 0x2ad3b0 (place - 1): 0x128f78 not in view 3 nor on the camera's own car (camera +444); 0x128f94 on that car only in view 3; 0x128fb0 on that car only while the camera's word +448 is 0; else always. System +77 set: only groups whose +12 is the system's +64.
- View: number +0, camera +56, matrices +68 (view), +72 (clip), +76 (screen). Focal = (word gp-25108 >> 1) / tan(half +132 >> 1, in 65536ths of a turn), 10 if that is 0.
- Particle: life +8 (1/1024 s), angle +10, place +16, frame +31. Age = 1 - life / 1024 / emitter's life. Pixels = size x focal / depth, at most the most; shown above 1 pixel and nearer than the far limit.
  Turn = angle -/+ spin (odd angle: minus). Width = pixels, height 7/8. Colours cut to 0..255. Cell = frame's low bits across, the next down.
  Depth: bits of the float Z, 28 bits, shifted right by word gp-23440, over 2^24. We drop by depth only, so a sprite is not lost as its middle leaves the picture.
- Soft sprite: per vertex the corner (+-127 in the normal) and the radius in metres (in w); per view a light block: how screen Z and W go with the distance ahead.
- The mirror and reflections are not narrowed; sprites in a wide view are, about their middle.

Dropped: "Particles: High" (level 2, only by an environment variable; never in the menu), the audits and logs of the study.

## 9. The lists
AttachDmaDataListMain (0x10a438, list in argument 2) is called for every list; the packets the original builds from it are read by nobody, so it does not run.
Nodes are linked by their first word; type +4 (half), parameter +6 (half), data +12.
| type | what | data |
|---|---|---|
| 0, 5 | strips; 5: polygons made this frame | +8 count; from +10 the quads (half) and +12 the address of each, 8 bytes apart; +6 the vertex program's flags |
| 1 | target | eRenderTarget; +6 the mode |
| 2, 3 | light material, light context | the material's data is at +256 in a race, +192 in the menus (word gp-21424) |
| 4 | GIF packet | +10 quads |
| 9, 12 | matrix pack, local matrix | |
The texture comes from AttachTextureEnvDirect (0x1090b8, argument 2) as it is called. Targets drawn: 0-4, 6-13 (0, 3 the 2D layer; 1, 2 the players; 7 the mirror; 8-13 the reflections).
A strip's draw is joined to the one before while target, matrices, flags, light and texture are the same. Snap: half the target's size.

At the frame's end (eDisplayFrame), for the next frame: mirror's target eGetRenderTarget(7) 0x105848, its texture 0x105aa0; last frame's screen buffer word gp-24920.
For this one: road shine texture *0x32f6d0; in the menus (word 0x330544 is 3) the cars' reflections come from the texture *0x32f6d8, else from target 8, filtered by its +0x6f;
reflection samples 0x2d7130 and 0x2d9158; the sun's depth rectangles: list at *(gp-24684) + 2128, halves +20..+26, at most 16.
All state starts empty with each frame. elSetupLightContext (0x115978): a light 1 or 2 without colour (context + i x 16) gets no direction (+0x40, lane i) and no place (+0x80 + i x 16): the game leaves stack rubbish there.

## 10. Laid over the views
Fog (0x119768): if word 0x32faa0; palettes 0x2da780 + view x 1024; darkens if the view's word (0x32fa98, 0x32fa9c) is 1. Depth of field (0x119f70): if it returns non-zero; palettes 0x2db380 + view x 1024.
Palettes in CSM1 order. Grey (0x11a9f0): ForceBlackAndWhite (gp-24048), or an active view (+4) with an active target (+8) and view +116. View by eGetView 0x107c90 (0, 1, 2), its target +48.

## 11. The cars' shadows (Shadows: High and more; races only)
The game's two polygons of a car (texture SHADOWRAMP: the sun's; <car>_SHADOWIG: the patch under it) in targets 1, 2 and 7 are replaced:
- The ray: 0x120d60 (the car's place) leaves it at 0x332920; without one (0.5, 0, -1); always downwards. The map holds 32 cells, one car each; a cell reaches 3.4 m to the sides and 4 m along the ray,
  more by the collision box (CarRenderInfo's first word -> +52 -> +8; count +16, points +32, 20 bytes each, x y z at +4): across + height + 0.3, at most 16; root + 1.2, at most 18.
- Strength: 90/128 x (sunlight - 0.4) / 0.6, sunlight = light context +212; none below 0.4.
- Opaque draws of the car cast; alpha-blended ones (glass) go to a half of their own. Drawn from the first view that shows the car.
- Soft edge: 0.07 m a metre of height, 0.012 to 0.12 m, times shadow_softness percent (25..200).
- The patch: u and v go straight with x and y (from three corners far apart); its height by the least-squares plane through all its corners (flat if steeper than 1); from 1 m below to 0.10 m above; colour of its first vertex.
- A shadow is laid at the place of the first such polygon in the view's draws; in the mirror before its first blended draw without depth; without a polygon after the view's last draw. Its box on the picture: the corners of its space, 1.75 of the cell deep for the sun's.
- A car without a cell or outline keeps the game's polygons.
AO: after the last solid draw of a player's view, never after its shadows; the picture's points to the world about the camera's place.

## 12. The hand-over
The lists are read on the game's thread as they come (they point at live data); the finished frame goes to the renderer's thread, one in hand at most. The game waits for it before the next, and before it asks for the last frame's depth.

## 13. Views, distance and detail
- CreateViewMatricies (0x10e638), wide race: for the call, a target of a player (up to 2) has its width (+0x1c) divided by f and its aspect
  (+0x58) multiplied by f. The mirror (view 3): with f13 = 0 the far plane is the camera's (+128) x draw distance, if that is under 10000.
- A view: id +0, camera +56, target +48; the players' views are 1 and 2, the mirror 3.
- TreeCull (0x150378): the model's height for the limit at cull info +192, times draw distance in views 1-3; the view at +128.
- GetPixelSize (0x107600) of a car: times draw distance in views 1-3.
- DrawAScenery (0x14fe18) with full detail: SceneryInfo (header +20, 40 bytes each) +12, the far size of the detailed model (half), is 0 for the
  call where the model (+20) is there; instances header +28, 48 bytes, kind +12.
- eModel::Render (0x10dc80): flag bit 0 ("far version") is taken off inside a car's render with full detail, unless the car's render was itself asked with it.
- Cars' levels of detail: words 0x32fc60 (body) and 0x32fc64 (tyres) force one when not -1; 0x32fc30 is the tyres' detail switch.
- Reflections High: table 0x2d6fd0, 72 words, all 1: every face in every frame.
- WhatSectionsShouldWeDraw (0x150950): with a longer distance or a very wide picture (f < 0.74) every loaded section (table 0x2f8fe8, numbers 0..89) is added for a player's view.
- CullView's (0x150b10) table: cull info +136 first, +140 now, +144 end, 8 bytes each; retail at 0x2f0ca8. Too small for longer distances: 1M entries in the memory past the PS2's (0x0C000000).
- Frame memory: two halves, words gp-19320 and -19316, size -19392, place -19388, end -19384, the current half -19376, ran-out flag -19372, bytes over -19368. 64 MB each in the
  memory past the PS2's; grown (at most 96 MB) after a frame that ran out.

## 14. Steps of the race above 30 a second
- Word gp-25272: retail's value at 30 steps, else 0.
- Tick: the world's clock (float gp-19572) x 30, once per pass of the world (count gp-19552). It is part of a replay's snapshot.
- AICarController::Think: one car in eight a step, by a count; at more steps by the tick: car thinks when tick mod 8 is its number (racers from +32 to +36, then traffic from +40, cars at +44 of the world gp-22120; +28 how many).
  TrafficDriver::Think (driver +20 the car, +8 its class): tick mod 12 = number x 2 + 1. Neither at 30 steps nor in the attract demo (word *(gp-22216) is 9).
- DoSteering (0x13b630): the least step float gp-31548 is for a thirtieth: x step x 30. The car's own steering scale (car +12, +768) comes off
  the wheel's word (driver +528) in steps that do not begin a thirtieth. Driver +560 the car.
- Averages of the AI (callers 0x139760..0x1398c8, 1 to 31 numbers): built with 8 times the room; the length used follows the steps (PidError::Record): N x steps / 30, kept with the newest numbers. Average: +0 room, +1 next, +2 held, +4 sum, +8 mean, +12 the numbers.
- JoyHandler_ResetCar (0x13c028): the reset sets the car's word +2140 (the police's interest); put back when no police is near (0x225d30 with manager gp-15620, distance float gp-15592), for a player's car outside the attract demo.
- The driver figure and the cutscenes run at 30 frames of animation: at more steps the time between two frames is a mix of both (rotations: the shorter way, made unit length).

## 15. FetchVRAM (0x111348)
Stages wait in a list at +80 and are done at +88. A node: destination +8, rectangle in halves +20..+26. The words are last frame's depth, PSMZ24.

## 16. 2D items of the game
Flailer strips: manager 29 layers of 8 bytes; a strip's polygons at +36, corners x and y at +0x10, +0x14, 16 bytes apart. Letters up to 40 x 40 with gaps under 32 on one row (4) are a line. The packets of a strip are known by the address AddData (0x104a20) gets.
