/* The splash's sound, played by AICAflow: the lamp engine, timed to the
 * picture. A brass lamp glints and its lid clanks; its engine chugs and
 * ticks at the picture's crank speed over a flywheel's whir; the smoke
 * swirls up over low air and a deep D, is pulled into the logo and lands
 * with a boom and a gong; its tail's pixels spark into place, the smoke
 * lifts off over a bowed gong, a glint sweeps up as the eyes open, the word
 * comes in on a run of glints and the blink ticks twice, all ringing on in a
 * hall tuned to D. About 5.8 s.
 *
 * Dreamcast only, and only in a program that sets ENJ_AICAFLOW_DIR to its
 * AICAflow checkout (see docs/splash.md): base_link.mk then builds
 * addons/aicaflow in and links AICAflow's host library.
 * AICAflow must be initialised:
 *
 *   enj_splash_options_t options = ENJ_SPLASH_DEFAULTS;
 *   options.sound = &enj_splash_aicaflow_sound;
 *   enj_splash_push(&options);
 *
 * It installs its own DSP program and loads a bank (75 KB) and a flow
 * (18 KB); when the splash ends the DSP is off and its ring free, and the
 * bank and flow are freed, or after a skip are freed as AICAflow recycles
 * the stopped flow's instance. Install the program's own DSP scene
 * afterwards. */
#ifndef ENJ_SPLASH_AICAFLOW_H
#define ENJ_SPLASH_AICAFLOW_H

#include <enDjinn/enj_splash.h>

ENJ_BEGIN_DECLS

extern const enj_splash_sound_t enj_splash_aicaflow_sound;

ENJ_END_DECLS

#endif
