# Splash screen

[Documentation](README.md)

enDjinn's splash screen, the lamp engine: in a dark room a brass lamp's
engine runs up, rattling harder as it goes, and smoke pours out of it; the
smoke climbs and gathers into the mascot, which opens its eyes and smiles,
and lifts off as the room lights up behind it. It lasts about 5.35 seconds
and fades in from, and out to, the colour the program shows around it.
Declarations are in [`enj_splash.h`](../include/enDjinn/enj_splash.h); the
[splash example](../examples/enj_splash/code/enj_splash.c) shows it and
plays it again on START.

## Showing it

After `enj_state_startup()`, push it over the mode the program starts in:

```c
enj_splash_options_t options = ENJ_SPLASH_DEFAULTS;
enj_splash_push(&options);
enj_state_run();
```

`enj_splash_push()` begins the splash and pushes a mode of its own. That
mode sets the PVR's background colour every frame, queues the drawing, skips
on START or A (`.skippable`), and when the splash is over puts back
`enj_state_get()->video.bg_color` and pops itself. The mode beneath gets its
`on_activation_fn` call as after any pop.

A program with a frame loop of its own drives it directly:

| Call | When |
| --- | --- |
| `enj_splash_begin(&options)` | Once. |
| `enj_splash_update(seconds)` | Each frame. Returns false once the splash is over. |
| `enj_splash_draw_opaque()` | Inside the open opaque list. |
| `enj_splash_draw_translucent()` | Inside the open translucent list. |
| `enj_splash_skip()` | To fade out now. |
| `enj_splash_end()` | Once update has returned false. |

Clear the screen to `enj_splash_screen()` each frame.

## Options

| Field | Default | Meaning |
| --- | --- | --- |
| `sound` | `NULL` | The sound to play with it; see below. |
| `skippable` | true | `enj_splash_push()` only: START or A skips. |
| `ready`, `user` | `NULL` | Asked every frame once the mascot is up and about to fade out; it stays up until it returns true. A skip fades out as soon as it is true. For loading behind the splash. |
| `background_from` | `ENJ_SPLASH_BACKGROUND_FROM_AUTO` | The splash's background as it starts: the dark room the lamp stands in before the light comes on, 0xRRGGBB. `ENJ_SPLASH_BACKGROUND_FROM_AUTO` dims `background_to`: `0x161a22` on the default, black on black. |
| `background_to` | `ENJ_SPLASH_WHITE` | The splash's background once the light is on, under the logo, 0xRRGGBB. The mascot is drawn for a light one. |
| `surround` | black | The screen before and after, which the splash fades in from and out to. |

`ENJ_SPLASH_WHITE` and the mascot's solid colours are colours RGB565 holds
exactly, so they stay flat in 16-bit modes; only fades and the one-pixel
edges dither.

## Sound

enDjinn plays no sound for the splash itself. `.sound` points at an
`enj_splash_sound_t`, five calls into the program's sound driver: `load` from
`enj_splash_begin()`, `start` at the third update, `ended`, `gain` while a
skip fades out, and `unload` from `enj_splash_end()`. `start` comes two
updates after the picture's first because a picture reaches the screen
about two vertical blanks after its update, while the sound starts at once.
The splash lets the sound ring out for up to 1.5 seconds after the picture.

