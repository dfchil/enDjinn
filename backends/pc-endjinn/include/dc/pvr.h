#ifndef PC_ENDJINN_DC_PVR_H
#define PC_ENDJINN_DC_PVR_H

#include <stdalign.h>
#include <stdint.h>
#include <string.h>

#include <dc/video.h>
#include <pc_endjinn/types.h>

typedef void *pvr_ptr_t;

typedef enum pvr_list {
  PVR_LIST_OP_POLY = 0,
  PVR_LIST_OP_MOD = 1,
  PVR_LIST_TR_POLY = 2,
  PVR_LIST_TR_MOD = 3,
  PVR_LIST_PT_POLY = 4,
} pvr_list_t;
typedef pvr_list_t pvr_list_type_t;

typedef enum pvr_palfmt {
  PVR_PAL_ARGB1555 = 0,
  PVR_PAL_RGB565 = 1,
  PVR_PAL_ARGB4444 = 2,
  PVR_PAL_ARGB8888 = 3,
} pvr_palfmt_t;

typedef enum pvr_pixel_mode {
  PVR_PIXEL_MODE_ARGB1555 = 0,
  PVR_PIXEL_MODE_RGB565 = 1,
  PVR_PIXEL_MODE_ARGB4444 = 2,
  PVR_PIXEL_MODE_YUV422 = 3,
  PVR_PIXEL_MODE_BUMP = 4,
  PVR_PIXEL_MODE_PAL_4BPP = 5,
  PVR_PIXEL_MODE_PAL_8BPP = 6,
} pvr_pixel_mode_t;

typedef enum pvr_filter_mode {
  PVR_FILTER_NEAREST = 0,
  PVR_FILTER_BILINEAR = 1,
  PVR_FILTER_TRILINEAR1 = 2,
  PVR_FILTER_TRILINEAR2 = 3,
  PVR_FILTER_NONE = PVR_FILTER_NEAREST,
} pvr_filter_mode_t;

typedef enum pvr_cull_mode {
  PVR_CULLING_NONE,
  PVR_CULLING_SMALL,
  PVR_CULLING_CCW,
  PVR_CULLING_CW,
} pvr_cull_mode_t;

typedef enum pvr_depthcmp_mode {
  PVR_DEPTHCMP_NEVER,
  PVR_DEPTHCMP_LESS,
  PVR_DEPTHCMP_EQUAL,
  PVR_DEPTHCMP_LEQUAL,
  PVR_DEPTHCMP_GREATER,
  PVR_DEPTHCMP_NOTEQUAL,
  PVR_DEPTHCMP_GEQUAL,
  PVR_DEPTHCMP_ALWAYS,
} pvr_depthcmp_mode_t;

typedef enum pvr_txr_shading_mode {
  PVR_TXRENV_REPLACE,
  PVR_TXRENV_MODULATE,
  PVR_TXRENV_DECAL,
  PVR_TXRENV_MODULATEALPHA,
} pvr_txr_shading_mode_t;

#define PVR_TXRALPHA_ENABLE 0
#define PVR_ALPHA_DISABLE 0
#define PVR_ALPHA_ENABLE 1
#define PVR_UVCLAMP_NONE 0
#define PVR_UVCLAMP_V 1
#define PVR_UVCLAMP_U 2
#define PVR_UVCLAMP_UV 3
#define PVR_UVFLIP_NONE 0
#define PVR_UVFLIP_V 1
#define PVR_UVFLIP_U 2
#define PVR_UVFLIP_UV 3
/* KOS's blend factors (pvr_blend_mode_t). On the PVR, 2 and 3 mean "the
 * other colour": the destination's as a source factor, the source's as a
 * destination factor. */
#define PVR_BLEND_ZERO 0
#define PVR_BLEND_ONE 1
#define PVR_BLEND_DESTCOLOR 2
#define PVR_BLEND_INVDESTCOLOR 3
#define PVR_BLEND_SRCALPHA 4
#define PVR_BLEND_INVSRCALPHA 5
#define PVR_BLEND_DESTALPHA 6
#define PVR_BLEND_INVDESTALPHA 7
/* blend.src_enable / blend.dst_enable: the PVR's secondary accumulation
 * buffer as the blend's source, or as where it blends to. */
