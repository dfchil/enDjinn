#ifndef ENJ_HOST_PVR_H
#define ENJ_HOST_PVR_H

#include <kos.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace enj_host_pvr {

/* A vertex's depth on the GPU: the PVR's 1/w times this, clamped to 0..1.
 * The PVR keeps 1/w as a float with no upper bound, so a face nearer than
 * 1/scale must not saturate: tied at 1.0, the face sent first won whatever
 * lay in front of it (a cockpit's dial and lamps over its steering wheel,
 * nearer than 0.25 with the car's depth lift). 1/16 keeps 1/w up to 16
 * apart, a point 1/16 in front of the eye. A power of two only moves the
 * exponent, so a float depth buffer keeps every bit of a far face. */
inline constexpr float kDepthScale = 1.0f / 16.0f;

struct QueuedPrimitive {
  float x[4];
  float y[4];
  float z[4];
  float u[4];
  float v[4];
  uint32_t color[4];
  uint32_t offset[4]; /* the vertices' offset colour (oargb), added when texture_mode has bit 6 */
  uint32_t count;
  uint32_t argb;
  pvr_list_t list;
  pvr_cull_mode_t culling;
  bool depth_test;
  bool depth_write;
  pvr_depthcmp_mode_t depth_cmp;
  bool alpha_cutout;
  /* KOS blend factors (PVR_BLEND_*), source and destination. The backends
   * apply them to the translucent list only. */
  uint32_t blend_src;
  uint32_t blend_dst;
  /* The secondary accumulation buffer (acc2_dst, acc2_src below). The
   * backends apply it to the translucent list only. */
  uint32_t acc2;
  /* gen.fog_type (PVR_FOG_*). */
  uint32_t fog_type{PVR_FOG_DISABLE};
  bool textured;
  pvr_ptr_t texture;
  uint32_t texture_format;
  uint32_t texture_width;
  uint32_t texture_height;
  pvr_filter_mode_t texture_filter;
  /* PVR TSP texture fields: environment (pvr_txr_shading_mode_t) in bits 0-1, UV clamp in 2-3,
   * UV flip in 4-5 (each U = 2, V = 1, as PVR_UVCLAMP_* / PVR_UVFLIP_*), offset colour on
   * (specular, textured polygons only, as on the PVR) in bit 6. */
  uint32_t texture_mode;
  bool modifier_receiver;
  bool modifier;
  bool modifier_volume;
  bool modifier_volume_last;
  uint32_t modifier_mode;
};

constexpr uint32_t texture_env(uint32_t mode) { return mode & 3u; }
constexpr uint32_t texture_clamp(uint32_t mode) { return (mode >> 2u) & 3u; }
constexpr uint32_t texture_flip(uint32_t mode) { return (mode >> 4u) & 3u; }
constexpr uint32_t texture_offset_bit = 64u;

/* A PVR blend factor as a backend sees it. On the PVR, factors 2 and 3 mean
 * "the other colour": the destination's colour when used as the source factor,
 * the source's colour when used as the destination factor. */
enum class BlendFactor : uint32_t {
  zero,
  one,
  src_color,
  one_minus_src_color,
  dst_color,
  one_minus_dst_color,
  src_alpha,
  one_minus_src_alpha,
  dst_alpha,
  one_minus_dst_alpha,
};

constexpr BlendFactor blend_factor(uint32_t pvr_factor, bool source) {
  switch (pvr_factor & 7u) {
  case 0u: return BlendFactor::zero;
  case 1u: return BlendFactor::one;
  case 2u: return source ? BlendFactor::dst_color : BlendFactor::src_color;
  case 3u:
    return source ? BlendFactor::one_minus_dst_color
                  : BlendFactor::one_minus_src_color;
  case 4u: return BlendFactor::src_alpha;
  case 5u: return BlendFactor::one_minus_src_alpha;
  case 6u: return BlendFactor::dst_alpha;
  default: return BlendFactor::one_minus_dst_alpha;
  }
}

/* The PVR's secondary accumulation buffer, from a header's blend.dst_enable
 * and src_enable. acc2_dst: the polygon blends into it instead of the frame
 * ("other colour" is then its colour); acc2_src: its colour is the blend's
 * source instead of the polygon's. Both at once change nothing, as on the
 * console. */
constexpr uint32_t acc2_dst = 1u;
constexpr uint32_t acc2_src = 2u;

/* KOS's translucent default, SRCALPHA / INVSRCALPHA. */
constexpr bool blend_is_default(uint32_t src, uint32_t dst) {
  return src == PVR_BLEND_SRCALPHA && dst == PVR_BLEND_INVSRCALPHA;
}

/* The PVR's fog registers, as KOS's pvr_fog_* functions set them. */
struct FogState {
  /* FOG_TABLE: 128 entries, farthest first. Entry i covers the scaled 1/w
   * from 2^(i/16) * (16 + i%16) / 16 to the next entry's start; its high
   * byte is the fog there, its low byte the fog at the segment's end. */
  std::array<uint16_t, 128> table{};
  /* FOG_DENSITY: the 1/w scale, bits 15-8 a mantissa over 128, bits 7-0 a
   * signed power of two. KOS's pvr_init sets 0xff07 (255). */
  uint32_t density{0xff07u};
  uint32_t table_color{0x007f7f7fu};  /* FOG_COL_RAM, xRGB */
  uint32_t vertex_color{0x007f7f7fu}; /* FOG_COL_VERT, xRGB */
};

const FogState &fog();
/* FOG_DENSITY as a float. */
float fog_scale(uint32_t density);
/* The table's fog (0 none, 1 full) for a pixel's 1/w, as the PVR looks it
 * up. The backends' shaders do the same. */
float fog_table_value(const FogState &state, float inverse_w);

struct DecodedMip {
  uint32_t width;
  uint32_t height;
  std::vector<uint8_t> pixels;
};

struct DecodedTexture {
  bool indexed;
  bool bump;
  uint32_t palette_base;
  std::vector<DecodedMip> mips;
};

const std::vector<QueuedPrimitive> &primitives();
void scene_begin();
void list_begin(pvr_list_t list);
void *dr_target();
void dr_commit(void *ptr);
void *texture_alloc(size_t size);
void texture_free(pvr_ptr_t ptr);
void texture_load(const void *src, pvr_ptr_t dst, size_t count);
void texture_load_ex(const void *src, pvr_ptr_t dst, uint32_t width,
                     uint32_t height, uint32_t flags);
void palette_format(pvr_palfmt_t format);
void palette_entry(uint32_t index, uint32_t value);
uint64_t palette_revision();
uint64_t palette_revision(uint32_t texture_format);
uint64_t texture_revision(pvr_ptr_t ptr);
std::array<uint32_t, 1024> palette_rgba();
bool decode_texture(const QueuedPrimitive &primitive, DecodedTexture &decoded);

}  // namespace enj_host_pvr

#endif
