/* The splash's picture, as enj_splash_scene.h says: plain C, no PVR.
 *
 * t is the splash's time. The lamp runs from 0; the smoke has a timeline of
 * its own, st = t - ENJ_SPLASH_LAMP_PRE, on which its puffs leave the spout
 * on the engine's strokes, swirl, and from about 0.75 gather each to its
 * square of the logo, which shows under them from 1.95 and is whole as they
 * break up from 2.0. The eyes open at 2.5, the smile grows from 2.65, the
 * tail's pixels fly out from 2.0 and the logo blinks at 3.45.
 *
 * The lamp's engine turns at lamp_hz(t): it starts at 0.3, is at full speed
 * by 1.0 and runs down from 1.5 to a stop at 2.2. Each time the piston tops
 * the lamp rattles on its foot and the camera takes some of the kick, more
 * as it climbs to the logo. AICAflow's sound for the splash chugs on the
 * same strokes, from the same function. */
#include "enj_splash_scene.h"

#include <enDjinn/enj_splash.h>

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

#include "enj_splash_art.h"

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))
#define PI 3.14159265358979f
#define PIECES ((int)ARRAY_LEN(enj_splash_art_pieces))
#define W ENJ_SPLASH_SCENE_WIDTH
#define H ENJ_SPLASH_SCENE_HEIGHT
#define PRE ENJ_SPLASH_LAMP_PRE

/* The room the lamp stands in, before the camera finds the light, on the
 * default background; on another, unless the program sets one, the
 * background dimmed as much. */
#define ROOM 0x161a22u
/* The lamp's shapes: 667 fills and 968 feathers. */
#define MAX_FILLS 896
#define MAX_FEATHERS 1152
/* Some 85 puffs at most, the wisps and the exhaust's. */
#define MAX_PUFFS 192
/* The smoke's squares of the logo, in pixels: one puff each. */
#define CELL 24.0f
/* The crank's angle every millisecond up to here. */
#define CRANK_STEPS 2600
/* The word comes in letter by letter, on the smoke's timeline, once the
 * smoke has gone: each letter on its own tine of the sound's run of glints,
 * at the tine's onset as tools/splash/splash_sound.c plays it (45 ms apart
 * from 2.85 plus its fixed jitter; the run's last three tines ring on after
 * the word). Each fades in this fast, starting TEXT_LEAD before its tine:
 * set by eye and ear, as a letter landing with its tine reads as late. */
static const float text_in[] = {2.835f, 2.884f, 2.930f, 2.973f, 3.028f, 3.069f, 3.128f};
#define TEXT_FADE 0.06f
#define TEXT_LEAD 0.15f
/* The puffs leave on the strokes' rhythm, this far apart. */
#define SMOKE_FROM 0.12f  /* the first puff leaves the spout */
#define SMOKE_SPAN 0.95f  /* and the stream runs this long */
/* By now the camera has left the lamp; its last sliver at the bottom is
 * covered, and it costs the SH-4 5 ms a frame to build. */
#define LAMP_GONE 2.3f

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline float smooth(float u) {
  u = clampf(u, 0.0f, 1.0f);
  return u * u * (3.0f - 2.0f * u);
}
static inline float ease_out_back(float u, float s) {
  u = clampf(u, 0.0f, 1.0f) - 1.0f;
  return 1.0f + u * u * ((s + 1.0f) * u + s);
}
static uint32_t hash(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352du;
  x ^= x >> 15;
  x *= 0x846ca68bu;
  x ^= x >> 16;
  return x;
}
/* The same number in [0, 1] every frame for (a, b). */
static float rnd(uint32_t a, uint32_t b) {
  return (float)(hash(a * 7919u + b * 104729u + 17u) & 0xffffffu) / 16777215.0f;
}

static const uint32_t smoke_rgb[3] = {0x6f93d0u, 0x9ab6e6u, 0x4064a8u};

/* The scene being built: the helpers add to it. */
static enj_splash_scene_t *S;

/* ---- the lamp's shapes ---------------------------------------------------- */

/* The lamp is lit from the upper left and a little in front: (LX, LY, LZ)
 * is the light's unit vector, y down the screen, z out of it. The shapes
 * take their colours raw, tone them for the light and mix them over the
 * screen as the lamp fades in. */
#define LX (-0.45f)
#define LY (-0.6f)
#define LZ 0.66f
static uint32_t lamp_screen;
static int32_t lamp_w;
/* raw, lit by l from -1 (in shadow) to 1 (in full light), over the screen. */
static uint32_t tone(uint32_t raw, float l) {
  l = clampf(l, -1.0f, 1.0f);
  const uint32_t c = l >= 0.0f ? enj_splash_mix(raw, 0xfff6dcu, (int32_t)(l * 190.0f))
                               : enj_splash_mix(raw, 0x241606u, (int32_t)(-l * 200.0f));
  return enj_splash_mix(lamp_screen, c, lamp_w);
}
/* raw on a surface facing (nx, ny, nz), the light's effect amt strong: as
 * it is where the light falls at about 70 degrees, lighter nearer square on,
 * darker turned away. */
static uint32_t lit(uint32_t raw, float nx, float ny, float nz, float amt) {
  return tone(raw, amt * 1.6f * (LX * nx + LY * ny + LZ * nz - 0.3f));
}

/* A feather along the edge a to b, on the side of the unit normal (nx, ny):
 * from the edge, opaque, to a pixel out, clear; ca at a and cb at b. The
 * fill covers the pixels inside, so a feather that started inside would
 * reach only half strength. */
static void feather_edge2(float ax, float ay, float bx, float by, float nx, float ny, float z, uint32_t ca, uint32_t cb) {
  if (S->feather_count == MAX_FEATHERS) {
    return;
  }
  S->feathers[S->feather_count++] = (enj_splash_feather_t){
      {ax, bx, ax + nx, bx + nx}, {ay, by, ay + ny, by + ny}, z, {ca & 0xffffffu, cb & 0xffffffu}};
}
static void fill4c(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, float z, uint32_t c0,
                   uint32_t c1, uint32_t c2, uint32_t c3) {
  if (S->fill_count < MAX_FILLS) {
    S->fills[S->fill_count++] = (enj_splash_fill_t){
        {x0, x1, x2, x3},
        {y0, y1, y2, y3},
        z,
        {0xff000000u | c0, 0xff000000u | c1, 0xff000000u | c2, 0xff000000u | c3}};
  }
}
/* A convex polygon of n points, filled and feathered all round: cm in the
 * middle and pc[k] at each point, or cm all over if pc is NULL. */
