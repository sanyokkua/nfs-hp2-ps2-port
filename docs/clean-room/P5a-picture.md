# P5a: from a frame's draw list to the picture (fact sheet)

What the part must do, written before its code. Facts are of three kinds: **[GS]** how the PS2's Graphics Synthesizer and
VU1 work (public hardware documentation), **[game]** what Hot Pursuit 2 does with them (its own code and data), **[port]**
what the port's settings promise. One session read the old renderer and writes the new one; the new code is written from this sheet.

## 1. Division

- The *reader* (P5b) turns the game's display lists into a frame: vertices, lights, textures, draws in order, effects.
- The *picture* (this sheet) draws a frame with Metal and shows it. It knows the GS, not the game's memory.
- The reader fills a frame on the game's thread; the picture has a thread of its own. At most one finished frame waits.

## 2. The target [GS] [game]

- The game's target is 512 x 448, 24-bit colour + 8-bit alpha, 24-bit depth, larger depth = nearer. The TV shows 444 of the 448 lines.
- A frame starts at colour 0, alpha 0x80, depth 0.
- Depth test is "greater or equal" or "always". Depth write is on or off for each draw. No culling. A strip beyond the far
  plane (z < 0) is not drawn; a strip nearer than the near limit is kept (depth clamps).
- Clip space x and y start at the top left (y down).
- The picture's height: 448/444 (rounded up) of the lines of the 4:3 box in the window, times Render Scale. 4:3 width = 4/3 of the
  lines, made even; the race's width is that times the race's aspect over 4:3. Menus stay in the 4:3 middle.
- GS pixels to picture pixels: x = left + gx * width/512, y = gy * height/448.
- A draw's view is a rectangle in GS pixels (the players' halves); it is the viewport and the scissor.

## 3. Vertices and matrices [GS]

- 32 bytes: position (3 floats), colour (4 bytes), ST (2 floats), normal (3 signed bytes, 127 = 1), K (signed byte, 1/16 mip level), W (float, 1/Q).
- Position x W is transformed by the draw's matrix (column-major).
- Colour is linear on the screen: multiply by w in the vertex stage, by 1/w in the pixel stage. ST is perspective correct.
- VU1 output lands on 1/16 pixel: for what VU1 transforms, x and y round to the nearest 1/16 GS pixel.
- A picture between two frames: a draw's matrix lies on the line from its halfway matrix (at 0.5) to its own (at 1);
  particles have a second copy of their vertices (place halfway) instead.

## 4. VU1's lighting [GS] [game]