#define PVR_BLEND_DISABLE 0
#define PVR_BLEND_ENABLE 1
#define PVR_MODIFIER_OTHER_POLY 0
#define PVR_MODIFIER_INCLUDE_LAST_POLY 1
#define PVR_MODIFIER_EXCLUDE_LAST_POLY 2

typedef struct pvr_init_params {
  int opb_sizes[5];
  int vertex_buf_size;
  int dma_enabled;
  int fsaa_enabled;
  int autosort_disabled;
  int opb_overflow_count;
  int vbuf_doublebuf_disabled;
} pvr_init_params_t;

typedef struct pvr_context_gen {
  int culling;
  int fog_type;
  int specular;
  int alpha;
  int shading;
} pvr_context_gen_t;
typedef struct pvr_context_txr {
  int enable;
  int format;
  int width;
  int height;
  pvr_ptr_t base;
  pvr_filter_mode_t filter;
  int mipmap;      /* KOS's txr.mipmap: the texture holds its smaller levels */
  int mipmap_bias; /* KOS's txr.mipmap_bias, which the host doesn't model */
  int alpha;
  int env;
  int uv_clamp;
  int uv_flip;
} pvr_context_txr_t;
typedef struct pvr_context_blend {
  int src;
  int dst;
  int src_enable; /* source: the secondary accumulation buffer */
  int dst_enable; /* destination: the secondary accumulation buffer */
} pvr_context_blend_t;
typedef struct pvr_context_depth {
  pvr_depthcmp_mode_t comparison;
  int write;
} pvr_context_depth_t;
typedef struct pvr_sprite_cxt {
  pvr_context_gen_t gen;
  pvr_list_t list_type;
  pvr_context_depth_t depth;
  pvr_context_txr_t txr;
  pvr_context_blend_t blend;
} pvr_sprite_cxt_t;
typedef struct pvr_poly_cxt {
  pvr_context_gen_t gen;
  pvr_list_t list_type;
  pvr_context_txr_t txr;
  pvr_context_txr_t txr2;
  pvr_context_blend_t blend;
  pvr_context_depth_t depth;
  int modifier;
} pvr_poly_cxt_t;

/* mode1 as fields, under KOS's names for the ones a program sets on a
 * compiled header (depth_cmp, depth_write_dis, culling). The bits are the
 * host's (the PC_ENDJINN_PVR_HEADER_* below), not the PVR's. */
typedef struct pc_endjinn_pvr_mode1 {
  uint32_t list_type : 3;       /* 2-0 */
  uint32_t blend_dst : 3;       /* 5-3: PVR_BLEND_*, with blend set */
  uint32_t txr_env : 2;         /* 7-6: pvr_txr_shading_mode_t */
  uint32_t uv_clamp : 2;        /* 9-8: pvr_uv_clamp_t */
  uint32_t uv_flip : 2;         /* 11-10: pvr_uv_flip_t */
  uint32_t blend_src : 3;       /* 14-12: PVR_BLEND_*, with blend set */
  uint32_t reserved1 : 1;       /* 15 */
  uint32_t depth_cmp : 3;       /* 18-16: pvr_depthcmp_mode_t */
  uint32_t specular : 1;        /* 19: gen.specular, the offset colour */
  uint32_t blend : 1;           /* 20: blend_src and blend_dst are set */
  uint32_t flat : 1;            /* 21: PVR_SHADE_FLAT */
  uint32_t volume_last : 1;     /* 22 */
  uint32_t depth_test_dis : 1;  /* 23: legacy, same as depth_cmp ALWAYS */
  uint32_t alpha_cutout : 1;    /* 24 */
  uint32_t depth_write_dis : 1; /* 25 */
  uint32_t culling : 2;         /* 27-26: pvr_cull_mode_t */
  uint32_t sprite : 1;          /* 28 */
  uint32_t modifier_volume : 1; /* 29 */
  uint32_t modifier : 1;        /* 30 */
  uint32_t textured : 1;        /* 31 */
} pc_endjinn_pvr_mode1_t;

