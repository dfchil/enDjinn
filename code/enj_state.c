#include <dc/maple/purupuru.h>
#include <dc/sound/sound.h>
#include <dc/video.h>
#include <enDjinn/enj_enDjinn.h>
#include <kos.h>
#include <malloc.h>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#ifdef ENJ_INJECT_QFONT
#include <enDjinn/enj_qfont.h>
#endif

#ifdef ENJ_DBG_GDB
#include <arch/gdb.h>
#endif

#ifdef ENJ_DCPROF
#include "../profilers/dcprof/profiler.h"
#endif
#ifdef ENJ_DBG_PRINT
#include <dc/perf_monitor.h>
#endif

#include <enDjinn/embeds/enj_logo_header.h>

#ifndef ENJ_KOS_INIT_FLAGS
#define ENJ_KOS_INIT_FLAGS INIT_DEFAULT
#endif
KOS_INIT_FLAGS(ENJ_KOS_INIT_FLAGS);

alignas(32) static enj_state_t state = {0};
enj_state_t *enj_state_get(void) { return &state; }

static inline void _vmu_splash_screen(void) {
  /** set vmu screens */
  vmufb_t vmufb;
  vmufb_clear(&vmufb);
  vmufb_paint_area(&vmufb, 16, 0, 32, 32, enj_logo_bitmap_header);
  vmufb_print_string_into(&vmufb, NULL, 1, 1, 48, 32, 0, "enDjinn");
  vmufb_print_string_into(&vmufb, NULL, 9, 6, 48, 32, 0, "r");
  vmufb_print_string_into(&vmufb, NULL, 8, 12, 48, 32, 0, "i");
  vmufb_print_string_into(&vmufb, NULL, 9, 17, 48, 32, 0, "v");
  vmufb_print_string_into(&vmufb, NULL, 9, 22, 48, 32, 0, "e");
  vmufb_print_string_into(&vmufb, NULL, 9, 27, 48, 32, 0, "n");

  for (int i = 0; i < MAPLE_PORT_COUNT; i++) {
    maple_device_t *vmulcd = enj_maple_port_type(i, MAPLE_FUNC_LCD);
    if (vmulcd) {
      vmufb_present(&vmufb, vmulcd);
    }
  }
}


void enj_state_init_defaults(void) {
#ifdef ENJ_DBG_GDB
  gdb_init();
#endif
#ifdef ENJ_DBG_PRINT
  ENJ_DEBUG_PRINT("ENJ_CBASEPATH %s\n", ENJ_CBASEPATH);
  ENJ_DEBUG_PRINT("ENJ_FSAA %d\n", ENJ_FSAA);
  ENJ_DEBUG_PRINT("ENJ_MODE_STACK_SIZE %d\n", ENJ_MODE_STACK_SIZE);
  ENJ_DEBUG_PRINT("ENJ_SHOWFRAMETIMES %d\n", ENJ_SHOWFRAMETIMES);
#endif

  // _vmu_splash_screen();

  state.flags.raw = 0;
  state.flags.initialized = 1;
  state.flags.soft_reset_enabled = 1;
  state.soft_reset_target_index = -1;
  state.exit_pattern = ((enj_ctrlr_state_t){.button = {.START = ENJ_BUTTON_DOWN,
                                                       .A = ENJ_BUTTON_DOWN,
                                                       .B = ENJ_BUTTON_DOWN,
                                                       .X = ENJ_BUTTON_DOWN,
                                                       .Y = ENJ_BUTTON_DOWN}})
                           .button.raw;
#ifdef ENJ_DEBUG_MENU
  state.debug_menu_pattern =
      ((enj_ctrlr_state_t){.button = {.DOWN = ENJ_BUTTON_DOWN,
                                      .X = ENJ_BUTTON_DOWN,
                                      .Y = ENJ_BUTTON_DOWN}})
          .button.raw;
#endif

  state.video.pvr_params = (pvr_init_params_t){
      .opb_sizes = {PVR_BINSIZE_16, PVR_BINSIZE_16, PVR_BINSIZE_16,
                    PVR_BINSIZE_16, PVR_BINSIZE_16},
      .vertex_buf_size = 1024 * 1024,
      .dma_enabled = 0,
      .fsaa_enabled = ENJ_FSAA,
      .autosort_disabled = 0,
      .opb_overflow_count = 2,
      .vbuf_doublebuf_disabled = 0,
  };
  state.video.display_mode = DM_640x480;
  state.video.pixel_mode = PM_RGB888P;
  state.video.bg_color.raw = 0x00000000;
}

