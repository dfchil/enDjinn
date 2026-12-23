/* The PVR's fog registers on the host, filled as KOS's pvr_fog.c fills them
 * (pvr_fog.c is (C)2002 Paul Boese, after Simon Fenney's description of the
 * table), and the table look-up that the backends' shaders repeat per pixel. */

#include "host_pvr.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace enj_host_pvr {
namespace {

FogState g_fog;
float g_fog_alpha = 0.0f;

/* KOS's inverse_w_depth table: the fog table's entry depths over the
 * linear range, 16 / (17 + i % 16) / 2^(i / 16). */
float inverse_w_depth(uint32_t i) {
  return 16.0f / static_cast<float>(17u + (i & 15u)) /
         static_cast<float>(1u << (i >> 4u));
}

/* KOS's neg_exp: exp(-|x|) from a 256-entry table over 0..10, linearly
 * interpolated, and 0.0006595 past its end. */
float neg_exp(float arg) {
  constexpr float increment = 10.0f / 256.0f;
  const float f = std::fabs(arg) * (1.0f / increment);
  const int k = static_cast<int>(f);
  if (k > 256 - 2) {
    return 0.0006595f;
  }
  const float a = std::exp(-static_cast<float>(k) * increment);
  const float b = std::exp(-static_cast<float>(k + 1) * increment);
  return a + (f - static_cast<float>(k)) * (b - a);
}

/* KOS's float16: sign, a 7-bit mantissa and the unbiased exponent. With a
 * negative value the sign bit becomes the mantissa's leading one. */
uint32_t float16(float f) {
  uint32_t bits;
  std::memcpy(&bits, &f, sizeof(bits));
  const uint32_t sign = (bits >> 16u) & 0x8000u;
  const uint32_t exponent = (((bits >> 23u) & 0xffu) - 127u) & 0xffu;
  const uint32_t mantissa = (bits >> 8u) & 0x7f00u;
  return sign | mantissa | exponent;
}

uint32_t pack_color(float a, float r, float g, float b) {
  return (static_cast<uint32_t>(a * 255.0f) << 24u) |
         (static_cast<uint32_t>(r * 255.0f) << 16u) |
         (static_cast<uint32_t>(g * 255.0f) << 8u) |
         static_cast<uint32_t>(b * 255.0f);
}

uint32_t fog_byte(float value) {
  return static_cast<uint32_t>(g_fog_alpha * 255.0f * value) & 0xffu;
}

}  // namespace

const FogState &fog() { return g_fog; }

float fog_scale(uint32_t density) {
  const float mantissa = static_cast<float>((density >> 8u) & 0xffu) / 128.0f;
  const int exponent = static_cast<int8_t>(density & 0xffu);
  return std::ldexp(mantissa, exponent);
}

float fog_table_value(const FogState &state, float inverse_w) {
  const float z =
      std::clamp(inverse_w * fog_scale(state.density), 1.0f, 255.9999f);
  const float exponent = std::floor(std::log2(z));
  const float m = z * 16.0f / std::exp2(exponent) - 16.0f;
  const uint32_t index =
      std::min(127u, static_cast<uint32_t>(exponent) * 16u +
                         static_cast<uint32_t>(std::floor(m)));
  const float fraction = m - std::floor(m);
  const float near_end = static_cast<float>(state.table[index] & 0xffu);
  const float far_end = static_cast<float>(state.table[index] >> 8u);
  return (far_end + (near_end - far_end) * fraction) / 255.0f;
}

}  // namespace enj_host_pvr

using enj_host_pvr::g_fog;
using enj_host_pvr::g_fog_alpha;

extern "C" {

void pvr_fog_table_color(float a, float r, float g, float b) {
  g_fog.table_color = enj_host_pvr::pack_color(a, r, g, b);
  g_fog_alpha = a;
}

void pvr_fog_vertex_color(float r, float g, float b) {
  g_fog.vertex_color = enj_host_pvr::pack_color(0.0f, r, g, b);
}

void pvr_fog_far_depth(float d) {
  g_fog.density = enj_host_pvr::float16(-std::fabs(d));
}

void pvr_fog_table_exp2(float density) {
  const float d2 = density * density;
  float z = 259.999999f;
  pvr_fog_far_depth(z);
  uint32_t high = enj_host_pvr::fog_byte(
      1.0f - enj_host_pvr::neg_exp(-(z * z * d2)));
  for (uint32_t i = 0u; i < 128u; i++) {
    z = enj_host_pvr::inverse_w_depth(i) * 259.999999f;
    const uint32_t low = enj_host_pvr::fog_byte(
        1.0f - enj_host_pvr::neg_exp(-(z * z * d2)));
    g_fog.table[i] = static_cast<uint16_t>((high << 8u) | low);
    high = low;
  }
}

void pvr_fog_table_exp(float density) {
  float z = 259.999999f;
  pvr_fog_far_depth(z);
  uint32_t high =
      enj_host_pvr::fog_byte(1.0f - enj_host_pvr::neg_exp(-(z * density)));
  for (uint32_t i = 0u; i < 128u; i++) {
    z = enj_host_pvr::inverse_w_depth(i) * 259.999999f;
    const uint32_t low =
        enj_host_pvr::fog_byte(1.0f - enj_host_pvr::neg_exp(-(z * density)));
    g_fog.table[i] = static_cast<uint16_t>((high << 8u) | low);
    high = low;
  }
}

/* As KOS: entries nearer than start / end of the way hold no fog, and the
 * rest step through inverse_w_depth for a perspective-correct ramp. */
void pvr_fog_table_linear(float start, float end) {
  start = std::fabs(start);
  end = std::fabs(end);
  if (start >= end) {
    return;
  }
  const uint32_t table_start = static_cast<uint32_t>((start / end) * 128.0f);
  const uint32_t non_zero_entries = 128u - table_start;
  const uint32_t step_size = 128u / non_zero_entries;
  pvr_fog_far_depth(end);
  uint32_t high = static_cast<uint32_t>(255.0f * g_fog_alpha);
  for (uint32_t entry = 0u, i = 0u; entry < 128u; entry++, i += step_size) {
    const uint32_t low = 127u - entry >= table_start
        ? static_cast<uint32_t>(enj_host_pvr::inverse_w_depth(i) * 255.0f *
                                g_fog_alpha)
        : 0u;
    g_fog.table[entry] = static_cast<uint16_t>(((high << 8u) & 0xff00u) | low);
    high = low;
  }
}

/* 129 values, farthest first, clamped to 0..1. As in KOS, the caller sets
 * the far depth. */
void pvr_fog_table_custom(float *table) {
  const auto value = [](float v) {
    return enj_host_pvr::fog_byte(std::clamp(v, 0.0f, 1.0f));
  };
  uint32_t high = value(table[0]);
  for (uint32_t i = 0u; i < 128u; i++) {
    const uint32_t low = value(table[i + 1u]);
    g_fog.table[i] = static_cast<uint16_t>((high << 8u) | low);
    high = low;
  }
}

}  // extern "C"
