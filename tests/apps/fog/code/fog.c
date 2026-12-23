#include <enDjinn/enj_enDjinn.h>

#include <stdio.h>

/* Draws the PVR's four fog types side by side for tests/fog_visual_test.py:
 * one row each (table, vertex, table mode 2, none), eight flat cells a row
 * at the 1/w where fog table entries 0, 16, ..., 112 start (1, 2, ..., 128,
 * with FOG_DENSITY at 1), so each cell's fog is one table byte. The table
 * ramps from 0 at the far end to 1 near the eye; vertex fog's cells take
 * their fog, k / 7, from the offset colour's alpha. Each cell's lower half is
 * drawn without fog in the colour its upper half should have, so a capture
 * that shifts colours (HDMI's YUV) shifts both halves alike. The same program runs on
 * a Dreamcast, where the PVR draws it: it prints FOG READY after a second,
 * for a capture to start, and ends after fifteen. */

#define CELL_W 64.0f
#define CELL_H 80.0f
#define LEFT 32.0f
#define TOP 40.0f
#define ROW_GAP 30.0f

static pvr_ptr_t white_texture;

static void quad(float x, float y, float z, uint32_t argb, uint32_t oargb) {
  const float h = CELL_H / 2.0f;
  static const float corners[4][2] = {
      {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}};
  for (int i = 0; i < 4; i++) {
    pvr_vertex_t *vertex = (pvr_vertex_t *)pvr_dr_target();
    vertex->flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
    vertex->x = x + corners[i][0] * CELL_W;
    vertex->y = y + corners[i][1] * h;
    vertex->z = z;
    vertex->u = corners[i][0];
    vertex->v = corners[i][1];
    vertex->argb = argb;
    vertex->oargb = oargb;
    pvr_dr_commit(vertex);
  }
}

static void header(pvr_list_t list, int fog_type, int textured) {
  pvr_poly_cxt_t context;
  if (textured) {
    pvr_poly_cxt_txr(&context, list,
                     PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_NONTWIDDLED, 8, 8,
                     white_texture, PVR_FILTER_NEAREST);
    context.txr.env = PVR_TXRENV_MODULATE;
    context.gen.specular = PVR_SPECULAR_ENABLE;
  } else {
    pvr_poly_cxt_col(&context, list);
  }
  context.gen.culling = PVR_CULLING_NONE;
  context.gen.fog_type = fog_type;
  pvr_poly_hdr_t *hdr = (pvr_poly_hdr_t *)pvr_dr_target();
  pvr_poly_compile(hdr, &context);
  pvr_dr_commit(hdr);
}

static float cell_x(int k) { return LEFT + (float)k * (CELL_W + 8.0f); }
static float row_y(int row) { return TOP + (float)row * (CELL_H + ROW_GAP); }
static float cell_z(int k) { return (float)(1 << k); }

/* The colours the fogged halves should have: the fog colour times the
 * table byte at cell k (rows 0 and 2), the vertex fog colour times k / 7
 * (row 1), and the unfogged grey (row 3). */
static uint32_t scale(uint32_t rgb, uint32_t by) {
  uint32_t out = 0xff000000u;
  for (int shift = 0; shift < 24; shift += 8) {
    const uint32_t c = (rgb >> shift) & 0xffu;
    out |= ((c * by + 127u) / 255u) << shift;
  }
  return out;
}

static uint32_t expected(int row, int k) {
  if (row == 1) {
    return scale(0x3fff7fu, (uint32_t)(k * 255 / 7));
  }
  if (row == 3) {
    return 0xff808080u;
  }
  return scale(0xff7f3fu, (uint32_t)(255 * 16 * k / 128));
}

static void render_reference(void) {
  header(PVR_LIST_OP_POLY, PVR_FOG_DISABLE, 0);
  for (int row = 0; row < 4; row++) {
    for (int k = 0; k < 8; k++) {
      quad(cell_x(k), row_y(row) + CELL_H / 2.0f, cell_z(k), expected(row, k),
           0u);
    }
  }
}

static void render_opaque(void *__unused data) {
  render_reference();
  /* Table fog over black: the fog colour times the table. */
  header(PVR_LIST_OP_POLY, PVR_FOG_TABLE, 0);
  for (int k = 0; k < 8; k++) {
    quad(cell_x(k), row_y(0), cell_z(k), 0xff000000u, 0u);
  }
  /* Vertex fog on a black-shaded white texture: the vertex fog colour
   * times the offset alpha. */
  header(PVR_LIST_OP_POLY, PVR_FOG_VERTEX, 1);
  for (int k = 0; k < 8; k++) {
    quad(cell_x(k), row_y(1), cell_z(k), 0xff000000u,
         (uint32_t)(k * 255 / 7) << 24);
  }
  /* No fog: the polygon's own grey at every depth. */
  header(PVR_LIST_OP_POLY, PVR_FOG_DISABLE, 0);
  for (int k = 0; k < 8; k++) {
    quad(cell_x(k), row_y(3), cell_z(k), 0xff808080u, 0u);
  }
}

static void render_translucent(void *__unused data) {
  /* Table mode 2: the fog colour with the table as alpha, over black. */
  header(PVR_LIST_TR_POLY, PVR_FOG_TABLE2, 0);
  for (int k = 0; k < 8; k++) {
    quad(cell_x(k), row_y(2), cell_z(k), 0xffffffffu, 0u);
  }
}

static void update(void *__unused data) {
  static int frames;
  if (++frames == 60) {
    printf("FOG READY\n");
    fflush(stdout);
  }
  if (frames >= 900) {
    enj_state_flag_shutdown(NULL);
    return;
  }
  enj_render_list_add(PVR_LIST_OP_POLY, render_opaque, NULL);
  enj_render_list_add(PVR_LIST_TR_POLY, render_translucent, NULL);
}

int main(__unused int argc, __unused char **argv) {
  enj_state_init_defaults();
  if (enj_state_startup() != 0) {
    return -1;
  }
  static uint16_t white[8 * 8];
  for (int i = 0; i < 8 * 8; i++) {
    white[i] = 0xffffu;
  }
  white_texture = pvr_mem_malloc(sizeof(white));
  pvr_txr_load(white, white_texture, sizeof(white));

  /* The colour first: KOS scales the table by its alpha. */
  pvr_fog_table_color(1.0f, 1.0f, 0.5f, 0.25f);
  pvr_fog_vertex_color(0.25f, 1.0f, 0.5f);
  pvr_fog_far_depth(1.0f);
  static float ramp[129];
  for (int i = 0; i < 129; i++) {
    ramp[i] = (float)i / 128.0f;
  }
  pvr_fog_table_custom(ramp);

  enj_mode_t mode = {.name = "Fog", .mode_updater = update};
  enj_mode_push(&mode);
  enj_state_run();
  return 0;
}
