/* The host's PVR fog: what a compiled header carries, the registers KOS's
 * pvr_fog_* functions leave, and the table look-up the shaders repeat. */

#include "../backends/host-common/host_pvr.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace {

void queue_triangle(int fog_type, int width, int height) {
  pvr_poly_cxt_t context{};
  pvr_poly_cxt_col(&context, PVR_LIST_OP_POLY);
  context.txr.width = width;
  context.txr.height = height;
  if (fog_type >= 0) {
    context.gen.fog_type = fog_type;
  }
  auto *header = static_cast<pvr_poly_hdr_t *>(enj_host_pvr::dr_target());
  pvr_poly_compile(header, &context);
  enj_host_pvr::dr_commit(header);
  for (int i = 0; i < 3; i++) {
    auto *vertex = static_cast<pvr_vertex_t *>(enj_host_pvr::dr_target());
    *vertex = {i == 2 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX,
               10.0f * static_cast<float>(i), 20.0f * static_cast<float>(i & 1),
               0.5f, 0.0f, 0.0f, 0xffffffffu, 0u};
    enj_host_pvr::dr_commit(vertex);
  }
}

bool near(float a, float b) { return std::fabs(a - b) < 1.0f / 512.0f; }

/* The scaled 1/w where table entry i starts. */
float entry_start(uint32_t i) {
  return std::exp2(static_cast<float>(i >> 4u)) *
         static_cast<float>(16u + (i & 15u)) / 16.0f;
}

}  // namespace

int main() {
  /* The header carries gen.fog_type; KOS's default is none, and the
   * texture's size survives beside it. */
  enj_host_pvr::scene_begin();
  enj_host_pvr::list_begin(PVR_LIST_OP_POLY);
  queue_triangle(-1, 8, 8);
  queue_triangle(PVR_FOG_TABLE, 1024, 1024);
  queue_triangle(PVR_FOG_VERTEX, 512, 64);
  queue_triangle(PVR_FOG_DISABLE, 8, 8);
  queue_triangle(PVR_FOG_TABLE2, 16, 1024);
  const auto &submitted = enj_host_pvr::primitives();
  assert(submitted.size() == 5u);
  assert(submitted[0].fog_type == PVR_FOG_DISABLE);
  assert(submitted[1].fog_type == PVR_FOG_TABLE);
  assert(submitted[1].texture_width == 1024u &&
         submitted[1].texture_height == 1024u);
  assert(submitted[2].fog_type == PVR_FOG_VERTEX);
  assert(submitted[2].texture_width == 512u &&
         submitted[2].texture_height == 64u);
  assert(submitted[3].fog_type == PVR_FOG_DISABLE);
  assert(submitted[4].fog_type == PVR_FOG_TABLE2);
  assert(submitted[4].texture_height == 1024u);

  /* FOG_DENSITY as KOS writes it: pvr_init's 0xff07 is 255, and a far
   * depth keeps its top seven mantissa bits. */
  const enj_host_pvr::FogState &fog = enj_host_pvr::fog();
  assert(fog.density == 0xff07u);
  assert(enj_host_pvr::fog_scale(0xff07u) == 255.0f);
  pvr_fog_far_depth(259.999999f);
  assert(fog.density == 0x8208u);
  assert(enj_host_pvr::fog_scale(fog.density) == 260.0f);
  pvr_fog_far_depth(1.0f);
  assert(enj_host_pvr::fog_scale(fog.density) == 1.0f);

  /* A custom table: each entry's high byte is its start, its low byte the
   * next entry's, and the look-up runs between them. */
  pvr_fog_table_color(1.0f, 0.25f, 0.5f, 0.75f);
  assert(fog.table_color == 0xff3f7fbfu);
  float ramp[129];
  for (uint32_t i = 0u; i < 129u; i++) {
    ramp[i] = static_cast<float>(i) / 128.0f;
  }
  pvr_fog_table_custom(ramp);
  for (uint32_t i = 0u; i < 128u; i++) {
    assert((fog.table[i] >> 8u) == static_cast<uint32_t>(ramp[i] * 255.0f));
    assert((fog.table[i] & 0xffu) ==
           static_cast<uint32_t>(ramp[i + 1u] * 255.0f));
  }
  for (uint32_t i = 0u; i < 127u; i++) {
    const float at_start = enj_host_pvr::fog_table_value(fog, entry_start(i));
    assert(near(at_start, static_cast<float>(fog.table[i] >> 8u) / 255.0f));
    const float middle = 0.5f * (entry_start(i) + entry_start(i + 1u));
    const float halfway = enj_host_pvr::fog_table_value(fog, middle);
    assert(near(halfway, 0.5f * (static_cast<float>(fog.table[i] >> 8u) +
                                 static_cast<float>(fog.table[i] & 0xffu)) /
                             255.0f));
  }
  /* Past either end the look-up clamps to the first or last entry. */
  assert(enj_host_pvr::fog_table_value(fog, 0.0f) == 0.0f);
  assert(near(enj_host_pvr::fog_table_value(fog, 1000.0f),
              static_cast<float>(fog.table[127] & 0xffu) / 255.0f));

  /* Linear fog, KOS's way: the fog is close to distance / end all the way
   * from the eye, and full past the end. KOS cuts the table at start / end
   * of its entries, but the entries are spaced by the log of 1/w, so the
   * cut lands very near the eye and the start barely shows. */
  pvr_fog_table_linear(100.0f, 400.0f);
  assert(enj_host_pvr::fog_scale(fog.density) == 400.0f);
  assert((fog.table[0] >> 8u) == 255u);
  assert(enj_host_pvr::fog_table_value(fog, 1.0f / 5.0f) == 0.0f);
  for (float distance = 10.0f; distance < 2000.0f; distance *= 1.1f) {
    const float value = enj_host_pvr::fog_table_value(fog, 1.0f / distance);
    if (distance <= 400.0f) {
      assert(std::fabs(value - distance / 400.0f) < 0.02f);
    } else {
      assert(value == 1.0f);
    }
  }
  float previous = 0.0f;
  for (float distance = 10.0f; distance < 2000.0f; distance *= 1.05f) {
    const float value = enj_host_pvr::fog_table_value(fog, 1.0f / distance);
    assert(value + 1.0f / 255.0f >= previous);
    previous = value;
  }

  /* Exponential fog grows with distance and with density. */
  pvr_fog_table_exp(0.01f);
  const float thin = enj_host_pvr::fog_table_value(fog, 1.0f / 50.0f);
  pvr_fog_table_exp(0.05f);
  const float thick = enj_host_pvr::fog_table_value(fog, 1.0f / 50.0f);
  assert(thin > 0.0f && thick > thin);

  std::puts("fog_test: ok");
  return 0;
}