void enj_state_soft_reset_set(uint32_t pattern) {
  state.exit_pattern = pattern;
}

void enj_state_flag_shutdown(void *__unused) { state.flags.shut_down = 1; }

void enj_ctrl_init_local_devices(void);
void enj_pacing_tick_begin(void);
#ifdef __EMSCRIPTEN__
int enj_pacing_web_due(void);
int enj_pacing_tick_end_web(void);
#else
void enj_pacing_tick_end(void);
#endif
void enj_rumble_init_local_devices(void);
void enj_rumble_update(void);

#if defined(ENJ_FRAME_RATE) && ENJ_FRAME_RATE > 0 && !defined(__EMSCRIPTEN__)
static void enj_state_wait_for_frame_deadline(uint64_t *deadline_ns) {
  const uint64_t frame_ns = 1000000000ull / ENJ_FRAME_RATE;
  uint64_t now_ns = timer_ns_gettime64();

  if (*deadline_ns == 0 || now_ns >= *deadline_ns + frame_ns) {
    /* More than a frame late: start the schedule again from now without
     * sleeping. Setting the next deadline a whole frame ahead made every
     * late frame sleep one more frame period (33 ms at 30 Hz). */
    *deadline_ns = now_ns;
    return;
  }
  *deadline_ns += frame_ns;

  now_ns = timer_ns_gettime64();
  if (now_ns < *deadline_ns) {
    usleep((useconds_t)((*deadline_ns - now_ns) / 1000ull));
  }
}
#endif

static void (*video_reset_callback)(void *data);
static void *video_reset_data;

int enj_video_fsaa(void) { return enj_state_get()->video.pvr_params.fsaa_enabled ? 1 : 0; }

int enj_video_xscale(void) { return enj_video_fsaa() ? 2 : 1; }

void enj_video_set_reset_callback(void (*callback)(void *data), void *data) {
  video_reset_callback = callback;
  video_reset_data = data;
}

/* PVR registers pvr_init() leaves as the program before set them. KOS never
 * writes OBJECT_CLIP (Sega's FPU_CULL_VAL). Sega's Holly notes strongly
 * recommend a value other than 0; 1.0f is what a retail program left there. */
static void pvr_registers_reset(void) {
#ifdef __DREAMCAST__
  PVR_SET(PVR_OBJECT_CLIP, 0x3f800000); /* 1.0f */
#endif
}

int enj_video_set_fsaa(int enabled) {
  enj_state_t *state = enj_state_get();

  enabled = enabled ? 1 : 0;
  if (!state->flags.started) {
    state->video.pvr_params.fsaa_enabled = enabled;
    return 0;
  }
  if (enj_video_fsaa() == enabled) {
    return 0;
  }
  // The last scene must be through the PVR before its memory goes.
  pvr_wait_ready();
  pvr_shutdown();
  state->video.pvr_params.fsaa_enabled = enabled;
  if (pvr_init(&state->video.pvr_params) < 0) {
    ENJ_DEBUG_PRINT("pvr_init failed switching FSAA.\n");
    return -1;
  }
  pvr_registers_reset();
  pvr_set_bg_color(state->video.bg_color.r / 255.0f,
                   state->video.bg_color.g / 255.0f,
                   state->video.bg_color.b / 255.0f);
#ifdef ENJ_INJECT_QFONT
  if (enj_qfont_init() != 0) {
    ENJ_DEBUG_PRINT("Could not reload the injected quick font.\n");
  }
#endif
  if (video_reset_callback != NULL) {
    video_reset_callback(video_reset_data);
  }
  return 0;
}

