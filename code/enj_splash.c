/* The splash's clock, sound and PVR side, and its enDjinn mode. The picture
 * itself, the timeline, the lamp, the smoke and the logo, is
 * enj_splash_scene.c's; this file hands it to the PVR with direct rendering,
 * scaled from the scene's 640 by 480 to the screen and moved by the camera.
 *
 * The smoke is drawn presorted: its puffs, a textured octagon each, go
 * back to front in the order they are sent, which costs the PVR far less
 * than autosort sorting so many large overlapping faces. The splash sets
 * presort each frame it draws and puts the program's mode back for two
 * frames after, so both of the PVR's tile matrices have it again. */
#include <enDjinn/enj_enDjinn.h>
#include <enDjinn/enj_splash.h>

#include <arch/timer.h>
#include <dc/pvr.h>
#include <dc/video.h>

#include <malloc.h>
#include <math.h>
#include <stdlib.h>

#include "enj_splash_scene.h"

/* A skip fades out over this long. */
#define SKIP_SECONDS 0.5f
/* After the picture, the sound rings out for SOUND_TAIL once it has ended,
 * but for no longer than SOUND_TAIL_MAX past the picture. */
#define SOUND_TAIL 0.6f
#define SOUND_TAIL_MAX 1.5f
/* Frames drawn with the program's sort mode before the splash is over. */
#define RESTORE_FRAMES 2
/* The puff texture's side, in texels. */
#define PUFF_TEX 64

/* The full-screen opaque polygon's depth: in front of KOS's background
 * plane, behind everything of the picture (from 0.6). */
#define BACKDROP_Z 0.0001f

static struct {
  bool active;
  bool sound;   /* loaded, and playing once started */
  bool started; /* the first update has been */
  bool skip_asked, skipped;
  bool released; /* ready has said yes, or there is no ready */
  const enj_splash_sound_t *snd;
  bool (*ready)(void *user);
  void *user;
  float t;           /* the timeline: seconds since the first update, less any hold */
  float clock;       /* seconds since the first update */
  float skip_at;     /* on the timeline, when a skip began to fade out */
  float picture_end; /* on the timeline */
  float picture_over; /* on the clock, when the picture was over, or < 0 */
  float sound_ended;  /* on the clock, when the sound was first seen ended, or < 0 */
  int restored;       /* frames since the picture with the program's sort mode */
  bool presort;       /* the program's own: autosort off */
  uint32_t surround;  /* the screen before and after */
  enj_splash_scene_t scene;
  pvr_ptr_t puff_tex;
  pvr_poly_hdr_t op_hdr, tr_hdr, puff_hdr;
  /* The scene to the screen: x * ax + bx, y * ay + by, with the camera. */
  float ax, bx, ay, by;
} s;

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

/* KOS writes the mode into the tile matrix of the TA's next target, and that
 * target changes only when the last frame's render starts. Under strict
 * pacing the updater runs right after the refresh, often before that start,
 * and the mode would land in the matrix being rendered: wait for the TA
 * first, as the render does before each scene anyway. */
static void presort_set(bool on) {
  pvr_wait_ready();
  pvr_set_presort_mode(on);
}

static inline void put(float x, float y, float z, float u, float v, uint32_t argb, bool eol) {
  pvr_vertex_t *vx = (pvr_vertex_t *)pvr_dr_target();
  vx->flags = eol ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
  vx->x = x * s.ax + s.bx;
  vx->y = y * s.ay + s.by;
  vx->z = z;
  vx->u = u;
  vx->v = v;
  vx->argb = argb;
  vx->oargb = 0;
  pvr_dr_commit(vx);
}

static void put_vertex(void *ctx, float x, float y, float z, uint32_t argb, bool eol) {
  (void)ctx;
  put(x, y, z, 0.0f, 0.0f, argb, eol);
}

static const enj_splash_sink_t pvr_sink = {put_vertex, NULL};

static void put_header(const pvr_poly_hdr_t *src) {
  pvr_poly_hdr_t *hdr = (pvr_poly_hdr_t *)pvr_dr_target();
  *hdr = *src;
  pvr_dr_commit(hdr);
}

/* Presorted, nothing translucent writes depth: a face would cut off the
 * ones after it at the same depth. */
static void compile_header(pvr_poly_hdr_t *hdr, pvr_list_t list) {
  pvr_poly_cxt_t cxt;
  pvr_poly_cxt_col(&cxt, list);
  cxt.gen.culling = PVR_CULLING_NONE;
  if (list == PVR_LIST_TR_POLY) {
    cxt.depth.write = PVR_DEPTHWRITE_DISABLE;
  }
  pvr_poly_compile(hdr, &cxt);
}

