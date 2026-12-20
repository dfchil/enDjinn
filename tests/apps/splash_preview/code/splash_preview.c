#include <enDjinn/enj_enDjinn.h>
#include <enDjinn/enj_splash.h>

#include <pc_endjinn/capture.h>

#include <stdio.h>
#include <stdlib.h>

/* Plays enDjinn's splash on pc-endjinn a sixtieth of a second a frame,
 * whatever the host's clock does, and writes each frame to DIR/NNNN.ppm:
 *   splash_preview DIR
 * Run it with ENJ_OFFSCREEN_CAPTURE=1; SPLASH_BG=RRGGBB sets the splash's
 * background and SPLASH_ROOM=RRGGBB its room. */

static const char *dir;
static int frame;

static void draw_opaque(void *data) {
  (void)data;
  enj_splash_draw_opaque();
}

static void draw_translucent(void *data) {
  (void)data;
  enj_splash_draw_translucent();
}

static void update(void *data) {
  (void)data;
  if (!enj_splash_update(frame ? 1.0f / 60.0f : 0.0f)) {
    enj_splash_end();
    printf("SPLASH frames=%d\n", frame);
    enj_state_flag_shutdown(NULL);
    return;
  }
  const uint32_t c = enj_splash_screen();
  pvr_set_bg_color((float)(c >> 16) / 255.0f, (float)((c >> 8) & 0xffu) / 255.0f, (float)(c & 0xffu) / 255.0f);
  enj_render_list_add(PVR_LIST_OP_POLY, draw_opaque, NULL);
  enj_render_list_add(PVR_LIST_TR_POLY, draw_translucent, NULL);
  char path[1024];
  snprintf(path, sizeof path, "%s/%04d.ppm", dir, frame++);
  enj_pc_capture_next_frame(path);
}

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "usage: %s DIR\n", argv[0]);
    return 2;
  }
  dir = argv[1];
  enj_state_init_defaults();
  if (enj_state_startup() != 0) {
    return 1;
  }
  enj_splash_options_t options = ENJ_SPLASH_DEFAULTS;
  const char *bg = getenv("SPLASH_BG");
  if (bg) {
    options.background = (uint32_t)strtoul(bg, NULL, 16);
  }
  const char *room = getenv("SPLASH_ROOM");
  if (room) {
    options.room = (uint32_t)strtoul(room, NULL, 16);
  }
  if (enj_splash_begin(&options) != 0) {
    return 1;
  }
  enj_mode_t mode = {.name = "splash_preview", .mode_updater = update};
  enj_mode_push(&mode);
  enj_state_run();
  return 0;
}
