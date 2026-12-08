/* The order enj_render_scene() calls the scene's hooks and renderers in, with
 * the PVR calls stubbed. Built twice: with ENJ_RENDER_ITEM_HOOKS=1 and
 * without, where item_begin and item_end must never run. */
#include <enDjinn/enj_enDjinn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char trace[4096];

static void note(const char *fmt, ...) {
  va_list ap;
  size_t n = strlen(trace);
  va_start(ap, fmt);
  vsnprintf(trace + n, sizeof(trace) - n, fmt, ap);
  va_end(ap);
}

/* Stubs for what enj_render.c calls. */
static enj_state_t state;
enj_state_t *enj_state_get(void) { return &state; }
void enj_host_scene_repeat(void) { note("repeat "); }
void *memalign(size_t alignment, size_t size) {
  void *p = NULL;
  return posix_memalign(&p, alignment, size) == 0 ? p : NULL;
}
void pvr_wait_ready(void) {}
void pvr_wait_render_done(void) {}
void pvr_set_pal_format(pvr_palfmt_t mode) { (void)mode; }
void pvr_scene_begin(void) { note("SB "); }
void pvr_scene_finish(void) { note("SF"); }
void pvr_list_begin(pvr_list_t list) { note("LB%d ", (int)list); }
void pvr_list_finish(void) { note("LF "); }

static void render_a(void *data) { note("a%d ", *(int *)data); }
static void render_b(void *data) { note("b%d ", *(int *)data); }
/* Queues render_b into the list being drawn, as a renderer may. */
static void render_q(void *data) {
  note("q ");
  enj_render_list_add(PVR_LIST_OP_POLY, render_b, data);
}

static char *name(void (*renderer)(void *)) {
  return renderer == render_a   ? "a"
         : renderer == render_b ? "b"
         : renderer == render_q ? "q"
                                : "?";
}

static void scene_begin(void *data) { note("sb%s ", (char *)data); }
static void list_begin(pvr_list_t list, void *data) {
  note("lb%d%s ", (int)list, (char *)data);
}
static void list_end(pvr_list_t list, void *data) {
  note("le%d%s ", (int)list, (char *)data);
}
static void lists_done(void *data) { note("ld%s ", (char *)data); }
static void item_begin(pvr_list_t list, void (*renderer)(void *),
                       void *renderer_data, void *data) {
  note("[%d%s%d%s ", (int)list, name(renderer), *(int *)renderer_data,
       (char *)data);
}
static void item_end(pvr_list_t list, void (*renderer)(void *),
                     void *renderer_data, void *data) {
  note("%d%s%d%s] ", (int)list, name(renderer), *(int *)renderer_data,
       (char *)data);
}

static int failures;

static void expect(const char *what, const char *want) {
  if (strcmp(trace, want) != 0) {
    fprintf(stderr, "%s:\n  got  %s\n  want %s\n", what, trace, want);
    failures++;
  }
  trace[0] = '\0';
}

int main(void) {
  static int one = 1, two = 2, three = 3;
  enj_render_hooks_t hooks = {
      .scene_begin = scene_begin,
      .list_begin = list_begin,
      .lists_done = lists_done,
      .data = "*",
      .list_end = list_end,
      .item_begin = item_begin,
      .item_end = item_end,
  };
  enj_render_hooks_set(&hooks);

  /* Opaque (0) and translucent (2); the empty lists are not opened. */
  enj_render_list_add(PVR_LIST_TR_POLY, render_b, &three);
  enj_render_list_add(PVR_LIST_OP_POLY, render_a, &one);
  enj_render_list_add(PVR_LIST_OP_POLY, render_b, &two);
  enj_render_scene();
#if ENJ_RENDER_ITEM_HOOKS == 1
  expect("scene, item hooks on",
         "SB sb* LB0 lb0* [0a1* a1 0a1*] [0b2* b2 0b2*] le0* LF "
         "LB2 lb2* [2b3* b3 2b3*] le2* LF ld* SF");
#else
  expect("scene, item hooks compiled out",
         "SB sb* LB0 lb0* a1 b2 le0* LF LB2 lb2* b3 le2* LF ld* SF");
#endif

  /* More items than one list segment holds. */
  for (int i = 0; i < 70; i++) {
    enj_render_list_add(PVR_LIST_OP_POLY, render_a, &one);
  }
  enj_render_scene();
  int items = 0, begins = 0;
  for (char *p = trace; (p = strstr(p, "a1 ")) != NULL; p++) items++;
  for (char *p = trace; (p = strstr(p, "[0a1*")) != NULL; p++) begins++;
  if (items != 70 || begins != (ENJ_RENDER_ITEM_HOOKS == 1 ? 70 : 0)) {
    fprintf(stderr, "70 items: %d renderers ran, %d item_begin\n", items,
            begins);
    failures++;
  }
  trace[0] = '\0';

  /* A renderer that queues into its own list: the new item is drawn in this
   * scene, also when it lands in a new segment. */
  for (int i = 0; i < 63; i++) {
    enj_render_list_add(PVR_LIST_OP_POLY, render_a, &one);
  }
  enj_render_list_add(PVR_LIST_OP_POLY, render_q, &two);
  trace[0] = '\0';
  enj_render_scene();
  char *q = strstr(trace, "q ");
#if ENJ_RENDER_ITEM_HOOKS == 1
  const char *tail = "0q2*] [0b2* b2 0b2*] le0* LF ld* SF";
#else
  const char *tail = "q b2 le0* LF ld* SF";
#endif
  if (q == NULL || strstr(q, tail) == NULL) {
    fprintf(stderr, "queued while drawing:\n  got  %s\n  want ...%s\n",
            q ? q : trace, tail);
    failures++;
  }
  trace[0] = '\0';

  /* enj_render_hooks_get returns what was set. */
  enj_render_hooks_t got;
  enj_render_hooks_get(&got);
  if (got.list_end != list_end || got.item_end != item_end ||
      got.data != hooks.data) {
    fprintf(stderr, "enj_render_hooks_get: not the hooks set\n");
    failures++;
  }

  /* A held frame calls no hooks. */
  enj_render_list_add(PVR_LIST_OP_POLY, render_a, &one);
  enj_render_hold_frame();
  enj_render_scene();
  expect("held frame", "repeat ");

  /* No hooks set. */
  enj_render_hooks_set(NULL);
  enj_render_hooks_get(&got);
  if (got.scene_begin != NULL || got.item_begin != NULL) {
    fprintf(stderr, "enj_render_hooks_get after NULL: not empty\n");
    failures++;
  }
  enj_render_list_add(PVR_LIST_OP_POLY, render_a, &one);
  enj_render_scene();
  expect("no hooks", "SB LB0 a1 LF SF");

  if (failures == 0) {
    printf("render hooks (ENJ_RENDER_ITEM_HOOKS=%d): ok\n",
           ENJ_RENDER_ITEM_HOOKS);
  }
  return failures != 0;
}