typedef struct {
  alignas(32) uint32_t cmd;
  union {
    uint32_t mode1;
    pc_endjinn_pvr_mode1_t m1;
  };
  uint32_t mode2;
  uint32_t mode3;
  uint32_t argb;
  uint32_t oargb;
  uint32_t reserved[2];
} pvr_sprite_hdr_t;
typedef pvr_sprite_hdr_t pvr_poly_hdr_t;
typedef pvr_poly_hdr_t pvr_poly_mod_hdr_t;
typedef pvr_poly_hdr_t pvr_mod_hdr_t;

typedef struct pvr_vertex {
  alignas(32) uint32_t flags;
  float x, y, z, u, v;
  uint32_t argb, oargb;
} pvr_vertex_t;

typedef struct pvr_vertex_pcm {
  alignas(32) uint32_t flags;
  float x, y, z;
  uint32_t argb0, argb1, d1, d2;
} pvr_vertex_pcm_t;

typedef struct pvr_vertex_tpcm {
  alignas(32) uint32_t flags;
  float x, y, z, u0, v0;
  uint32_t argb0, oargb0;
  float u1, v1;
  uint32_t argb1, oargb1, d1, d2, d3, d4;
} pvr_vertex_tpcm_t;

typedef struct pvr_sprite_col {
  alignas(32) uint32_t flags;
  float ax, ay, az, bx, by, bz, cx, cy, cz, dx, dy;
  uint32_t d1, d2, d3, d4;
} pvr_sprite_col_t;

typedef struct pvr_sprite_txr {
  alignas(32) uint32_t flags;
  float ax, ay, az, bx, by, bz, cx, cy, cz, dx, dy;
  uint32_t dummy;
  uint32_t auv, buv, cuv;
} pvr_sprite_txr_t;

typedef struct pvr_modifier_vol {
  alignas(32) uint32_t flags;
  float ax, ay, az, bx, by, bz, cx, cy, cz;
  uint32_t d1, d2, d3, d4, d5, d6;
} pvr_modifier_vol_t;

#define PVR_CULLING_CCW 2
/* As KOS: fog modes (drawn as the PVR does, see pvr_fog_* below), shading (PVR_SHADE_FLAT gives
 * a triangle its last vertex's colour, as the PVR does), and depth writes,
 * where 0 writes and PVR_DEPTHWRITE_DISABLE does not. */
#define PVR_FOG_TABLE 0
#define PVR_FOG_VERTEX 1
#define PVR_FOG_DISABLE 2
#define PVR_FOG_TABLE2 3
#define PVR_SHADE_FLAT 0
#define PVR_SHADE_GOURAUD 1
#define PVR_DEPTHWRITE_ENABLE 0
#define PVR_DEPTHWRITE_DISABLE 1
#define PVR_SPECULAR_ENABLE 1
#define PVR_BINSIZE_0 0
#define PVR_BINSIZE_8 8
#define PVR_BINSIZE_16 16
#define PVR_BINSIZE_32 32
#define PVR_CMD_VERTEX 0xe0000000u
#define PVR_CMD_VERTEX_EOL 0xf0000000u
static inline uint32_t PVR_PACK_16BIT_UV(float u, float v) {
  union {
    float f;
    uint32_t i;
  } up = {.f = u}, vp = {.f = v};
  return (up.i & 0xffff0000u) | (vp.i >> 16u);
}
#define PC_ENDJINN_PVR_HEADER_SPRITE 0x10000000u
/* Bit 25 set: no depth writes (m1.depth_write_dis), as KOS's bit 26. */
#define PC_ENDJINN_PVR_HEADER_DEPTH_WRITE_DISABLE 0x02000000u
#define PC_ENDJINN_PVR_HEADER_DEPTH_CMP_SHIFT 16u
#define PC_ENDJINN_PVR_HEADER_DEPTH_CMP_MASK \
  (0x7u << PC_ENDJINN_PVR_HEADER_DEPTH_CMP_SHIFT)
/* The texture environment (txr.env, pvr_txr_shading_mode_t), UV clamp
 * (txr.uv_clamp) and UV flip (txr.uv_flip), two bits each, and bit 19 set:
 * add the vertices' offset colour (gen.specular). */