static void fe_polygon_c(const float *px, const float *py, const uint32_t *pc, int n, float z, uint32_t cm) {
  float mx = 0.0f, my = 0.0f;
  for (int k = 0; k < n; k++) {
    mx += px[k];
    my += py[k];
  }
  mx /= (float)n;
  my /= (float)n;
  for (int k = 0; k < n; k++) {
    const int k1 = (k + 1) % n;
    const uint32_t c0 = pc ? pc[k] : cm, c1 = pc ? pc[k1] : cm;
    fill4c(mx, my, px[k], py[k], px[k1], py[k1], px[k1], py[k1], z, cm, c0, c1, c1);
    float nx = py[k1] - py[k], ny = px[k] - px[k1];
    const float d = sqrtf(nx * nx + ny * ny);
    if (d < 1e-4f) {
      continue;
    }
    nx /= d;
    ny /= d;
    if (nx * (px[k] - mx) + ny * (py[k] - my) < 0.0f) {
      nx = -nx;
      ny = -ny;
    }
    feather_edge2(px[k], py[k], px[k1], py[k1], nx, ny, z, c0, c1);
  }
}
static void fe_polygon(const float *px, const float *py, int n, float z, uint32_t rgb) {
  fe_polygon_c(px, py, NULL, n, z, rgb);
}
enum { ELLIPSE_SEG = 28 };
static float unit_cos[ELLIPSE_SEG], unit_sin[ELLIPSE_SEG]; /* no sine per vertex on the SH-4 */
/* An ellipse round (x, y), ra along the unit direction (ux, uy) and rb
 * across it, in as few sides as its size needs: 7 for a rivet, 14 for a
 * hub, 28 for the body. Flat in rgb if amt is 0, else raw shaded as a dome. */
static void ellipse(float x, float y, float ra, float rb, float ux, float uy, float z, uint32_t rgb, uint32_t raw,
                    float amt) {
  const float r = fmaxf(ra, rb);
  const int step = r < 4.5f ? 4 : r < 12.0f ? 2 : 1, n = ELLIPSE_SEG / step;
  float px[ELLIPSE_SEG], py[ELLIPSE_SEG];
  uint32_t pc[ELLIPSE_SEG];
  for (int k = 0; k < n; k++) {
    const float c = unit_cos[k * step], sn = unit_sin[k * step];
    px[k] = x + ra * c * ux - rb * sn * uy;
    py[k] = y + ra * c * uy + rb * sn * ux;
    if (amt != 0.0f) {
      pc[k] = lit(raw, c * ux - sn * uy, c * uy + sn * ux, 0.0f, amt);
    }
  }
  fe_polygon_c(px, py, amt != 0.0f ? pc : NULL, n, z, amt != 0.0f ? lit(raw, 0.0f, 0.0f, 1.0f, amt) : rgb);
}
static void fe_ellipse(float x, float y, float rx, float ry, float z, uint32_t rgb) {
  ellipse(x, y, rx, ry, 1.0f, 0.0f, z, rgb, 0, 0.0f);
}
static void fe_dome(float x, float y, float rx, float ry, float z, uint32_t raw, float amt) {
  ellipse(x, y, rx, ry, 1.0f, 0.0f, z, 0, raw, amt);
}
static void fe_quad(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, float z, uint32_t rgb) {
  const float px[4] = {x0, x1, x2, x3}, py[4] = {y0, y1, y2, y3};
  fe_polygon(px, py, 4, z, rgb);
}
static void fe_line(float ax, float ay, float bx, float by, float w, float z, uint32_t rgb) {
  const float dx = bx - ax, dy = by - ay, d = sqrtf(dx * dx + dy * dy);
  if (d < 1e-4f) {
    return;
  }
  const float nx = -dy / d * w * 0.5f, ny = dx / d * w * 0.5f;
  fe_quad(ax + nx, ay + ny, bx + nx, by + ny, bx - nx, by - ny, ax - nx, ay - ny, z, rgb);
}
/* An upright round body, shaded in strips across it: half0 each side of x
 * at y0, half1 at y1, its foot bowing down by bow in the middle (an ellipse
 * bow_rx wide, for one standing in a collar; 0 for a straight one). Its
 * foot is feathered only if `foot`. */
static void fe_round(float x, float half0, float half1, float y0, float y1, float bow, float bow_rx, bool foot, float z,
                     uint32_t raw, float amt) {
  enum { STRIPS = 6 };
  float xt[STRIPS + 1], xb[STRIPS + 1], yb[STRIPS + 1];
  uint32_t c[STRIPS + 1];
  for (int i = 0; i <= STRIPS; i++) {
    const float u = -1.0f + 2.0f * (float)i / STRIPS;
    xt[i] = x + half0 * u;
    xb[i] = x + half1 * u;
    const float d = half1 * u / (bow_rx > 0.0f ? bow_rx : 1.0f);
    yb[i] = y1 + bow * sqrtf(fmaxf(0.0f, 1.0f - d * d));
    c[i] = lit(raw, u, 0.0f, sqrtf(fmaxf(0.0f, 1.0f - u * u)), amt);
  }
  for (int i = 0; i < STRIPS; i++) {
    fill4c(xt[i], y0, xb[i], yb[i], xt[i + 1], y0, xb[i + 1], yb[i + 1], z, c[i], c[i], c[i + 1], c[i + 1]);
    feather_edge2(xt[i], y0, xt[i + 1], y0, 0.0f, -1.0f, z, c[i], c[i + 1]);
    if (foot) {
      const float dx = xb[i + 1] - xb[i], dy = yb[i + 1] - yb[i], d = sqrtf(dx * dx + dy * dy);
      feather_edge2(xb[i], yb[i], xb[i + 1], yb[i + 1], -dy / d, dx / d, z, c[i], c[i + 1]);
    }
  }
  for (int side = 0; side < 2; side++) {
    const int i = side ? STRIPS : 0;
    const float dx = xb[i] - xt[i], dy = yb[i] - y0, d = sqrtf(dx * dx + dy * dy), sg = side ? 1.0f : -1.0f;
    float nx = dy / d, ny = -dx / d;
    if (nx * sg < 0.0f) {
      nx = -nx;
      ny = -ny;
    }
    feather_edge2(xt[i], y0, xb[i], yb[i], nx, ny, z, c[i], c[i]);
  }
}
/* A thick arc, radius r, width w, from angle a0 to a1: filled in one piece,
 * feathered only along its two curves and its ends, so its segments leave
 * no seams. Flat in rgb if amt is 0, else raw shaded as a round bar bent
 * into the arc, its outer edge facing out and its inner edge in. */
