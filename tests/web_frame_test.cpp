#include "../backends/host-common/host_pvr.h"
#include "../backends/web-endjinn/web_endjinn_frame.h"

#include <cassert>

namespace {

using enj_host_pvr::BlendFactor;
using enj_host_pvr::blend_factor;

/* 2 and 3 are the other side's colour. */
static_assert(blend_factor(PVR_BLEND_DESTCOLOR, true) == BlendFactor::dst_color);
static_assert(blend_factor(PVR_BLEND_DESTCOLOR, false) == BlendFactor::src_color);
static_assert(blend_factor(PVR_BLEND_INVDESTCOLOR, true) ==
              BlendFactor::one_minus_dst_color);
static_assert(blend_factor(PVR_BLEND_INVDESTCOLOR, false) ==
              BlendFactor::one_minus_src_color);
static_assert(blend_factor(PVR_BLEND_ONE, false) == BlendFactor::one);
static_assert(blend_factor(PVR_BLEND_INVDESTALPHA, true) ==
              BlendFactor::one_minus_dst_alpha);

void submit_vertices(float x, const uint32_t (&argb)[3] = {0xffffffffu,
                                                          0xffffffffu,
                                                          0xffffffffu},
                     float z = 0.5f) {
  for (int i = 0; i < 3; i++) {
    auto *vertex = static_cast<pvr_vertex_t *>(enj_host_pvr::dr_target());
    *vertex = {i == 2 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX,
               x + static_cast<float>(i * 8),
               10.0f + static_cast<float>((i & 1) * 8),
               z, 0.0f, 0.0f, argb[i], 0u};
    enj_host_pvr::dr_commit(vertex);
  }
}

void submit_header(pvr_list_t list, bool alpha_cutout, int blend_src,
                   int blend_dst, bool strip_blend_bit = false) {
  pvr_poly_cxt_t context{};
  pvr_poly_cxt_col(&context, list);
  context.gen.culling = PVR_CULLING_NONE;
  context.gen.alpha = alpha_cutout ? 1u : 0u;
  if (blend_src >= 0) {
    context.blend.src = blend_src;
    context.blend.dst = blend_dst;
  }
  auto *header = static_cast<pvr_poly_hdr_t *>(enj_host_pvr::dr_target());
  pvr_poly_compile(header, &context);
  if (strip_blend_bit) {
    /* A header compiled before the blend bits were carried. */
    header->mode1 &= ~PC_ENDJINN_PVR_HEADER_BLEND_MASK;
  }
  enj_host_pvr::dr_commit(header);
}

void submit_triangle(bool alpha_cutout, float x) {
  submit_header(PVR_LIST_OP_POLY, alpha_cutout, -1, -1);
  submit_vertices(x);
}

void submit_translucent(int blend_src, int blend_dst, float x,
                        bool strip_blend_bit = false) {
  submit_header(PVR_LIST_TR_POLY, false, blend_src, blend_dst,
                strip_blend_bit);
  submit_vertices(x);
}

}  // namespace

int main() {
  enj_host_pvr::scene_begin();
  enj_host_pvr::list_begin(PVR_LIST_OP_POLY);
  submit_triangle(false, 10.0f);
  submit_triangle(true, 40.0f);

  const auto &frame = web_endjinn::build_frame({640, 480}, false, true);
  assert(frame.batches.size() == 2u);
  assert(!frame.batches[0].alpha_cutout);
  assert(frame.batches[1].alpha_cutout);
  assert(frame.batches[0].vertex_count == 3u);
  assert(frame.batches[1].vertex_count == 3u);
  /* KOS's defaults: the opaque lists replace, the others blend by alpha. */
  assert(frame.batches[0].blend_src == PVR_BLEND_ONE);
  assert(frame.batches[0].blend_dst == PVR_BLEND_ZERO);

  /* Translucent batches split where the blend factors change; a header with
   * no blend bits gets the translucent default. */
  enj_host_pvr::scene_begin();
  enj_host_pvr::list_begin(PVR_LIST_TR_POLY);
  submit_translucent(-1, -1, 10.0f);
  submit_translucent(PVR_BLEND_ONE, PVR_BLEND_ONE, 40.0f);
  submit_translucent(PVR_BLEND_ONE, PVR_BLEND_ONE, 70.0f);
  submit_translucent(PVR_BLEND_DESTCOLOR, PVR_BLEND_ZERO, 100.0f);
  submit_translucent(PVR_BLEND_ONE, PVR_BLEND_ONE, 130.0f, true);

  const auto &blended = web_endjinn::build_frame({640, 480}, false, false);
  assert(blended.batches.size() == 4u);
  assert(blended.batches[0].blend_src == PVR_BLEND_SRCALPHA);
  assert(blended.batches[0].blend_dst == PVR_BLEND_INVSRCALPHA);
  assert(blended.batches[1].blend_src == PVR_BLEND_ONE);
  assert(blended.batches[1].blend_dst == PVR_BLEND_ONE);
  assert(blended.batches[1].vertex_count == 6u);
  assert(blended.batches[2].blend_src == PVR_BLEND_DESTCOLOR);
  assert(blended.batches[2].blend_dst == PVR_BLEND_ZERO);
  assert(blended.batches[3].blend_src == PVR_BLEND_SRCALPHA);
  assert(blended.batches[3].blend_dst == PVR_BLEND_INVSRCALPHA);

  /* A vertex of transparent black (0) keeps its colour, as on the PVR,
   * rather than taking the header's white. */
  enj_host_pvr::scene_begin();
  enj_host_pvr::list_begin(PVR_LIST_TR_POLY);
  submit_header(PVR_LIST_TR_POLY, false, -1, -1);
  submit_vertices(10.0f, {0u, 0x80ff0000u, 0u});
  const auto &primitive = enj_host_pvr::primitives().back();
  assert(primitive.color[0] == 0u);
  assert(primitive.color[1] == 0x80ff0000u);
  assert(primitive.color[2] == 0u);

  /* The PVR's 1/w has no upper bound: faces nearer than 0.25 (1/w 5 and 10)
   * keep their order in depth rather than both saturating at 1.0, where the
   * face sent first would win the GREATER test. 1/w past 16 still clamps. */
  enj_host_pvr::scene_begin();
  enj_host_pvr::list_begin(PVR_LIST_OP_POLY);
  submit_header(PVR_LIST_OP_POLY, false, -1, -1);
  submit_vertices(10.0f, {0xffffffffu, 0xffffffffu, 0xffffffffu}, 5.0f);
  submit_header(PVR_LIST_OP_POLY, false, -1, -1);
  submit_vertices(40.0f, {0xffffffffu, 0xffffffffu, 0xffffffffu}, 10.0f);
  submit_header(PVR_LIST_OP_POLY, false, -1, -1);
  submit_vertices(70.0f, {0xffffffffu, 0xffffffffu, 0xffffffffu}, 32.0f);
  const auto &near = web_endjinn::build_frame({640, 480}, false, false);
  assert(near.vertices.size() == 9u);
  const float depth5 = near.vertices[0].position[2];
  const float depth10 = near.vertices[3].position[2];
  assert(depth5 < depth10 && depth10 < 1.0f);
  assert(near.vertices[3].position[3] == 10.0f);
  assert(near.vertices[6].position[2] == 1.0f);
  return 0;
}