22 quads for each light: 0-3 colour of the 3 lights and the ambient, 4-6 direction rows (transposed), 12 eye, 14-16 reflection rows,
18 material (specular power as two numbers, least specular base, share of vertex colour), 19 diffuse (w: reflection base),
20 specular (w: reflection slope), 21 gloss (power's two numbers, base, slope).

- Fast power: read the float's bits as an integer, multiply by p, add b, read back. Inverse root: p = -0.5, b = bits 0x4ebe6189.
- R = V - 2(V.N)N with V = position - eye, scaled by the fast inverse root of R.R.
- Flags: 0x80 lit, 0x40 road shine, 0x100 sphere map, 4 gloss in alpha.
- Lit: for each light, colour x diffuse x max(0, L.N) + colour x specular x pow(max(L.R, least)), plus ambient; times
  1 + (vertex colour - 255) x share; clamp 0..255; cut to whole numbers. Alpha: the same sum of the alphas with L.N, or
  gloss base + slope x specular of the first light.
- Road (0x40): alpha = gloss base + slope x pow(max(L0.R, least), gloss power), cut to a byte.
- Sphere map (third pass): Q = reflection rows with x and z negated, times R; ST = Q.xy x fast inverse root(|Q + (0,0,1)|^2) / 2 + 1/2;
  colour 128 (or the lit colour with gloss); alpha = low byte of (base + slope x Q.z).

## 5. Texture and pixel arithmetic [GS]

- Bytes, 0x80 = 1.0. Vertex colour is cut to whole numbers (+0.01 against rounding).
- TFX: MODULATE (Cv x Ct) >> 7 with clamp 255; DECAL Ct; HIGHLIGHT modulate + Av, alpha At + Av; HIGHLIGHT2 the same with alpha At.
- Level = log2(1/Q) x 2^L + K, where 1/Q is w. Level <= 0: magnify filter. Bilinear weights have 8 bits; results are cut down.
- Wrap: repeat or clamp for each axis.
- The GPU's own filter at the GS's level is within 2 of 255 of the integer sum and much cheaper: use it, but near the alpha
  test's edge (within 6 of 48) and in the sphere map take the integer sum.
- Alpha test: alpha > 0x30 or the pixel is dropped, colour and depth.
- [port] Anisotropic filtering: only for what VU1 transforms and not in the reflection views; the 2D keeps the GS's sampling
  (the map's thin line vanishes otherwise). It needs all levels down to 1 texel: each made from the one above by halves; a cut-out
  texture (at least 2 % of texels at or under 48, 2 % at 96 or more, 85 % one or the other) keeps the share that passes the test.
- Reflection views are 16-bit colour: 5 bits a channel (cut), alpha bit set where something opaque is drawn, clear at the start.

## 6. Blending [GS] [game]

As is the pixel's alpha / 0x80 or a fixed factor; it may pass 1. Ad is the target's alpha / 0x80. The product is cut down (>> 7).

| ALPHA | result |
|---|---|
| 0x0a | Cs |
| 0x44 | (Cs - Cd) A + Cd |
| 0x48 | Cs A + Cd |
| 0x42 | Cd - Cs A |
| 0x58 | Cs Ad + Cd |
| 0x54 | (Cs - Cd) Ad + Cd |
| 0x40 | Cd; the alpha alone is written |

The target's alpha always takes the pixel's own alpha (not a blend), except in passes by Ad (0x58, 0x54), which leave it.
It matters only where a later pass or the mirror reads it: the road's shine, a glossy reflection, the mirror view.

## 7. Passes of a strip [game]

1. The strip itself.
2. Road (0x40, when the frame has the shine texture): shine texture, 0x58, no depth write.
3. Sphere map (0x100): 0x58 with gloss, 0x48 without or in the showroom (which has a map of its own, 32-bit with alpha).
   With gloss the blend is five variables of the game, A B C D FIX at 0x32F70C..0x32F71C: 0 2 1 1 0x10 (0x58), or 2 2 1 0 0x80 under the
   Chrome Cars code: the map in place of the strip's colour.
   The game's map keeps 5 bits a channel and alpha 1.

## 8. Other views of a frame [game]

- Mirror: 256 x 64 GS pixels at the picture's scale (width/2, height/7), linear filter, drawn only when it has strips; it stays otherwise.
- Six reflection views, 64 x 64 (High: 128), cleared to the grey 96 + 16 i (5 bits), alpha 0.
- Sphere map, 256 x 256 (High: 512), never cleared after its start: each view drawn this frame except the third is laid on by a 7 x 7 grid
  (5 x 5 cells used) of x, y, z, s, t, u, v; then the third view by four more grids. Place = s, t cut to 1/256.
  Arithmetic for each pixel: As = 64 x (view's alpha bit), Cs = view x 96 >> 7, result = ((Cs - Cd) x As >> 7) + Cd, cut to 5 bits.
- Previous picture: a frame may ask for the last finished one as a texture (blend with previous).
- Depth rectangles: the game reads small parts of the last frame's depth (the sun's glare); 24-bit words.

## 9. Effects over a view, in the order of the draws [game] [port]

- Fog: palette of 256 by depth >> 8 (255 past 0xffff). Mode "over": (P - Cd) Ap + Cd; mode "darken": Cd x Ap.
- Black and white: the green channel for all.
- Depth of field: amount from the palette's alpha. [port] blur = Gaussian of 1.41 GS pixels (5 x 5 weights as 3 x 3 linear taps,
  offset 1.3208, weights 0.3036, 0.3482) from the picture's level that has one texel for a GS pixel, amount interpolated between palette entries, never
  past the view.
- [port] Shadows High/Maximum/Ultra: a map of the cars from the sun, 8 x 4 cells (256, 512, 1024 texels each), the lower half has the
  glass; the furthest surface is kept. Laid over the picture by its depth: place = matrix x (x, y, depth, 1). Two kinds: the
  patch under the car (texture, between a low and a high limit above the ground plane, only on ground-like surfaces) and the outline (32 taps on a disc,
  each a share between 4 texels, disc width = distance between car and place x a factor, within limits; glass counts 0.6; fades beyond 1 to 1.75).
  With MSAA, by the samples. Not drawn where a pixel is not behind the car's surface (margin 0.0012).
- [port] Ambient occlusion: half size; normal from the depth; 10 taps in a spiral turned by a 4 x 4 pattern; fades from 50 to 90 m; laid over by 16
  taps weighted by depth.
- [port] Soft particles: a sprite as a ball: share = part of the ball in front of what is behind it; needs a copy of the depth before the first one.
- [port] "Particles: High": sprites computed on the GPU from birth data and the game's own steps (drag by the square, gravity, speed and
  direction cut to bytes).

## 10. The finished picture [port]

SMAA (MIT, a maintained library: stays) -> brightness, contrast, gamma in the picture's own area -> dithering -> window. The copy for
"previous picture" is taken before these. Then the FPS meter, the SAVED note, the menu.

## 11. To the window [port]

- VSync on: shown at the screen's refresh. Off: at once, may tear.
- Rates: 30/60: the game's own frames, evenly spaced by the clock. Above 60: pictures between two frames, spaced 1/rate. With VSync no more than the
  screen has. Unlimited: as many as fit in 1/60 s, the frame itself is always the last.
- A picture that is late by more than one is left out; the game is never held back.

## 12. What costs time (measured with the old renderer), and what the new one does about it

| Cost | Answer |
|---|---|
| CPU waits for the GPU's last picture before it starts the next | three pictures in flight, buffers in a ring |
| Vertices and lights copied twice (host, then GPU memory) | Apple's memory is shared: written once, where the GPU reads |
| One layer (MoltenVK) translates every call, barrier and layout | Metal directly |
| An effect ends the pass, stores and loads colour and depth | passes joined where nothing is read back; no store of what nobody reads |
| Pixel shader branches on every setting of a draw | shaders specialised by function constants, one for each kind of draw |
| Every strip is hashed whole every frame on the CPU | P5b |

## 13. Proof

The old Vulkan build stays as reference. The same demo steps in both, pictures at 1:1 without MSAA: mean difference and the largest place are reported;
every graphics setting on and off; frame times in the same scenes on a quiet Mac.
