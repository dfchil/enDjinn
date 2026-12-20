/* The DSP program the splash's sound rings in: a small room and three
 * damped feedback combs tuned to chosen pitches. Built with AICAflow's
 * public DSP program API. Private to addons/aicaflow. */
#ifndef ENJ_SPLASH_DSP_H
#define ENJ_SPLASH_DSP_H

#include <aicaflow/dsp.h>

#include <stdint.h>

#define ENJ_SPLASH_RESONATORS 3

typedef struct {
  /* afx_dsp_program_room's feedback (at most 26208) and damping, and how
   * loud the room's own combs come out. */
  uint16_t room_feedback, room_damping;
  float room_wet;
  /* Each comb's pitch, and how much of it goes left and right. */
  float hz[ENJ_SPLASH_RESONATORS], left[ENJ_SPLASH_RESONATORS], right[ENJ_SPLASH_RESONATORS];
  /* The one-pole low-pass in each comb's loop: 1 lets everything through,
   * less darkens each pass. */
  float damp;
  /* How long a comb rings, to -60 dB, at low frequencies. */
  float ring_seconds;
  /* The combs' input gain, and how much of them feeds the room. */
  float input, to_room;
} enj_splash_resonators_t;

/* Writes the program: the room on MIXS0, the combs on MIXS1, both to the
 * outputs. Returns AFX_OK or the first error. */
int enj_splash_resonator_room(afx_dsp_program_t *p, const enj_splash_resonators_t *res);

#endif