int enj_state_startup(void) {
  enj_state_t *state = enj_state_get();

  if (!state->flags.initialized) {
    ENJ_DEBUG_PRINT(
        "enDjinn not initialized! Call enj_state_init_defaults() first.\n");
    return -1;
  }
  if (state->flags.started) {
    ENJ_DEBUG_PRINT("enDjinn is already started.\n");
    return -1;
  }

  vid_set_mode(state->video.display_mode, state->video.pixel_mode);
  if (pvr_init(&state->video.pvr_params) < 0) {
    ENJ_DEBUG_PRINT("pvr_init failed.\n");
    return -1;
  }
  pvr_registers_reset();
  pvr_set_bg_color(state->video.bg_color.r / 255.0f,
                   state->video.bg_color.g / 255.0f,
                   state->video.bg_color.b / 255.0f);

#ifdef ENJ_DBG_PRINT
  perf_monitor_init(PMCR_OPERAND_CACHE_READ_MISS_MODE,
                    PMCR_INSTRUCTION_CACHE_MISS_MODE);
#endif

#ifdef ENJ_DCPROF
  profiler_init("/pc/gmon.out");
  profiler_start();
#endif

#ifdef ENJ_INJECT_QFONT
  if (enj_qfont_init() != 0) {
    ENJ_DEBUG_PRINT("Could not initialize the injected quick font.\n");
    pvr_shutdown();
    return -1;
  }
#endif

  state->flags.started = 1;

  if (!state->flags.no_input_init) {
    enj_ctrl_init_local_devices();
    enj_rumble_init_local_devices();
  }
  // An application with its own AICA firmware (AICAflow, for one) loads it
  // itself; snd_init would load KOS's sound driver first.
  if (!state->flags.no_snd_init) {
    snd_init();
  }

  return 0;
}

static int enj_state_run_frame(enj_state_t *state,
                               enj_ctrlr_state_t **cstates) {
  if (state->flags.shut_down) {
    return 0;
  }
  if (state->flags.end_mode) {
    if (enj_mode_pop() == NULL) {
      return 0;
    }
    state->flags.end_mode = 0;
  }
  enj_ctrl_map_states();
  if (state->flags.soft_reset_enabled && !(enj_mode_get()->no_soft_reset)) {
    for (int i = 0; i < MAPLE_PORT_COUNT; i++) {
      if (cstates[i] && enj_ctrlr_button_combo_raw(cstates[i]->button.raw,
                                                   state->exit_pattern)) {
        cstates[i]->button.raw &= ~(state->exit_pattern << 1);

        int mode_index = enj_mode_get_current_index();
        if (mode_index == 0) {
          enj_state_flag_shutdown(NULL);
          break;
        }
        if (state->soft_reset_target_index != -1 &&
            mode_index != state->soft_reset_target_index) {
          enj_mode_cut_to_soft_reset_target();
        } else {
#ifdef ENJ_DBG_PRINT
          enj_mode_t *from_mode = enj_mode_get();
#endif
          enj_mode_pop();
#ifdef ENJ_DBG_PRINT
          enj_mode_t *nxt_mode = enj_mode_get();
          ENJ_DEBUG_PRINT("Exiting from mode '%s':%d to mode '%s:%d'\n",
                          from_mode->name, mode_index, nxt_mode->name,
                          enj_mode_get_current_index());
#endif
        }
      }
    }
  }
#ifdef ENJ_DEBUG_MENU
  // Not part of the soft reset above: a game mode may well have no_soft_reset.
  if (state->debug_menu_open != NULL) {
    for (int i = 0; i < MAPLE_PORT_COUNT; i++) {
      if (cstates[i] && enj_ctrlr_button_combo_raw(cstates[i]->button.raw,
                                                   state->debug_menu_pattern)) {
        state->debug_menu_open(cstates[i]);
      }
    }
  }
#endif
  enj_pacing_tick_begin();
  enj_render_next_frame(enj_mode_get());
  enj_rumble_update();
  return 1;
}

