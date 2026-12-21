/* enDjinn's splash screen, the lamp engine: a brass lamp's engine runs up
 * in a dark room, rattling harder as it goes, and smoke pours out of it; the
 * smoke climbs into the mascot, which takes shape, opens its eyes and
 * smiles, and the smoke lifts off as the room lights up. About 5.35 s. The
 * logo is drawn from docs/img/enDjinn.svg and the lamp from polygons, both
 * anti-aliased vector shapes; the smoke is puffs of one 64x64 texture it
 * makes itself (8 KB of VRAM). No files.
 *
 * It plays no sound of its own; a program gives it one through .sound.
 * enDjinn has one timed to the picture, played by AICAflow
 * (enj_splash_aicaflow_sound in <enDjinn/enj_splash_aicaflow.h>).
 *
 * In an enDjinn program, after enj_state_startup():
 *
 *   enj_splash_options_t options = ENJ_SPLASH_DEFAULTS;
 *   enj_splash_push(&options);    the splash's mode, over the current one
 *   enj_state_run();
 *
 * The mode pops itself once the splash is over, revealing the mode beneath,
 * whose on_activation_fn is called as for any pop. START or A skips it.
 *
 * Or from a program's own frame loop, as with AICAflow's splash:
 *
 *   enj_splash_begin(&options);                   once
 *   running = enj_splash_update(seconds);         seconds since the last frame
 *   enj_splash_draw_opaque();                     inside the open OP list
 *   enj_splash_draw_translucent();                inside the open TR list
 *   enj_splash_end();                             once update returns false
 *
 * and clear the screen to enj_splash_screen() each frame.
 *
 * The splash draws into the opaque and translucent lists only, at z from
 * 0.6 to about 3.1, with direct rendering, centred on vid_mode's resolution
 * with or without FSAA. Its smoke needs the translucent list drawn in the
 * order it is submitted: the splash turns presort on (pvr_set_presort_mode)
 * every frame it shows, and puts the program's mode back for the two
 * frames after, so a program drawing its own lists in the same frames gets
 * presort too. It takes about 140 KB of the heap from begin to end. */
#ifndef ENJ_SPLASH_H
#define ENJ_SPLASH_H

#include <stdbool.h>
#include <stdint.h>

#include <enDjinn/enj_api.h>

ENJ_BEGIN_DECLS

/* The splash's sound, played by the program's sound driver. Every call is
 * made on the splash's thread; any may be NULL. */
typedef struct {
  /* From enj_splash_begin: load what the sound needs. Non-zero means there
   * is no sound, and nothing else is called. */
  int (*load)(void *user);
  /* At the third update, as the first picture reaches the screen: start it.
   * Non-zero stops the sound there. */
  int (*start)(void *user);
  /* Whether it has played to its end. The splash lets it ring out for a
   * moment after the picture, until this is true. */
  bool (*ended)(void *user);
  /* Its loudness, 255 full to 0 silent, as a skip fades it out. */
  void (*gain)(void *user, uint8_t gain);
  /* From enj_splash_end: stop it and free what load took. */
  void (*unload)(void *user);
  void *user;
} enj_splash_sound_t;

typedef struct {
  /* NULL for a silent splash. Borrowed until enj_splash_end. */
  const enj_splash_sound_t *sound;
  /* enj_splash_push only: START or A on any controller skips. */
  bool skippable;
  /* NULL, or asked every frame once the name is in and the logo is about to
   * fade out: the logo stays up until it returns true. A skip fades out as
   * soon as it is true. */
  bool (*ready)(void *user);
  void *user;
  /* The splash's background as it starts, the dark room the lamp stands in
   * before the light comes on, 0xRRGGBB; or ENJ_SPLASH_BACKGROUND_FROM_AUTO
   * for background_to dimmed (0x161a22 on the default, black on black). */
  uint32_t background_from;
  /* The splash's background once the light is on, under the logo, 0xRRGGBB.
   * The mascot is drawn for a light one. */
  uint32_t background_to;
  /* The screen before and after, 0xRRGGBB: the splash fades in from it and
   * out to it. */
  uint32_t surround;
} enj_splash_options_t;

/* Near-white, a colour RGB565 holds exactly, so that it stays flat in
 * 16-bit modes. The mascot's solid colours are such colours too. */
#define ENJ_SPLASH_WHITE 0xf8fcf8u

/* For options.background_from: background_to, dimmed. */
#define ENJ_SPLASH_BACKGROUND_FROM_AUTO 0xff000000u

#define ENJ_SPLASH_DEFAULTS                                                                        \
  {.sound = NULL, .skippable = true, .ready = NULL, .user = NULL, .background_from = ENJ_SPLASH_BACKGROUND_FROM_AUTO, \
   .background_to = ENJ_SPLASH_WHITE, .surround = 0x000000u}

/* Sets the splash up. Returns 0, or the sound's load result: the picture
 * plays either way. The sound starts two updates after the first, with the
 * first picture on the screen. */
int enj_splash_begin(const enj_splash_options_t *options);
/* Moves the splash on by seconds. Returns false once it is over: the picture
 * faded out to the surround and the sound rung out. */
bool enj_splash_update(float seconds);
/* Draw the current frame into the open opaque or translucent list. */
void enj_splash_draw_opaque(void);
void enj_splash_draw_translucent(void);
/* Fades the splash out now, over half a second, or once ready says so. */
void enj_splash_skip(void);
/* Stops the sound and frees what enj_splash_begin set up. */
void enj_splash_end(void);
/* The screen's colour now, 0xRRGGBB: the background, or on the way to or
 * from the surround. */
uint32_t enj_splash_screen(void);

/* Begins the splash and pushes a mode that runs it inside enj_state_run():
 * it sets the PVR's background colour each frame, queues the drawing, skips
 * on START or A if .skippable, and when the splash is over ends it, puts
 * back enDjinn's background colour and pops itself. Returns 0, or as
 * enj_splash_begin, or -1 if the mode stack is full (the splash is then
 * ended again). */
int enj_splash_push(const enj_splash_options_t *options);

ENJ_END_DECLS

#endif
