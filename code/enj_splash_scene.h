/* The splash's picture without the PVR: a brass oil lamp with an engine on
 * its back starts in the dark, chugging faster, and smoke pours from its
 * spout; the camera follows the smoke up and to the right into the light,
 * where it gathers into the logo, which opens its eyes and smiles while the
 * smoke breaks up, and the tail's pixels fly out.
 *
 * Everything is laid out on a 640 by 480 screen with the logo in the middle;
 * enj_splash.c maps it to the real one and moves it by the camera. Private
 * to enDjinn. */
#ifndef ENJ_SPLASH_SCENE_H
#define ENJ_SPLASH_SCENE_H

#include <stdbool.h>
#include <stdint.h>

#include "enj_splash_frame.h"

/* Seconds. AICAflow's sound for the splash is timed to these. */
/* The lamp runs this long before the smoke's own timeline starts. */
#define ENJ_SPLASH_LAMP_PRE 0.8f
#define ENJ_SPLASH_FADE_OUT_START (3.95f + ENJ_SPLASH_LAMP_PRE)
#define ENJ_SPLASH_FADE_OUT_END (4.35f + ENJ_SPLASH_LAMP_PRE)
#define ENJ_SPLASH_SECONDS (4.55f + ENJ_SPLASH_LAMP_PRE)

/* The scene's size. */
#define ENJ_SPLASH_SCENE_WIDTH 640.0f
#define ENJ_SPLASH_SCENE_HEIGHT 480.0f

/* An opaque four-cornered fill, drawn as one strip: corners 0, 1, 2, 3,
 * each its own colour, shaded between them. */
typedef struct {
  float x[4], y[4], z;
  uint32_t argb[4];
} enj_splash_fill_t;

/* A one-pixel feather along a fill's edge: corners 0 and 1 on the edge,
 * opaque in rgb[0] and rgb[1], 2 and 3 a pixel out in the same colours,
 * clear; drawn translucent. */
typedef struct {
  float x[4], y[4], z;
  uint32_t rgb[2];
} enj_splash_feather_t;

/* A puff of smoke: the soft puff texture over a disc of radius r, its colour
 * and alpha argb. The faint wisps, z below 2.95, go under the rest. */
typedef struct {
  float x, y, r, z;
  uint32_t argb;
} enj_splash_puff_t;

typedef struct {
  float x, y;   /* the cell's top left at rest */
  uint32_t rgb; /* the logo's colour there */
  float born;   /* when its puff leaves the spout, on the smoke's timeline */
} enj_splash_cell_t;

typedef struct {
  /* This frame: the screen's colour, the logo (if shown), the lamp's fills
   * and feathers, the puffs, and the camera's offset, to add to all of them. */
  uint32_t screen;
  enj_splash_frame_t logo;
  bool logo_shown;
  enj_splash_fill_t *fills;
  enj_splash_feather_t *feathers;
  enj_splash_puff_t *puffs;
  int fill_count, feather_count, puff_count;
  float cam_x, cam_y;

  /* Set up once. */
  uint32_t background_from; /* the room in the dark, by default background_to dimmed */
  uint32_t background_to;   /* the light on */
  uint32_t surround;
  enj_splash_cell_t *cells; /* the logo cut into squares: one puff each */
  int cell_count;
  float spiral_x, spiral_y; /* the tail's spiral, where its pixels fly out of */
  float *crank;             /* the lamp's crank angle every millisecond */
  float strokes[64];        /* when the piston tops, seconds */
  int stroke_count;
} enj_splash_scene_t;

/* Allocates what the scene needs (about 130 KB) and works out the smoke's
 * cells; the colours are the options' own. Returns 0, or -1 with nothing
 * allocated. */
int enj_splash_scene_init(enj_splash_scene_t *scene, uint32_t background_from, uint32_t background_to,
                          uint32_t surround);
/* Builds the frame at t seconds, faded `out` of the way to the surround:
 * 0 not at all, 1 all the way (a skip). */
void enj_splash_scene_build(enj_splash_scene_t *scene, float t, float out);
void enj_splash_scene_free(enj_splash_scene_t *scene);

#endif