static void arc(float cx, float cy, float r, float w, float a0, float a1, float z, uint32_t rgb, uint32_t raw, float amt) {
  const float ri = r - w * 0.5f, ro = r + w * 0.5f;
  /* About 4 pixels a side along the outer curve, so a whole wheel is round. */
  const int SEG = (int)clampf(fabsf(a1 - a0) * ro / 4.0f, 4.0f, 40.0f);
  float c0 = cosf(a0), s0 = sinf(a0);
  uint32_t ci0 = rgb, co0 = rgb;
  if (amt != 0.0f) {
    ci0 = lit(raw, -0.6f * c0, -0.6f * s0, 0.8f, amt);
    co0 = lit(raw, 0.6f * c0, 0.6f * s0, 0.8f, amt);
  }
  const uint32_t cia = ci0, coa = co0;
  for (int k = 0; k < SEG; k++) {
    const float u1 = a0 + (a1 - a0) * (float)(k + 1) / SEG;
    const float c1 = cosf(u1), s1 = sinf(u1);
    uint32_t ci1 = rgb, co1 = rgb;
    if (amt != 0.0f) {
      ci1 = lit(raw, -0.6f * c1, -0.6f * s1, 0.8f, amt);
      co1 = lit(raw, 0.6f * c1, 0.6f * s1, 0.8f, amt);
    }
    fill4c(cx + ri * c0, cy + ri * s0, cx + ro * c0, cy + ro * s0, cx + ri * c1, cy + ri * s1, cx + ro * c1, cy + ro * s1, z,
           ci0, co0, ci1, co1);
    const float um = a0 + (a1 - a0) * ((float)k + 0.5f) / SEG, nx = cosf(um), ny = sinf(um);
    feather_edge2(cx + ro * c0, cy + ro * s0, cx + ro * c1, cy + ro * s1, nx, ny, z, co0, co1);
    feather_edge2(cx + ri * c0, cy + ri * s0, cx + ri * c1, cy + ri * s1, -nx, -ny, z, ci0, ci1);
    c0 = c1;
    s0 = s1;
    ci0 = ci1;
    co0 = co1;
  }
  const float e[2] = {a0, a1}, dir = a1 > a0 ? 1.0f : -1.0f;
  const uint32_t ei[2] = {cia, ci0}, eo[2] = {coa, co0};
  for (int k = 0; k < 2; k++) {
    const float c = cosf(e[k]), sn = sinf(e[k]), side = k ? 1.0f : -1.0f;
    feather_edge2(cx + ri * c, cy + ri * sn, cx + ro * c, cy + ro * sn, -sn * side * dir, c * side * dir, z, ei[k], eo[k]);
  }
}
static void fe_arc(float cx, float cy, float r, float w, float a0, float a1, float z, uint32_t rgb) {
  arc(cx, cy, r, w, a0, a1, z, rgb, 0, 0.0f);
}
static void fe_ring(float cx, float cy, float r, float w, float a0, float a1, float z, uint32_t raw, float amt) {
  arc(cx, cy, r, w, a0, a1, z, 0, raw, amt);
}

/* A strip of n points along (px, py), pw wide at each: filled in one piece,
 * feathered along both sides, and across its ends if `caps`, so a curve of
 * many segments shows no joins. Its left side (to the left of travel, as
 * the screen shows it) is cl[k] at each point and its right cr[k], or rgb
 * all over if they are NULL. */
enum { RIBBON_MAX = 16 };
static void fe_ribbon(const float *px, const float *py, const float *pw, const uint32_t *cl, const uint32_t *cr, int n,
                      bool caps, float z, uint32_t rgb) {
  float lx[RIBBON_MAX], ly[RIBBON_MAX], rx[RIBBON_MAX], ry[RIBBON_MAX], tx[RIBBON_MAX], ty[RIBBON_MAX];
  uint32_t ql[RIBBON_MAX], qr[RIBBON_MAX];
  for (int i = 0; i < n; i++) {
    const int a = i ? i - 1 : 0, b = i + 1 < n ? i + 1 : n - 1;
    float dx = px[b] - px[a], dy = py[b] - py[a];
    const float d = sqrtf(dx * dx + dy * dy);
    dx /= d;
    dy /= d;
    tx[i] = dx;
    ty[i] = dy;
    lx[i] = px[i] - dy * pw[i] * 0.5f;
    ly[i] = py[i] + dx * pw[i] * 0.5f;
    rx[i] = px[i] + dy * pw[i] * 0.5f;
    ry[i] = py[i] - dx * pw[i] * 0.5f;
    ql[i] = cl ? cl[i] : rgb;
    qr[i] = cr ? cr[i] : rgb;
  }
  for (int i = 0; i + 1 < n; i++) {
    fill4c(lx[i], ly[i], rx[i], ry[i], lx[i + 1], ly[i + 1], rx[i + 1], ry[i + 1], z, ql[i], qr[i], ql[i + 1], qr[i + 1]);
    /* Each side's own normal, turned away from the strip. */
    for (int side = 0; side < 2; side++) {
      const float *ex = side ? rx : lx, *ey = side ? ry : ly;
      const uint32_t *q = side ? qr : ql;
      const float dx = ex[i + 1] - ex[i], dy = ey[i + 1] - ey[i], d = sqrtf(dx * dx + dy * dy);
      if (d < 1e-4f) {
        continue;
      }
      float nx = -dy / d, ny = dx / d;
      const float ox = side ? ty[i] : -ty[i], oy = side ? -tx[i] : tx[i];
      if (nx * ox + ny * oy < 0.0f) {
        nx = -nx;
        ny = -ny;
      }
      feather_edge2(ex[i], ey[i], ex[i + 1], ey[i + 1], nx, ny, z, q[i], q[i + 1]);
    }
  }
  if (caps) {
    feather_edge2(rx[0], ry[0], lx[0], ly[0], -tx[0], -ty[0], z, qr[0], ql[0]);
    feather_edge2(lx[n - 1], ly[n - 1], rx[n - 1], ry[n - 1], tx[n - 1], ty[n - 1], z, ql[n - 1], qr[n - 1]);
  }
}

/* The lamp's raw colours. */
#define GOLD 0xd6a84au
#define BRASS 0xc49342u /* the cylinder, a shade under the gold */
#define SHADE 0xa77a2eu
#define DARK 0x6e4f1eu
#define LIGHT 0xf6e0a2u
#define STEEL 0x55657eu
#define STEEL_L 0x8b9bb4u
#define SHINE 0xfffbe8u
#define SHADOW 0x3c2a0eu
#define FLOOR_SHADOW 0x4e3816u

/* A cooling fin across the cylinder at (x, y), its lit top edge brightest
 * on the left, and its shadow on the cylinder under it at zs. */
static void fin(float x, float y, float s, float z, float zs) {
  fe_round(x, 20 * s, 20 * s, y + 2.25f * s, y + 4.6f * s, 0.0f, 0.0f, true, zs, SHADOW, 0.5f);
  fe_round(x, 28 * s, 28 * s, y - 2.25f * s, y + 2.25f * s, 0.0f, 0.0f, true, z, GOLD, 0.8f);
  fe_line(x - 26 * s, y - 1.3f * s, x + 6 * s, y - 1.3f * s, 1.6f * s, z + 0.001f, tone(LIGHT, 0.0f));
  fe_line(x - 22 * s, y - 1.3f * s, x - 12 * s, y - 1.3f * s, 1.6f * s, z + 0.002f, tone(SHINE, 0.0f));
}

/* The lamp, at (lx, ly), s its size, its colours mixed w/256 over the
 * screen, the crank at `phase`. */