#define PC_ENDJINN_PVR_HEADER_ENV_SHIFT 6u
#define PC_ENDJINN_PVR_HEADER_CLAMP_SHIFT 8u
#define PC_ENDJINN_PVR_HEADER_FLIP_SHIFT 10u
#define PC_ENDJINN_PVR_HEADER_TXR_MASK (0x3fu << PC_ENDJINN_PVR_HEADER_ENV_SHIFT)
#define PC_ENDJINN_PVR_HEADER_SPECULAR 0x00080000u
/* Host-private flags occupy separate unused bits for retained renderer state
 * and volume boundaries. */
#define PC_ENDJINN_PVR_HEADER_ALPHA_CUTOUT 0x01000000u
#define PC_ENDJINN_PVR_HEADER_DEPTH_TEST_DISABLE 0x00800000u
#define PC_ENDJINN_PVR_HEADER_VOLUME_LAST 0x00400000u
/* Bit 20 set: the blend factors in bits 14-12 (source) and 5-3 (destination)
 * are the context's; clear, as in a header built by hand, the translucent
 * list blends SRCALPHA, INVSRCALPHA. */
#define PC_ENDJINN_PVR_HEADER_BLEND 0x00100000u
#define PC_ENDJINN_PVR_HEADER_BLEND_SRC_SHIFT 12u
#define PC_ENDJINN_PVR_HEADER_BLEND_DST_SHIFT 3u
/* In the header's oargb, above the texture filter: the PVR's TSP bits 24
 * (blend into the secondary accumulation buffer) and 25 (the secondary
 * buffer as the blend's source), from blend.dst_enable and src_enable. */
#define PC_ENDJINN_PVR_HEADER_FILTER_MASK 0x00ffffffu
#define PC_ENDJINN_PVR_HEADER_ACC2_DST 0x01000000u
#define PC_ENDJINN_PVR_HEADER_ACC2_SRC 0x02000000u
#define PC_ENDJINN_PVR_HEADER_BLEND_MASK \
  (PC_ENDJINN_PVR_HEADER_BLEND | (0x7u << PC_ENDJINN_PVR_HEADER_BLEND_SRC_SHIFT) | \
   (0x7u << PC_ENDJINN_PVR_HEADER_BLEND_DST_SHIFT))
/* Bit 21 set: flat shading (gen.shading == PVR_SHADE_FLAT). */
#define PC_ENDJINN_PVR_HEADER_FLAT 0x00200000u
#define PC_ENDJINN_PVR_HEADER_CULL_SHIFT 26u
/* mode3 holds the texture's width in bits 15-0 and its height in bits 29-16,
 * and in bits 31-30 gen.fog_type XOR PVR_FOG_DISABLE: a header whose mode3
 * holds only the size, as one built by hand, draws without fog. */
#define PC_ENDJINN_PVR_HEADER_HEIGHT_MASK 0x3fffu
#define PC_ENDJINN_PVR_HEADER_FOG_SHIFT 30u
#define PC_ENDJINN_PVR_HEADER_CULL_MASK (0x3u << PC_ENDJINN_PVR_HEADER_CULL_SHIFT)
#if ((PC_ENDJINN_PVR_HEADER_DEPTH_WRITE_DISABLE | \
      PC_ENDJINN_PVR_HEADER_DEPTH_TEST_DISABLE | \
      PC_ENDJINN_PVR_HEADER_ALPHA_CUTOUT | \
      PC_ENDJINN_PVR_HEADER_VOLUME_LAST | \
      PC_ENDJINN_PVR_HEADER_DEPTH_CMP_MASK) & \
     (PC_ENDJINN_PVR_HEADER_CULL_MASK | PC_ENDJINN_PVR_HEADER_SPRITE)) != 0u || \
    (PC_ENDJINN_PVR_HEADER_FLAT & \
     (PC_ENDJINN_PVR_HEADER_DEPTH_WRITE_DISABLE | \
      PC_ENDJINN_PVR_HEADER_DEPTH_TEST_DISABLE | \
      PC_ENDJINN_PVR_HEADER_ALPHA_CUTOUT | \
      PC_ENDJINN_PVR_HEADER_VOLUME_LAST | \
      PC_ENDJINN_PVR_HEADER_DEPTH_CMP_MASK | 0x7u)) != 0u || \
    (PC_ENDJINN_PVR_HEADER_DEPTH_CMP_MASK & \
     (PC_ENDJINN_PVR_HEADER_DEPTH_WRITE_DISABLE | \
      PC_ENDJINN_PVR_HEADER_DEPTH_TEST_DISABLE | \
      PC_ENDJINN_PVR_HEADER_ALPHA_CUTOUT | \
      PC_ENDJINN_PVR_HEADER_VOLUME_LAST | 0x7u)) != 0u || \
    (PC_ENDJINN_PVR_HEADER_DEPTH_WRITE_DISABLE & \
     PC_ENDJINN_PVR_HEADER_DEPTH_TEST_DISABLE) != 0u || \
    (PC_ENDJINN_PVR_HEADER_DEPTH_WRITE_DISABLE & \
     PC_ENDJINN_PVR_HEADER_ALPHA_CUTOUT) != 0u || \
    (PC_ENDJINN_PVR_HEADER_DEPTH_TEST_DISABLE & \
     PC_ENDJINN_PVR_HEADER_ALPHA_CUTOUT) != 0u || \
    ((PC_ENDJINN_PVR_HEADER_DEPTH_WRITE_DISABLE | \
      PC_ENDJINN_PVR_HEADER_DEPTH_TEST_DISABLE | \
      PC_ENDJINN_PVR_HEADER_ALPHA_CUTOUT) & \
     PC_ENDJINN_PVR_HEADER_VOLUME_LAST) != 0u
