/* The splash's sound on AICAflow: tools/splash/splash_sound.c's bank and
 * flow, played once as an instance of the flow, through a DSP program of a
 * room and resonators, here a hall on D (enj_splash_dsp.c). Only AICAflow's
 * public host API. Built only for a program that sets ENJ_AICAFLOW_DIR
 * (base_link.mk). */
#include <enDjinn/enj_splash_aicaflow.h>

#include <aicaflow/bank.h>
#include <aicaflow/dsp.h>
#include <aicaflow/host.h>
#include <aicaflow/result.h>

#include <stdbool.h>

#include "enj_splash_dsp.h"
#include "enj_splash_sound_assets.h"

/* A big hall, its combs on D3, A3 and D4, so that the deep D the smoke
 * swells on, the landing's gong and the glints ring on in it. */
static const enj_splash_resonators_t hall = {
    .room_feedback = 26200, /* afx_dsp_program_room takes at most 26208 */
    .room_damping = 5000,
    .room_wet = 1.5f,
    .hz = {146.83f, 220.0f, 293.66f},
    .left = {0.5f, 0.6f, 0.3f},
    .right = {0.5f, 0.3f, 0.6f},
    .damp = 0.8f,
    .ring_seconds = 2.6f,
    .input = 0.4f,
    .to_room = 0.3f,
};

static afx_bank_t bank;
static afx_asset_t flow;
static afx_instance_t instance;
static bool scene_installed;
/* The firmware has reported the instance running: until then its status is
 * still AFX_FREE, which does not mean it has ended. */
static bool seen_running;

/* Polled rather than through the end callback, which belongs to the program. */
static bool ended(void *user) {
  (void)user;
  afx_instance_status_t status;
  if (!instance) {
    return true;
  }
  if (afx_instance_status(instance, &status) != AFX_OK) {
    return true; /* recycled: it ended */
  }
  const uint32_t state = status.state;
  if (state == AFX_FREE) {
    return seen_running;
  }
  seen_running = true;
  return state == AFX_DONE || state == AFX_ERROR;
}

/* A flow or bank still in use is freed once its instance is recycled. */
static void unload(void *user) {
  if (instance && !ended(user)) {
    (void)afx_instance_stop(instance);
  }
  if (flow) {
    (void)afx_asset_release(flow);
  }
  /* A stopped flow retains the bank until its instance is recycled: released,
   * the bank goes with the flow. */
  if (bank.asset) {
    (void)afx_asset_release(bank.asset);
  }
  bank = (afx_bank_t){0};
  if (scene_installed) {
    (void)afx_dsp_scene_disable();
  }
  instance = 0;
  flow = 0;
  scene_installed = false;
}

/* AICAflow is already running: the program started it. The scene goes in
 * first, so its delay ring does not split the asset arena. */
static int load(void *user) {
  afx_dsp_program_t program;
  bank = (afx_bank_t){0};
  flow = 0;
  instance = 0;
  seen_running = false;
  int result = enj_splash_resonator_room(&program, &hall);
  if (!result) {
    result = afx_dsp_scene_program(&program, sizeof(program));
  }
  scene_installed = result == AFX_OK;
  if (!result) {
    result = afx_bank_load_memory(&bank, enj_splash_sound_bank, sizeof(enj_splash_sound_bank));
  }
  if (!result) {
    result = afx_bank_flow_upload(&bank, enj_splash_sound_flow, sizeof(enj_splash_sound_flow), &flow);
  }
  if (result != AFX_OK) {
    unload(user);
  }
  return result;
}

static int start(void *user) {
  (void)user;
  return afx_instance_activate(flow, &instance);
}

static void gain(void *user, uint8_t value) {
  (void)user;
  if (instance) {
    (void)afx_instance_gain(instance, value);
  }
}

const enj_splash_sound_t enj_splash_aicaflow_sound = {
    .load = load, .start = start, .ended = ended, .gain = gain, .unload = unload, .user = NULL};