static void draw_lamp(float lx, float ly, float s, float phase, int32_t w) {
  lamp_screen = S->screen;
  lamp_w = w;
  const uint32_t shade = tone(SHADE, 0.0f), dark = tone(DARK, 0.0f), light = tone(LIGHT, 0.0f);
  const uint32_t steel = tone(STEEL, 0.0f), shine = tone(SHINE, 0.0f);
  const float z = 0.6f;
  /* The engine at its back: a finned cylinder, the piston, a flywheel and
   * the rod between them. */
  const float cyl_x = lx - 6.0f * s, cyl_top = ly - 92.0f * s, cyl_bot = ly - 18.0f * s;
  fe_round(cyl_x, 20 * s, 20 * s, cyl_top, cyl_bot, 0.0f, 0.0f, true, z, BRASS, 0.9f);
  /* The fins; the lowest is drawn with the collar, over the body. */
  for (int k = 0; k < 5; k++) {
    fin(cyl_x, cyl_top + (7.0f + 10.5f * (float)k) * s, s, z + 0.01f, z + 0.005f);
  }
  const float stroke = 0.5f - 0.5f * cosf(phase); /* 0 at the top */
  const float head = cyl_top - (8.0f + 20.0f * (1.0f - stroke)) * s;
  fe_round(cyl_x, 3.5f * s, 3.5f * s, head, cyl_top + 2 * s, 0.0f, 0.0f, true, z + 0.02f, STEEL_L, 0.8f);
  fe_line(cyl_x - 1.5f * s, cyl_top + 2 * s, cyl_x - 1.5f * s, head, 1.6f * s, z + 0.021f, shine);
  fe_round(cyl_x, 13 * s, 13 * s, head - 6 * s, head + 3 * s, 0.0f, 0.0f, true, z + 0.03f, GOLD, 0.8f);
  fe_line(cyl_x - 11 * s, head - 4.5f * s, cyl_x + 4 * s, head - 4.5f * s, 2.0f * s, z + 0.031f, light);
  const float fw_x = lx - 66.0f * s, fw_y = ly - 62.0f * s, fw_r = 27.0f * s;
  /* Its pedestal: a post up from the body to the axle, behind the wheel,
   * its foot under the body. */
  fe_round(fw_x, 3.5f * s, 9 * s, fw_y, ly - 12 * s, 0.0f, 0.0f, true, z - 0.01f, DARK, 0.7f);
  fe_ring(fw_x, fw_y, fw_r, 6.0f * s, 0.0f, 2.0f * PI, z + 0.015f, SHADE, 0.8f);
  for (int k = 0; k < 5; k++) {
    const float a = phase + 2.0f * PI * (float)k / 5.0f;
    fe_line(fw_x, fw_y, fw_x + (fw_r - 2.0f * s) * cosf(a), fw_y + (fw_r - 2.0f * s) * sinf(a), 3.0f * s, z + 0.02f,
            shade);
  }
  /* The rim's shine, fixed to the light while the wheel turns. */
  fe_arc(fw_x, fw_y, fw_r + 1.2f * s, 2.0f * s, PI * 1.02f, PI * 1.48f, z + 0.017f, light);
  fe_arc(fw_x, fw_y, fw_r + 1.2f * s, 2.0f * s, PI * 1.16f, PI * 1.32f, z + 0.018f, shine);
  fe_dome(fw_x, fw_y, 6.0f * s, 6.0f * s, z + 0.03f, LIGHT, 0.6f);
  fe_ellipse(fw_x - 1.8f * s, fw_y - 1.8f * s, 2.2f * s, 2.2f * s, z + 0.031f, shine);
  const float pin_x = fw_x + 0.62f * fw_r * cosf(phase - PI * 0.5f), pin_y = fw_y + 0.62f * fw_r * sinf(phase - PI * 0.5f);
  fe_line(pin_x, pin_y, cyl_x, head, 4.0f * s, z + 0.04f, steel);
  fe_dome(pin_x, pin_y, 3.5f * s, 3.5f * s, z + 0.045f, STEEL_L, 0.7f);
  /* The lamp: a foot, the body with its shadow and shine, a curving spout,
   * the lid ring and a curled handle. */
  fe_ellipse(lx, ly + 40 * s, 44 * s, 8 * s, z + 0.05f, tone(FLOOR_SHADOW, 0.0f));
  fe_round(lx, 22 * s, 34 * s, ly + 18 * s, ly + 40 * s, 0.0f, 0.0f, true, z + 0.051f, SHADE, 0.8f);
  {
    /* The body's shadow on the foot, just under its belly, within the
     * foot's sides. */
    enum { BS = 9 };
    float px[BS], py[BS], pw[BS];
    for (int k = 0; k < BS; k++) {
      const float u = -1.0f + 2.0f * (float)k / (BS - 1), dx = 23.0f * u;
      px[k] = lx + dx * s;
      py[k] = ly + (31.0f * sqrtf(1.0f - dx * dx / 6400.0f) + 1.0f) * s;
      pw[k] = 5.0f * s;
    }
    fe_ribbon(px, py, pw, NULL, NULL, BS, true, z + 0.052f, tone(SHADOW, 0.0f));
  }
  /* The spout: one tapering curve out of the body's side and up to the
   * right, its root under the body, round: dark beneath, lit on top, with a
   * lit line along it. */
  enum { SP = 12 };
  float sx[SP], sy[SP], sw[SP], hx[SP], hy[SP], hw[SP];
  uint32_t sl[SP], sr[SP];
  for (int k = 0; k < SP; k++) {
    const float u = (float)k / (SP - 1), v = 1.0f - u;
    sx[k] = lx + (v * v * 48.0f + 2.0f * u * v * 120.0f + u * u * 142.0f) * s;
    sy[k] = ly + (v * v * 4.0f + 2.0f * u * v * 2.0f - u * u * 44.0f) * s;
    sw[k] = (8.0f + 18.0f * v * v) * s;
  }
  for (int k = 0; k < SP; k++) {
    const int a = k ? k - 1 : 0, b = k + 1 < SP ? k + 1 : SP - 1;
    const float dx = sx[b] - sx[a], dy = sy[b] - sy[a], d = sqrtf(dx * dx + dy * dy), tx = dx / d, ty = dy / d;
    sl[k] = lit(GOLD, -ty * 0.75f, tx * 0.75f, 0.66f, 0.8f);
    sr[k] = lit(GOLD, ty * 0.75f, -tx * 0.75f, 0.66f, 0.8f);
  }
  fe_ribbon(sx, sy, sw, sl, sr, SP, true, z + 0.055f, 0);
  {
    /* Its mouth, seen a little from the side: a lit rim round a dark hole,
     * across the tube's end and foreshortened along it. */
    const float dx = sx[SP - 1] - sx[SP - 2], dy = sy[SP - 1] - sy[SP - 2], d = sqrtf(dx * dx + dy * dy);
    const float tx = dx / d, ty = dy / d, r = 0.5f * sw[SP - 1];
    ellipse(sx[SP - 1], sy[SP - 1], 0.42f * (r + 1.2f * s), r + 1.2f * s, tx, ty, z + 0.057f, 0, GOLD, 0.8f);
    ellipse(sx[SP - 1] + 0.3f * s * tx, sy[SP - 1] + 0.3f * s * ty, 0.36f * (r - 0.3f * s), r - 0.3f * s, tx, ty,
            z + 0.0572f, tone(SHADOW, 0.0f), 0, 0.0f);
  }
  for (int pass = 0; pass < 2; pass++) {
    const int k0 = pass ? 5 : 3, k1 = pass ? 8 : SP - 2; /* short of the mouth */
    int n = 0;
    for (int k = k0; k <= k1; k++, n++) {
      const int a = k - 1, b = k + 1 < SP ? k + 1 : SP - 1;
      const float dx = sx[b] - sx[a], dy = sy[b] - sy[a], d = sqrtf(dx * dx + dy * dy), o = 0.28f * sw[k];
      hx[n] = sx[k] + dy / d * o;
      hy[n] = sy[k] - dx / d * o;
      hw[n] = 2.0f * s;
    }
    fe_ribbon(hx, hy, hw, NULL, NULL, n, true, z + 0.0565f + 0.0005f * (float)pass, pass ? shine : light);
  }
  fe_dome(lx, ly, 80 * s, 31 * s, z + 0.06f, GOLD, 0.75f);
  fe_dome(lx + 6 * s, ly + 15 * s, 62 * s, 12 * s, z + 0.061f, SHADE, 0.6f);
  fe_ellipse(lx - 24 * s, ly - 13 * s, 34 * s, 8 * s, z + 0.062f, light);
  fe_ellipse(lx - 34 * s, ly - 15 * s, 12 * s, 3.5f * s, z + 0.0625f, shine);
  /* A band of rivets round the belly. */
  for (int k = 0; k < 9; k++) {
    /* Evenly along the middle of the band (lx + 6, ly + 15, 62 by 12),
     * well in from its ends, bowing down with the belly. */
    const float u = (float)k / 4.0f - 1.0f, rx = lx + (6.0f + 50.0f * u) * s;
    const float ry = ly + (12.0f + 6.0f * sqrtf(1.0f - 0.8f * u * u)) * s;
    fe_ellipse(rx, ry, 2.6f * s, 2.6f * s, z + 0.0627f, dark);
    fe_ellipse(rx - 0.7f * s, ry - 0.7f * s, 1.1f * s, 1.1f * s, z + 0.0628f, light);
  }
  /* The cylinder stands in a collar on a plate: its foot drawn again over
   * the body, down to the collar's front lip. */
  const float col_y = ly - 22 * s, col_rx = 22 * s, col_ry = 5 * s;
  fe_dome(cyl_x, col_y, 32 * s, 7 * s, z + 0.063f, SHADE, 0.6f);
  fe_round(cyl_x, 20 * s, 20 * s, ly - 31 * s, col_y, col_ry, col_rx, false, z + 0.064f, BRASS, 0.9f);
  fin(cyl_x, cyl_top + (7.0f + 10.5f * 5.0f) * s, s, z + 0.066f, z + 0.065f);
  {
    enum { LIP = 13 };
    float px[LIP], py[LIP], pw[LIP];
    uint32_t pc[LIP];
    for (int k = 0; k < LIP; k++) {
      const float a = PI * (float)k / (LIP - 1);
      px[k] = cyl_x + (col_rx + 1.0f * s) * cosf(a);
      py[k] = col_y + (col_ry + 0.6f * s) * sinf(a);
      pw[k] = 3.2f * s;
      pc[k] = lit(GOLD, cosf(a), 0.0f, sinf(a), 0.8f); /* facing out of the round */
    }
    fe_ribbon(px, py, pw, pc, pc, LIP, true, z + 0.067f, 0);
  }
  /* The handle: a curl out of the body's back and into it again, both ends
   * under the body. */
  fe_ring(lx - 82.0f * s, ly - 4.0f * s, 20.0f * s, 8.0f * s, PI * 0.3f, PI * 1.8f, z + 0.05f, GOLD, 0.8f);
  fe_arc(lx - 82.0f * s, ly - 4.0f * s, 22.5f * s, 2.0f * s, PI * 1.05f, PI * 1.45f, z + 0.0505f, light);
}