#error "pc-enDjinn private PVR header flags overlap another header field"
#endif
#if ((PC_ENDJINN_PVR_HEADER_TXR_MASK | PC_ENDJINN_PVR_HEADER_SPECULAR) & \
     (PC_ENDJINN_PVR_HEADER_DEPTH_WRITE_DISABLE | \
      PC_ENDJINN_PVR_HEADER_DEPTH_TEST_DISABLE | \
      PC_ENDJINN_PVR_HEADER_ALPHA_CUTOUT | \
      PC_ENDJINN_PVR_HEADER_VOLUME_LAST | PC_ENDJINN_PVR_HEADER_FLAT | \
      PC_ENDJINN_PVR_HEADER_DEPTH_CMP_MASK | PC_ENDJINN_PVR_HEADER_CULL_MASK | \
      PC_ENDJINN_PVR_HEADER_SPRITE | 0xe0000007u)) != 0u || \
    (PC_ENDJINN_PVR_HEADER_TXR_MASK & PC_ENDJINN_PVR_HEADER_SPECULAR) != 0u
#error "pc-enDjinn texture state bits overlap another header field"
#endif
#if (PC_ENDJINN_PVR_HEADER_BLEND_MASK & \
     (PC_ENDJINN_PVR_HEADER_TXR_MASK | PC_ENDJINN_PVR_HEADER_SPECULAR | \
      PC_ENDJINN_PVR_HEADER_DEPTH_WRITE_DISABLE | \
      PC_ENDJINN_PVR_HEADER_DEPTH_TEST_DISABLE | \
      PC_ENDJINN_PVR_HEADER_ALPHA_CUTOUT | \
      PC_ENDJINN_PVR_HEADER_VOLUME_LAST | PC_ENDJINN_PVR_HEADER_FLAT | \
      PC_ENDJINN_PVR_HEADER_DEPTH_CMP_MASK | PC_ENDJINN_PVR_HEADER_CULL_MASK | \
      PC_ENDJINN_PVR_HEADER_SPRITE | 0xe0000007u)) != 0u
#error "pc-enDjinn blend bits overlap another header field"
#endif
_Static_assert(sizeof(pc_endjinn_pvr_mode1_t) == sizeof(uint32_t),
               "pc-enDjinn mode1 fields");

