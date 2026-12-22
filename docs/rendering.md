# Rendering

[Documentation](README.md)

enDjinn does not wrap the PVR. It decides when each list is open and calls
application code at that moment; the application still writes PVR headers and
vertices itself, usually through KOS direct rendering (`pvr_dr_target()` /
`pvr_dr_commit()`). Declarations are in
[`enj_render.h`](../include/enDjinn/enj_render.h) and
[`enj_draw.h`](../include/enDjinn/enj_draw.h).

## Render lists

Each frame, the active mode's updater runs first. It changes game state and
queues work with `enj_render_list_add(list, renderer, data)`. enDjinn then
opens each PVR list in enum order — `PVR_LIST_OP_POLY`, `PVR_LIST_OP_MOD`,
`PVR_LIST_TR_POLY`, `PVR_LIST_TR_MOD`, `PVR_LIST_PT_POLY` — and calls that
list's renderers in the order they were queued.

The render queue copies the callback and the `data` pointer, not the
pointed-to payload. Consequently:

- `data` must remain valid until the renderer is called later that frame;
- durable mode/game state is the safest payload;
- a pointer to an updater's automatic local variable is unsafe after the
  updater returns; and
- render callbacks must submit commands compatible with the list they were
  queued into.

Invalid list values and null callbacks are ignored. The queue grows in
segments of 64 entries per list and keeps them for later frames; in a build
with `ENJ_DBG_PRINT`, `enj_render_print_list_sizes()` prints its footprint.

A renderer may be queued on several lists, as the
[fonts example](../examples/enj_fonts/code/enj_fonts.c) does for its opaque,
translucent and punch-through text.

## Frame hooks

- `enj_render_post_callback_set(fn, data)` registers one callback that runs
  after `pvr_scene_finish()` every frame.
- `enj_render_hooks_set(&hooks)` sets what runs around the lists of a
  submitted scene: `scene_begin` after `pvr_scene_begin()`, `list_begin` after
  each `pvr_list_begin()`, `lists_done` after the last list closed and before
  `pvr_scene_finish()`. A game that queues each draw straight into its list
  needs them: a list is then a pass of its own over the frame, and
  `list_begin` puts back what the pass starts from. `list_end` runs after a
  list's last renderer, before `pvr_list_finish()`.
- In a build with `ENJ_RENDER_ITEM_HOOKS=1`, `item_begin` and `item_end` run
  before and after each queued renderer, with the list, the renderer and the
  data it was queued with. They are for tools that measure or hash what each
  renderer submits; nothing is called per primitive. Without the switch the
  calls are compiled out. They see only what goes through
  `enj_render_list_add()`: whatever a game submits from `list_begin`,
  `lists_done` or outside the scene counts for no renderer. Make does not rebuild
  `enj_render.o` when only the switch changes: clean the build after a flip.

  ```c
  /* Bytes of the TA's vertex buffer each renderer filled this frame. */
  #if ENJ_RENDER_ITEM_HOOKS != 1
  #error "this tool needs ENJ_RENDER_ITEM_HOOKS=1" /* not zeros at run time */
  #endif
  static uint32_t before;
  static void item_begin(pvr_list_t list, void (*fn)(void *), void *fn_data,
                         void *data) {
    (void)list, (void)fn, (void)fn_data, (void)data;
    before = PVR_GET(PVR_TA_VERTBUF_POS);
  }
  static void item_end(pvr_list_t list, void (*fn)(void *), void *fn_data,
                       void *data) {
    (void)list, (void)fn_data, (void)data;
    account(fn, PVR_GET(PVR_TA_VERTBUF_POS) - before);
  }
  ```

  There is one set of hooks. A tool that adds its own on top of a game's
  takes the game's with `enj_render_hooks_get()` first and calls them from
  its own.

  `PVR_TA_VERTBUF_POS` is where the TA has written in its vertex buffer, so
  it moves as the TA takes in what a renderer sends it directly (store queues,
  `pvr_dr`, or `pvr_prim()` without vertex DMA). The TA is a few blocks behind
  what was sent: at most a few vertices still on its input side when the
  renderer returns count for the next one. The number is the space the TA
  used, not the bytes the renderer sent: the TA keeps a 32-byte header or
  vertex in fewer words, so it is typically about half, and the object
  pointer lists grow elsewhere.

  With KOS's vertex DMA the TA gets a list only after it closes; compare
  `pvr_vertbuf_tail(list)` instead. A hash of the vertices needs them in RAM:
  the vertex DMA buffer has them, while a renderer that writes straight to the
  TA has to be pointed at a RAM buffer for the measuring run. In that run
  `PVR_TA_VERTBUF_POS` does not move for it at all, so take the count from the
  renderer's own write pointer there.
- `enj_render_lists_clear()` drops everything queued, for a frame abandoned
  half way.
- `enj_render_palette_mode_set(fmt)` changes the PVR palette format once the
  current frame's lists are submitted. enDjinn first waits for the PVR to
  finish rendering (`pvr_wait_render_done()`), then calls
  `pvr_set_pal_format()`.
- `enj_render_hold_frame()`, called from an updater, shows the previous frame
  again instead of this frame's lists. A game that shows one step on two
  display refreshes uses it where the second refresh must not redraw. On the
  Dreamcast no scene is submitted and the PVR keeps the last frame; the host
  backends present the last scene's primitives again.

## Sprites and 64-byte primitives

`enj_draw_sprite(corners, hdr, uvs)` submits one textured sprite from four
`{x, y, z}` corners. It commits `hdr` first when it is not null, so several
sprites can share one header committed by the caller. When `uvs` is null the
whole texture is mapped. The sprite, controls and modes examples use it.

Sprites and modifier-volume triangles are 64-byte primitives that are written
through the 32-byte store queue in two halves.
`enj_draw_pvr_dr64_init(&first, &second)` points `first` at the next store
queue slot. Fill `first`, call `enj_draw_pvr_dr64_commit_1st()`, which points
`second` at the following slot, then fill `second` and call
`enj_draw_pvr_dr64_commit_2nd()`. The
[flat modifiers example](../examples/enj_flat_modifiers/code/enj_flat_modifiers.c)
submits modifier triangles this way.

## FSAA and screen coordinates

`ENJ_FSAA=1` enables horizontal FSAA. The PVR then works on a 1280x480
surface, and `ENJ_XSCALE` (from `enj_defs.h`) becomes 2; multiply screen x
coordinates by it, as the examples do.

## Modifier volumes

The two modifier examples are the reference: `enj_flat_modifiers` uses a
planar screen-oriented volume and `enj_deep_modifiers` a closed, clipped cube
over opaque and translucent receivers. `flat` and `deep` are enDjinn teaching
terms, not KOS APIs. The PC and Web backends emulate modifier volumes with
the semantics and limits described in the
[pc-enDjinn support document](../backends/pc-endjinn/SUPPORTED.md#modifier-volume-semantics).