/* The shapes from fills[f0] and feathers[e0] on: turned by a about (px, py),
 * then moved by (dx, dy). */
static void jolt(int f0, int e0, float px, float py, float a, float dx, float dy) {
  const float c = cosf(a), sn = sinf(a);
  for (int i = f0; i < S->fill_count; i++) {
    for (int k = 0; k < 4; k++) {
      const float x = S->fills[i].x[k] - px, y = S->fills[i].y[k] - py;
      S->fills[i].x[k] = px + c * x - sn * y + dx;
      S->fills[i].y[k] = py + sn * x + c * y + dy;
    }
  }
  for (int i = e0; i < S->feather_count; i++) {
    for (int k = 0; k < 4; k++) {
      const float x = S->feathers[i].x[k] - px, y = S->feathers[i].y[k] - py;
      S->feathers[i].x[k] = px + c * x - sn * y + dx;
      S->feathers[i].y[k] = py + sn * x + c * y + dy;
    }
  }
}

/* ---- the engine ------------------------------------------------------------ */

/* The crank's turns a second at t. AICAflow's sound integrates the same. */
static float lamp_hz(float t) {
  if (t < 0.3f || t > 2.2f) {
    return 0.0f;
  }
  return (2.0f + 11.3f * smooth((t - 0.3f) / 0.7f)) * (1.0f - 0.85f * smooth((t - 1.5f) / 0.6f));
}
static float crank_at(float t) {
  const int i = (int)(t * 1000.0f);
  return S->crank[i < 0 ? 0 : i >= CRANK_STEPS ? CRANK_STEPS - 1 : i];
}
/* The engine's rattle at t: each stroke kicks, the kick rings and dies in
 * about 50 ms, harder the faster the crank turns; the last heavy strokes as
 * it runs down into the logo kick at full strength too. dx, dy and rock
 * come out about -1 to 1. */
static void rattle(float t, float *dx, float *dy, float *rock) {
  *dx = *dy = *rock = 0.0f;
  for (int k = 0; k < S->stroke_count; k++) {
    const float u = t - S->strokes[k];
    if (u < 0.0f) {
      break;
    }
    if (u > 0.12f) {
      continue;
    }
    const uint32_t h = (uint32_t)k * 2654435761u;
    const float side = (float)((h >> 8) & 1023u) / 511.5f - 1.0f, lift = 0.7f + 0.3f * ((float)((h >> 20) & 255u) / 255.0f);
    const float speed = clampf(lamp_hz(S->strokes[k]) / 13.3f, 0.0f, 1.0f);
    const float amp = 0.35f + 0.65f * fmaxf(speed, smooth((S->strokes[k] - 1.2f) / 0.4f));
    const float ring = expf(-u / 0.04f) * cosf(2.0f * PI * 22.0f * u);
    *dx += amp * ring * side;
    *dy -= amp * ring * lift;
    *rock += amp * ring * ((k & 1) ? 1.0f : -1.0f);
  }
}

/* ---- the smoke ------------------------------------------------------------- */

static void puff(float x, float y, float r, float z, uint32_t argb) {
  if (S->puff_count < MAX_PUFFS) {
    S->puffs[S->puff_count++] = (enj_splash_puff_t){x, y, r, z, argb};
  }
}
/* A puff of exhaust from (x, y), `since` seconds old, blown up and right. */
static void exhaust(float x, float y, float since, float size, float alpha) {
  if (since < 0.0f || since > 0.7f) {
    return;
  }
  const float u = since / 0.7f, grow = 1.0f - (1.0f - u) * (1.0f - u);
  puff(x + 40.0f * grow * size, y - 70.0f * grow * size, size * (18.0f + 50.0f * grow), 3.5f,
       (uint32_t)(255.0f * alpha * (1.0f - u) * (1.0f - u)) << 24 | smoke_rgb[1]);
}