#define PVR_TXRFMT_MIPMAP (1u << 31)
#define PVR_TXRFMT_VQ_DISABLE (0u << 30)
#define PVR_TXRFMT_VQ_ENABLE (1u << 30)
#define PVR_TXRFMT_ARGB1555 (0u << 27)
#define PVR_TXRFMT_RGB565 (1u << 27)
#define PVR_TXRFMT_ARGB4444 (2u << 27)
#define PVR_TXRFMT_YUV422 (3u << 27)
#define PVR_TXRFMT_BUMP (4u << 27)
#define PVR_TXRFMT_PAL4BPP (5u << 27)
#define PVR_TXRFMT_PAL8BPP (6u << 27)
#define PVR_TXRFMT_TWIDDLED (0u << 26)
#define PVR_TXRFMT_NONTWIDDLED (1u << 26)
#define PVR_TXRFMT_POW2_STRIDE (0u << 25)
#define PVR_TXRFMT_X32_STRIDE (1u << 25)
#define PVR_TXRFMT_8BPP_PAL(x) ((uint32_t)(x) << 25)
#define PVR_TXRFMT_4BPP_PAL(x) ((uint32_t)(x) << 21)

#define PVR_TXRLOAD_4BPP 0x01u
#define PVR_TXRLOAD_8BPP 0x02u
#define PVR_TXRLOAD_16BPP 0x03u

PC_ENDJINN_BEGIN_DECLS
uint32_t enj_host_pvr_register_modifier_texture(
    const pvr_context_txr_t *texture);
int pvr_init(const pvr_init_params_t *params);
void pvr_shutdown(void);
void pvr_set_bg_color(float r, float g, float b);
/* Presorted (true): the translucent list is drawn in the order it was sent,
 * from the next frame on; false sorts it by depth again. */
void pvr_set_presort_mode(bool presort);
void pvr_wait_ready(void);
void pvr_scene_begin(void);
void pvr_scene_finish(void);
void pvr_list_begin(pvr_list_t list);
void pvr_list_finish(void);
void pvr_wait_render_done(void);
void pvr_set_pal_format(pvr_palfmt_t mode);
void pvr_set_pal_entry(uint32_t index, uint32_t value);
void *pvr_mem_malloc(size_t size);
/* The host's textures live in host memory: what a program may still
 * allocate, reported as the Dreamcast's 8 MB of VRAM. */
size_t pvr_mem_available(void);
void pvr_mem_free(pvr_ptr_t ptr);
void pvr_txr_load(const void *src, pvr_ptr_t dst, size_t count);
void pvr_txr_load_ex(const void *src, pvr_ptr_t dst, uint32_t width,
                     uint32_t height, uint32_t flags);
/* KOS's fog API. The host keeps the PVR's fog registers (table, density,
 * colours) and draws each polygon's gen.fog_type with them. */
void pvr_fog_table_color(float a, float r, float g, float b);
void pvr_fog_vertex_color(float r, float g, float b);
void pvr_fog_far_depth(float d);
void pvr_fog_table_exp2(float density);
void pvr_fog_table_exp(float density);
void pvr_fog_table_linear(float start, float end);
void pvr_fog_table_custom(float *table);
void *pvr_dr_target(void);
void pvr_dr_commit(void *ptr);
PC_ENDJINN_END_DECLS

static inline void pvr_sprite_cxt_col(pvr_sprite_cxt_t *cxt,
                                      pvr_list_t list) {
  memset(cxt, 0, sizeof(*cxt));
  cxt->list_type = list;
  /* KOS's defaults: the opaque lists replace, the others blend by alpha. */
  cxt->blend.src = list > PVR_LIST_OP_MOD ? PVR_BLEND_SRCALPHA : PVR_BLEND_ONE;
  cxt->blend.dst = list > PVR_LIST_OP_MOD ? PVR_BLEND_INVSRCALPHA : PVR_BLEND_ZERO;
  cxt->gen.culling = PVR_CULLING_CCW;
  cxt->gen.fog_type = PVR_FOG_DISABLE; /* KOS's default */
  cxt->gen.specular = 0;
  cxt->gen.shading = PVR_SHADE_GOURAUD;
  cxt->depth.comparison = PVR_DEPTHCMP_GREATER;
  cxt->depth.write = PVR_DEPTHWRITE_ENABLE;
}

static inline void pvr_sprite_cxt_txr(pvr_sprite_cxt_t *cxt,
                                      pvr_list_t list, int texture_format,
                                      int width, int height, pvr_ptr_t texture,
                                      pvr_filter_mode_t filter) {
  pvr_sprite_cxt_col(cxt, list);
  cxt->txr.enable = 1;
  cxt->txr.format = texture_format;
  cxt->txr.width = width;
  cxt->txr.height = height;
  cxt->txr.base = texture;
  cxt->txr.filter = filter;
  cxt->txr.env = PVR_TXRENV_MODULATEALPHA; /* KOS's default */
}

