#ifndef PC_ENDJINN_FRAME_H
#define PC_ENDJINN_FRAME_H

#include "../host-common/host_translucent_sort.h"

#include <kos.h>

#include <cstdint>
#include <vector>

namespace pc_endjinn {

struct PcVertex {
    /* NDC x and y, depth, and the vertex's 1/w as submitted (the PVR's z): the
     * vertex shader turns 1/w back into clip-space w, so UVs and colours are
     * interpolated with perspective, as the PVR does. */
    float position[4];
    float color[4];
    float offset[4]; /* PVR offset colour: rgb added when the batch has
                      * texture_offset_bit, alpha the vertex fog */
    float uv[2];
};

struct alignas(16) GpuModifierTriangle {
    float a[4];
    float b[4];
    float c[4];
    uint32_t state[4];
};

static_assert(sizeof(GpuModifierTriangle) == 64u);

struct DrawBatch {
    pvr_list_t list;
    uint32_t first_vertex;
    uint32_t vertex_count;
    bool depth_test;
    bool depth_write;
    pvr_depthcmp_mode_t depth_cmp;
    bool textured;
    pvr_ptr_t texture;
    uint32_t texture_format;
    uint32_t texture_width;
    uint32_t texture_height;
    pvr_filter_mode_t texture_filter;
    uint32_t texture_mode;  // enj_host_pvr::QueuedPrimitive::texture_mode
    uint32_t palette_base;
    bool modifier_receiver;
    bool modifier;
    bool modifier_volume;
    bool modifier_volume_last;
    uint32_t modifier_mode;
    bool alpha_cutout;
    uint32_t blend_src;  // PVR_BLEND_*; applied to PVR_LIST_TR_POLY only
    uint32_t blend_dst;
    uint32_t acc2;       // enj_host_pvr::acc2_*; PVR_LIST_TR_POLY only
    uint32_t fog_type;   // PVR_FOG_*
};

struct FrameDrawData {
    std::vector<PcVertex> vertices;
    std::vector<DrawBatch> batches;
    std::vector<GpuModifierTriangle> translucent_modifiers;
    enj_host_translucent_sort::Diagnostics translucent_sort;
};

FrameDrawData build_frame_draw_data(const vid_mode_t &video_mode,
                                    bool fsaa_enabled,
                                    bool translucent_autosort);

}  // namespace pc_endjinn

#endif