/* The lids: closed until `open`, open over 0.16 s, and a blink at `blink`. */
static float lid_at(float t, float open, float blink) {
  float lid = 1.0f - smooth((t - open) / 0.16f);
  const float b = t - blink;
  if (b > 0.0f && b < 0.07f) {
    lid = fmaxf(lid, smooth(b / 0.07f));
  } else if (b >= 0.07f && b < 0.2f) {
    lid = fmaxf(lid, 1.0f - smooth((b - 0.1f) / 0.1f));
  }
  return lid;
}

/* The point a puff is at u of its way up the plume from the spout (px, py)
 * to (x, y), the vortex's entry: rising first, then leaning in. */
static void plume(float px, float py, float uo, float *x, float *y) {
  const float v = 1.0f - uo, qx = px + 40.0f, qy = py - 160.0f;
  *x = v * v * px + 2.0f * v * uo * qx + uo * uo * *x;
  *y = v * v * py + 2.0f * v * uo * qy + uo * uo * *y;
}

#define VORTEX_R 165.0f  /* the vortex's radius where the plume joins it */
#define VORTEX_IN 1.3f   /* the entry's angle: low right, where the plume
                          * leans in; the vortex turns anticlockwise on
                          * screen, as the tail curls */
#define PLUME_TIME 0.7f  /* seconds from the spout to the vortex */

/* The angle a puff has come round the vortex `since` seconds after joining
 * it: faster as it is drawn in. The vortex's angles fall, anticlockwise on
 * screen. */
static float vortex_turn(float since) {
  since = fmaxf(since, 0.0f);
  return since * (2.6f + 1.6f * fminf(since, 1.2f));
}
/* Its radius: it joins the vortex at the entry's, then spreads out to `ring`
 * times that, out towards the screen's corners, closing in a little as it
 * circles on. */
static float vortex_radius(float since, float ring) {
  since = fmaxf(since, 0.0f);
  return VORTEX_R * (1.0f + (ring - 1.0f) * smooth(since / 0.5f)) * (1.0f - 0.15f * smooth(since / 1.1f));
}
/* x in [0, 2 pi). */
static float wrap(float x) {
  x = fmodf(x, 2.0f * PI);
  return x < 0.0f ? x + 2.0f * PI : x;
}

/* The smoke at st on its own timeline, from the spout at (px, py), as much
 * of it kept as `keep`. It is one stream: each puff leaves the spout on a
 * stroke, a little after it, climbs the plume to the vortex's entry low on
 * its right, circles on anticlockwise round the middle behind the ones
 * before it, faster as it is drawn in, and spirals in to its square of the
 * logo, shrinking and taking its colour; it breaks up once the logo is
 * whole. Wisps that never
 * gather take the same way, round the outside. */
static void smoke(float st, float px, float py, float keep) {
  const float cx = W * 0.5f, cy = H * 0.5f, c = CELL;
  for (int i = 0; i < S->cell_count; i++) {
    const enj_splash_cell_t *cell = &S->cells[i];
    const uint32_t n = (uint32_t)i;
    const float born = cell->born;
    const float in = smooth((st - born) / 0.08f);
    if (in <= 0.0f) {
      continue;
    }
    /* Up the plume to the entry, then round the vortex and in to its
     * square: in the vortex's own squashed circle, angle and radius go
     * over to its square's, the angle always onwards (falling). */
    const float arrive = born + PLUME_TIME, since = st - arrive, ring = 0.85f + 1.0f * rnd(n, 13u);
    const float pace = 0.75f + 0.5f * rnd(n, 12u); /* its own speed round, to spread them */
    const float go = fmaxf(arrive + 0.15f, 1.2f + 0.35f * rnd(n, 15u)), end = fmaxf(go + 0.4f, 1.95f + 0.3f * rnd(n, 14u));
    const float e = smooth((st - go) / (end - go));
    const float tx = cell->x + c * 0.5f - cx, ty = (cell->y + c * 0.5f - cy) / 0.7f;
    const float at = VORTEX_IN - pace * vortex_turn(go - arrive);
    const float aim = at - 0.6f - wrap(at - 0.6f - atan2f(ty, tx));
    const float ang = (1.0f - e) * (VORTEX_IN - pace * vortex_turn(since)) + e * aim;
    const float rad = (1.0f - e) * vortex_radius(since, ring) + e * sqrtf(tx * tx + ty * ty);
    float x = cx + rad * cosf(ang), y = cy + 0.7f * rad * sinf(ang);
    const float breathe = 1.0f + 0.12f * sinf(2.0f * PI * (0.6f + 0.5f * rnd(n, 18u)) * st + 6.0f * rnd(n, 19u));
    float r = ((40.0f + 32.0f * rnd(n, 16u)) * (1.0f - e) + c * 1.6f * e) * breathe;
    /* Up the plume, swaying, the column widening on the way, the smoke
     * leaving the spout pale and blueing as it goes. */
    /* At an even pace up the plume, so that it flows on into the vortex
     * rather than piling up at the entry. */
    const float uo = clampf((st - born) / PLUME_TIME, 0.0f, 1.0f), v = 1.0f - uo;
    const float mid = 4.0f * uo * v; /* 0 at both ends, 1 half way */
    const float sway = 26.0f * sinf(5.0f * uo + 2.5f * st + 6.0f * rnd(n, 25u)) * mid;
    const float spread = 60.0f * (rnd(n, 27u) - 0.5f) * mid;
    plume(px, py, uo, &x, &y);
    x += sway + spread;
    y += 0.4f * spread;
    r *= 0.45f + 0.55f * uo;
    const float fresh = v * v;
    float alpha = (0.21f + 0.50f * e * e) * in;
    /* Breaking up: grows a little, rises and thins away. */
    const float off = smooth((st - 2.0f - 0.4f * rnd(n, 17u)) / 0.6f);
    r *= 1.0f + 0.45f * off;
    y -= 50.0f * off;
    alpha *= (1.0f - off) * (1.0f - off);
    if (alpha * keep <= 0.03f) {
      continue; /* too faint to see, as dear for the PVR to fill */
    }
    /* The colour of its square only near the end, and smoke again as it
     * goes; the eyes' whites and blacks stay smoke, the logo shows them. */
    const uint32_t cr = cell->rgb >> 16, cg = (cell->rgb >> 8) & 0xffu, cb = cell->rgb & 0xffu;
    const uint32_t luma = (cr * 3u + cg * 6u + cb) / 10u;
    const uint32_t target = luma > 200u || luma < 50u ? 0x4064a8u : cell->rgb;
    uint32_t rgb = enj_splash_mix(enj_splash_mix(smoke_rgb[i % 3], target, (int32_t)(e * e * 256.0f)), smoke_rgb[i % 3],
                                  (int32_t)(off * 256.0f));
    if (fresh > 0.0f) {
      rgb = enj_splash_mix(rgb, 0xd2ddf0u, (int32_t)(fresh * 200.0f));
    }
    puff(x, y, r, 3.0f + 0.0001f * (float)i, (uint32_t)(255.0f * alpha * keep) << 24 | rgb);
  }
  for (int k = 0; k < 10; k++) {
    const uint32_t n = (uint32_t)k;
    const float wb = 0.1f + 0.07f * (float)k; /* one after another */
    if (st <= wb || st <= 0.0f) {
      continue;
    }
    const float life = smooth((st - wb) / 0.15f) * (1.0f - smooth((st - 1.4f - 0.5f * rnd(n, 23u)) / 0.5f));
    if (life <= 0.0f) {
      continue;
    }
    const float since = st - wb - PLUME_TIME, ring = 1.6f + 0.5f * rnd(n, 22u);
    const float ang = VORTEX_IN - 0.8f * vortex_turn(since), rad = vortex_radius(since, ring);
    float x = cx + rad * cosf(ang), y = cy + 0.7f * rad * sinf(ang);
    const float uo = clampf((st - wb) / PLUME_TIME, 0.0f, 1.0f);
    plume(px, py, uo, &x, &y);
    puff(x, y, (80.0f + 50.0f * rnd(n, 24u)) * (0.4f + 0.6f * uo), 2.9f,
         (uint32_t)(96.0f * life * keep) << 24 | smoke_rgb[k % 3]);
  }
}

