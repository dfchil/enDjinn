#include <enDjinn/enj_enDjinn.h>
#include <enDjinn/enj_splash.h>

#include <stdio.h>

/* Plays enDjinn's splash once on a Dreamcast under strict pacing, prints a
 * SPLASH line with what it cost and exits: the ticks, how many were late,
 * and the PVR's longest render, longest vertex submission and largest
 * vertex buffer use. */

static bool over;
static uint64_t render_max_ns, buf_max_ns;
static size_t vtx_max;

static void after_scene(void *data) {
  (void)data;
  pvr_stats_t st;
  if (pvr_get_stats(&st) == 0) {
    render_max_ns = st.rnd_last_time > render_max_ns ? st.rnd_last_time : render_max_ns;
    buf_max_ns = st.buf_last_time > buf_max_ns ? st.buf_last_time : buf_max_ns;
    vtx_max = st.vtx_buffer_used > vtx_max ? st.vtx_buffer_used : vtx_max;
  }
}

static void base_update(void *data) {
  (void)data;
  if (over) {
    enj_state_flag_shutdown(NULL);
  }
}

/* The splash's mode has popped itself. */
static void splash_over(enj_mode_t *prev, enj_mode_t *next) {
  (void)prev;
  (void)next;
  enj_pacing_stats_t st;
  enj_pacing_stats(&st);
  printf("SPLASH ticks=%u rendered=%u late=%u render_max_us=%u submit_max_us=%u vtx_max=%u\n",
         (unsigned)st.ticks, (unsigned)st.rendered, (unsigned)st.late, (unsigned)(render_max_ns / 1000),
         (unsigned)(buf_max_ns / 1000), (unsigned)vtx_max);
  over = true;
}

int main(int argc, char **argv) {
  (void)argc;
  (void)argv;
  enj_state_init_defaults();
  if (enj_state_startup() != 0) {
    return 1;
  }
  enj_pacing_set(ENJ_PACING_STRICT);
  enj_mode_t base = {.name = "splash_run", .mode_updater = base_update, .on_activation_fn = splash_over};
  enj_mode_push(&base);
  enj_render_post_callback_set(after_scene, NULL);
  printf("SPLASH start\n");
  enj_splash_push(NULL);
  enj_state_run();
  return 0;
}
