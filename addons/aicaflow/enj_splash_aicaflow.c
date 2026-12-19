/* The splash's sound on AICAflow: tools/splash/splash_sound.c's bank and
 * flow, played by AICAflow's splash sound player through its room and
 * resonators, here a hall on D. Built only for a program that sets
 * ENJ_AICAFLOW_DIR (base_link.mk). */
#include <enDjinn/enj_splash_aicaflow.h>

#include <aicaflow/result.h>
#include <aicaflow/splash_sound.h>

#include <stddef.h>

#include "enj_splash_sound_assets.h"

/* A big hall, its combs on D3, A3 and D4, so that the deep D the smoke
 * swells on, the landing's gong and the glints ring on in it. */
static const afx_splash_resonators_t hall = {
    .room_feedback = 26200, /* afx_dsp_program_room takes at most 26208 */
    .room_damping = 5000,
    .room_wet = 1.5,
    .hz = {146.83, 220.0, 293.66},
    .left = {0.5, 0.6, 0.3},
    .right = {0.5, 0.3, 0.6},
    .damp = 0.8,
    .ring_seconds = 2.6,
    .input = 0.4,
    .to_room = 0.3,
};

static const afx_splash_sound_t sound = {
    enj_splash_sound_bank, sizeof(enj_splash_sound_bank), enj_splash_sound_flow, sizeof(enj_splash_sound_flow),
    &hall,
};

static int load(void *user) {
  (void)user;
  const int result = afx_splash_sound_load(&sound);
  if (result != AFX_OK) {
    afx_splash_sound_unload();
  }
  return result;
}

static int start(void *user) {
  (void)user;
  return afx_splash_sound_start();
}

static bool ended(void *user) {
  (void)user;
  return afx_splash_sound_ended();
}

static void gain(void *user, uint8_t value) {
  (void)user;
  afx_splash_sound_gain(value);
}

static void unload(void *user) {
  (void)user;
  afx_splash_sound_unload();
}

const enj_splash_sound_t enj_splash_aicaflow_sound = {
    .load = load, .start = start, .ended = ended, .gain = gain, .unload = unload, .user = NULL};