/* The tail's pixels: in the spiral until 2.0 on the smoke's timeline, then
 * flown out to their places one after another, arcing up. */
static void pixels_fly(float st) {
  for (int n = 0; n < PIECES; n++) {
    const enj_splash_piece_t *pc = &enj_splash_art_pieces[n];
    if (pc->role != ENJ_SPLASH_ROLE_PARTICLE) {
      continue;
    }
    const float u = clampf((st - 2.0f - 0.07f * (float)pc->item) / 0.3f, 0.0f, 1.0f);
    const float back = 1.0f - u * u * (3.0f - 2.0f * u);
    if (back <= 0.0f) {
      continue;
    }
    float mx = 0.0f, my = 0.0f;
    for (unsigned i = pc->first_point; i < pc->first_point + pc->points; i++) {
      mx += S->logo.x[i];
      my += S->logo.y[i];
    }
    mx /= (float)pc->points;
    my /= (float)pc->points;
    const float dx = (S->spiral_x - mx) * back, dy = (S->spiral_y - my) * back - 40.0f * sinf(PI * back);
    for (unsigned i = pc->first_point; i < pc->first_point + pc->points; i++) {
      S->logo.x[i] += dx;
      S->logo.y[i] += dy;
    }
  }
}

/* ---- set up ----------------------------------------------------------------- */

/* The logo's colour at (x, y) at rest, over the background, or -1 where
 * there is none. */
static int64_t colour_at(float x, float y) {
  int64_t out = -1;
  for (int n = 0; n < PIECES; n++) {
    const enj_splash_piece_t *pc = &enj_splash_art_pieces[n];
    if (pc->role == ENJ_SPLASH_ROLE_LID) {
      continue; /* the eyes open */
    }
    bool in = false;
    for (unsigned s = pc->first_strip; s < (unsigned)(pc->first_strip + pc->strips) && !in; s++) {
      const enj_splash_span_t *span = &enj_splash_art_strips[s];
      const uint16_t *idx = &enj_splash_art_strip_index[span->first];
      for (unsigned i = 2; i < span->count && !in; i++) {
        const float ax = S->logo.x[idx[i - 2]], ay = S->logo.y[idx[i - 2]];
        const float bx = S->logo.x[idx[i - 1]], by = S->logo.y[idx[i - 1]];
        const float qx = S->logo.x[idx[i]], qy = S->logo.y[idx[i]];
        const float d1 = (x - bx) * (ay - by) - (ax - bx) * (y - by);
        const float d2 = (x - qx) * (by - qy) - (bx - qx) * (y - qy);
        const float d3 = (x - ax) * (qy - ay) - (qx - ax) * (y - ay);
        const bool neg = d1 < 0 || d2 < 0 || d3 < 0, pos = d1 > 0 || d2 > 0 || d3 > 0;
        in = !(neg && pos);
      }
    }
    if (!in) {
      continue;
    }
    const uint32_t under = out < 0 ? S->background_to : (uint32_t)out, a = pc->argb >> 24;
    out = enj_splash_mix(under, pc->argb & 0xffffffu, (int32_t)(a + (a >> 7)));
  }
  return out;
}

/* The room in the dark for a background: ROOM on the default, and on
 * another the background dimmed by as much, channel by channel. */
static uint32_t dimmed(uint32_t background) {
  uint32_t out = 0;
  for (int shift = 0; shift <= 16; shift += 8) {
    const uint32_t r = (ROOM >> shift) & 0xffu, b = (background >> shift) & 0xffu, w = (ENJ_SPLASH_WHITE >> shift) & 0xffu;
    const uint32_t v = r * b / w;
    out |= (v > 255u ? 255u : v) << shift;
  }
  return out;
}

