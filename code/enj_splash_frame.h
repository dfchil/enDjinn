/* The splash's logo without the PVR: the pose it is in, and the vertices of
 * a frame, handed to a sink one at a time. enj_splash_scene.c moves it and
 * puts the lamp and the smoke round it; enj_splash.c's sink writes it to
 * the PVR. Private to enDjinn. */
#ifndef ENJ_SPLASH_FRAME_H
#define ENJ_SPLASH_FRAME_H

#include <stdbool.h>
#include <stdint.h>

/* The geometry's records, which tools/splash/svg2splash.py writes into
 * enj_splash_art.h. Points are in the SVG's units. */
typedef struct {
  uint16_t first, count;
} enj_splash_span_t;

/* A closed outline: count points from first, and which side of it is empty,
 * where the feather goes: +1 for the side of the normal (dy, -dx) of its
 * travel, -1 for the other. */
typedef struct {
  uint16_t first, count;
  int8_t side;
} enj_splash_ring_t;

enum {
  ENJ_SPLASH_ROLE_BODY,
  ENJ_SPLASH_ROLE_LID,
  ENJ_SPLASH_ROLE_PUPIL,
  ENJ_SPLASH_ROLE_MOUTH,
  ENJ_SPLASH_ROLE_LETTER,
  ENJ_SPLASH_ROLE_PARTICLE,
};

/* One filled shape of the SVG: its points, the strips over its fill (spans
 * of enj_splash_art_strip_index) and its rings, its colour 0xAARRGGBB with
 * the fill's opacity as alpha, and what the splash animates it as. */
typedef struct {
  uint16_t first_point, points;
  uint16_t first_strip, strips;
  uint16_t first_ring, rings;
  uint32_t argb;
  uint8_t role, item;
} enj_splash_piece_t;

/* The logo at one moment: its size and place, its eyes and smile, and how
 * far it has faded in over the background. */
typedef struct {
  float k;      /* screen pixels per SVG unit */
  float cx, cy; /* the screen point the mascot's middle is drawn at */
  float lid[2]; /* each eyelid: 1 closed, 0 open */
  float mouth;  /* the smile: 0 a short dash, 1 all of it */
  float fade;   /* the logo over the background: 0 none, 1 all */
} enj_splash_pose_t;

/* The logo at rest, eyes open and smiling, on a screen of width by height
 * pixels. */
void enj_splash_pose_rest(enj_splash_pose_t *pose, float width, float height);

/* What receives a frame's vertices: x and y in screen pixels, z bigger
 * nearer, the colour, and whether the vertex ends a strip. */
typedef struct {
  void (*vertex)(void *ctx, float x, float y, float z, uint32_t argb, bool eol);
  void *ctx;
} enj_splash_sink_t;

#define ENJ_SPLASH_MAX_PIECES 32

/* A frame: the points' screen positions, worked out once and drawn by both
 * lists, and each piece's weight over the background. The caller owns the
 * buffers, enj_splash_frame_points() floats each. */
typedef struct {
  float *x, *y;
  uint16_t q[ENJ_SPLASH_MAX_PIECES]; /* 0 hidden to 256 full colour */
  uint32_t bg;                       /* the colour the logo fades to, 0xRRGGBB */
} enj_splash_frame_t;

/* The number of points the buffers need. */
unsigned enj_splash_frame_points(void);
void enj_splash_frame_build(enj_splash_frame_t *frame, const enj_splash_pose_t *pose, uint32_t bg);
/* The fills of the opaque pieces, then, for the translucent list, the fills
 * of the translucent ones and every piece's feather: a one-pixel ramp from
 * the piece's alpha to none across its outline. */
void enj_splash_frame_draw_opaque(const enj_splash_frame_t *frame, const enj_splash_sink_t *sink);
void enj_splash_frame_draw_translucent(const enj_splash_frame_t *frame, const enj_splash_sink_t *sink);

/* The colour between from (w 0) and to (w 256), 0xRRGGBB. */
static inline uint32_t enj_splash_mix(uint32_t from, uint32_t to, int32_t w) {
  uint32_t out = 0;
  for (int shift = 0; shift <= 16; shift += 8) {
    const int32_t a = (int32_t)((from >> shift) & 0xffu), b = (int32_t)((to >> shift) & 0xffu);
    out |= (uint32_t)(a + (((b - a) * w) >> 8)) << shift;
  }
  return out;
}

#endif
