#include <dc/video.h>
#ifdef ENJ_DBG_PRINT
#include <dc/perf_monitor.h>
#endif
#include <enDjinn/enj_enDjinn.h>
#include <malloc.h>
#include <string.h>

#define RENDERLIST_SEGMENT_SIZE 64
#define NUM_RENDERLISTS PVR_LIST_PT_POLY - PVR_LIST_OP_POLY + 1

typedef struct enj_render_item_s {
  void (*renderer)(void *data);
  void *data;
} enj_render_item_t;

typedef struct enj_renderlist_s {
  int count;
  struct enj_renderlist_s *next_list;
  alignas(32) enj_render_item_t items[RENDERLIST_SEGMENT_SIZE];
} enj_renderlist_t;

alignas(32) static uint8_t num_allocations[NUM_RENDERLISTS] = {0};
alignas(32) static enj_renderlist_t *first_renderlists[NUM_RENDERLISTS] = {0};
alignas(32) static enj_renderlist_t *active_renderlists[NUM_RENDERLISTS] = {0};

/** optionally set a callback method after each rendering iteration */
static void *_render_post_data = NULL;
static void (*_render_post_call)(void *) = NULL;

static enj_render_hooks_t _render_hooks;

static pvr_palfmt_t enj_palette_mode_switch;
static int enj_palette_mode_switch_pending;

static int enj_render_hold_pending;

#ifndef __DREAMCAST__
/* Host backends: present the last scene's primitives again. */
void enj_host_scene_repeat(void);
#endif

void enj_render_hold_frame(void) { enj_render_hold_pending = 1; }

void enj_render_palette_mode_set(pvr_palfmt_t mode) {
  enj_palette_mode_switch = mode;
  enj_palette_mode_switch_pending = 1;
}

void enj_render_hooks_set(const enj_render_hooks_t *hooks) {
  if (hooks != NULL) {
    _render_hooks = *hooks;
  } else {
    memset(&_render_hooks, 0, sizeof(_render_hooks));
  }
#if ENJ_RENDER_ITEM_HOOKS != 1
  if (_render_hooks.item_begin != NULL || _render_hooks.item_end != NULL) {
    ENJ_DEBUG_PRINT("enj_render_hooks_set: item_begin/item_end are not called "
                    "without ENJ_RENDER_ITEM_HOOKS=1\n");
  }
#endif
}

void enj_render_hooks_get(enj_render_hooks_t *hooks) {
  if (hooks != NULL) {
    *hooks = _render_hooks;
  }
}

void enj_render_post_callback_set(void (*post_call)(void *), void *data) {
  _render_post_call = post_call;
  _render_post_data = data;
}

void enj_render_list_add(pvr_list_t renderlist, void (*renderer)(void *data),
                         void *data) {
  if (renderlist > PVR_LIST_PT_POLY || renderlist < PVR_LIST_OP_POLY) {
    ENJ_DEBUG_PRINT("Error: renderlist out of bounds\n");
    return;
  }
  if (renderer == NULL) {
    ENJ_DEBUG_PRINT("Error: renderer callback is NULL\n");
    return;
  }
  // if (renderlist == PVR_LIST_OP_POLY) {
  //   renderer(data);
  //   return;
  // }
  enj_renderlist_t *list = active_renderlists[renderlist];

  if (list == NULL) {
    list = memalign(32, sizeof(enj_renderlist_t));
    if (!list) {
      ENJ_DEBUG_PRINT("Error: renderlist allocation failed\n");
      return;
    }
    list->next_list = NULL;
    list->count = 0;
    list->next_list = NULL;
    active_renderlists[renderlist] = first_renderlists[renderlist] = list;
    num_allocations[renderlist]++;
  }
  if (list->count == RENDERLIST_SEGMENT_SIZE) {
    if (list->next_list == NULL) {
      list->next_list = (void *)memalign(32, sizeof(enj_renderlist_t));
      if (!list->next_list) {
        ENJ_DEBUG_PRINT("Error: renderlist next allocation failed\n");
        return;
      }
      list = list->next_list;
      list->next_list = NULL;
      num_allocations[renderlist]++;
    } else {
      list = list->next_list;
    }
    list->count = 0;
    active_renderlists[renderlist] = list;
  }
  list->items[list->count].renderer = renderer;
  list->items[list->count].data = data;
  list->count++;
}

void enj_render_lists_clear(void) {
  for (int i = PVR_LIST_OP_POLY; i <= PVR_LIST_PT_POLY; i++) {
    active_renderlists[i] = first_renderlists[i];
    enj_renderlist_t *list = active_renderlists[i];
    while (list != NULL) {
      list->count = 0;
      list = list->next_list;
    }
  }
}

/* Whether pvr_init gave the list any bins. Opening a list without bins and
 * finishing it marks it transferred, and the PVR then waits for a list it can
 * never receive. Without enDjinn's startup the parameters are unknown, so
 * every list counts as enabled, as before. */