static inline void pvr_poly_cxt_col(pvr_poly_cxt_t *cxt, pvr_list_t list) {
  memset(cxt, 0, sizeof(*cxt));
  cxt->list_type = list;
  cxt->blend.src = list > PVR_LIST_OP_MOD ? PVR_BLEND_SRCALPHA : PVR_BLEND_ONE;
  cxt->blend.dst = list > PVR_LIST_OP_MOD ? PVR_BLEND_INVSRCALPHA : PVR_BLEND_ZERO;
  cxt->gen.culling = PVR_CULLING_CCW;
  cxt->gen.fog_type = PVR_FOG_DISABLE; /* KOS's default */
  cxt->gen.specular = 0;
  cxt->gen.shading = PVR_SHADE_GOURAUD;
  cxt->depth.comparison = PVR_DEPTHCMP_GREATER;
  cxt->depth.write = PVR_DEPTHWRITE_ENABLE;
}

static inline void pvr_poly_cxt_txr(pvr_poly_cxt_t *cxt, pvr_list_t list,
                                    int texture_format, int width, int height,
                                    pvr_ptr_t texture,
                                    pvr_filter_mode_t filter) {
  pvr_poly_cxt_col(cxt, list);
  cxt->txr.enable = 1;
  cxt->txr.format = texture_format;
  cxt->txr.width = width;
  cxt->txr.height = height;
  cxt->txr.base = texture;
  cxt->txr.filter = filter;
}

static inline void pvr_poly_cxt_col_mod(pvr_poly_cxt_t *cxt,
                                        pvr_list_t list) {
  pvr_poly_cxt_col(cxt, list);
  cxt->modifier = 1;
}

static inline void pvr_poly_cxt_txr_mod(
    pvr_poly_cxt_t *cxt, pvr_list_t list, int texture_format, int width,
    int height, pvr_ptr_t texture, pvr_filter_mode_t filter,
    int texture_format2, int width2, int height2, pvr_ptr_t texture2,
    pvr_filter_mode_t filter2) {
  pvr_poly_cxt_txr(cxt, list, texture_format, width, height, texture, filter);
  cxt->modifier = 1;
  cxt->txr2.enable = 1;
  cxt->txr2.format = texture_format2;
  cxt->txr2.width = width2;
  cxt->txr2.height = height2;
  cxt->txr2.base = texture2;
  cxt->txr2.filter = filter2;
  cxt->txr2.env = PVR_TXRENV_MODULATEALPHA; /* KOS's default */
}