static void enj_state_shutdown(void) {
#ifdef ENJ_DCPROF
  profiler_stop();
  profiler_clean_up();
#endif

#ifdef ENJ_INJECT_QFONT
  enj_qfont_shutdown();
#endif
  pvr_shutdown();

#ifdef ENJ_DBG_PRINT
  perf_monitor_print(stdout);

  FILE *stats_out = fopen(ENJ_CBASEPATH "/pstats.txt", "a");
  if (stats_out != NULL) {
    perf_monitor_print(stats_out);
    fclose(stats_out);
  }
#endif

  // clear vmu screens and stop rumblers
  vmufb_t *vmufb = NULL;
  for (int i = 0; i < MAPLE_PORT_COUNT; i++) {
    maple_device_t *vmulcd = enj_maple_port_type(i, MAPLE_FUNC_LCD);
    if (vmulcd) {
      if (vmufb == NULL) {
        vmufb = memalign(32, sizeof(vmufb_t));
        vmufb_clear(vmufb);
      }
      vmufb_present(vmufb, vmulcd);
    }
    maple_device_t *rumbler = enj_maple_port_type(i, MAPLE_FUNC_PURUPURU);
    if (rumbler) {
      purupuru_rumble_raw(rumbler, (purupuru_effect_t){.motor = 1}.raw);
    }
  }
  if (vmufb != NULL) {
    free(vmufb);
    usleep(100000); // allow time for VMU to update
  }

#ifdef RELEASEBUILD
  arch_set_exit_path(ARCH_EXIT_REBOOT);
#endif
}

#ifdef __EMSCRIPTEN__
#if defined(ENJ_FRAME_RATE) && ENJ_FRAME_RATE > 0
static double enj_state_web_next_frame_ms;
#endif

static void enj_state_web_frame(void *arg) {
  if (enj_pacing_get() != ENJ_PACING_FREE) {
    if (!enj_pacing_web_due()) {
      return;
    }
    int running = enj_state_run_frame(enj_state_get(), arg);
    if (running && enj_pacing_tick_end_web()) {
      running = enj_state_run_frame(enj_state_get(), arg);
      enj_pacing_tick_end_web();
    }
    if (running) {
      return;
    }
    emscripten_cancel_main_loop();
    enj_state_shutdown();
    return;
  }
#if defined(ENJ_FRAME_RATE) && ENJ_FRAME_RATE > 0
  const double frame_ms = 1000.0 / ENJ_FRAME_RATE;
  const double now_ms = emscripten_get_now();
  if (enj_state_web_next_frame_ms == 0.0) {
    enj_state_web_next_frame_ms = now_ms;
  }
  /* Animation frames come a little before or after their refresh, so a
   * frame due within 3 ms runs now: without the slack, a frame rate equal
   * to the display's skipped every frame whose callback came early. The
   * callbacks between frames on a faster display come at least a refresh
   * early (4.2 ms at 240 Hz) and still wait. */
  if (now_ms + 3.0 < enj_state_web_next_frame_ms) {
    return;
  }
  if (now_ms - enj_state_web_next_frame_ms > frame_ms) {
    enj_state_web_next_frame_ms = now_ms;
  }
  enj_state_web_next_frame_ms += frame_ms;
#endif

  if (enj_state_run_frame(enj_state_get(), arg)) {
    enj_pacing_tick_end_web();
    return;
  }
  emscripten_cancel_main_loop();
  enj_state_shutdown();
}
#endif

void enj_state_run(void) {
  if (enj_mode_get_current_index() < 0) {
    ENJ_DEBUG_PRINT(
        "No mode pushed! Call enj_mode_push() before enj_state_run().\n");
    return;
  }
  enj_state_t *state = enj_state_get();
  if (!state->flags.started) {
    ENJ_DEBUG_PRINT("enDjinn not started! Call enj_state_startup() before "
                    "enj_state_run().\n");
    return;
  }
  enj_ctrlr_state_t **cstates = enj_ctrl_get_states();

#ifdef __EMSCRIPTEN__
#if defined(ENJ_FRAME_RATE) && ENJ_FRAME_RATE > 0
  enj_state_web_next_frame_ms = 0.0;
#endif
  emscripten_set_main_loop_arg(enj_state_web_frame, cstates, 0, 1);
#else
#if defined(ENJ_FRAME_RATE) && ENJ_FRAME_RATE > 0
  uint64_t frame_deadline_ns = 0;
#endif
  while (enj_state_run_frame(state, cstates)) {
#if defined(ENJ_FRAME_RATE) && ENJ_FRAME_RATE > 0
    if (enj_pacing_get() == ENJ_PACING_FREE) {
      enj_state_wait_for_frame_deadline(&frame_deadline_ns);
    } else {
      frame_deadline_ns = 0;   // the deadline starts again if FREE comes back
    }
#endif
    enj_pacing_tick_end();
  }
  enj_state_shutdown();
#endif
}