static int enj_render_list_enabled(int rlist) {
  enj_state_t *state = enj_state_get();
  if (!state->flags.started) {
    return 1;
  }
  return state->video.pvr_params.opb_sizes[rlist] != PVR_BINSIZE_0;
}

static int enj_render_list_queued(int rlist) {
  for (enj_renderlist_t *list = first_renderlists[rlist]; list != NULL;
       list = list->next_list) {
    if (list->count > 0) {
      return 1;
    }
  }
  return 0;
}

void enj_render_scene(void) {
  if (enj_render_hold_pending) {
    enj_render_hold_pending = 0;
#ifndef __DREAMCAST__
    enj_host_scene_repeat();
#endif
    enj_render_lists_clear();
    if (_render_post_call != NULL) {
      _render_post_call(_render_post_data);
    }
    return;
  }
#if ENJ_SHOWFRAMETIMES == 1
  vid_border_color(255, 255, 0); // waiting for the PVR
#endif
  pvr_wait_ready();
#if ENJ_SHOWFRAMETIMES == 1
  vid_border_color(0, 255, 0); // submitting the lists
#endif
  pvr_scene_begin();
  if (_render_hooks.scene_begin != NULL) {
    _render_hooks.scene_begin(_render_hooks.data);
  }
  for (int rlist = PVR_LIST_OP_POLY; rlist <= PVR_LIST_PT_POLY; rlist++) {
    // A list with nothing queued need not be opened: pvr_scene_finish blanks
    // the enabled lists that were not submitted.
    if (!enj_render_list_queued(rlist) || !enj_render_list_enabled(rlist)) {
      continue;
    }
    pvr_list_begin(rlist);
    if (_render_hooks.list_begin != NULL) {
      _render_hooks.list_begin(rlist, _render_hooks.data);
    }
    for (enj_renderlist_t *list = first_renderlists[rlist]; list != NULL;
         list = list->next_list) {
      for (int j = 0; j < list->count; j++) {
#if ENJ_RENDER_ITEM_HOOKS == 1
        enj_render_item_t *item = &list->items[j];
        if (_render_hooks.item_begin != NULL) {
          _render_hooks.item_begin(rlist, item->renderer, item->data,
                                   _render_hooks.data);
        }
        item->renderer(item->data);
        if (_render_hooks.item_end != NULL) {
          _render_hooks.item_end(rlist, item->renderer, item->data,
                                 _render_hooks.data);
        }
#else
        list->items[j].renderer(list->items[j].data);
#endif
      }
    }
    if (_render_hooks.list_end != NULL) {
      _render_hooks.list_end(rlist, _render_hooks.data);
    }
    pvr_list_finish();
  }
  if (_render_hooks.lists_done != NULL) {
    _render_hooks.lists_done(_render_hooks.data);
  }
  if (enj_palette_mode_switch_pending) {
#if ENJ_SHOWFRAMETIMES == 1
    vid_border_color(255, 255, 0);
#endif
    pvr_wait_render_done();
#if ENJ_SHOWFRAMETIMES == 1
    vid_border_color(0, 255, 0);
#endif
    pvr_set_pal_format(enj_palette_mode_switch);
    enj_palette_mode_switch_pending = 0;
  }
#if ENJ_SHOWFRAMETIMES == 1
  vid_border_color(255, 255, 0);
#endif
  pvr_scene_finish();
#if ENJ_SHOWFRAMETIMES == 1
  vid_border_color(0, 255, 0);
#endif
  enj_render_lists_clear();

  if (_render_post_call != NULL) {
    _render_post_call(_render_post_data);
  }
#if ENJ_SHOWFRAMETIMES == 1
  vid_border_color(255, 0, 0);
#endif
}

void enj_render_next_frame(enj_mode_t *current_updater) {
  if (current_updater == NULL || current_updater->mode_updater == NULL) {
    ENJ_DEBUG_PRINT("Error: current mode has no updater\n");
    return;
  }
  enj_render_lists_clear();

#if ENJ_SHOWFRAMETIMES == 1
  vid_border_color(0, 0, 255);
#endif
#ifdef ENJ_DBG_PRINT
  perf_monitor();
#endif

  // update game logic and build custom rendering list
  current_updater->mode_updater(current_updater->data);
  enj_render_scene();
}

void enj_render_print_list_sizes(void) {
#ifdef ENJ_DBG_PRINT
  size_t total_bytes = 0;
  for (int i = PVR_LIST_OP_POLY; i <= PVR_LIST_PT_POLY; i++) {
    total_bytes += num_allocations[i] * sizeof(enj_renderlist_t);
    ENJ_DEBUG_PRINT("Renderlist %d, entries: %zu, bytes: %zu\n", i,
                    num_allocations[i] * RENDERLIST_SEGMENT_SIZE,
                    num_allocations[i] * sizeof(enj_renderlist_t));
  }
  ENJ_DEBUG_PRINT("Total bytes used in renderlists: %zu\n\n", total_bytes);
  ENJ_DEBUG_PRINT(
      "***************************************************************\n");
#endif
}