/* The puff: white, its alpha falling off from the middle like a gaussian,
 * to nothing at the rim; the vertices give it its colour and alpha. */
static int make_puff(void) {
  static const float rad[4] = {0.0f, 0.3f, 0.62f, 1.0f}, share[4] = {1.0f, 0.72f, 0.28f, 0.0f};
  uint16_t *buf = memalign(32, PUFF_TEX * PUFF_TEX * sizeof(uint16_t));
  s.puff_tex = pvr_mem_malloc(PUFF_TEX * PUFF_TEX * sizeof(uint16_t));
  if (!buf || !s.puff_tex) {
    free(buf);
    if (s.puff_tex) {
      pvr_mem_free(s.puff_tex);
      s.puff_tex = NULL;
    }
    return -1;
  }
  for (int y = 0; y < PUFF_TEX; y++) {
    for (int x = 0; x < PUFF_TEX; x++) {
      const float dx = ((float)x + 0.5f) / (PUFF_TEX * 0.5f) - 1.0f, dy = ((float)y + 0.5f) / (PUFF_TEX * 0.5f) - 1.0f;
      const float d = sqrtf(dx * dx + dy * dy);
      float a = 0.0f;
      for (int k = 0; k < 3; k++) {
        if (d >= rad[k] && d < rad[k + 1]) {
          a = share[k] + (share[k + 1] - share[k]) * (d - rad[k]) / (rad[k + 1] - rad[k]);
        }
      }
      buf[y * PUFF_TEX + x] = (uint16_t)((uint16_t)lroundf(a * 15.0f) << 12 | 0x0fffu);
    }
  }
  pvr_txr_load_ex(buf, s.puff_tex, PUFF_TEX, PUFF_TEX, PVR_TXRLOAD_16BPP);
  free(buf);
  pvr_poly_cxt_t cxt;
  pvr_poly_cxt_txr(&cxt, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_TWIDDLED, PUFF_TEX, PUFF_TEX, s.puff_tex,
                   PVR_FILTER_BILINEAR);
  cxt.gen.culling = PVR_CULLING_NONE;
  cxt.txr.env = PVR_TXRENV_MODULATEALPHA;
  cxt.depth.write = PVR_DEPTHWRITE_DISABLE;
  cxt.txr.uv_clamp = PVR_UVCLAMP_UV; /* the octagon's corners reach past the texture: its clear edge */
  pvr_poly_compile(&s.puff_hdr, &cxt);
  return 0;
}

static void sound_unload(void) {
  if (s.sound && s.snd->unload) {
    s.snd->unload(s.snd->user);
  }
  s.sound = false;
}

/* Works the frame out for the timeline's t, and where it goes on the
 * screen. */
static void build(void) {
  float out = 0.0f;
  if (s.t >= s.picture_end) {
    out = 1.0f;
  } else if (s.skipped) {
    out = clampf((s.t - s.skip_at) / SKIP_SECONDS, 0.0f, 1.0f);
  }
  enj_splash_scene_build(&s.scene, s.t, out);
  const float xscale = enj_video_fsaa() ? 2.0f : 1.0f;
  const float w = (float)vid_mode->width, h = (float)vid_mode->height, k = h / ENJ_SPLASH_SCENE_HEIGHT;
  s.ax = k * xscale;
  s.bx = (w * 0.5f + (s.scene.cam_x - ENJ_SPLASH_SCENE_WIDTH * 0.5f) * k) * xscale;
  s.ay = k;
  s.by = h * 0.5f + (s.scene.cam_y - ENJ_SPLASH_SCENE_HEIGHT * 0.5f) * k;
}

int enj_splash_begin(const enj_splash_options_t *options) {
  const enj_splash_options_t defaults = ENJ_SPLASH_DEFAULTS;
  if (!options) {
    options = &defaults;
  }
  enj_splash_end();
  s = (typeof(s)){0};
  s.surround = options->surround & 0xffffffu;
  if (enj_splash_scene_init(&s.scene, options->background, options->surround) != 0) {
    return -1;
  }
  if (make_puff() != 0) {
    enj_splash_scene_free(&s.scene);
    return -1;
  }
  s.picture_end = ENJ_SPLASH_SECONDS;
  s.picture_over = -1.0f;
  s.sound_ended = -1.0f;
  s.ready = options->ready;
  s.user = options->user;
  s.released = !options->ready;
  s.presort = enj_state_get()->video.pvr_params.autosort_disabled != 0;
  compile_header(&s.op_hdr, PVR_LIST_OP_POLY);
  compile_header(&s.tr_hdr, PVR_LIST_TR_POLY);
  s.active = true;
  build();
  int result = 0;
  s.snd = options->sound;
  if (s.snd) {
    result = s.snd->load ? s.snd->load(s.snd->user) : 0;
    s.sound = result == 0;
  }
  return result;
}

