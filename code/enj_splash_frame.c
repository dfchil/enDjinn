/* The splash's logo, as enj_splash_frame.h says: plain C, no PVR. The
 * pieces are drawn as svg2splash.py laid them out, but for the eyelids,
 * squashed up to their tops to open the eyes, and the smile, grown from
 * its middle. */
#include "enj_splash_frame.h"

#include <math.h>
#include <stddef.h>

#include "enj_splash_art.h"

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

_Static_assert(ARRAY_LEN(enj_splash_art_pieces) <= ENJ_SPLASH_MAX_PIECES, "too many pieces");

/* The mascot's height on the screen. */
#define HEIGHT_FRACTION 0.86f

void enj_splash_pose_rest(enj_splash_pose_t *p, float width, float height) {
  p->k = height * HEIGHT_FRACTION / (ENJ_SPLASH_ART_Y1 - ENJ_SPLASH_ART_Y0);
  p->cx = width * 0.5f;
  p->cy = height * 0.5f;
  p->lid[0] = p->lid[1] = 0.0f;
  p->mouth = 1.0f;
  p->fade = 1.0f;
}

unsigned enj_splash_frame_points(void) { return ENJ_SPLASH_ART_POINTS; }

void enj_splash_frame_build(enj_splash_frame_t *f, const enj_splash_pose_t *p, uint32_t bg) {
  const float mx = (ENJ_SPLASH_ART_X0 + ENJ_SPLASH_ART_X1) * 0.5f, my = (ENJ_SPLASH_ART_Y0 + ENJ_SPLASH_ART_Y1) * 0.5f;
  const float ox = p->cx - mx * p->k, oy = p->cy - my * p->k;
  const int32_t fade_q = (int32_t)(p->fade * 256.0f + 0.5f);
  f->bg = bg;
  for (size_t n = 0; n < ARRAY_LEN(enj_splash_art_pieces); n++) {
    const enj_splash_piece_t *pc = &enj_splash_art_pieces[n];
    const unsigned end = pc->first_point + pc->points;
    const int item = pc->item;
    /* A lid all but open is not drawn: under it is the eye. */
    f->q[n] = pc->role == ENJ_SPLASH_ROLE_LID && p->lid[item] < 0.01f ? 0 : (uint16_t)fade_q;
    if (f->q[n] == 0) {
      continue;
    }
    if (pc->role == ENJ_SPLASH_ROLE_LID) {
      const float top = enj_splash_art_lid_box[item][1], lid = p->lid[item];
      for (unsigned i = pc->first_point; i < end; i++) {
        f->x[i] = ox + enj_splash_art_xy[i][0] * p->k;
        f->y[i] = oy + (top + (enj_splash_art_xy[i][1] - top) * lid) * p->k;
      }
    } else if (pc->role == ENJ_SPLASH_ROLE_MOUTH) {
      const float *box = enj_splash_art_mouth_box[0];
      const float mcx = (box[0] + box[2]) * 0.5f, mcy = (box[1] + box[3]) * 0.5f;
      const float mkx = 0.3f + 0.7f * p->mouth, mky = 0.35f + 0.65f * p->mouth;
      for (unsigned i = pc->first_point; i < end; i++) {
        f->x[i] = ox + (mcx + (enj_splash_art_xy[i][0] - mcx) * mkx) * p->k;
        f->y[i] = oy + (mcy + (enj_splash_art_xy[i][1] - mcy) * mky) * p->k;
      }
    } else {
      for (unsigned i = pc->first_point; i < end; i++) {
        f->x[i] = ox + enj_splash_art_xy[i][0] * p->k;
        f->y[i] = oy + enj_splash_art_xy[i][1] * p->k;
      }
    }
  }
}

static inline float piece_z(size_t n) { return 1.0f + 0.01f * (float)n; }