static inline void pvr_sprite_compile(pvr_sprite_hdr_t *hdr,
                                      const pvr_sprite_cxt_t *cxt) {
  memset(hdr, 0, sizeof(*hdr));
  hdr->cmd = 0x80000000u;
  hdr->mode1 = PC_ENDJINN_PVR_HEADER_SPRITE | (uint32_t)cxt->list_type |
      (cxt->txr.enable ? 0x80000000u : 0u) |
      (cxt->depth.write == PVR_DEPTHWRITE_DISABLE
           ? PC_ENDJINN_PVR_HEADER_DEPTH_WRITE_DISABLE
           : 0u) |
      (((uint32_t)cxt->depth.comparison & 0x7u)
       << PC_ENDJINN_PVR_HEADER_DEPTH_CMP_SHIFT) |
      (cxt->gen.alpha ? PC_ENDJINN_PVR_HEADER_ALPHA_CUTOUT : 0u) |
      (cxt->gen.shading == PVR_SHADE_FLAT ? PC_ENDJINN_PVR_HEADER_FLAT : 0u) |
      (cxt->gen.specular ? PC_ENDJINN_PVR_HEADER_SPECULAR : 0u) |
      (((uint32_t)cxt->txr.env & 0x3u) << PC_ENDJINN_PVR_HEADER_ENV_SHIFT) |
      (((uint32_t)cxt->txr.uv_clamp & 0x3u) << PC_ENDJINN_PVR_HEADER_CLAMP_SHIFT) |
      (((uint32_t)cxt->txr.uv_flip & 0x3u) << PC_ENDJINN_PVR_HEADER_FLIP_SHIFT) |
      (((uint32_t)cxt->gen.culling & 0x3u) << PC_ENDJINN_PVR_HEADER_CULL_SHIFT) |
      PC_ENDJINN_PVR_HEADER_BLEND |
      (((uint32_t)cxt->blend.src & 0x7u) << PC_ENDJINN_PVR_HEADER_BLEND_SRC_SHIFT) |
      (((uint32_t)cxt->blend.dst & 0x7u) << PC_ENDJINN_PVR_HEADER_BLEND_DST_SHIFT);
  /* KOS compiles txr.mipmap into the texture word's bit 31, where the host
   * reads PVR_TXRFMT_MIPMAP */
  hdr->mode2 = (uint32_t)cxt->txr.format |
               (cxt->txr.mipmap ? PVR_TXRFMT_MIPMAP : 0u);
  hdr->mode3 = (uint32_t)cxt->txr.width | ((uint32_t)cxt->txr.height << 16u) |
      ((((uint32_t)cxt->gen.fog_type ^ PVR_FOG_DISABLE) & 0x3u)
       << PC_ENDJINN_PVR_HEADER_FOG_SHIFT);
  hdr->argb = 0xffffffffu;
  hdr->oargb = ((uint32_t)cxt->txr.filter & PC_ENDJINN_PVR_HEADER_FILTER_MASK) |
      (cxt->blend.dst_enable ? PC_ENDJINN_PVR_HEADER_ACC2_DST : 0u) |
      (cxt->blend.src_enable ? PC_ENDJINN_PVR_HEADER_ACC2_SRC : 0u);
  const uintptr_t base = (uintptr_t)cxt->txr.base;
  hdr->reserved[0] = (uint32_t)base;
#if UINTPTR_MAX > UINT32_MAX
  hdr->reserved[1] = (uint32_t)(base >> 32u);
#endif
}

static inline void pvr_poly_compile(pvr_poly_hdr_t *hdr,
                                    const pvr_poly_cxt_t *cxt) {
  pvr_sprite_cxt_t sprite = {.gen = cxt->gen,
                             .list_type = cxt->list_type,
                             .depth = cxt->depth,
                             .txr = cxt->txr,
                             .blend = cxt->blend};
  pvr_sprite_compile(hdr, &sprite);
  hdr->mode1 &= ~PC_ENDJINN_PVR_HEADER_SPRITE;
}

static inline void pvr_poly_mod_compile(pvr_poly_mod_hdr_t *hdr,
                                        const pvr_poly_cxt_t *cxt) {
  pvr_poly_compile(hdr, cxt);
  hdr->mode1 |= cxt->modifier ? 0x40000000u : 0u;
  if (cxt->modifier && cxt->txr2.enable) {
    hdr->cmd |= enj_host_pvr_register_modifier_texture(&cxt->txr2) &
                0x0fffffffu;
  }
}

static inline void pvr_mod_compile(pvr_mod_hdr_t *hdr, pvr_list_t list,
                                   uint32_t mode, uint32_t culling) {
  memset(hdr, 0, sizeof(*hdr));
  hdr->cmd = 0x80000000u;
  hdr->mode1 = (uint32_t)list | 0x20000000u |
      ((culling & 0x3u) << PC_ENDJINN_PVR_HEADER_CULL_SHIFT) |
      (mode == PVR_MODIFIER_INCLUDE_LAST_POLY ||
               mode == PVR_MODIFIER_EXCLUDE_LAST_POLY
           ? PC_ENDJINN_PVR_HEADER_VOLUME_LAST
           : 0u);
  hdr->oargb = mode;
  hdr->argb = 0xffffffffu;
}

/* KOS's render statistics. pc-enDjinn keeps none: every field reads 0. */
typedef struct pvr_stats {
  uint64_t frame_last_time, reg_last_time, rnd_last_time, buf_last_time;
  size_t frame_count, vbl_count, vtx_buffer_used, vtx_buffer_used_max;
  float frame_rate;
  uint32_t enabled_list_mask;
} pvr_stats_t;

static inline int pvr_get_stats(pvr_stats_t *stat) {
  memset(stat, 0, sizeof(*stat));
  return 0;
}

#endif