static bool visible(void) { return s.active && s.t < s.picture_end; }

bool enj_splash_update(float seconds) {
  if (!s.active) {
    return false;
  }
  /* The first update starts the clock and the sound together. */
  if (!s.started) {
    s.started = true;
    if (s.sound && s.snd->start && s.snd->start(s.snd->user) != 0) {
      sound_unload();
    }
  } else {
    s.clock += seconds;
    s.t += seconds;
  }
  /* Hold the finished logo, just before its fade-out, until the program is
   * ready; a skip asks straight away. */
  if (!s.released && (s.t >= ENJ_SPLASH_FADE_OUT_START || s.skip_asked)) {
    if (s.ready(s.user)) {
      s.released = true;
    } else if (s.t > ENJ_SPLASH_FADE_OUT_START) {
      s.t = ENJ_SPLASH_FADE_OUT_START;
    }
  }
  if (s.skip_asked && s.released && !s.skipped) {
    /* Everything fades to the surround from here. */
    s.skipped = true;
    s.skip_at = s.t;
    s.picture_end = fminf(s.picture_end, s.t + SKIP_SECONDS);
  }
  build();
  if (visible()) {
    presort_set(true);
  } else {
    presort_set(s.presort);
    s.restored++;
  }
  if (s.sound) {
    if (s.skipped && s.snd->gain) {
      const float left = clampf((s.picture_end - s.t) / SKIP_SECONDS, 0.0f, 1.0f);
      s.snd->gain(s.snd->user, (uint8_t)lroundf(255.0f * left * left));
    }
    if (s.sound_ended < 0.0f && (!s.snd->ended || s.snd->ended(s.snd->user))) {
      s.sound_ended = s.clock;
    }
  }
  if (s.t < s.picture_end || s.restored < RESTORE_FRAMES) {
    return true;
  }
  if (s.picture_over < 0.0f) {
    s.picture_over = s.clock;
  }
  if (!s.sound || s.skipped) {
    return false;
  }
  if (s.sound_ended >= 0.0f) {
    return s.clock < fmaxf(s.sound_ended, s.picture_over) + SOUND_TAIL;
  }
  return s.clock < s.picture_over + SOUND_TAIL_MAX;
}

/* A screen-sized vertex, not moved by the camera. */
static inline void put_screen(float x, float y, uint32_t argb, bool eol) {
  pvr_vertex_t *vx = (pvr_vertex_t *)pvr_dr_target();
  vx->flags = eol ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
  vx->x = x;
  vx->y = y;
  vx->z = BACKDROP_Z;
  vx->u = 0.0f;
  vx->v = 0.0f;
  vx->argb = argb;
  vx->oargb = 0;
  pvr_dr_commit(vx);
}

void enj_splash_draw_opaque(void) {
  if (!visible()) {
    return;
  }
  const enj_splash_scene_t *sc = &s.scene;
  put_header(&s.op_hdr);
  /* Presorted smoke needs an opaque polygon over the whole screen (Sega's
   * Holly notes: drawing restriction III, CLX bug 7). Without one the PVR
   * sorted the translucent list by depth on some runs and not others,
   * whatever the tiles' presort bits said. In the screen's colour, just in
   * front of the background plane, it changes nothing in the picture. */
  const float w = (float)vid_mode->width * (enj_video_fsaa() ? 2.0f : 1.0f), h = (float)vid_mode->height;
  const uint32_t back = 0xff000000u | sc->screen;
  put_screen(0.0f, h, back, false);
  put_screen(0.0f, 0.0f, back, false);
  put_screen(w, h, back, false);
  put_screen(w, 0.0f, back, true);
  if (sc->logo_shown) {
    enj_splash_frame_draw_opaque(&sc->logo, &pvr_sink);
  }
  for (int i = 0; i < sc->fill_count; i++) {
    const enj_splash_fill_t *f = &sc->fills[i];
    for (int k = 0; k < 4; k++) {
      put(f->x[k], f->y[k], f->z, 0.0f, 0.0f, f->argb, k == 3);
    }
  }
}

/* An octagon round each puff rather than its square: a sixth less for the
 * PVR to fill, the same picture, the corners being clear. One strip,
 * zigzagging across. */