static void draw_fill(const enj_splash_frame_t *f, size_t n, const enj_splash_sink_t *sink) {
  const enj_splash_piece_t *pc = &enj_splash_art_pieces[n];
  const uint32_t argb = (pc->argb & 0xff000000u) | enj_splash_mix(f->bg, pc->argb, f->q[n]);
  const float z = piece_z(n);
  for (unsigned s = pc->first_strip; s < pc->first_strip + pc->strips; s++) {
    const enj_splash_span_t *span = &enj_splash_art_strips[s];
    const uint16_t *index = &enj_splash_art_strip_index[span->first];
    for (unsigned i = 0; i < span->count; i++) {
      const uint16_t v = index[i];
      sink->vertex(sink->ctx, f->x[v], f->y[v], z, argb, i + 1u == span->count);
    }
  }
}

void enj_splash_frame_draw_opaque(const enj_splash_frame_t *f, const enj_splash_sink_t *sink) {
  for (size_t n = 0; n < ARRAY_LEN(enj_splash_art_pieces); n++) {
    if (f->q[n] && enj_splash_art_pieces[n].argb >> 24 == 0xffu) {
      draw_fill(f, n, sink);
    }
  }
}

/* The unit normal (dy, -dx) of the edge from a to b, or 0 if it has no
 * length. */
static inline void edge_normal(const enj_splash_frame_t *f, uint16_t a, uint16_t b, float *nx, float *ny) {
  const float dx = f->x[b] - f->x[a], dy = f->y[b] - f->y[a], d = dx * dx + dy * dy;
  if (d < 1e-8f) {
    *nx = *ny = 0.0f;
    return;
  }
  const float r = 1.0f / sqrtf(d);
  *nx = dy * r;
  *ny = -dx * r;
}

/* The feather: from the outline, at the piece's alpha, to a pixel out, at
 * none, along the mitred normal on the empty side. The fill already covers
 * the pixels inside the outline, so a feather that started inside would
 * reach only half strength at the edge. The mitre is capped at about three
 * pixels at the sharpest corners. */
static void draw_ring(const enj_splash_frame_t *f, size_t n, const enj_splash_ring_t *ring,
                      const enj_splash_sink_t *sink) {
  const enj_splash_piece_t *pc = &enj_splash_art_pieces[n];
  const uint32_t rgb = enj_splash_mix(f->bg, pc->argb, f->q[n]), alpha = pc->argb & 0xff000000u;
  const float z = piece_z(n), half = 0.5f * (float)ring->side;
  const uint16_t first = ring->first, count = ring->count;
  float n0x, n0y;
  edge_normal(f, first + count - 1, first, &n0x, &n0y);
  for (unsigned i = 0; i <= count; i++) {
    const uint16_t v = first + i % count, next = first + (i + 1) % count;
    float n1x, n1y;
    edge_normal(f, v, next, &n1x, &n1y);
    /* (n0 + n1) * 2 / |n0 + n1|^2 is the mitre: 1 / cos of half the turn
     * long. Past the limit, or beside an edge with no length, one edge's
     * normal stands in. */
    float mx = n0x + n1x, my = n0y + n1y;
    const float d = mx * mx + my * my;
    if (d < 0.4f) {
      const bool first_edge = n0x != 0.0f || n0y != 0.0f;
      mx = first_edge ? n0x : n1x;
      my = first_edge ? n0y : n1y;
    } else {
      mx *= 2.0f / d;
      my *= 2.0f / d;
    }
    mx *= half;
    my *= half;
    const float x = f->x[v], y = f->y[v];
    sink->vertex(sink->ctx, x, y, z, alpha | rgb, false);
    sink->vertex(sink->ctx, x + 2.0f * mx, y + 2.0f * my, z, rgb, i == count);
    n0x = n1x;
    n0y = n1y;
  }
}

void enj_splash_frame_draw_translucent(const enj_splash_frame_t *f, const enj_splash_sink_t *sink) {
  for (size_t n = 0; n < ARRAY_LEN(enj_splash_art_pieces); n++) {
    const enj_splash_piece_t *pc = &enj_splash_art_pieces[n];
    if (!f->q[n]) {
      continue;
    }
    if (pc->argb >> 24 != 0xffu) {
      draw_fill(f, n, sink);
    }
    for (unsigned r = pc->first_ring; r < pc->first_ring + pc->rings; r++) {
      draw_ring(f, n, &enj_splash_art_rings[r], sink);
    }
  }
}