enDjinn has a sound made for it, timed to the picture: the engine chugging
at the lamp's own crank speed, the smoke swirling up and landing as the
logo with a gong, the word coming in on a run of glints, a letter on
each, all ringing on in a hall. It is an [AICAflow](https://github.com/dfchil/AICAflow) bank and
flow, played once as an instance through AICAflow's public host API. It is
in `addons/aicaflow`, outside the library, and a Dreamcast program that uses
AICAflow builds it in by setting `ENJ_AICAFLOW_DIR` to its AICAflow
checkout in `local.cfg.mk`, with AICAflow's `driver/sh4` built:

```make
ENJ_AICAFLOW_DIR := path/to/AICAflow
```

`base_link.mk` then adds AICAflow's headers and links its host library. The program hands the sound to the splash:

```c
#include <enDjinn/enj_splash_aicaflow.h>

options.sound = &enj_splash_aicaflow_sound;
```

It installs its own DSP program and loads a bank (75 KB) and a flow
(18 KB), all freed again when the splash ends; install the program's own
DSP scene afterwards. What it is made of:

- **Bank**: a struck steel plate, 0.7 s at 22.05 kHz, made by modal
  synthesis: twenty partials at a plate's inharmonic ratios to A3, each a
  slightly detuned pair so that it beats, the higher ones dying sooner,
  after a click of noise; a music box tine, 0.8 s, three cantilever modes
  over A5; a noise loop (8 KB, 8-bit); and a saw and a sine cycle. Played
  higher and with short envelopes, the plate is also the engine's ticks, the
  sparks and the blink; played low and long, the gongs.
- **Flow**: 2349 events, 18 KB, on 22 channels. The engine's chugs follow
  the scene's `lamp_hz`, integrated a millisecond at a time; the smoke's
  events run `ENJ_SPLASH_LAMP_PRE` (0.8 s) after the lamp's.
- **DSP**: a room and three resonators, damped feedback combs, built with
  AICAflow's DSP program API in `addons/aicaflow/enj_splash_dsp.c`: a big
  hall, the combs on D3, A3 and D4. The lamp's clank, the landing's gong and the glints go
  to the combs, and the gongs and the air all to the room, so they ring on
  after the logo lands.

[`tools/splash/splash_sound.c`](../tools/splash/splash_sound.c) writes it
with AICAforge's event compiler; `tools/splash/splash_sound.sh AICAFLOW_DIR`
builds and runs it and writes `addons/aicaflow/enj_splash_sound_assets.c`
and `.h`, the bank and flow as C arrays.

AICAflow loads its own firmware onto the AICA. A program that uses it sets
`flags.no_snd_init` before `enj_state_startup()`. Otherwise the startup loads
KOS's sound driver onto the ARM, and `afx_init()` stops it again straight
away:

```c
enj_state_init_defaults();
enj_state_get()->flags.no_snd_init = 1;
enj_state_startup();
afx_init(firmware, sizeof(firmware));
```

## What it uses

- The opaque and translucent lists, with direct rendering, at z from 0.6 to
  about 3.1; no fog or modifier volumes.
- One 64x64 ARGB4444 texture, a soft round puff it makes at
  `enj_splash_begin()`: 8 KB of VRAM.
- Presort for the translucent list: the smoke must be drawn in the order it
  is submitted. The splash calls `pvr_set_presort_mode(true)` every frame it
  shows, and for the two frames after puts back the mode enDjinn was set up
  with (`video.pvr_params.autosort_disabled`), as KOS sets the mode for the
  frame being built. It waits for the TA (`pvr_wait_ready()`) before each
  call: under strict pacing the update runs before the last frame's render
  has started, and KOS would put the mode in the matrix being rendered.
- Besides the logo's strips, at most 896 fills and 1,152 feathers for the
  lamp and 192 smoke puffs a frame, at most about 390 KB of the vertex
  buffer (386 KB measured on a Dreamcast) and some 130 KB of heap from
  `enj_splash_begin()` to `enj_splash_end()`.
- `vid_mode`'s resolution, with or without FSAA.

## How it draws

The picture is laid out on a 640x480 stage, which the splash scales to the
screen's height and centres; the camera moves over it.

[`tools/splash/svg2splash.py`](../tools/splash/svg2splash.py) turns
[`docs/img/enDjinn.svg`](img/enDjinn.svg) into `code/enj_splash_art.h`:
each filled shape becomes a piece with its points, triangle strips over its
fill and its outlines. [`enj_splash_frame.c`](../code/enj_splash_frame.c)
draws the logo at rest: each opaque piece's fill in the opaque list, the
translucent ones and the shading in the translucent list, and a one-pixel
feather outside every outline, from the piece's alpha at the outline to none
a pixel out, so that the edges are smooth without FSAA. (The fill already
covers the pixels inside, so a feather that started inside would reach only
half strength; the lamp's feathers lie outside its edges the same way.) The eyelids are the outline's eye holes
filled with the face's colour, squashed up to open the eyes; the mouth
grows into its smile.

[`enj_splash_scene.c`](../code/enj_splash_scene.c) makes the rest of each
frame, with no PVR calls:

- the lamp, from filled polygons each with a feather round its edge: its
  cylinder, piston, flywheel and spout, brass lit from the upper left. Each
  part is shaded across its corners (Gouraud) as the round thing it is: the
  body as a dome, the cylinder, fins and foot in upright strips, the spout
  as a tube, the handle and the flywheel's rim as bent bars; the fins and
  the body cast a little shadow under them. Its
  crank speed follows a curve (`lamp_hz`); at each top of the piston the lamp
  jolts and rattles, harder as the engine runs up, and the camera kicks
  with it;
- the smoke, as textured octagons, in one stream: puffs leave the spout at
  an even rate, rise up a curved plume into a vortex above the lamp, swirl
  round it anticlockwise, the way the tail curls, and spiral in from there
  each to its cell of the logo's outline (24 px cells), pale while fresh
  and taking the logo's colour as they land; a few large wisps swirl wider
  behind them;
- the logo fading in under the smoke as it gathers, its word only after
  the smoke has gone (which spares the PVR that fill), and the room's light
  coming up as the smoke lifts off.

The lamp is no longer drawn once it is out of sight (from 2.3 s).

`make -C tests splash-preview` builds
[`tests/apps/splash_preview`](../tests/apps/splash_preview/code/splash_preview.c)
for pc-endjinn, which plays the splash offscreen at 60 frames a second and
saves every frame, and writes them to `tests/splash_preview.mp4`.
`SPLASH_BG_TO=000000 make -C tests splash-preview` previews it on another
background, and `SPLASH_BG_FROM=RRGGBB` with another dark room to start in.