static void draw_puffs(bool wisps) {
  static const int8_t zig[8] = {0, 1, 7, 2, 6, 3, 5, 4};
  static const float oc[8] = {1.0f, 0.70710678f, 0.0f, -0.70710678f, -1.0f, -0.70710678f, 0.0f, 0.70710678f};
  static const float os[8] = {0.0f, 0.70710678f, 1.0f, 0.70710678f, 0.0f, -0.70710678f, -1.0f, -0.70710678f};
  const float out = 1.0823922f; /* the corners out at r / cos(22.5 degrees) */
  for (int i = 0; i < s.scene.puff_count; i++) {
    const enj_splash_puff_t *p = &s.scene.puffs[i];
    if ((p->z < 2.95f) != wisps) {
      continue;
    }
    const float r = p->r * out;
    for (int k = 0; k < 8; k++) {
      const float c = oc[zig[k]], sn = os[zig[k]];
      put(p->x + r * c, p->y + r * sn, p->z, 0.5f + 0.5f * out * c, 0.5f + 0.5f * out * sn, p->argb, k == 7);
    }
  }
}

void enj_splash_draw_translucent(void) {
  if (!visible()) {
    return;
  }
  const enj_splash_scene_t *sc = &s.scene;
  put_header(&s.tr_hdr);
  if (sc->logo_shown) {
    enj_splash_frame_draw_translucent(&sc->logo, &pvr_sink);
  }
  for (int i = 0; i < sc->feather_count; i++) {
    const enj_splash_feather_t *f = &sc->feathers[i];
    for (int k = 0; k < 4; k++) {
      put(f->x[k], f->y[k], f->z, 0.0f, 0.0f, k < 2 ? f->argb_in : f->argb_out, k == 3);
    }
  }
  if (sc->puff_count) {
    /* Back to front: the wisps under the puffs. */
    put_header(&s.puff_hdr);
    draw_puffs(true);
    draw_puffs(false);
  }
}

void enj_splash_skip(void) {
  if (s.active) {
    s.skip_asked = true;
  }
}

void enj_splash_end(void) {
  if (s.active) {
    sound_unload();
    if (s.restored < RESTORE_FRAMES) {
      presort_set(s.presort); /* the next frame's, at least */
    }
    enj_splash_scene_free(&s.scene);
    if (s.puff_tex) {
      pvr_mem_free(s.puff_tex);
    }
  }
  s.active = false;
  s.puff_tex = NULL;
}

uint32_t enj_splash_screen(void) { return s.active ? s.scene.screen : s.surround; }

/* The mode. */

static struct {
  enj_mode_t mode;
  bool skippable;
  bool first;
  uint64_t last_us;
} m;

static void set_bg(uint32_t rgb) {
  pvr_set_bg_color((float)(rgb >> 16) / 255.0f, (float)((rgb >> 8) & 0xffu) / 255.0f,
                   (float)(rgb & 0xffu) / 255.0f);
}

static void draw_opaque(void *data) {
  (void)data;
  enj_splash_draw_opaque();
}

static void draw_translucent(void *data) {
  (void)data;
  enj_splash_draw_translucent();
}

static void mode_update(void *data) {
  (void)data;
  if (m.skippable) {
    enj_ctrlr_state_t **ctrls = enj_ctrl_get_states();
    for (size_t i = 0; i < enj_ctrl_states_length(); i++) {
      if (ctrls[i] && (ctrls[i]->button.START == ENJ_BUTTON_DOWN_THIS_FRAME ||
                       ctrls[i]->button.A == ENJ_BUTTON_DOWN_THIS_FRAME)) {
        enj_splash_skip();
      }
    }
  }
  const uint64_t now = timer_us_gettime64();
  const float seconds = m.first ? 0.0f : (float)(now - m.last_us) * 1e-6f;
  m.first = false;
  m.last_us = now;
  if (!enj_splash_update(seconds)) {
    enj_splash_end();
    const enj_color_t bg = enj_state_get()->video.bg_color;
    set_bg((uint32_t)bg.r << 16 | (uint32_t)bg.g << 8 | bg.b);
    enj_mode_flag_end_current();
    return;
  }
  set_bg(enj_splash_screen());
  enj_render_list_add(PVR_LIST_OP_POLY, draw_opaque, NULL);
  enj_render_list_add(PVR_LIST_TR_POLY, draw_translucent, NULL);
}

int enj_splash_push(const enj_splash_options_t *options) {
  const enj_splash_options_t defaults = ENJ_SPLASH_DEFAULTS;
  if (!options) {
    options = &defaults;
  }
  const int result = enj_splash_begin(options);
  m = (typeof(m)){
      .mode = {.mode_updater = mode_update, .name = "enj_splash"},
      .skippable = options->skippable,
      .first = true,
  };
  if (!s.active) {
    return result;
  }
  set_bg(enj_splash_screen());
  if (!enj_mode_push(&m.mode)) {
    enj_splash_end();
    return -1;
  }
  return result;
}
