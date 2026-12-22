#include <enDjinn/enj_enDjinn.h>
#include <enDjinn/enj_splash.h>

/* enDjinn's splash, then a screen to show it again from. */

static void render_PT(void *data) {
  (void)data;
  enj_font_scale_set(2);
  enj_qfont_write("Press START to see the splash again.", 20 * ENJ_XSCALE, 220, PVR_LIST_PT_POLY);
  enj_font_scale_set(1);
}

static void main_mode_updater(void *data) {
  (void)data;
  enj_ctrlr_state_t **ctrls = enj_ctrl_get_states();
  for (size_t i = 0; i < enj_ctrl_states_length(); i++) {
    if (ctrls[i] && ctrls[i]->button.START == ENJ_BUTTON_DOWN_THIS_FRAME) {
      enj_splash_push(NULL);
      return;
    }
  }
  enj_render_list_add(PVR_LIST_PT_POLY, render_PT, NULL);
}

int main(int argc, char **argv) {
  (void)argc;
  (void)argv;
  enj_state_init_defaults();
  if (enj_state_startup() != 0) {
    ENJ_DEBUG_PRINT("enDjinn startup failed, exiting\n");
    return -1;
  }
  enj_mode_t main_mode = {.name = "Main Mode", .mode_updater = main_mode_updater};
  enj_mode_push(&main_mode);
  /* Over the main mode: it pops itself when it is over, or on START or A. */
  enj_splash_push(NULL);
  enj_state_run();
  return 0;
}