int enj_splash_scene_init(enj_splash_scene_t *scene, uint32_t background_from, uint32_t background_to,
                          uint32_t surround) {
  *scene = (enj_splash_scene_t){.background_to = background_to & 0xffffffu, .surround = surround & 0xffffffu};
  scene->background_from = background_from == ENJ_SPLASH_BACKGROUND_FROM_AUTO ? dimmed(scene->background_to)
                                                                               : background_from & 0xffffffu;
  S = scene;
  const unsigned points = enj_splash_frame_points();
  scene->logo.x = malloc(points * sizeof(float));
  scene->logo.y = malloc(points * sizeof(float));
  scene->fills = malloc(MAX_FILLS * sizeof(enj_splash_fill_t));
  scene->feathers = malloc(MAX_FEATHERS * sizeof(enj_splash_feather_t));
  scene->puffs = malloc(MAX_PUFFS * sizeof(enj_splash_puff_t));
  scene->crank = malloc(CRANK_STEPS * sizeof(float));
  /* The logo at rest, and the squares it is cut into. */
  enj_splash_pose_t p;
  enj_splash_pose_rest(&p, W, H);
  float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
  int nx = 0, ny = 0;
  if (scene->logo.x && scene->logo.y) {
    enj_splash_frame_build(&scene->logo, &p, scene->background_to);
    /* Only the pieces the rest pose builds: the open lids are skipped, and
     * their points hold whatever the heap held, from the program before. */
    for (int n = 0; n < PIECES; n++) {
      const enj_splash_piece_t *pc = &enj_splash_art_pieces[n];
      if (!scene->logo.q[n]) {
        continue;
      }
      for (unsigned i = pc->first_point; i < (unsigned)pc->first_point + pc->points; i++) {
        x0 = fminf(x0, scene->logo.x[i]);
        y0 = fminf(y0, scene->logo.y[i]);
        x1 = fmaxf(x1, scene->logo.x[i]);
        y1 = fmaxf(y1, scene->logo.y[i]);
      }
    }
    nx = (int)ceilf((x1 - x0) / CELL) + 1;
    ny = (int)ceilf((y1 - y0) / CELL) + 1;
    scene->cells = malloc(sizeof(enj_splash_cell_t) * (size_t)(nx * ny));
  }
  if (!scene->logo.x || !scene->logo.y || !scene->fills || !scene->feathers || !scene->puffs || !scene->crank ||
      !scene->cells) {
    enj_splash_scene_free(scene);
    return -1;
  }
  for (int j = 0; j < ny; j++) {
    for (int i = 0; i < nx; i++) {
      const float x = x0 + (float)i * CELL, y = y0 + (float)j * CELL;
      const int64_t rgb = colour_at(x + CELL * 0.5f, y + CELL * 0.5f);
      if (rgb >= 0) {
        scene->cells[scene->cell_count++] = (enj_splash_cell_t){x, y, (uint32_t)rgb, 0.0f};
      }
    }
  }
  /* The puffs leave the spout one after another at an even rate, a steady
   * stream, in an order that mixes the logo's squares. */
  for (int i = 0; i < scene->cell_count; i++) {
    const float key = rnd((uint32_t)i, 11u);
    int rank = 0;
    for (int j = 0; j < scene->cell_count; j++) {
      const float kj = rnd((uint32_t)j, 11u);
      rank += kj < key || (kj == key && j < i);
    }
    scene->cells[i].born = SMOKE_FROM + SMOKE_SPAN * ((float)rank + 0.5f * (1.0f + rnd((uint32_t)i, 26u))) /
                                            (float)scene->cell_count;
  }
  const float mx = (ENJ_SPLASH_ART_X0 + ENJ_SPLASH_ART_X1) * 0.5f, my = (ENJ_SPLASH_ART_Y0 + ENJ_SPLASH_ART_Y1) * 0.5f;
  scene->spiral_x = p.cx + (ENJ_SPLASH_ART_SPIRAL_X - mx) * p.k;
  scene->spiral_y = p.cy + (ENJ_SPLASH_ART_SPIRAL_Y - my) * p.k;
  /* The crank's angle, integrated a millisecond at a time, and its tops. */
  float a = 0.0f;
  for (int i = 0; i < CRANK_STEPS; i++) {
    const float before = a;
    a += 2.0f * PI * lamp_hz((float)i * 0.001f) * 0.001f;
    scene->crank[i] = a;
    if (floorf(a / (2.0f * PI)) > floorf(before / (2.0f * PI)) && scene->stroke_count < (int)ARRAY_LEN(scene->strokes)) {
      scene->strokes[scene->stroke_count++] = (float)i * 0.001f;
    }
  }
  for (int k = 0; k < ELLIPSE_SEG; k++) {
    unit_cos[k] = cosf(2.0f * PI * (float)k / ELLIPSE_SEG);
    unit_sin[k] = sinf(2.0f * PI * (float)k / ELLIPSE_SEG);
  }
  return 0;
}

void enj_splash_scene_free(enj_splash_scene_t *scene) {
  free(scene->logo.x);
  free(scene->logo.y);
  free(scene->fills);
  free(scene->feathers);
  free(scene->puffs);
  free(scene->crank);
  free(scene->cells);
  *scene = (enj_splash_scene_t){0};
}

/* ---- each frame ----------------------------------------------------------- */

void enj_splash_scene_build(enj_splash_scene_t *scene, float t, float out) {
  S = scene;
  scene->fill_count = scene->feather_count = scene->puff_count = 0;
  const float st = t - PRE;
  const float s = 1.25f;
  /* The lamp sits low left of the logo; the camera starts on it in the dark
   * and pans up into the light while the smoke rises. */
  const float lx = W * 0.5f - 330.0f, ly = H * 0.5f + 360.0f;
  const float spout_x = lx + 144.0f * s, spout_y = ly - 46.0f * s;
  const float pan = smooth((t - 0.95f) / 1.25f), in = smooth(t / 0.35f);
  const float cam0x = W * 0.5f - (lx + 20.0f * s), cam0y = H * 0.5f + 25.0f - ly;
  const float shift_x = cam0x * (1.0f - pan), shift_y = cam0y * (1.0f - pan);
  /* The screen: the room fading in from the surround, the light the camera
   * finds, and the surround again at the end or on a skip. */
  const float surround = st < 0.3f ? 0.0f : smooth((st - 4.35f) / 0.2f);
  const uint32_t light = enj_splash_mix(scene->background_to, scene->surround, (int32_t)(surround * 256.0f));
  const uint32_t room = enj_splash_mix(scene->surround, scene->background_from, (int32_t)(in * 256.0f));
  scene->screen = enj_splash_mix(enj_splash_mix(room, light, (int32_t)(pan * 256.0f)), scene->surround,
                                 (int32_t)(out * 256.0f));
  const float keep = (1.0f - surround) * (1.0f - out);
  /* The logo, solidifying under the smoke from 1.95; its word later. */
  enj_splash_pose_t p;
  enj_splash_pose_rest(&p, W, H);
  p.lid[0] = p.lid[1] = lid_at(st, 2.5f, 3.45f);
  p.mouth = st < 2.65f ? 0.0f : ease_out_back((st - 2.65f) / 0.28f, 2.2f);
  p.fade = clampf(1.0f - (st - 3.95f) / 0.4f, 0.0f, 1.0f) * (1.0f - out);
  const float solid = smooth((st - 1.95f) / 0.4f);
  scene->logo_shown = solid > 0.0f;
  if (scene->logo_shown) {
    enj_splash_frame_build(&scene->logo, &p, scene->screen);
    /* The word comes in letter by letter once the smoke has gone, each on
     * its tine: the PVR then has no smoke to fill over it either. */
    for (int n = 0; n < PIECES; n++) {
      const enj_splash_piece_t *pc = &enj_splash_art_pieces[n];
      const float word = pc->role == ENJ_SPLASH_ROLE_LETTER ? smooth((st - text_in[pc->item] + TEXT_LEAD) / TEXT_FADE) : 1.0f;
      scene->logo.q[n] = (uint16_t)((float)scene->logo.q[n] * solid * word);
    }
    pixels_fly(st);
  }
  smoke(st, spout_x, spout_y, keep);
  float rx, ry, rock;
  rattle(t, &rx, &ry, &rock);
  if (t < LAMP_GONE && ly - 130.0f * s + shift_y < H && lx + 190.0f * s + shift_x > 0.0f) {
    const int f0 = scene->fill_count, e0 = scene->feather_count;
    draw_lamp(lx, ly, s, crank_at(t), (int32_t)(in * (1.0f - out) * 256.0f));
    /* The lamp rattles on its foot with every stroke. */
    jolt(f0, e0, lx, ly + 40.0f * s, 0.045f * rock, 4.0f * rx, 5.0f * ry);
  }
  /* Before the smoke: a puff from the spout at each of the piston's tops. */
  for (int k = 0; k < scene->stroke_count; k++) {
    if (scene->strokes[k] < PRE + 0.15f) {
      exhaust(spout_x, spout_y, t - scene->strokes[k], 0.6f + 0.4f * (scene->strokes[k] / PRE), 0.55f * (1.0f - out));
    }
  }
  /* The camera takes some of each kick, more as it climbs to the logo, so
   * the rattle carries into the gathering smoke. */
  const float kick = 1.0f + 6.0f * smooth((t - 0.7f) / 0.6f);
  scene->cam_x = shift_x + kick * rx;
  scene->cam_y = shift_y + kick * ry;
}
