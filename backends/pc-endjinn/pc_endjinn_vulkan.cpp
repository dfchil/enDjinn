#include <kos.h>

#include "../host-common/host_limits.h"
#include "../host-common/host_pvr.h"
#include "pc_endjinn_frame.h"
#include <pc_endjinn/timing.h>

#include <SDL.h>
#include <SDL_vulkan.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>
#include <vector>

extern "C" void enj_host_input_request_quit(void);
extern "C" void enj_host_input_shutdown(void);

namespace {

vid_mode_t g_vid_mode{640, 480};
float g_bg_color[3] = {0.0f, 0.0f, 0.0f};
SDL_Window *g_window = nullptr;
VkInstance g_instance = VK_NULL_HANDLE;
VkSurfaceKHR g_surface = VK_NULL_HANDLE;
VkPhysicalDevice g_physical_device = VK_NULL_HANDLE;
VkDevice g_device = VK_NULL_HANDLE;
VkQueue g_graphics_queue = VK_NULL_HANDLE;
uint32_t g_graphics_queue_family = 0u;
VkSwapchainKHR g_swapchain = VK_NULL_HANDLE;
VkFormat g_swapchain_format = VK_FORMAT_B8G8R8A8_UNORM;
VkExtent2D g_extent{1280u, 960u};
VkRect2D g_content_rect{{0, 0}, {1280u, 960u}};
std::vector<VkImage> g_swapchain_images;
std::vector<VkImageView> g_swapchain_views;
/* The replay-raster gate may run from a macOS GUI launcher whose drawable is
 * not presentable to the process.  This explicit opt-in target preserves the
 * Vulkan/PVR render path but never calls acquire/present. */
bool g_offscreen_capture = false;
bool g_offscreen_color_initialized = false;
VkImage g_offscreen_color_image = VK_NULL_HANDLE;
VkDeviceMemory g_offscreen_color_memory = VK_NULL_HANDLE;
VkImageView g_offscreen_color_view = VK_NULL_HANDLE;
VkImage g_depth_image = VK_NULL_HANDLE;
VkDeviceMemory g_depth_memory = VK_NULL_HANDLE;
VkImageView g_depth_view = VK_NULL_HANDLE;
VkFormat g_depth_format = VK_FORMAT_UNDEFINED;
VkRenderPass g_render_pass = VK_NULL_HANDLE;
/* The PVR's secondary accumulation buffer: a second colour attachment the
 * translucent faces with blend.dst_enable blend into, read back as an input
 * attachment by those with blend.src_enable. Cleared to zero each frame (the
 * console's starts each tile with the last tile's picture, which a program
 * clears before it uses it). */
VkImage g_acc2_image = VK_NULL_HANDLE;
VkDeviceMemory g_acc2_memory = VK_NULL_HANDLE;
VkImageView g_acc2_view = VK_NULL_HANDLE;
VkDescriptorSetLayout g_acc2_set_layout = VK_NULL_HANDLE;
VkDescriptorPool g_acc2_pool = VK_NULL_HANDLE;
VkDescriptorSet g_acc2_set = VK_NULL_HANDLE;
std::vector<VkFramebuffer> g_framebuffers;
VkPipelineLayout g_pipeline_layout = VK_NULL_HANDLE;
VkPipeline g_opaque_pipeline = VK_NULL_HANDLE;
VkPipeline g_opaque_no_depth_write_pipeline = VK_NULL_HANDLE;
VkPipeline g_opaque_no_depth_test_pipeline = VK_NULL_HANDLE;
/* PVR_DEPTHCMP_ALWAYS in the punch-through and translucent lists: their own
 * alpha cutout and blending, over whatever is there. */
VkPipeline g_punch_through_no_depth_test_pipeline = VK_NULL_HANDLE;
VkPipeline g_translucent_no_depth_test_pipeline = VK_NULL_HANDLE;
VkPipeline g_punch_through_pipeline = VK_NULL_HANDLE;
VkPipeline g_punch_through_no_depth_write_pipeline = VK_NULL_HANDLE;
VkPipeline g_translucent_pipeline = VK_NULL_HANDLE;
/* The same with VK_COMPARE_OP_GREATER_OR_EQUAL, for PVR_DEPTHCMP_GEQUAL.
 * The others compare GREATER, KOS's default; ALWAYS has its own above. */
VkPipeline g_opaque_gequal_pipeline = VK_NULL_HANDLE;
VkPipeline g_opaque_no_depth_write_gequal_pipeline = VK_NULL_HANDLE;
VkPipeline g_punch_through_gequal_pipeline = VK_NULL_HANDLE;
VkPipeline g_punch_through_no_depth_write_gequal_pipeline = VK_NULL_HANDLE;
VkPipeline g_translucent_gequal_pipeline = VK_NULL_HANDLE;
/* Translucent faces that write depth: the PVR's presorted list (autosort
 * off) tests and writes depth as each header says. */
VkPipeline g_translucent_depth_write_pipeline = VK_NULL_HANDLE;
VkPipeline g_translucent_depth_write_gequal_pipeline = VK_NULL_HANDLE;
VkPipeline g_modifier_translucent_depth_pipeline = VK_NULL_HANDLE;
VkPipeline g_modifier_xor_pipeline = VK_NULL_HANDLE;
VkPipeline g_modifier_or_pipeline = VK_NULL_HANDLE;
VkPipeline g_modifier_include_pipeline = VK_NULL_HANDLE;
VkPipeline g_modifier_exclude_pipeline = VK_NULL_HANDLE;
VkPipeline g_modifier_clear_current_pipeline = VK_NULL_HANDLE;
VkPipeline g_modifier_opaque_receiver_pipeline = VK_NULL_HANDLE;
VkPipeline g_modifier_legacy_include_pipeline = VK_NULL_HANDLE;
VkPipeline g_modifier_legacy_exclude_pipeline = VK_NULL_HANDLE;
VkPipeline g_modifier_translucent_receiver_pipeline = VK_NULL_HANDLE;
/* The translucent list's pipelines differ in depth state, fragment shader and
 * blend factors. The recipe is the create-info they share, copied when the
 * fixed pipelines are made; translucent_pipeline() builds a pipeline for any
 * other blend pair from it the first time a batch asks for one. */
enum class TranslucentVariant : uint32_t {
    test,           // GREATER, no depth write
    test_gequal,    // GEQUAL, no depth write
    write,          // GREATER, depth write (autosort off)
    write_gequal,   // GEQUAL, depth write (autosort off)
    no_test,        // PVR_DEPTHCMP_ALWAYS or depth test off
    modifier_depth, // translucent modifier receivers
};
struct TranslucentRecipe {
    VkPipelineShaderStageCreateInfo stages[2];
    VkVertexInputBindingDescription binding;
    VkVertexInputAttributeDescription attrs[4];
    VkPipelineVertexInputStateCreateInfo vertex_input;
    VkPipelineInputAssemblyStateCreateInfo assembly;
    VkViewport viewport;
    VkRect2D scissor;
    VkPipelineViewportStateCreateInfo viewport_state;
    VkPipelineRasterizationStateCreateInfo raster;
    VkPipelineMultisampleStateCreateInfo ms;
    VkPipelineDepthStencilStateCreateInfo depth_state;
    VkPipelineColorBlendAttachmentState blend_att[2]; // the frame, acc2
    VkPipelineColorBlendStateCreateInfo blend;
    VkGraphicsPipelineCreateInfo pipe;
};
TranslucentRecipe g_translucent_recipe{};
VkShaderModule g_vert_module = VK_NULL_HANDLE;
VkShaderModule g_frag_module = VK_NULL_HANDLE;
VkShaderModule g_modifier_frag_module = VK_NULL_HANDLE;
/* Keyed by variant << 8 | acc2 << 6 | PVR src << 3 | PVR dst; never holds
 * the default pair without acc2, whose pipelines are the fixed ones above. */
std::map<uint32_t, VkPipeline> g_translucent_blend_pipelines;
VkDescriptorSetLayout g_texture_set_layout = VK_NULL_HANDLE;
VkDescriptorPool g_descriptor_pool = VK_NULL_HANDLE;
/* The pool had no set left for a texture: the cache starts again before the
 * next frame records (reset_texture_cache). */
bool g_texture_descriptors_full = false;
VkCommandPool g_command_pool = VK_NULL_HANDLE;
std::vector<VkCommandBuffer> g_command_buffers;
VkSemaphore g_image_available = VK_NULL_HANDLE;
VkSemaphore g_render_finished = VK_NULL_HANDLE;
VkFence g_in_flight = VK_NULL_HANDLE;
VkBuffer g_vertex_buffer = VK_NULL_HANDLE;
VkDeviceMemory g_vertex_memory = VK_NULL_HANDLE;
size_t g_vertex_capacity = 0u;
VkBuffer g_translucent_modifier_buffer = VK_NULL_HANDLE;
VkDeviceMemory g_translucent_modifier_memory = VK_NULL_HANDLE;
VkBuffer g_fog_buffer = VK_NULL_HANDLE;
VkDeviceMemory g_fog_memory = VK_NULL_HANDLE;
uint64_t g_presented_frames = 0u;
bool g_translucent_autosort = true;
bool g_fsaa_enabled = false;
bool g_fullscreen_toggle_requested = false;
int g_last_window_width = 1280;
int g_last_window_height = 960;
bool g_swapchain_readback_supported = false;
bool g_screenshot_environment_checked = false;
bool g_screenshot_pending = false;
std::string g_screenshot_path;
uint64_t g_screenshot_frame = 0u;

struct TexturePush {
    uint32_t indexed;
    uint32_t palette_base;
    uint32_t filter_mode;
    uint32_t texture_mode;  // DrawBatch::texture_mode (MODULATEALPHA when untextured)
    uint32_t modifier_count;
    uint32_t modifier_area;
    uint32_t acc2_source; // 1: the blend's source is the acc2 buffer
    uint32_t fog_type;  // DrawBatch::fog_type, PVR_FOG_*
};

/* The PVR's fog registers for the shaders (std140, binding 4). */
struct GpuFog {
    uint32_t table[128];
    float table_color[4];
    float vertex_color[4];
    float scale;
    float reserved[3];
};

using pc_endjinn::DrawBatch;
using pc_endjinn::FrameDrawData;
using pc_endjinn::GpuModifierTriangle;
using pc_endjinn::PcVertex;
using enj_host_pvr::QueuedPrimitive;

struct GpuImage {
    VkImage image{VK_NULL_HANDLE};
    VkDeviceMemory memory{VK_NULL_HANDLE};
    VkImageView view{VK_NULL_HANDLE};
    VkSampler sampler{VK_NULL_HANDLE};
    uint32_t width{};
    uint32_t height{};
    uint32_t mip_count{};
    VkFormat format{VK_FORMAT_UNDEFINED};
};

struct GpuTexture {
    pvr_ptr_t source{};
    uint32_t source_format{};
    uint32_t width{};
    uint32_t height{};
    pvr_filter_mode_t filter{PVR_FILTER_NEAREST};
    uint32_t wrap{};  // the clamp and flip bits of DrawBatch::texture_mode its sampler has
    uint64_t revision{};
    bool indexed{};
    uint32_t palette_base{};
    GpuImage image;
    VkDescriptorSet descriptor{VK_NULL_HANDLE};
};

GpuImage g_white_texture;
GpuImage g_default_index_texture;
GpuImage g_palette_texture;
std::vector<GpuTexture> g_texture_cache;
VkDescriptorSet g_default_texture_descriptor = VK_NULL_HANDLE;
uint64_t g_uploaded_palette_revision = 0u;
enj_pc_frame_timing g_frame_timing{};
enj_pc_frame_timing g_frame_timing_pending{};

uint64_t timing_now_ns()
{
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
}

bool create_draw_resources();

bool offscreen_capture_requested()
{
    const char *const value = std::getenv("ENJ_OFFSCREEN_CAPTURE");
    return value != nullptr && std::strcmp(value, "1") == 0;
}

bool native_composition_raster_requested()
{
    const char *const value = std::getenv("ENJ_NATIVE_COMPOSITION_RASTER");
    return value != nullptr && std::strcmp(value, "1") == 0;
}

int SDLCALL pc_endjinn_event_watch(void *, SDL_Event *event)
{
    if (event != nullptr &&
        (event->type == SDL_QUIT ||
         (event->type == SDL_KEYDOWN && event->key.keysym.sym == SDLK_ESCAPE))) {
        enj_host_input_request_quit();
    }
    if (event != nullptr && event->type == SDL_KEYDOWN && event->key.repeat == 0) {
        const bool alt_enter = event->key.keysym.sym == SDLK_RETURN &&
            (event->key.keysym.mod & KMOD_ALT) != 0;
        if (event->key.keysym.sym == SDLK_F11 || alt_enter) {
            g_fullscreen_toggle_requested = true;
        }
    }
    return 1;
}

void update_content_rect()
{
    if (g_offscreen_capture && native_composition_raster_requested()) {
        g_content_rect = {{0, 0}, g_extent};
        return;
    }
    const uint64_t width = g_extent.width;
    const uint64_t height = g_extent.height;
    uint32_t content_width = g_extent.width;
    uint32_t content_height = g_extent.height;
#if defined(ENJ_INTEGER_PRESENT_WIDTH) != defined(ENJ_INTEGER_PRESENT_HEIGHT)
#error "define both ENJ_INTEGER_PRESENT_WIDTH and ENJ_INTEGER_PRESENT_HEIGHT"
#elif defined(ENJ_INTEGER_PRESENT_WIDTH)
    static_assert(ENJ_INTEGER_PRESENT_WIDTH > 0,
                  "integer presentation width must be positive");
    static_assert(ENJ_INTEGER_PRESENT_HEIGHT > 0,
                  "integer presentation height must be positive");
    const uint32_t integer_scale = std::min(
        g_extent.width / static_cast<uint32_t>(ENJ_INTEGER_PRESENT_WIDTH),
        g_extent.height / static_cast<uint32_t>(ENJ_INTEGER_PRESENT_HEIGHT));
    if (integer_scale != 0u) {
        content_width = static_cast<uint32_t>(ENJ_INTEGER_PRESENT_WIDTH) *
            integer_scale;
        content_height = static_cast<uint32_t>(ENJ_INTEGER_PRESENT_HEIGHT) *
            integer_scale;
    } else if (width * ENJ_INTEGER_PRESENT_HEIGHT >
               height * ENJ_INTEGER_PRESENT_WIDTH) {
        content_width = static_cast<uint32_t>(
            height * ENJ_INTEGER_PRESENT_WIDTH / ENJ_INTEGER_PRESENT_HEIGHT);
    } else {
        content_height = static_cast<uint32_t>(
            width * ENJ_INTEGER_PRESENT_HEIGHT / ENJ_INTEGER_PRESENT_WIDTH);
    }
#else
    if (width * 3u > height * 4u) {
        content_width = static_cast<uint32_t>(height * 4u / 3u);
    } else if (width * 3u < height * 4u) {
        content_height = static_cast<uint32_t>(width * 3u / 4u);
    }
#endif
    g_content_rect.offset.x = static_cast<int32_t>((g_extent.width - content_width) / 2u);
    g_content_rect.offset.y = static_cast<int32_t>((g_extent.height - content_height) / 2u);
    g_content_rect.extent = {content_width, content_height};
}

void update_window_mode()
{
    if (g_window == nullptr) {
        return;
    }
    if (g_fullscreen_toggle_requested) {
        const Uint32 flags = SDL_GetWindowFlags(g_window);
        const bool fullscreen = (flags & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0u;
        (void)SDL_SetWindowFullscreen(
            g_window, fullscreen ? 0u : SDL_WINDOW_FULLSCREEN_DESKTOP);
        g_fullscreen_toggle_requested = false;
        return;
    }
    if ((SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0u) {
        return;
    }

    int width = 0;
    int height = 0;
    SDL_GetWindowSize(g_window, &width, &height);
    if (width <= 0 || height <= 0) {
        return;
    }
    if (std::abs(width * 3 - height * 4) > 4) {
        const int width_delta = std::abs(width - g_last_window_width);
        const int height_delta = std::abs(height - g_last_window_height);
        if (width_delta >= height_delta) {
            height = std::max(1, width * 3 / 4);
        } else {
            width = std::max(1, height * 4 / 3);
        }
        SDL_SetWindowSize(g_window, width, height);
    }
    g_last_window_width = width;
    g_last_window_height = height;
}

void set_window_title(const char *title)
{
    if (g_window != nullptr && title != nullptr) {
        SDL_SetWindowTitle(g_window, title);
    }
}

std::vector<char> read_file(const char *path)
{
    std::ifstream file(path, std::ios::ate | std::ios::binary);
    if (!file) {
        return {};
    }
    const std::streamsize size = file.tellg();
    if (size <= 0) {
        return {};
    }
    std::vector<char> bytes(static_cast<size_t>(size));
    file.seekg(0);
    file.read(bytes.data(), size);
    return bytes;
}

std::vector<char> read_shader_file(const char *name)
{
    const char *roots[] = {
        "",
        "build/pc-endjinn/",
    };
    for (const char *root : roots) {
        char path[512];
        std::snprintf(path, sizeof(path), "%s%s", root, name);
        std::vector<char> bytes = read_file(path);
        if (!bytes.empty()) {
            return bytes;
        }
    }
    return {};
}

float clamp01(float value)
{
    return std::min(std::max(value, 0.0f), 1.0f);
}

uint32_t find_memory_type(uint32_t bits, VkMemoryPropertyFlags flags)
{
    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(g_physical_device, &props);
    for (uint32_t i = 0u; i < props.memoryTypeCount; i++) {
        if ((bits & (1u << i)) != 0u &&
            (props.memoryTypes[i].propertyFlags & flags) == flags) {
            return i;
        }
    }
    return 0u;
}

VkShaderModule create_shader_module(const std::vector<char> &bytes)
{
    if (bytes.empty()) {
        return VK_NULL_HANDLE;
    }
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = bytes.size();
    info.pCode = reinterpret_cast<const uint32_t *>(bytes.data());
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(g_device, &info, nullptr, &module) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return module;
}

void destroy_gpu_image(GpuImage &texture)
{
    if (texture.sampler != VK_NULL_HANDLE) {
        vkDestroySampler(g_device, texture.sampler, nullptr);
    }
    if (texture.view != VK_NULL_HANDLE) {
        vkDestroyImageView(g_device, texture.view, nullptr);
    }
    if (texture.image != VK_NULL_HANDLE) {
        vkDestroyImage(g_device, texture.image, nullptr);
    }
    if (texture.memory != VK_NULL_HANDLE) {
        vkFreeMemory(g_device, texture.memory, nullptr);
    }
    texture = {};
}

void destroy_texture_resources()
{
    for (GpuTexture &texture : g_texture_cache) {
        destroy_gpu_image(texture.image);
    }
    g_texture_cache.clear();
    g_default_texture_descriptor = VK_NULL_HANDLE;
    destroy_gpu_image(g_white_texture);
    destroy_gpu_image(g_default_index_texture);
    destroy_gpu_image(g_palette_texture);
    g_uploaded_palette_revision = 0u;
    if (g_descriptor_pool != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(g_device, g_descriptor_pool, nullptr);
        g_descriptor_pool = VK_NULL_HANDLE;
    }
}

bool create_staging_buffer(VkDeviceSize size, VkBuffer &buffer,
                           VkDeviceMemory &memory)
{
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = size;
    info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(g_device, &info, nullptr, &buffer) != VK_SUCCESS) {
        return false;
    }
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(g_device, buffer, &req);
    VkMemoryAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = find_memory_type(
        req.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (vkAllocateMemory(g_device, &alloc, nullptr, &memory) != VK_SUCCESS) {
        vkDestroyBuffer(g_device, buffer, nullptr);
        buffer = VK_NULL_HANDLE;
        return false;
    }
    return vkBindBufferMemory(g_device, buffer, memory, 0u) == VK_SUCCESS;
}

bool create_readback_buffer(VkDeviceSize size, VkBuffer &buffer,
                            VkDeviceMemory &memory)
{
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = size;
    info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(g_device, &info, nullptr, &buffer) != VK_SUCCESS) {
        return false;
    }
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(g_device, buffer, &req);
    VkMemoryAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = find_memory_type(
        req.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (vkAllocateMemory(g_device, &alloc, nullptr, &memory) != VK_SUCCESS ||
        vkBindBufferMemory(g_device, buffer, memory, 0u) != VK_SUCCESS) {
        if (memory != VK_NULL_HANDLE) {
            vkFreeMemory(g_device, memory, nullptr);
            memory = VK_NULL_HANDLE;
        }
        vkDestroyBuffer(g_device, buffer, nullptr);
        buffer = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

/* A host-visible, coherent buffer the CPU rewrites between frames. */
bool create_host_buffer(VkDeviceSize size, VkBufferUsageFlags usage,
                        VkBuffer &buffer, VkDeviceMemory &memory)
{
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = size;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(g_device, &info, nullptr, &buffer) != VK_SUCCESS) {
        return false;
    }
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(g_device, buffer, &req);
    VkMemoryAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = find_memory_type(
        req.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (vkAllocateMemory(g_device, &alloc, nullptr, &memory) != VK_SUCCESS ||
        vkBindBufferMemory(g_device, buffer, memory, 0u) != VK_SUCCESS) {
        if (memory != VK_NULL_HANDLE) {
            vkFreeMemory(g_device, memory, nullptr);
            memory = VK_NULL_HANDLE;
        }
        vkDestroyBuffer(g_device, buffer, nullptr);
        buffer = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

bool create_translucent_modifier_buffer()
{
    return create_host_buffer(
        static_cast<VkDeviceSize>(
            enj_host_limits::translucent_modifier_triangles) *
            sizeof(GpuModifierTriangle),
        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, g_translucent_modifier_buffer,
        g_translucent_modifier_memory);
}

bool create_fog_buffer()
{
    return create_host_buffer(sizeof(GpuFog),
                              VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                              g_fog_buffer, g_fog_memory);
}

void load_screenshot_request_from_environment()
{
    if (g_screenshot_environment_checked) {
        return;
    }
    g_screenshot_environment_checked = true;
    const char *const candidate = std::getenv("ENJ_SCREENSHOT_PATH");
    if (candidate == nullptr || *candidate == '\0') {
        return;
    }
    g_screenshot_path = candidate;
    g_screenshot_pending = true;
    const char *const frame_text = std::getenv("ENJ_SCREENSHOT_FRAME");
    if (frame_text != nullptr && *frame_text != '\0') {
        char *end = nullptr;
        const unsigned long long parsed = std::strtoull(frame_text, &end, 10);
        if (end != frame_text && *end == '\0') {
            g_screenshot_frame = static_cast<uint64_t>(parsed);
        }
    }
}

const char *screenshot_path()
{
    load_screenshot_request_from_environment();
    return g_screenshot_pending && g_presented_frames >= g_screenshot_frame
        ? g_screenshot_path.c_str() : nullptr;
}

void finish_screenshot_request()
{
    g_screenshot_pending = false;
    g_screenshot_path.clear();
}

bool write_screenshot_ppm(const char *path, VkDeviceMemory memory,
                          VkDeviceSize size)
{
    if (g_swapchain_format != VK_FORMAT_B8G8R8A8_UNORM || path == nullptr) {
        return false;
    }
    void *mapped = nullptr;
    if (vkMapMemory(g_device, memory, 0u, size, 0u, &mapped) != VK_SUCCESS) {
        return false;
    }
    FILE *const output = std::fopen(path, "wb");
    if (output == nullptr) {
        vkUnmapMemory(g_device, memory);
        return false;
    }
    std::fprintf(output, "P6\n%u %u\n255\n", g_extent.width, g_extent.height);
    const uint8_t *const pixels = static_cast<const uint8_t *>(mapped);
    for (uint32_t y = 0u; y < g_extent.height; ++y) {
        for (uint32_t x = 0u; x < g_extent.width; ++x) {
            const uint8_t *const bgra = pixels + (y * g_extent.width + x) * 4u;
            const uint8_t rgb[3] = {bgra[2], bgra[1], bgra[0]};
            std::fwrite(rgb, sizeof(rgb), 1u, output);
        }
    }
    const bool ok = std::fclose(output) == 0;
    vkUnmapMemory(g_device, memory);
    return ok;
}

VkSamplerAddressMode address_mode(uint32_t clamp, uint32_t flip)
{
    return clamp != 0u ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
        : flip != 0u   ? VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT
                       : VK_SAMPLER_ADDRESS_MODE_REPEAT;
}

// wrap: the clamp (bits 0-1) and flip (bits 2-3) of DrawBatch::texture_mode >> 2; U = 2, V = 1.
bool upload_gpu_image(GpuImage &texture, VkFormat format,
                      const std::vector<enj_host_pvr::DecodedMip> &mips,
                      pvr_filter_mode_t filter, uint32_t wrap = 0u)
{
    if (mips.empty() || mips[0].pixels.empty()) {
        return false;
    }
    size_t byte_count = 0u;
    for (const auto &mip : mips) {
        byte_count += mip.pixels.size();
    }
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory staging_memory = VK_NULL_HANDLE;
    if (!create_staging_buffer(byte_count, staging, staging_memory)) {
        return false;
    }
    void *mapped = nullptr;
    if (vkMapMemory(g_device, staging_memory, 0u, byte_count, 0u, &mapped) != VK_SUCCESS) {
        vkDestroyBuffer(g_device, staging, nullptr);
        vkFreeMemory(g_device, staging_memory, nullptr);
        return false;
    }
    size_t offset = 0u;
    std::vector<VkBufferImageCopy> regions;
    regions.reserve(mips.size());
    for (size_t level = 0u; level < mips.size(); level++) {
        const auto &mip = mips[level];
        std::memcpy(static_cast<uint8_t *>(mapped) + offset,
                    mip.pixels.data(), mip.pixels.size());
        VkBufferImageCopy region{};
        region.bufferOffset = offset;
        region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.imageSubresource.mipLevel = static_cast<uint32_t>(level);
        region.imageSubresource.layerCount = 1u;
        region.imageExtent = {mip.width, mip.height, 1u};
        regions.push_back(region);
        offset += mip.pixels.size();
    }
    vkUnmapMemory(g_device, staging_memory);

    const bool existing = texture.image != VK_NULL_HANDLE;
    if (!existing) {
        VkImageCreateInfo image{};
        image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image.imageType = VK_IMAGE_TYPE_2D;
        image.extent = {mips[0].width, mips[0].height, 1u};
        image.mipLevels = static_cast<uint32_t>(mips.size());
        image.arrayLayers = 1u;
        image.format = format;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vkCreateImage(g_device, &image, nullptr, &texture.image) != VK_SUCCESS) {
            vkDestroyBuffer(g_device, staging, nullptr);
            vkFreeMemory(g_device, staging_memory, nullptr);
            return false;
        }
        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(g_device, texture.image, &req);
        VkMemoryAllocateInfo alloc{};
        alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        alloc.allocationSize = req.size;
        alloc.memoryTypeIndex = find_memory_type(
            req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (vkAllocateMemory(g_device, &alloc, nullptr, &texture.memory) != VK_SUCCESS ||
            vkBindImageMemory(g_device, texture.image, texture.memory, 0u) != VK_SUCCESS) {
            vkDestroyBuffer(g_device, staging, nullptr);
            vkFreeMemory(g_device, staging_memory, nullptr);
            destroy_gpu_image(texture);
            return false;
        }
        texture.width = mips[0].width;
        texture.height = mips[0].height;
        texture.mip_count = static_cast<uint32_t>(mips.size());
        texture.format = format;
    }

    VkCommandBufferAllocateInfo command_alloc{};
    command_alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    command_alloc.commandPool = g_command_pool;
    command_alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    command_alloc.commandBufferCount = 1u;
    VkCommandBuffer command = VK_NULL_HANDLE;
    if (vkAllocateCommandBuffers(g_device, &command_alloc, &command) != VK_SUCCESS) {
        vkDestroyBuffer(g_device, staging, nullptr);
        vkFreeMemory(g_device, staging_memory, nullptr);
        return false;
    }
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(command, &begin);
    VkImageMemoryBarrier to_transfer{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    to_transfer.oldLayout = existing ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                                     : VK_IMAGE_LAYOUT_UNDEFINED;
    to_transfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_transfer.srcAccessMask = existing ? VK_ACCESS_SHADER_READ_BIT : 0u;
    to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    to_transfer.image = texture.image;
    to_transfer.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    to_transfer.subresourceRange.levelCount = texture.mip_count;
    to_transfer.subresourceRange.layerCount = 1u;
    vkCmdPipelineBarrier(
        command,
        existing ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT, 0u, 0u, nullptr, 0u, nullptr, 1u, &to_transfer);
    vkCmdCopyBufferToImage(command, staging, texture.image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           static_cast<uint32_t>(regions.size()), regions.data());
    VkImageMemoryBarrier to_shader = to_transfer;
    to_shader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_shader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    to_shader.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    to_shader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0u, 0u, nullptr,
                         0u, nullptr, 1u, &to_shader);
    vkEndCommandBuffer(command);
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1u;
    submit.pCommandBuffers = &command;
    const bool submitted =
        vkQueueSubmit(g_graphics_queue, 1u, &submit, VK_NULL_HANDLE) == VK_SUCCESS;
    if (submitted) {
        vkQueueWaitIdle(g_graphics_queue);
    }
    vkFreeCommandBuffers(g_device, g_command_pool, 1u, &command);
    vkDestroyBuffer(g_device, staging, nullptr);
    vkFreeMemory(g_device, staging_memory, nullptr);
    if (!submitted) {
        return false;
    }

    if (!existing) {
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = texture.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = format;
        view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        view.subresourceRange.levelCount = texture.mip_count;
        view.subresourceRange.layerCount = 1u;
        if (vkCreateImageView(g_device, &view, nullptr, &texture.view) != VK_SUCCESS) {
            destroy_gpu_image(texture);
            return false;
        }
        const bool nearest = filter == PVR_FILTER_NEAREST;
        VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sampler.magFilter = nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        sampler.minFilter = nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        sampler.mipmapMode = filter == PVR_FILTER_TRILINEAR1 ||
                              filter == PVR_FILTER_TRILINEAR2
            ? VK_SAMPLER_MIPMAP_MODE_LINEAR
            : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sampler.addressModeU = address_mode(wrap & 2u, wrap & 8u);
        sampler.addressModeV = address_mode(wrap & 1u, wrap & 4u);
        sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        sampler.maxLod = static_cast<float>(texture.mip_count);
        if (vkCreateSampler(g_device, &sampler, nullptr, &texture.sampler) != VK_SUCCESS) {
            destroy_gpu_image(texture);
            return false;
        }
    }
    return true;
}

enj_host_pvr::DecodedMip solid_mip(uint32_t rgba)
{
    enj_host_pvr::DecodedMip mip{1u, 1u, std::vector<uint8_t>(4u)};
    std::memcpy(mip.pixels.data(), &rgba, 4u);
    return mip;
}

void write_texture_descriptor(const GpuTexture &texture)
{
    const GpuImage &color = texture.indexed ? g_white_texture : texture.image;
    const GpuImage &index = texture.indexed ? texture.image : g_default_index_texture;
    VkDescriptorImageInfo images[3] = {
        {color.sampler, color.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {index.sampler, index.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {g_palette_texture.sampler, g_palette_texture.view,
         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
    VkWriteDescriptorSet writes[5]{};
    for (uint32_t i = 0u; i < 3u; i++) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = texture.descriptor;
        writes[i].dstBinding = i;
        writes[i].descriptorCount = 1u;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[i].pImageInfo = &images[i];
    }
    VkDescriptorBufferInfo modifier_buffer{
        g_translucent_modifier_buffer, 0u, VK_WHOLE_SIZE};
    writes[3].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[3].dstSet = texture.descriptor;
    writes[3].dstBinding = 3u;
    writes[3].descriptorCount = 1u;
    writes[3].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[3].pBufferInfo = &modifier_buffer;
    VkDescriptorBufferInfo fog_buffer{g_fog_buffer, 0u, VK_WHOLE_SIZE};
    writes[4].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[4].dstSet = texture.descriptor;
    writes[4].dstBinding = 4u;
    writes[4].descriptorCount = 1u;
    writes[4].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    writes[4].pBufferInfo = &fog_buffer;
    vkUpdateDescriptorSets(g_device, 5u, writes, 0u, nullptr);
}

bool allocate_texture_descriptor(GpuTexture &texture)
{
    VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    alloc.descriptorPool = g_descriptor_pool;
    alloc.descriptorSetCount = 1u;
    alloc.pSetLayouts = &g_texture_set_layout;
    if (vkAllocateDescriptorSets(g_device, &alloc, &texture.descriptor) != VK_SUCCESS) {
        return false;
    }
    write_texture_descriptor(texture);
    return true;
}

bool create_builtin_textures()
{
    const std::vector<enj_host_pvr::DecodedMip> white = {solid_mip(0xffffffffu)};
    enj_host_pvr::DecodedMip index{1u, 1u, std::vector<uint8_t>(1u, 0u)};
    const auto palette = enj_host_pvr::palette_rgba();
    enj_host_pvr::DecodedMip palette_mip{
        1024u, 1u, std::vector<uint8_t>(palette.size() * sizeof(uint32_t))};
    std::memcpy(palette_mip.pixels.data(), palette.data(), palette_mip.pixels.size());
    g_uploaded_palette_revision = enj_host_pvr::palette_revision();
    const bool uploaded =
           upload_gpu_image(g_white_texture, VK_FORMAT_R8G8B8A8_UNORM, white,
                            PVR_FILTER_NEAREST) &&
           upload_gpu_image(g_default_index_texture, VK_FORMAT_R8_UINT, {index},
                            PVR_FILTER_NEAREST) &&
           upload_gpu_image(g_palette_texture, VK_FORMAT_R8G8B8A8_UNORM,
                            {palette_mip}, PVR_FILTER_NEAREST);
    if (!uploaded) {
        return false;
    }
    GpuTexture untextured{};
    untextured.image = g_white_texture;
    if (!allocate_texture_descriptor(untextured)) {
        return false;
    }
    g_default_texture_descriptor = untextured.descriptor;
    return true;
}

bool update_palette_texture()
{
    const uint64_t revision = enj_host_pvr::palette_revision();
    if (revision == g_uploaded_palette_revision) {
        return true;
    }
    const auto palette = enj_host_pvr::palette_rgba();
    enj_host_pvr::DecodedMip mip{
        1024u, 1u, std::vector<uint8_t>(palette.size() * sizeof(uint32_t))};
    std::memcpy(mip.pixels.data(), palette.data(), mip.pixels.size());
    if (!upload_gpu_image(g_palette_texture, VK_FORMAT_R8G8B8A8_UNORM, {mip},
                          PVR_FILTER_NEAREST)) {
        return false;
    }
    g_uploaded_palette_revision = revision;
    return true;
}

uint32_t texture_storage_format(uint32_t format)
{
    const uint32_t pixel_format = (format >> 27u) & 7u;
    if (pixel_format == PVR_PIXEL_MODE_PAL_4BPP) {
        return format & ~PVR_TXRFMT_4BPP_PAL(0x3fu);
    }
    if (pixel_format == PVR_PIXEL_MODE_PAL_8BPP) {
        return format & ~PVR_TXRFMT_8BPP_PAL(0x03u);
    }
    return format;
}

GpuTexture *gpu_texture_for(const DrawBatch &batch)
{
    if (!batch.textured) {
        return nullptr;
    }
    const uint32_t storage_format = texture_storage_format(batch.texture_format);
    auto found = std::find_if(
        g_texture_cache.begin(), g_texture_cache.end(),
        [&](const GpuTexture &texture) {
            return texture.source == batch.texture &&
                   texture.source_format == storage_format &&
                   texture.width == batch.texture_width &&
                   texture.height == batch.texture_height &&
                   texture.filter == batch.texture_filter &&
                   texture.wrap == batch.texture_mode >> 2u;
        });
    const uint64_t revision = enj_host_pvr::texture_revision(batch.texture);
    if (found != g_texture_cache.end() && found->revision == revision &&
        found->descriptor != VK_NULL_HANDLE) {
        return &*found;
    }

    QueuedPrimitive primitive{};
    primitive.textured = true;
    primitive.texture = batch.texture;
    primitive.texture_format = batch.texture_format;
    primitive.texture_width = batch.texture_width;
    primitive.texture_height = batch.texture_height;
    primitive.texture_filter = batch.texture_filter;
    enj_host_pvr::DecodedTexture decoded;
    if (!enj_host_pvr::decode_texture(primitive, decoded)) {
        return nullptr;
    }
    if (found == g_texture_cache.end()) {
        g_texture_cache.push_back({});
        found = g_texture_cache.end() - 1;
        found->source = batch.texture;
        found->source_format = storage_format;
        found->width = batch.texture_width;
        found->height = batch.texture_height;
        found->filter = batch.texture_filter;
        found->wrap = batch.texture_mode >> 2u;
    } else {
        destroy_gpu_image(found->image);
    }
    found->indexed = decoded.indexed;
    found->palette_base = decoded.palette_base;
    found->revision = revision;
    const VkFormat format = decoded.indexed ? VK_FORMAT_R8_UINT
                                            : VK_FORMAT_R8G8B8A8_UNORM;
    const pvr_filter_mode_t upload_filter =
        decoded.indexed ? PVR_FILTER_NEAREST : batch.texture_filter;
    if (!upload_gpu_image(found->image, format, decoded.mips, upload_filter,
                          found->wrap)) {
        return nullptr;
    }
    if (found->descriptor == VK_NULL_HANDLE) {
        if (!allocate_texture_descriptor(*found)) {
            /* No entry without a set: the cache would hand it out next frame
             * and the draw would bind a null set. This frame draws it white;
             * the next starts the cache again. */
            destroy_gpu_image(found->image);
            g_texture_cache.erase(found);
            g_texture_descriptors_full = true;
            return nullptr;
        }
    } else {
        write_texture_descriptor(*found);
    }
    return &*found;
}

/* Every texture cached so far (a long run through many levels fills the
 * descriptor pool, one set per texture, sampler and wrap): their images and
 * sets go, the default set comes back. Only between frames, with none in
 * flight. */
bool reset_texture_cache()
{
    for (GpuTexture &texture : g_texture_cache) {
        destroy_gpu_image(texture.image);
    }
    g_texture_cache.clear();
    g_default_texture_descriptor = VK_NULL_HANDLE;
    if (vkResetDescriptorPool(g_device, g_descriptor_pool, 0u) != VK_SUCCESS) {
        return false;
    }
    GpuTexture untextured{};
    untextured.image = g_white_texture;
    if (!allocate_texture_descriptor(untextured)) {
        return false;
    }
    g_default_texture_descriptor = untextured.descriptor;
    return true;
}

void destroy_frame_resources()
{
    destroy_texture_resources();
    if (g_translucent_modifier_buffer != VK_NULL_HANDLE) {
        vkDestroyBuffer(g_device, g_translucent_modifier_buffer, nullptr);
        g_translucent_modifier_buffer = VK_NULL_HANDLE;
    }
    if (g_translucent_modifier_memory != VK_NULL_HANDLE) {
        vkFreeMemory(g_device, g_translucent_modifier_memory, nullptr);
        g_translucent_modifier_memory = VK_NULL_HANDLE;
    }
    if (g_fog_buffer != VK_NULL_HANDLE) {
        vkDestroyBuffer(g_device, g_fog_buffer, nullptr);
        g_fog_buffer = VK_NULL_HANDLE;
    }
    if (g_fog_memory != VK_NULL_HANDLE) {
        vkFreeMemory(g_device, g_fog_memory, nullptr);
        g_fog_memory = VK_NULL_HANDLE;
    }
    if (g_vertex_buffer != VK_NULL_HANDLE) {
        vkDestroyBuffer(g_device, g_vertex_buffer, nullptr);
        g_vertex_buffer = VK_NULL_HANDLE;
    }
    if (g_vertex_memory != VK_NULL_HANDLE) {
        vkFreeMemory(g_device, g_vertex_memory, nullptr);
        g_vertex_memory = VK_NULL_HANDLE;
    }
    g_vertex_capacity = 0u;
    if (g_in_flight != VK_NULL_HANDLE) {
        vkDestroyFence(g_device, g_in_flight, nullptr);
        g_in_flight = VK_NULL_HANDLE;
    }
    if (g_render_finished != VK_NULL_HANDLE) {
        vkDestroySemaphore(g_device, g_render_finished, nullptr);
        g_render_finished = VK_NULL_HANDLE;
    }
    if (g_image_available != VK_NULL_HANDLE) {
        vkDestroySemaphore(g_device, g_image_available, nullptr);
        g_image_available = VK_NULL_HANDLE;
    }
    if (!g_command_buffers.empty()) {
        vkFreeCommandBuffers(
            g_device,
            g_command_pool,
            static_cast<uint32_t>(g_command_buffers.size()),
            g_command_buffers.data());
        g_command_buffers.clear();
    }
    if (g_command_pool != VK_NULL_HANDLE) {
        vkDestroyCommandPool(g_device, g_command_pool, nullptr);
        g_command_pool = VK_NULL_HANDLE;
    }
    if (g_opaque_pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(g_device, g_opaque_pipeline, nullptr);
        g_opaque_pipeline = VK_NULL_HANDLE;
    }
    if (g_opaque_no_depth_write_pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(g_device, g_opaque_no_depth_write_pipeline, nullptr);
        g_opaque_no_depth_write_pipeline = VK_NULL_HANDLE;
    }
    if (g_opaque_no_depth_test_pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(g_device, g_opaque_no_depth_test_pipeline, nullptr);
        g_opaque_no_depth_test_pipeline = VK_NULL_HANDLE;
    }
    if (g_punch_through_no_depth_test_pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(g_device, g_punch_through_no_depth_test_pipeline, nullptr);
        g_punch_through_no_depth_test_pipeline = VK_NULL_HANDLE;
    }
    if (g_translucent_no_depth_test_pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(g_device, g_translucent_no_depth_test_pipeline, nullptr);
        g_translucent_no_depth_test_pipeline = VK_NULL_HANDLE;
    }
    if (g_punch_through_pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(g_device, g_punch_through_pipeline, nullptr);
        g_punch_through_pipeline = VK_NULL_HANDLE;
    }
    if (g_punch_through_no_depth_write_pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(g_device, g_punch_through_no_depth_write_pipeline,
                          nullptr);
        g_punch_through_no_depth_write_pipeline = VK_NULL_HANDLE;
    }
    if (g_translucent_pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(g_device, g_translucent_pipeline, nullptr);
        g_translucent_pipeline = VK_NULL_HANDLE;
    }
    const auto destroy_pipeline = [](VkPipeline &pipeline) {
        if (pipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(g_device, pipeline, nullptr);
            pipeline = VK_NULL_HANDLE;
        }
    };
    destroy_pipeline(g_opaque_gequal_pipeline);
    destroy_pipeline(g_opaque_no_depth_write_gequal_pipeline);
    destroy_pipeline(g_punch_through_gequal_pipeline);
    destroy_pipeline(g_punch_through_no_depth_write_gequal_pipeline);
    destroy_pipeline(g_translucent_gequal_pipeline);
    destroy_pipeline(g_translucent_depth_write_pipeline);
    destroy_pipeline(g_translucent_depth_write_gequal_pipeline);
    destroy_pipeline(g_modifier_xor_pipeline);
    destroy_pipeline(g_modifier_or_pipeline);
    destroy_pipeline(g_modifier_include_pipeline);
    destroy_pipeline(g_modifier_exclude_pipeline);
    destroy_pipeline(g_modifier_clear_current_pipeline);
    destroy_pipeline(g_modifier_opaque_receiver_pipeline);
    destroy_pipeline(g_modifier_translucent_depth_pipeline);
    destroy_pipeline(g_modifier_legacy_include_pipeline);
    destroy_pipeline(g_modifier_legacy_exclude_pipeline);
    destroy_pipeline(g_modifier_translucent_receiver_pipeline);
    for (auto &entry : g_translucent_blend_pipelines) {
        destroy_pipeline(entry.second);
    }
    g_translucent_blend_pipelines.clear();
    const auto destroy_module = [](VkShaderModule &module) {
        if (module != VK_NULL_HANDLE) {
            vkDestroyShaderModule(g_device, module, nullptr);
            module = VK_NULL_HANDLE;
        }
    };
    destroy_module(g_vert_module);
    destroy_module(g_frag_module);
    destroy_module(g_modifier_frag_module);
    if (g_pipeline_layout != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(g_device, g_pipeline_layout, nullptr);
        g_pipeline_layout = VK_NULL_HANDLE;
    }
    if (g_texture_set_layout != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(g_device, g_texture_set_layout, nullptr);
        g_texture_set_layout = VK_NULL_HANDLE;
    }
    if (g_acc2_pool != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(g_device, g_acc2_pool, nullptr);
        g_acc2_pool = VK_NULL_HANDLE;
        g_acc2_set = VK_NULL_HANDLE;
    }
    if (g_acc2_set_layout != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(g_device, g_acc2_set_layout, nullptr);
        g_acc2_set_layout = VK_NULL_HANDLE;
    }
    for (VkFramebuffer framebuffer : g_framebuffers) {
        vkDestroyFramebuffer(g_device, framebuffer, nullptr);
    }
    g_framebuffers.clear();
    if (g_render_pass != VK_NULL_HANDLE) {
        vkDestroyRenderPass(g_device, g_render_pass, nullptr);
        g_render_pass = VK_NULL_HANDLE;
    }
    if (g_depth_view != VK_NULL_HANDLE) {
        vkDestroyImageView(g_device, g_depth_view, nullptr);
        g_depth_view = VK_NULL_HANDLE;
    }
    if (g_depth_image != VK_NULL_HANDLE) {
        vkDestroyImage(g_device, g_depth_image, nullptr);
        g_depth_image = VK_NULL_HANDLE;
    }
    if (g_depth_memory != VK_NULL_HANDLE) {
        vkFreeMemory(g_device, g_depth_memory, nullptr);
        g_depth_memory = VK_NULL_HANDLE;
    }
    if (g_acc2_view != VK_NULL_HANDLE) {
        vkDestroyImageView(g_device, g_acc2_view, nullptr);
        g_acc2_view = VK_NULL_HANDLE;
    }
    if (g_acc2_image != VK_NULL_HANDLE) {
        vkDestroyImage(g_device, g_acc2_image, nullptr);
        g_acc2_image = VK_NULL_HANDLE;
    }
    if (g_acc2_memory != VK_NULL_HANDLE) {
        vkFreeMemory(g_device, g_acc2_memory, nullptr);
        g_acc2_memory = VK_NULL_HANDLE;
    }
    if (g_offscreen_color_view != VK_NULL_HANDLE) {
        vkDestroyImageView(g_device, g_offscreen_color_view, nullptr);
        g_offscreen_color_view = VK_NULL_HANDLE;
    }
    if (g_offscreen_color_image != VK_NULL_HANDLE) {
        vkDestroyImage(g_device, g_offscreen_color_image, nullptr);
        g_offscreen_color_image = VK_NULL_HANDLE;
    }
    if (g_offscreen_color_memory != VK_NULL_HANDLE) {
        vkFreeMemory(g_device, g_offscreen_color_memory, nullptr);
        g_offscreen_color_memory = VK_NULL_HANDLE;
    }
    g_offscreen_color_initialized = false;
    for (VkImageView view : g_swapchain_views) {
        vkDestroyImageView(g_device, view, nullptr);
    }
    g_swapchain_views.clear();
    if (g_swapchain != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(g_device, g_swapchain, nullptr);
        g_swapchain = VK_NULL_HANDLE;
    }
    g_swapchain_images.clear();
}

bool create_swapchain()
{
    VkSurfaceCapabilitiesKHR caps{};
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g_physical_device, g_surface, &caps) !=
        VK_SUCCESS) {
        return false;
    }
    uint32_t format_count = 0u;
    vkGetPhysicalDeviceSurfaceFormatsKHR(g_physical_device, g_surface, &format_count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(format_count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(g_physical_device, g_surface, &format_count, formats.data());
    VkSurfaceFormatKHR chosen = formats.empty()
        ? VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR}
        : formats[0];
    for (const VkSurfaceFormatKHR &format : formats) {
        if (format.format == VK_FORMAT_B8G8R8A8_UNORM) {
            chosen = format;
            break;
        }
    }
    g_swapchain_format = chosen.format;
    if (caps.currentExtent.width != UINT32_MAX) {
        g_extent = caps.currentExtent;
    } else {
        int drawable_w = 0;
        int drawable_h = 0;
        SDL_Vulkan_GetDrawableSize(g_window, &drawable_w, &drawable_h);
        g_extent.width = std::min(
            std::max(static_cast<uint32_t>(std::max(drawable_w, 1)), caps.minImageExtent.width),
            caps.maxImageExtent.width);
        g_extent.height = std::min(
            std::max(static_cast<uint32_t>(std::max(drawable_h, 1)), caps.minImageExtent.height),
            caps.maxImageExtent.height);
    }
    uint32_t image_count = caps.minImageCount + 1u;
    if (caps.maxImageCount > 0u && image_count > caps.maxImageCount) {
        image_count = caps.maxImageCount;
    }
    g_swapchain_readback_supported =
        (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0u;
    VkSwapchainCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface = g_surface;
    info.minImageCount = image_count;
    info.imageFormat = chosen.format;
    info.imageColorSpace = chosen.colorSpace;
    info.imageExtent = g_extent;
    info.imageArrayLayers = 1u;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (g_swapchain_readback_supported) {
        info.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    }
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    info.clipped = VK_TRUE;
    if (vkCreateSwapchainKHR(g_device, &info, nullptr, &g_swapchain) != VK_SUCCESS) {
        return false;
    }
    vkGetSwapchainImagesKHR(g_device, g_swapchain, &image_count, nullptr);
    g_swapchain_images.resize(image_count);
    vkGetSwapchainImagesKHR(g_device, g_swapchain, &image_count, g_swapchain_images.data());
    g_swapchain_views.resize(g_swapchain_images.size());
    for (size_t i = 0; i < g_swapchain_images.size(); i++) {
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = g_swapchain_images[i];
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = g_swapchain_format;
        view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        view.subresourceRange.levelCount = 1u;
        view.subresourceRange.layerCount = 1u;
        if (vkCreateImageView(g_device, &view, nullptr, &g_swapchain_views[i]) != VK_SUCCESS) {
            return false;
        }
    }
    return true;
}

bool create_offscreen_color_resources()
{
    /* Use a large default target unless a test requests the configured
     * application aperture directly. */
    g_swapchain_format = VK_FORMAT_B8G8R8A8_UNORM;
    if (native_composition_raster_requested()) {
#if defined(ENJ_INTEGER_PRESENT_WIDTH) && defined(ENJ_INTEGER_PRESENT_HEIGHT)
        g_extent = VkExtent2D{ENJ_INTEGER_PRESENT_WIDTH,
                              ENJ_INTEGER_PRESENT_HEIGHT};
#else
        g_extent = VkExtent2D{640u, 480u};
#endif
    } else {
        g_extent = VkExtent2D{1280u, 960u};
    }
    g_swapchain_readback_supported = true;
    update_content_rect();
    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = VK_IMAGE_TYPE_2D;
    image.extent = {g_extent.width, g_extent.height, 1u};
    image.mipLevels = 1u;
    image.arrayLayers = 1u;
    image.format = g_swapchain_format;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    image.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateImage(g_device, &image, nullptr, &g_offscreen_color_image) != VK_SUCCESS) {
        return false;
    }
    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(g_device, g_offscreen_color_image, &req);
    VkMemoryAllocateInfo memory{};
    memory.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    memory.allocationSize = req.size;
    memory.memoryTypeIndex = find_memory_type(
        req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(g_device, &memory, nullptr, &g_offscreen_color_memory) != VK_SUCCESS ||
        vkBindImageMemory(g_device, g_offscreen_color_image, g_offscreen_color_memory, 0u) !=
            VK_SUCCESS) {
        return false;
    }
    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = g_offscreen_color_image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = g_swapchain_format;
    view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    view.subresourceRange.levelCount = 1u;
    view.subresourceRange.layerCount = 1u;
    if (vkCreateImageView(g_device, &view, nullptr, &g_offscreen_color_view) != VK_SUCCESS) {
        return false;
    }
    std::fprintf(stderr,
                 "pc-enDjinn: offscreen Vulkan capture target=%ux%u native=%u\n",
                 g_extent.width, g_extent.height,
                 native_composition_raster_requested() ? 1u : 0u);
    return true;
}

bool recreate_draw_resources()
{
    if (g_device == VK_NULL_HANDLE) {
        return false;
    }
    vkDeviceWaitIdle(g_device);
    destroy_frame_resources();
    return create_draw_resources();
}

bool create_depth_resources()
{
    constexpr VkFormat candidates[] = {
        VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT};
    for (VkFormat candidate : candidates) {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(g_physical_device, candidate, &properties);
        if (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
            g_depth_format = candidate;
            break;
        }
    }
    if (g_depth_format == VK_FORMAT_UNDEFINED) {
        return false;
    }
    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = VK_IMAGE_TYPE_2D;
    image.extent = {g_extent.width, g_extent.height, 1u};
    image.mipLevels = 1u;
    image.arrayLayers = 1u;
    image.format = g_depth_format;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateImage(g_device, &image, nullptr, &g_depth_image) != VK_SUCCESS) {
        return false;
    }

    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(g_device, g_depth_image, &req);
    VkMemoryAllocateInfo mem{};
    mem.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mem.allocationSize = req.size;
    mem.memoryTypeIndex = find_memory_type(
        req.memoryTypeBits,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(g_device, &mem, nullptr, &g_depth_memory) != VK_SUCCESS) {
        return false;
    }
    if (vkBindImageMemory(g_device, g_depth_image, g_depth_memory, 0u) != VK_SUCCESS) {
        return false;
    }

    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = g_depth_image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = g_depth_format;
    view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    view.subresourceRange.levelCount = 1u;
    view.subresourceRange.layerCount = 1u;
    return vkCreateImageView(g_device, &view, nullptr, &g_depth_view) == VK_SUCCESS;
}

bool create_acc2_resources()
{
    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = VK_IMAGE_TYPE_2D;
    image.extent = {g_extent.width, g_extent.height, 1u};
    image.mipLevels = 1u;
    image.arrayLayers = 1u;
    image.format = g_swapchain_format;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    image.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
        VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateImage(g_device, &image, nullptr, &g_acc2_image) != VK_SUCCESS) {
        return false;
    }
    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(g_device, g_acc2_image, &req);
    VkMemoryAllocateInfo mem{};
    mem.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mem.allocationSize = req.size;
    mem.memoryTypeIndex = find_memory_type(
        req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(g_device, &mem, nullptr, &g_acc2_memory) != VK_SUCCESS ||
        vkBindImageMemory(g_device, g_acc2_image, g_acc2_memory, 0u) != VK_SUCCESS) {
        return false;
    }
    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = g_acc2_image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = g_swapchain_format;
    view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    view.subresourceRange.levelCount = 1u;
    view.subresourceRange.layerCount = 1u;
    return vkCreateImageView(g_device, &view, nullptr, &g_acc2_view) == VK_SUCCESS;
}

VkBlendFactor vk_blend_factor(uint32_t pvr_factor, bool source)
{
    using enj_host_pvr::BlendFactor;
    switch (enj_host_pvr::blend_factor(pvr_factor, source)) {
    case BlendFactor::zero: return VK_BLEND_FACTOR_ZERO;
    case BlendFactor::one: return VK_BLEND_FACTOR_ONE;
    case BlendFactor::src_color: return VK_BLEND_FACTOR_SRC_COLOR;
    case BlendFactor::one_minus_src_color:
        return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case BlendFactor::dst_color: return VK_BLEND_FACTOR_DST_COLOR;
    case BlendFactor::one_minus_dst_color:
        return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case BlendFactor::src_alpha: return VK_BLEND_FACTOR_SRC_ALPHA;
    case BlendFactor::one_minus_src_alpha:
        return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case BlendFactor::dst_alpha: return VK_BLEND_FACTOR_DST_ALPHA;
    case BlendFactor::one_minus_dst_alpha:
        return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    }
    return VK_BLEND_FACTOR_ONE;
}

/* Builds one translucent pipeline from the recipe. Into the frame, the
 * header's factors blend the colour and alpha keeps the default blend for
 * every pair. Into the acc2 buffer (acc2_dst) the frame is left alone and
 * the factors blend alpha too, as the PVR's do: a later acc2_src face reads
 * that alpha. */
bool create_translucent_pipeline(TranslucentVariant variant, uint32_t src,
                                 uint32_t dst, uint32_t acc2, VkPipeline *out)
{
    TranslucentRecipe r = g_translucent_recipe;
    r.vertex_input.pVertexBindingDescriptions = &r.binding;
    r.vertex_input.pVertexAttributeDescriptions = r.attrs;
    r.viewport_state.pViewports = &r.viewport;
    r.viewport_state.pScissors = &r.scissor;
    r.blend.pAttachments = r.blend_att;
    r.pipe.pStages = r.stages;
    r.pipe.pVertexInputState = &r.vertex_input;
    r.pipe.pInputAssemblyState = &r.assembly;
    r.pipe.pViewportState = &r.viewport_state;
    r.pipe.pRasterizationState = &r.raster;
    r.pipe.pMultisampleState = &r.ms;
    r.pipe.pDepthStencilState = &r.depth_state;
    r.pipe.pColorBlendState = &r.blend;
    r.stages[1].module = variant == TranslucentVariant::modifier_depth
        ? g_modifier_frag_module
        : g_frag_module;
    r.depth_state.depthTestEnable =
        variant == TranslucentVariant::no_test ? VK_FALSE : VK_TRUE;
    r.depth_state.depthWriteEnable =
        variant == TranslucentVariant::write ||
                variant == TranslucentVariant::write_gequal
            ? VK_TRUE
            : VK_FALSE;
    r.depth_state.depthCompareOp =
        variant == TranslucentVariant::test_gequal ||
                variant == TranslucentVariant::write_gequal
            ? VK_COMPARE_OP_GREATER_OR_EQUAL
            : VK_COMPARE_OP_GREATER;
    const bool into_acc2 = acc2 == enj_host_pvr::acc2_dst;
    VkPipelineColorBlendAttachmentState &att = r.blend_att[into_acc2 ? 1 : 0];
    att.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    att.blendEnable = VK_TRUE;
    att.srcColorBlendFactor = vk_blend_factor(src, true);
    att.dstColorBlendFactor = vk_blend_factor(dst, false);
    att.colorBlendOp = VK_BLEND_OP_ADD;
    att.srcAlphaBlendFactor = into_acc2 ? att.srcColorBlendFactor : VK_BLEND_FACTOR_ONE;
    att.dstAlphaBlendFactor = into_acc2 ? att.dstColorBlendFactor
                                        : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    att.alphaBlendOp = VK_BLEND_OP_ADD;
    if (into_acc2) {
        r.blend_att[0].colorWriteMask = 0u;
        r.blend_att[0].blendEnable = VK_FALSE;
    }
    return vkCreateGraphicsPipelines(g_device, VK_NULL_HANDLE, 1u, &r.pipe,
                                     nullptr, out) == VK_SUCCESS;
}

/* The pipeline for a translucent batch: the fixed one for KOS's default
 * SRCALPHA / INVSRCALPHA, otherwise one built for (src, dst) and kept until
 * the pipelines are made again. A pair that fails to build draws with the
 * default blend. */
VkPipeline translucent_pipeline(TranslucentVariant variant, VkPipeline fixed,
                                uint32_t src, uint32_t dst, uint32_t acc2 = 0u)
{
    src &= 7u;
    dst &= 7u;
    acc2 &= 3u;
    if (acc2 == 0u && enj_host_pvr::blend_is_default(src, dst)) {
        return fixed;
    }
    const uint32_t key = (static_cast<uint32_t>(variant) << 8u) |
        (acc2 << 6u) | (src << 3u) | dst;
    const auto found = g_translucent_blend_pipelines.find(key);
    if (found != g_translucent_blend_pipelines.end()) {
        return found->second != VK_NULL_HANDLE ? found->second : fixed;
    }
    VkPipeline pipeline = VK_NULL_HANDLE;
    if (!create_translucent_pipeline(variant, src, dst, acc2, &pipeline)) {
        std::fprintf(stderr,
                     "pc-enDjinn: no pipeline for blend %u/%u (acc2 %u); "
                     "using the default blend\n",
                     src, dst, acc2);
        pipeline = VK_NULL_HANDLE;
    }
    g_translucent_blend_pipelines.emplace(key, pipeline);
    return pipeline != VK_NULL_HANDLE ? pipeline : fixed;
}

bool create_render_pipeline()
{
    VkAttachmentDescription color{};
    color.format = g_swapchain_format;
    color.samples = VK_SAMPLE_COUNT_1_BIT;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.initialLayout = g_offscreen_capture
        ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
    color.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkAttachmentDescription depth{};
    depth.format = g_depth_format;
    depth.samples = VK_SAMPLE_COUNT_1_BIT;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depth.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    /* The acc2 buffer, written as colour attachment 1 and read as input
     * attachment 0 in the same subpass: GENERAL for both. */
    VkAttachmentDescription acc2{};
    acc2.format = g_swapchain_format;
    acc2.samples = VK_SAMPLE_COUNT_1_BIT;
    acc2.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    acc2.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    acc2.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    acc2.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    acc2.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    acc2.finalLayout = VK_IMAGE_LAYOUT_GENERAL;
    VkAttachmentReference color_ref[2]{};
    color_ref[0].attachment = 0u;
    color_ref[0].layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color_ref[1].attachment = 2u;
    color_ref[1].layout = VK_IMAGE_LAYOUT_GENERAL;
    VkAttachmentReference acc2_input_ref{};
    acc2_input_ref.attachment = 2u;
    acc2_input_ref.layout = VK_IMAGE_LAYOUT_GENERAL;
    VkAttachmentReference depth_ref{};
    depth_ref.attachment = 1u;
    depth_ref.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 2u;
    subpass.pColorAttachments = color_ref;
    subpass.inputAttachmentCount = 1u;
    subpass.pInputAttachments = &acc2_input_ref;
    subpass.pDepthStencilAttachment = &depth_ref;
    VkSubpassDependency deps[2]{};
    VkSubpassDependency &dep = deps[0];
    dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    dep.dstSubpass = 0u;
    dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    /* Within the subpass, between faces that write the acc2 buffer and
     * faces that read it (acc2_barrier). */
    deps[1].srcSubpass = 0u;
    deps[1].dstSubpass = 0u;
    deps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    deps[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    deps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    deps[1].dstAccessMask = VK_ACCESS_INPUT_ATTACHMENT_READ_BIT |
        VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    deps[1].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
    const VkAttachmentDescription attachments[3] = {color, depth, acc2};
    VkRenderPassCreateInfo render_pass{};
    render_pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    render_pass.attachmentCount = 3u;
    render_pass.pAttachments = attachments;
    render_pass.subpassCount = 1u;
    render_pass.pSubpasses = &subpass;
    render_pass.dependencyCount = 2u;
    render_pass.pDependencies = deps;
    if (vkCreateRenderPass(g_device, &render_pass, nullptr, &g_render_pass) != VK_SUCCESS) {
        return false;
    }
    const size_t framebuffer_count = g_offscreen_capture ? 1u : g_swapchain_views.size();
    g_framebuffers.resize(framebuffer_count);
    for (size_t i = 0; i < framebuffer_count; i++) {
        VkImageView attachments_for_fb[3] = {
            g_offscreen_capture ? g_offscreen_color_view : g_swapchain_views[i], g_depth_view,
            g_acc2_view};
        VkFramebufferCreateInfo fb{};
        fb.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fb.renderPass = g_render_pass;
        fb.attachmentCount = 3u;
        fb.pAttachments = attachments_for_fb;
        fb.width = g_extent.width;
        fb.height = g_extent.height;
        fb.layers = 1u;
        if (vkCreateFramebuffer(g_device, &fb, nullptr, &g_framebuffers[i]) != VK_SUCCESS) {
            return false;
        }
    }

    std::vector<char> vert = read_shader_file("flat.vert.spv");
    std::vector<char> frag = read_shader_file("flat.frag.spv");
    std::vector<char> modifier_frag = read_shader_file("flat_modifier.frag.spv");
    std::vector<char> punch_frag = read_shader_file("flat_punch.frag.spv");
    VkShaderModule vert_module = create_shader_module(vert);
    VkShaderModule frag_module = create_shader_module(frag);
    VkShaderModule modifier_frag_module = create_shader_module(modifier_frag);
    VkShaderModule punch_frag_module = create_shader_module(punch_frag);
    if (vert_module == VK_NULL_HANDLE || frag_module == VK_NULL_HANDLE ||
        modifier_frag_module == VK_NULL_HANDLE ||
        punch_frag_module == VK_NULL_HANDLE) {
        std::fprintf(stderr, "pc-enDjinn: missing pc-endjinn flat shaders\n");
        return false;
    }
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vert_module;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = frag_module;
    stages[1].pName = "main";
    VkVertexInputBindingDescription binding{};
    binding.binding = 0u;
    binding.stride = sizeof(PcVertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    VkVertexInputAttributeDescription attrs[4]{};
    attrs[0] = {0u, 0u, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(PcVertex, position)};
    attrs[1] = {1u, 0u, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(PcVertex, color)};
    attrs[2] = {2u, 0u, VK_FORMAT_R32G32_SFLOAT, offsetof(PcVertex, uv)};
    attrs[3] = {3u, 0u, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(PcVertex, offset)};
    VkPipelineVertexInputStateCreateInfo vertex_input{};
    vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertex_input.vertexBindingDescriptionCount = 1u;
    vertex_input.pVertexBindingDescriptions = &binding;
    vertex_input.vertexAttributeDescriptionCount = 4u;
    vertex_input.pVertexAttributeDescriptions = attrs;
    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    update_content_rect();
    VkViewport viewport{
        static_cast<float>(g_content_rect.offset.x),
        static_cast<float>(g_content_rect.offset.y),
        static_cast<float>(g_content_rect.extent.width),
        static_cast<float>(g_content_rect.extent.height),
        0.0f,
        1.0f};
    VkRect2D scissor = g_content_rect;
    VkPipelineViewportStateCreateInfo viewport_state{};
    viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport_state.viewportCount = 1u;
    viewport_state.pViewports = &viewport;
    viewport_state.scissorCount = 1u;
    viewport_state.pScissors = &scissor;
    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    // ponytail: 2D PVR packets mix cull directions; add per-context pipelines for 3D parity.
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{};
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depth_state{};
    depth_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth_state.depthTestEnable = VK_TRUE;
    depth_state.depthWriteEnable = VK_TRUE;
    depth_state.depthCompareOp = VK_COMPARE_OP_GREATER;
    /* Every pipeline writes the frame (attachment 0) only; the acc2 buffer
     * (attachment 1) only the translucent ones built for it. */
    VkPipelineColorBlendAttachmentState blend_atts[2]{};
    VkPipelineColorBlendAttachmentState &blend_att = blend_atts[0];
    blend_att.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blend{};
    blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blend.attachmentCount = 2u;
    blend.pAttachments = blend_atts;
    VkDescriptorSetLayoutBinding texture_bindings[5]{};
    for (uint32_t i = 0u; i < 3u; i++) {
        texture_bindings[i].binding = i;
        texture_bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        texture_bindings[i].descriptorCount = 1u;
        texture_bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    texture_bindings[3].binding = 3u;
    texture_bindings[3].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    texture_bindings[3].descriptorCount = 1u;
    texture_bindings[3].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    texture_bindings[4].binding = 4u;
    texture_bindings[4].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    texture_bindings[4].descriptorCount = 1u;
    texture_bindings[4].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo set_layout{};
    set_layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set_layout.bindingCount = 5u;
    set_layout.pBindings = texture_bindings;
    if (vkCreateDescriptorSetLayout(g_device, &set_layout, nullptr,
                                    &g_texture_set_layout) != VK_SUCCESS) {
        return false;
    }
    VkDescriptorPoolSize pool_sizes[3]{};
    pool_sizes[0].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    /* One set per cached texture (and sampler, wrap): a game going through
     * many scenes holds thousands; reset_texture_cache when it is full. */
    pool_sizes[0].descriptorCount = 3u * 4096u;
    pool_sizes[1].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    pool_sizes[1].descriptorCount = 4096u;
    pool_sizes[2].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    pool_sizes[2].descriptorCount = 4096u;
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = 4096u;
    pool.poolSizeCount = 3u;
    pool.pPoolSizes = pool_sizes;
    if (vkCreateDescriptorPool(g_device, &pool, nullptr, &g_descriptor_pool) != VK_SUCCESS) {
        return false;
    }
    /* Set 1: the acc2 buffer as an input attachment. */
    VkDescriptorSetLayoutBinding acc2_binding{};
    acc2_binding.binding = 0u;
    acc2_binding.descriptorType = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
    acc2_binding.descriptorCount = 1u;
    acc2_binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo acc2_layout{};
    acc2_layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    acc2_layout.bindingCount = 1u;
    acc2_layout.pBindings = &acc2_binding;
    if (vkCreateDescriptorSetLayout(g_device, &acc2_layout, nullptr,
                                    &g_acc2_set_layout) != VK_SUCCESS) {
        return false;
    }
    VkDescriptorPoolSize acc2_pool_size{VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 1u};
    VkDescriptorPoolCreateInfo acc2_pool{};
    acc2_pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    acc2_pool.maxSets = 1u;
    acc2_pool.poolSizeCount = 1u;
    acc2_pool.pPoolSizes = &acc2_pool_size;
    if (vkCreateDescriptorPool(g_device, &acc2_pool, nullptr, &g_acc2_pool) != VK_SUCCESS) {
        return false;
    }
    VkDescriptorSetAllocateInfo acc2_alloc{};
    acc2_alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    acc2_alloc.descriptorPool = g_acc2_pool;
    acc2_alloc.descriptorSetCount = 1u;
    acc2_alloc.pSetLayouts = &g_acc2_set_layout;
    if (vkAllocateDescriptorSets(g_device, &acc2_alloc, &g_acc2_set) != VK_SUCCESS) {
        return false;
    }
    VkDescriptorImageInfo acc2_image{VK_NULL_HANDLE, g_acc2_view, VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet acc2_write{};
    acc2_write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    acc2_write.dstSet = g_acc2_set;
    acc2_write.descriptorCount = 1u;
    acc2_write.descriptorType = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
    acc2_write.pImageInfo = &acc2_image;
    vkUpdateDescriptorSets(g_device, 1u, &acc2_write, 0u, nullptr);
    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    push.size = sizeof(TexturePush);
    const VkDescriptorSetLayout set_layouts[2] = {g_texture_set_layout, g_acc2_set_layout};
    VkPipelineLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout.setLayoutCount = 2u;
    layout.pSetLayouts = set_layouts;
    layout.pushConstantRangeCount = 1u;
    layout.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(g_device, &layout, nullptr, &g_pipeline_layout) != VK_SUCCESS) {
        return false;
    }
    VkGraphicsPipelineCreateInfo pipe{};
    pipe.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipe.stageCount = 2u;
    pipe.pStages = stages;
    pipe.pVertexInputState = &vertex_input;
    pipe.pInputAssemblyState = &assembly;
    pipe.pViewportState = &viewport_state;
    pipe.pRasterizationState = &raster;
    pipe.pMultisampleState = &ms;
    pipe.pDepthStencilState = &depth_state;
    pipe.pColorBlendState = &blend;
    pipe.layout = g_pipeline_layout;
    pipe.renderPass = g_render_pass;
    bool ok = true;
    /* GREATER, then the same pipelines with GEQUAL. */
    for (uint32_t gequal = 0u; gequal < 2u; ++gequal) {
        depth_state.depthCompareOp = gequal != 0u
            ? VK_COMPARE_OP_GREATER_OR_EQUAL
            : VK_COMPARE_OP_GREATER;
        stages[1].module = frag_module;
        depth_state.depthWriteEnable = VK_TRUE;
        ok = ok && vkCreateGraphicsPipelines(
            g_device, VK_NULL_HANDLE, 1u, &pipe, nullptr,
            gequal != 0u ? &g_opaque_gequal_pipeline
                         : &g_opaque_pipeline) == VK_SUCCESS;

        depth_state.depthWriteEnable = VK_FALSE;
        ok = ok && vkCreateGraphicsPipelines(
            g_device, VK_NULL_HANDLE, 1u, &pipe, nullptr,
            gequal != 0u ? &g_opaque_no_depth_write_gequal_pipeline
                         : &g_opaque_no_depth_write_pipeline) == VK_SUCCESS;
        depth_state.depthWriteEnable = VK_TRUE;

        stages[1].module = punch_frag_module;
        ok = ok && vkCreateGraphicsPipelines(
            g_device, VK_NULL_HANDLE, 1u, &pipe, nullptr,
            gequal != 0u ? &g_punch_through_gequal_pipeline
                         : &g_punch_through_pipeline) == VK_SUCCESS;

        depth_state.depthWriteEnable = VK_FALSE;
        ok = ok && vkCreateGraphicsPipelines(
            g_device, VK_NULL_HANDLE, 1u, &pipe, nullptr,
            gequal != 0u ? &g_punch_through_no_depth_write_gequal_pipeline
                         : &g_punch_through_no_depth_write_pipeline) ==
            VK_SUCCESS;
    }
    depth_state.depthCompareOp = VK_COMPARE_OP_GREATER;

    depth_state.depthTestEnable = VK_FALSE;
    ok = ok && vkCreateGraphicsPipelines(
        g_device, VK_NULL_HANDLE, 1u, &pipe, nullptr,
        &g_punch_through_no_depth_test_pipeline) == VK_SUCCESS;
    depth_state.depthTestEnable = VK_TRUE;

    stages[1].module = frag_module;
    /* PVR_DEPTHCMP_ALWAYS bypasses the existing depth buffer. */
    depth_state.depthTestEnable = VK_FALSE;
    depth_state.depthWriteEnable = VK_FALSE;
    ok = ok && vkCreateGraphicsPipelines(
        g_device, VK_NULL_HANDLE, 1u, &pipe, nullptr,
        &g_opaque_no_depth_test_pipeline) == VK_SUCCESS;

    depth_state.depthTestEnable = VK_TRUE;
    blend_att.blendEnable = VK_TRUE;
    blend_att.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blend_att.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend_att.colorBlendOp = VK_BLEND_OP_ADD;
    blend_att.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend_att.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend_att.alphaBlendOp = VK_BLEND_OP_ADD;

    /* The translucent pipelines come from the recipe, which keeps the shader
     * modules for pipelines made later (translucent_pipeline). Transparent
     * modifier receivers (modifier_depth) evaluate the submitted volume
     * events at each fragment's own PVR depth, then discard the unselected
     * area. */
    g_translucent_recipe.stages[0] = stages[0];
    g_translucent_recipe.stages[1] = stages[1];
    g_translucent_recipe.binding = binding;
    std::memcpy(g_translucent_recipe.attrs, attrs, sizeof(attrs));
    g_translucent_recipe.vertex_input = vertex_input;
    g_translucent_recipe.assembly = assembly;
    g_translucent_recipe.viewport = viewport;
    g_translucent_recipe.scissor = scissor;
    g_translucent_recipe.viewport_state = viewport_state;
    g_translucent_recipe.raster = raster;
    g_translucent_recipe.ms = ms;
    g_translucent_recipe.depth_state = depth_state;
    std::memcpy(g_translucent_recipe.blend_att, blend_atts, sizeof(blend_atts));
    g_translucent_recipe.blend = blend;
    g_translucent_recipe.pipe = pipe;
    g_vert_module = vert_module;
    g_frag_module = frag_module;
    g_modifier_frag_module = modifier_frag_module;
    const uint32_t src = PVR_BLEND_SRCALPHA;
    const uint32_t dst = PVR_BLEND_INVSRCALPHA;
    ok = ok && create_translucent_pipeline(TranslucentVariant::test, src, dst, 0u,
                                           &g_translucent_pipeline);
    ok = ok && create_translucent_pipeline(TranslucentVariant::test_gequal,
                                           src, dst, 0u,
                                           &g_translucent_gequal_pipeline);
    ok = ok && create_translucent_pipeline(
        TranslucentVariant::write, src, dst, 0u,
        &g_translucent_depth_write_pipeline);
    ok = ok && create_translucent_pipeline(
        TranslucentVariant::write_gequal, src, dst, 0u,
        &g_translucent_depth_write_gequal_pipeline);
    ok = ok && create_translucent_pipeline(
        TranslucentVariant::no_test, src, dst, 0u,
        &g_translucent_no_depth_test_pipeline);
    ok = ok && create_translucent_pipeline(
        TranslucentVariant::modifier_depth, src, dst, 0u,
        &g_modifier_translucent_depth_pipeline);
    stages[1].module = frag_module;

    /* Opaque modifier volumes use two stencil bits, matching the PVR's
     * per-pixel state machine: bit 1 is the current volume result and bit 0
     * is the accumulated area-1 result. */
    depth_state.depthTestEnable = VK_TRUE;
    depth_state.depthWriteEnable = VK_FALSE;
    depth_state.depthCompareOp = VK_COMPARE_OP_GREATER;
    depth_state.stencilTestEnable = VK_TRUE;
    depth_state.front.failOp = VK_STENCIL_OP_KEEP;
    depth_state.front.passOp = VK_STENCIL_OP_INVERT;
    depth_state.front.depthFailOp = VK_STENCIL_OP_KEEP;
    depth_state.front.compareOp = VK_COMPARE_OP_ALWAYS;
    depth_state.front.compareMask = 0x02u;
    depth_state.front.writeMask = 0x02u;
    depth_state.front.reference = 0u;
    depth_state.back = depth_state.front;
    blend_att.colorWriteMask = 0u;
    blend_att.blendEnable = VK_FALSE;
    ok = ok && vkCreateGraphicsPipelines(
        g_device, VK_NULL_HANDLE, 1u, &pipe, nullptr,
        &g_modifier_xor_pipeline) == VK_SUCCESS;

    depth_state.front.passOp = VK_STENCIL_OP_REPLACE;
    depth_state.front.reference = 0x02u;
    depth_state.back = depth_state.front;
    ok = ok && vkCreateGraphicsPipelines(
        g_device, VK_NULL_HANDLE, 1u, &pipe, nullptr,
        &g_modifier_or_pipeline) == VK_SUCCESS;

    /* Inclusion computes summary |= current. The reference value selects
     * current (bit 1) and writes one to summary (bit 0). */
    depth_state.depthTestEnable = VK_FALSE;
    depth_state.front.compareOp = VK_COMPARE_OP_EQUAL;
    depth_state.front.compareMask = 0x02u;
    depth_state.front.writeMask = 0x01u;
    depth_state.front.reference = 0x03u;
    depth_state.front.passOp = VK_STENCIL_OP_REPLACE;
    depth_state.back = depth_state.front;
    ok = ok && vkCreateGraphicsPipelines(
        g_device, VK_NULL_HANDLE, 1u, &pipe, nullptr,
        &g_modifier_include_pipeline) == VK_SUCCESS;

    /* Exclusion computes summary &= !current. */
    depth_state.front.reference = 0x02u;
    depth_state.front.passOp = VK_STENCIL_OP_ZERO;
    depth_state.back = depth_state.front;
    ok = ok && vkCreateGraphicsPipelines(
        g_device, VK_NULL_HANDLE, 1u, &pipe, nullptr,
        &g_modifier_exclude_pipeline) == VK_SUCCESS;

    depth_state.front.compareOp = VK_COMPARE_OP_ALWAYS;
    depth_state.front.compareMask = 0x02u;
    depth_state.front.writeMask = 0x02u;
    depth_state.front.reference = 0u;
    depth_state.front.passOp = VK_STENCIL_OP_ZERO;
    depth_state.back = depth_state.front;
    ok = ok && vkCreateGraphicsPipelines(
        g_device, VK_NULL_HANDLE, 1u, &pipe, nullptr,
        &g_modifier_clear_current_pipeline) == VK_SUCCESS;

    /* Re-shade only the visible area-1 fragments of opaque receivers. */
    depth_state.depthTestEnable = VK_TRUE;
    depth_state.depthCompareOp = VK_COMPARE_OP_EQUAL;
    depth_state.front.compareOp = VK_COMPARE_OP_EQUAL;
    depth_state.front.compareMask = 0x01u;
    depth_state.front.writeMask = 0u;
    depth_state.front.reference = 0x01u;
    depth_state.front.passOp = VK_STENCIL_OP_KEEP;
    depth_state.back = depth_state.front;
    blend_att.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    blend_att.blendEnable = VK_FALSE;
    ok = ok && vkCreateGraphicsPipelines(
        g_device, VK_NULL_HANDLE, 1u, &pipe, nullptr,
        &g_modifier_opaque_receiver_pipeline) == VK_SUCCESS;

    /* Keep the old screen-space mask on a separate bit for translucent
     * receivers, whose per-layer classification needs a future event path. */
    depth_state.depthTestEnable = VK_FALSE;
    depth_state.front.compareOp = VK_COMPARE_OP_ALWAYS;
    depth_state.front.compareMask = 0x04u;
    depth_state.front.writeMask = 0x04u;
    depth_state.front.reference = 0x04u;
    depth_state.front.passOp = VK_STENCIL_OP_REPLACE;
    depth_state.back = depth_state.front;
    blend_att.colorWriteMask = 0u;
    ok = ok && vkCreateGraphicsPipelines(
        g_device, VK_NULL_HANDLE, 1u, &pipe, nullptr,
        &g_modifier_legacy_include_pipeline) == VK_SUCCESS;

    depth_state.front.passOp = VK_STENCIL_OP_ZERO;
    depth_state.back = depth_state.front;
    ok = ok && vkCreateGraphicsPipelines(
        g_device, VK_NULL_HANDLE, 1u, &pipe, nullptr,
        &g_modifier_legacy_exclude_pipeline) == VK_SUCCESS;

    depth_state.depthTestEnable = VK_TRUE;
    depth_state.depthCompareOp = VK_COMPARE_OP_GREATER;
    depth_state.front.compareOp = VK_COMPARE_OP_EQUAL;
    depth_state.front.compareMask = 0x04u;
    depth_state.front.writeMask = 0u;
    depth_state.front.reference = 0x04u;
    depth_state.front.passOp = VK_STENCIL_OP_KEEP;
    depth_state.back = depth_state.front;
    blend_att.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    blend_att.blendEnable = VK_TRUE;
    ok = ok && vkCreateGraphicsPipelines(
        g_device, VK_NULL_HANDLE, 1u, &pipe, nullptr,
        &g_modifier_translucent_receiver_pipeline) == VK_SUCCESS;

    vkDestroyShaderModule(g_device, punch_frag_module, nullptr);
    return ok;
}

bool create_draw_resources()
{
    g_offscreen_capture = offscreen_capture_requested();
    if ((!g_offscreen_capture && !create_swapchain()) ||
        (g_offscreen_capture && !create_offscreen_color_resources()) ||
        !create_depth_resources() || !create_acc2_resources() ||
        !create_render_pipeline() ||
        !create_translucent_modifier_buffer() || !create_fog_buffer()) {
        return false;
    }
    VkCommandPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool.queueFamilyIndex = g_graphics_queue_family;
    pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    if (vkCreateCommandPool(g_device, &pool, nullptr, &g_command_pool) != VK_SUCCESS) {
        return false;
    }
    g_command_buffers.resize(g_framebuffers.size());
    VkCommandBufferAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    alloc.commandPool = g_command_pool;
    alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    alloc.commandBufferCount = static_cast<uint32_t>(g_command_buffers.size());
    if (vkAllocateCommandBuffers(g_device, &alloc, g_command_buffers.data()) != VK_SUCCESS) {
        return false;
    }
    VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    const bool sync_created =
        vkCreateSemaphore(g_device, &sem, nullptr, &g_image_available) == VK_SUCCESS &&
        vkCreateSemaphore(g_device, &sem, nullptr, &g_render_finished) == VK_SUCCESS &&
        vkCreateFence(g_device, &fence, nullptr, &g_in_flight) == VK_SUCCESS;
    return sync_created && create_builtin_textures();
}

bool ensure_vertex_buffer(size_t vertex_count)
{
    const size_t bytes = vertex_count * sizeof(PcVertex);
    if (bytes == 0u) {
        return true;
    }
    if (g_vertex_buffer != VK_NULL_HANDLE && g_vertex_capacity >= bytes) {
        return true;
    }
    if (g_vertex_buffer != VK_NULL_HANDLE) {
        vkDestroyBuffer(g_device, g_vertex_buffer, nullptr);
        vkFreeMemory(g_device, g_vertex_memory, nullptr);
    }
    VkBufferCreateInfo buffer{};
    buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer.size = bytes;
    buffer.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(g_device, &buffer, nullptr, &g_vertex_buffer) != VK_SUCCESS) {
        return false;
    }
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(g_device, g_vertex_buffer, &req);
    VkMemoryAllocateInfo mem{};
    mem.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mem.allocationSize = req.size;
    mem.memoryTypeIndex = find_memory_type(
        req.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (vkAllocateMemory(g_device, &mem, nullptr, &g_vertex_memory) != VK_SUCCESS) {
        return false;
    }
    vkBindBufferMemory(g_device, g_vertex_buffer, g_vertex_memory, 0u);
    g_vertex_capacity = bytes;
    return true;
}

bool upload_translucent_modifiers(
    const std::vector<GpuModifierTriangle> &modifiers)
{
    if (modifiers.size() >
        enj_host_limits::translucent_modifier_triangles) {
        std::fprintf(stderr,
                     "pc-enDjinn: translucent modifier triangle overflow "
                     "(%zu > %zu); frame rejected\n",
                     modifiers.size(),
                     enj_host_limits::translucent_modifier_triangles);
        return false;
    }
    if (modifiers.empty()) {
        return true;
    }
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(modifiers.size()) *
        sizeof(GpuModifierTriangle);
    void *mapped = nullptr;
    if (vkMapMemory(g_device, g_translucent_modifier_memory, 0u, bytes, 0u,
                    &mapped) != VK_SUCCESS) {
        return false;
    }
    std::memcpy(mapped, modifiers.data(), static_cast<size_t>(bytes));
    vkUnmapMemory(g_device, g_translucent_modifier_memory);
    return true;
}

bool upload_fog()
{
    const enj_host_pvr::FogState &state = enj_host_pvr::fog();
    GpuFog fog{};
    for (uint32_t i = 0u; i < 128u; i++) {
        fog.table[i] = state.table[i];
    }
    const auto unpack = [](uint32_t rgb, float out[4]) {
        out[0] = static_cast<float>((rgb >> 16u) & 0xffu) / 255.0f;
        out[1] = static_cast<float>((rgb >> 8u) & 0xffu) / 255.0f;
        out[2] = static_cast<float>(rgb & 0xffu) / 255.0f;
        out[3] = 1.0f;
    };
    unpack(state.table_color, fog.table_color);
    unpack(state.vertex_color, fog.vertex_color);
    fog.scale = enj_host_pvr::fog_scale(state.density);
    void *mapped = nullptr;
    if (vkMapMemory(g_device, g_fog_memory, 0u, sizeof(fog), 0u, &mapped) !=
        VK_SUCCESS) {
        return false;
    }
    std::memcpy(mapped, &fog, sizeof(fog));
    vkUnmapMemory(g_device, g_fog_memory);
    return true;
}

bool draw_frame(const FrameDrawData &frame)
{
    if (g_device == VK_NULL_HANDLE || (!g_offscreen_capture && g_swapchain == VK_NULL_HANDLE) ||
        g_opaque_pipeline == VK_NULL_HANDLE ||
        g_opaque_no_depth_write_pipeline == VK_NULL_HANDLE ||
        g_opaque_no_depth_test_pipeline == VK_NULL_HANDLE ||
        g_punch_through_no_depth_test_pipeline == VK_NULL_HANDLE ||
        g_translucent_no_depth_test_pipeline == VK_NULL_HANDLE ||
        g_punch_through_pipeline == VK_NULL_HANDLE ||
        g_punch_through_no_depth_write_pipeline == VK_NULL_HANDLE ||
        g_translucent_pipeline == VK_NULL_HANDLE ||
        g_modifier_translucent_depth_pipeline == VK_NULL_HANDLE ||
        g_modifier_xor_pipeline == VK_NULL_HANDLE ||
        g_modifier_or_pipeline == VK_NULL_HANDLE ||
        g_modifier_include_pipeline == VK_NULL_HANDLE ||
        g_modifier_exclude_pipeline == VK_NULL_HANDLE ||
        g_modifier_clear_current_pipeline == VK_NULL_HANDLE ||
        g_modifier_opaque_receiver_pipeline == VK_NULL_HANDLE ||
        g_modifier_legacy_include_pipeline == VK_NULL_HANDLE ||
        g_modifier_legacy_exclude_pipeline == VK_NULL_HANDLE ||
        g_modifier_translucent_receiver_pipeline == VK_NULL_HANDLE ||
        g_command_buffers.empty()) {
        set_window_title("pc-enDjinn - draw unavailable");
        return false;
    }
    /* Palette and texture refreshes can replace images used by the preceding
     * frame, so wait before mutating either cache.  Keep the fence signalled
     * until every fallible preparation step has completed. */
    uint64_t phase_ns = timing_now_ns();
    if (vkWaitForFences(g_device, 1u, &g_in_flight, VK_TRUE, UINT64_MAX) !=
        VK_SUCCESS) {
        set_window_title("pc-enDjinn - frame fence wait failed");
        return false;
    }
    g_frame_timing_pending.fence_ns = timing_now_ns() - phase_ns;
    phase_ns = timing_now_ns();
    if (!update_palette_texture()) {
        set_window_title("pc-enDjinn - palette upload failed");
        return false;
    }
    for (int pass = 0; pass < 2; pass++) {
        g_texture_descriptors_full = false;
        for (const DrawBatch &batch : frame.batches) {
            if (batch.textured && gpu_texture_for(batch) == nullptr &&
                !g_texture_descriptors_full) {
                std::fprintf(stderr, "pc-enDjinn: texture decode/upload failed\n");
            }
        }
        if (!g_texture_descriptors_full) {
            break;
        }
        /* The fence above has the last frame done: nothing uses the cache. */
        std::fprintf(stderr, "pc-enDjinn: texture cache full, starting it again\n");
        if (!reset_texture_cache()) {
            set_window_title("pc-enDjinn - texture cache reset failed");
            return false;
        }
    }
    g_frame_timing_pending.texture_ns = timing_now_ns() - phase_ns;
    phase_ns = timing_now_ns();
    uint32_t image_index = 0u;
    if (!g_offscreen_capture) {
        VkResult acquire = vkAcquireNextImageKHR(
            g_device, g_swapchain, UINT64_MAX, g_image_available, VK_NULL_HANDLE, &image_index);
        if (acquire == VK_ERROR_OUT_OF_DATE_KHR) {
            return recreate_draw_resources();
        }
        if (acquire != VK_SUCCESS && acquire != VK_SUBOPTIMAL_KHR) {
            set_window_title("pc-enDjinn - vkAcquireNextImageKHR failed");
            return false;
        }
    }

    g_frame_timing_pending.acquire_ns = timing_now_ns() - phase_ns;
    phase_ns = timing_now_ns();
    if (!ensure_vertex_buffer(frame.vertices.size())) {
        set_window_title("pc-enDjinn - vertex buffer failed");
        return false;
    }
    if (!frame.vertices.empty()) {
        void *mapped = nullptr;
        const VkDeviceSize bytes =
            static_cast<VkDeviceSize>(frame.vertices.size() * sizeof(PcVertex));
        if (vkMapMemory(g_device, g_vertex_memory, 0u, bytes, 0u, &mapped) != VK_SUCCESS) {
            set_window_title("pc-enDjinn - vertex map failed");
            return false;
        }
        std::memcpy(mapped, frame.vertices.data(), static_cast<size_t>(bytes));
        vkUnmapMemory(g_device, g_vertex_memory);
    }
    if (!upload_translucent_modifiers(frame.translucent_modifiers)) {
        set_window_title("pc-enDjinn - translucent modifier upload failed");
        return false;
    }
    if (!upload_fog()) {
        set_window_title("pc-enDjinn - fog upload failed");
        return false;
    }

    g_frame_timing_pending.vertex_ns = timing_now_ns() - phase_ns;
    phase_ns = timing_now_ns();
    const char *const requested_screenshot = screenshot_path();
    const bool capture_screenshot = requested_screenshot != nullptr &&
        (g_offscreen_capture || g_swapchain_readback_supported);
    VkBuffer screenshot_buffer = VK_NULL_HANDLE;
    VkDeviceMemory screenshot_memory = VK_NULL_HANDLE;
    const VkDeviceSize screenshot_bytes =
        static_cast<VkDeviceSize>(g_extent.width) * g_extent.height * 4u;
    if (capture_screenshot &&
        !create_readback_buffer(screenshot_bytes, screenshot_buffer,
                                screenshot_memory)) {
        std::fprintf(stderr, "pc-enDjinn: screenshot readback allocation failed\n");
        return false;
    }

    VkCommandBuffer cmd = g_command_buffers[image_index];
    vkResetCommandBuffer(cmd, 0u);
    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    if (vkBeginCommandBuffer(cmd, &begin) != VK_SUCCESS) {
        if (screenshot_buffer != VK_NULL_HANDLE) {
            vkDestroyBuffer(g_device, screenshot_buffer, nullptr);
            vkFreeMemory(g_device, screenshot_memory, nullptr);
        }
        set_window_title("pc-enDjinn - command begin failed");
        return false;
    }
    if (g_offscreen_capture && !g_offscreen_color_initialized) {
        VkImageMemoryBarrier initialize{};
        initialize.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        initialize.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        initialize.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        initialize.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        initialize.image = g_offscreen_color_image;
        initialize.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        initialize.subresourceRange.levelCount = 1u;
        initialize.subresourceRange.layerCount = 1u;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0u,
                             0u, nullptr, 0u, nullptr, 1u, &initialize);
        g_offscreen_color_initialized = true;
    }
    VkClearValue clears[3]{}; // the frame, depth, acc2 (zero)
    clears[0].color.float32[0] = 0.0f;
    clears[0].color.float32[1] = 0.0f;
    clears[0].color.float32[2] = 0.0f;
    clears[0].color.float32[3] = 1.0f;
    clears[1].depthStencil = {0.0f, 0u};
    VkRenderPassBeginInfo pass{};
    pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    pass.renderPass = g_render_pass;
    pass.framebuffer = g_framebuffers[image_index];
    pass.renderArea.extent = g_extent;
    pass.clearValueCount = 3u;
    pass.pClearValues = clears;
    vkCmdBeginRenderPass(cmd, &pass, VK_SUBPASS_CONTENTS_INLINE);
    VkClearAttachment content_clear{};
    content_clear.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    content_clear.colorAttachment = 0u;
    content_clear.clearValue.color.float32[0] = g_bg_color[0];
    content_clear.clearValue.color.float32[1] = g_bg_color[1];
    content_clear.clearValue.color.float32[2] = g_bg_color[2];
    content_clear.clearValue.color.float32[3] = 1.0f;
    VkClearRect content_clear_rect{};
    content_clear_rect.rect = g_content_rect;
    content_clear_rect.layerCount = 1u;
    vkCmdClearAttachments(cmd, 1u, &content_clear, 1u, &content_clear_rect);
    if (!frame.vertices.empty()) {
        VkDeviceSize offset = 0u;
        vkCmdBindVertexBuffers(cmd, 0u, 1u, &g_vertex_buffer, &offset);
        uint32_t opaque_volume_first_vertex = UINT32_MAX;
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                g_pipeline_layout, 1u, 1u, &g_acc2_set, 0u,
                                nullptr);
        /* How the last translucent face used the acc2 buffer: a face that
         * reads it after one that wrote it, or writes it after one that read
         * it, waits for the other. */
        uint32_t acc2_last = 0u;
        for (const DrawBatch &batch : frame.batches) {
            const uint32_t acc2 = batch.list == PVR_LIST_TR_POLY &&
                    !batch.modifier_receiver && !batch.modifier_volume
                ? batch.acc2 & 3u
                : 0u;
            if (acc2 == (enj_host_pvr::acc2_dst | enj_host_pvr::acc2_src)) {
                continue; /* the acc2 buffer onto itself: nothing, as on the PVR */
            }
            if (acc2 != 0u) {
                if (acc2_last != 0u && acc2_last != acc2) {
                    VkMemoryBarrier barrier{};
                    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
                    barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                    barrier.dstAccessMask = VK_ACCESS_INPUT_ATTACHMENT_READ_BIT |
                        VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                    vkCmdPipelineBarrier(
                        cmd,
                        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                        VK_DEPENDENCY_BY_REGION_BIT, 1u, &barrier, 0u, nullptr,
                        0u, nullptr);
                }
                acc2_last = acc2;
            }
            const bool opaque_modifier_volume =
                batch.modifier_volume && batch.list == PVR_LIST_OP_MOD;
            if (opaque_modifier_volume &&
                opaque_volume_first_vertex == UINT32_MAX) {
                opaque_volume_first_vertex = batch.first_vertex;
            }
            VkPipeline pipeline = g_opaque_pipeline;
            if (!batch.depth_test) {
                pipeline = batch.list == PVR_LIST_TR_POLY
                    ? translucent_pipeline(
                          TranslucentVariant::no_test,
                          g_translucent_no_depth_test_pipeline,
                          batch.blend_src, batch.blend_dst, acc2)
                    : batch.alpha_cutout || batch.list == PVR_LIST_PT_POLY
                    ? g_punch_through_no_depth_test_pipeline
                    : g_opaque_no_depth_test_pipeline;
            } else if (batch.modifier_volume) {
                if (opaque_modifier_volume) {
                    /* A non-final modifier instruction denotes the PVR's
                     * open/planar OR mode. Closed volumes, including their
                     * final polygon, use parity/XOR. */
                    pipeline = !batch.modifier_volume_last &&
                            batch.modifier_mode != PVR_MODIFIER_OTHER_POLY
                        ? g_modifier_or_pipeline
                        : g_modifier_xor_pipeline;
                } else {
                    pipeline = batch.modifier_mode ==
                            PVR_MODIFIER_EXCLUDE_LAST_POLY
                        ? g_modifier_legacy_exclude_pipeline
                        : g_modifier_legacy_include_pipeline;
                }
            } else if (batch.modifier && batch.list == PVR_LIST_OP_POLY) {
                pipeline = g_modifier_opaque_receiver_pipeline;
            } else if (batch.modifier_receiver &&
                       batch.list == PVR_LIST_TR_POLY) {
                pipeline = translucent_pipeline(
                    TranslucentVariant::modifier_depth,
                    g_modifier_translucent_depth_pipeline, batch.blend_src,
                    batch.blend_dst);
            } else if ((batch.alpha_cutout && batch.list != PVR_LIST_TR_POLY) ||
                       batch.list == PVR_LIST_PT_POLY) {
                /* KOS's gen.alpha on a translucent face only lets its alpha
                 * count (TSP UseAlpha): it blends, it is not cut out. */
                const bool gequal = batch.depth_cmp == PVR_DEPTHCMP_GEQUAL;
                pipeline = batch.depth_write
                    ? (gequal ? g_punch_through_gequal_pipeline
                              : g_punch_through_pipeline)
                    : (gequal ? g_punch_through_no_depth_write_gequal_pipeline
                              : g_punch_through_no_depth_write_pipeline);
            } else if (batch.list == PVR_LIST_TR_POLY) {
                const bool gequal = batch.depth_cmp == PVR_DEPTHCMP_GEQUAL;
                const bool write = !g_translucent_autosort && batch.depth_write;
                pipeline = translucent_pipeline(
                    write ? (gequal ? TranslucentVariant::write_gequal
                                    : TranslucentVariant::write)
                          : (gequal ? TranslucentVariant::test_gequal
                                    : TranslucentVariant::test),
                    write ? (gequal ? g_translucent_depth_write_gequal_pipeline
                                    : g_translucent_depth_write_pipeline)
                          : (gequal ? g_translucent_gequal_pipeline
                                    : g_translucent_pipeline),
                    batch.blend_src, batch.blend_dst, acc2);
            } else if (!batch.depth_write) {
                pipeline = batch.depth_cmp == PVR_DEPTHCMP_GEQUAL
                    ? g_opaque_no_depth_write_gequal_pipeline
                    : g_opaque_no_depth_write_pipeline;
            } else if (batch.depth_cmp == PVR_DEPTHCMP_GEQUAL) {
                pipeline = g_opaque_gequal_pipeline;
            }
            GpuTexture *texture = gpu_texture_for(batch);
            const VkDescriptorSet descriptor = texture == nullptr
                ? g_default_texture_descriptor
                : texture->descriptor;
            TexturePush push{};
            push.indexed = texture != nullptr && texture->indexed ? 1u : 0u;
            push.palette_base = batch.palette_base;
            push.filter_mode = static_cast<uint32_t>(batch.texture_filter);
            push.texture_mode = texture != nullptr ? batch.texture_mode
                                                   : PVR_TXRENV_MODULATEALPHA;
            push.modifier_count = static_cast<uint32_t>(
                frame.translucent_modifiers.size());
            push.fog_type = batch.fog_type;
            push.modifier_area = batch.modifier_receiver &&
                    batch.list == PVR_LIST_TR_POLY
                ? (batch.modifier ? 2u : 1u)
                : 0u;
            push.acc2_source = acc2 == enj_host_pvr::acc2_src ? 1u : 0u;
            const auto draw = [&](VkPipeline selected, uint32_t first,
                                  uint32_t count) {
                if (count == 0u) {
                    return;
                }
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                  selected);
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                        g_pipeline_layout, 0u, 1u,
                                        &descriptor, 0u, nullptr);
                vkCmdPushConstants(cmd, g_pipeline_layout,
                                   VK_SHADER_STAGE_FRAGMENT_BIT, 0u,
                                   sizeof(push), &push);
                vkCmdDraw(cmd, count, 1u, first, 0u);
            };
            draw(pipeline, batch.first_vertex, batch.vertex_count);

            if (opaque_modifier_volume && batch.modifier_volume_last) {
                const uint32_t volume_end =
                    batch.first_vertex + batch.vertex_count;
                const uint32_t volume_vertex_count =
                    opaque_volume_first_vertex == UINT32_MAX ||
                            volume_end < opaque_volume_first_vertex
                        ? 0u
                        : volume_end - opaque_volume_first_vertex;
                draw(batch.modifier_mode == PVR_MODIFIER_EXCLUDE_LAST_POLY
                         ? g_modifier_exclude_pipeline
                         : g_modifier_include_pipeline,
                     opaque_volume_first_vertex, volume_vertex_count);
                draw(g_modifier_clear_current_pipeline,
                     opaque_volume_first_vertex, volume_vertex_count);
                opaque_volume_first_vertex = UINT32_MAX;
            }
        }
    }
    vkCmdEndRenderPass(cmd);
    if (g_offscreen_capture) {
        if (capture_screenshot) {
            VkImageMemoryBarrier to_transfer{};
            to_transfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            to_transfer.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            to_transfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            to_transfer.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            to_transfer.image = g_offscreen_color_image;
            to_transfer.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            to_transfer.subresourceRange.levelCount = 1u;
            to_transfer.subresourceRange.layerCount = 1u;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT, 0u,
                                 0u, nullptr, 0u, nullptr, 1u, &to_transfer);
            VkBufferImageCopy copy{};
            copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            copy.imageSubresource.layerCount = 1u;
            copy.imageExtent = {g_extent.width, g_extent.height, 1u};
            vkCmdCopyImageToBuffer(cmd, g_offscreen_color_image,
                                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                   screenshot_buffer, 1u, &copy);
            VkImageMemoryBarrier restore{};
            restore.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            restore.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            restore.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            restore.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            restore.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            restore.image = g_offscreen_color_image;
            restore.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            restore.subresourceRange.levelCount = 1u;
            restore.subresourceRange.layerCount = 1u;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0u,
                                 0u, nullptr, 0u, nullptr, 1u, &restore);
        }
    } else {
        VkImageMemoryBarrier after_render{};
        after_render.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        after_render.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        after_render.newLayout = capture_screenshot
            ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
            : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        after_render.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        after_render.dstAccessMask = capture_screenshot
            ? VK_ACCESS_TRANSFER_READ_BIT : 0u;
        after_render.image = g_swapchain_images[image_index];
        after_render.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        after_render.subresourceRange.levelCount = 1u;
        after_render.subresourceRange.layerCount = 1u;
        vkCmdPipelineBarrier(
            cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            capture_screenshot ? VK_PIPELINE_STAGE_TRANSFER_BIT
                               : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
            0u, 0u, nullptr, 0u, nullptr, 1u, &after_render);
        if (capture_screenshot) {
            VkBufferImageCopy copy{};
            copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            copy.imageSubresource.layerCount = 1u;
            copy.imageExtent = {g_extent.width, g_extent.height, 1u};
            vkCmdCopyImageToBuffer(cmd, g_swapchain_images[image_index],
                                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                   screenshot_buffer, 1u, &copy);
            VkImageMemoryBarrier to_present{};
            to_present.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            to_present.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            to_present.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            to_present.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            to_present.image = g_swapchain_images[image_index];
            to_present.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            to_present.subresourceRange.levelCount = 1u;
            to_present.subresourceRange.layerCount = 1u;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0u,
                                 0u, nullptr, 0u, nullptr, 1u, &to_present);
        }
    }
    if (vkEndCommandBuffer(cmd) != VK_SUCCESS) {
        if (screenshot_buffer != VK_NULL_HANDLE) {
            vkDestroyBuffer(g_device, screenshot_buffer, nullptr);
            vkFreeMemory(g_device, screenshot_memory, nullptr);
        }
        set_window_title("pc-enDjinn - command end failed");
        return false;
    }

    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.waitSemaphoreCount = g_offscreen_capture ? 0u : 1u;
    submit.pWaitSemaphores = g_offscreen_capture ? nullptr : &g_image_available;
    submit.pWaitDstStageMask = g_offscreen_capture ? nullptr : &wait_stage;
    submit.commandBufferCount = 1u;
    submit.pCommandBuffers = &cmd;
    submit.signalSemaphoreCount = g_offscreen_capture ? 0u : 1u;
    submit.pSignalSemaphores = g_offscreen_capture ? nullptr : &g_render_finished;
    if (vkResetFences(g_device, 1u, &g_in_flight) != VK_SUCCESS) {
        if (screenshot_buffer != VK_NULL_HANDLE) {
            vkDestroyBuffer(g_device, screenshot_buffer, nullptr);
            vkFreeMemory(g_device, screenshot_memory, nullptr);
        }
        set_window_title("pc-enDjinn - frame fence reset failed");
        return false;
    }
    if (vkQueueSubmit(g_graphics_queue, 1u, &submit, g_in_flight) != VK_SUCCESS) {
        if (screenshot_buffer != VK_NULL_HANDLE) {
            vkDestroyBuffer(g_device, screenshot_buffer, nullptr);
            vkFreeMemory(g_device, screenshot_memory, nullptr);
        }
        set_window_title("pc-enDjinn - queue submit failed");
        return false;
    }
    g_frame_timing_pending.record_ns = timing_now_ns() - phase_ns;
    phase_ns = timing_now_ns();

    if (capture_screenshot) {
        vkWaitForFences(g_device, 1u, &g_in_flight, VK_TRUE, UINT64_MAX);
        const bool written = write_screenshot_ppm(
            requested_screenshot, screenshot_memory, screenshot_bytes);
        vkDestroyBuffer(g_device, screenshot_buffer, nullptr);
        vkFreeMemory(g_device, screenshot_memory, nullptr);
        if (!written) {
            std::fprintf(stderr, "pc-enDjinn: screenshot write failed\n");
        } else {
            std::fprintf(stderr, "pc-enDjinn: screenshot=%s\n", requested_screenshot);
            finish_screenshot_request();
        }
    } else if (requested_screenshot != nullptr) {
        std::fprintf(stderr, "pc-enDjinn: swapchain readback unsupported\n");
        finish_screenshot_request();
    }

    if (g_offscreen_capture) {
        return true;
    }
    VkPresentInfoKHR present{};
    present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    present.waitSemaphoreCount = 1u;
    present.pWaitSemaphores = &g_render_finished;
    present.swapchainCount = 1u;
    present.pSwapchains = &g_swapchain;
    present.pImageIndices = &image_index;
    const VkResult presented = vkQueuePresentKHR(g_graphics_queue, &present);
    g_frame_timing_pending.present_ns = timing_now_ns() - phase_ns;
    if (presented == VK_ERROR_OUT_OF_DATE_KHR || presented == VK_SUBOPTIMAL_KHR) {
        (void)recreate_draw_resources();
    }
    return true;
}

bool has_device_extension(VkPhysicalDevice device, const char *name)
{
    uint32_t count = 0u;
    if (vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr) != VK_SUCCESS) {
        return false;
    }
    std::vector<VkExtensionProperties> extensions(count);
    if (vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data()) !=
        VK_SUCCESS) {
        return false;
    }
    for (const VkExtensionProperties &extension : extensions) {
        if (std::strcmp(extension.extensionName, name) == 0) {
            return true;
        }
    }
    return false;
}

bool has_instance_extension(const char *name)
{
    uint32_t count = 0u;
    if (vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr) != VK_SUCCESS) {
        return false;
    }
    std::vector<VkExtensionProperties> extensions(count);
    if (vkEnumerateInstanceExtensionProperties(nullptr, &count, extensions.data()) !=
        VK_SUCCESS) {
        return false;
    }
    for (const VkExtensionProperties &extension : extensions) {
        if (std::strcmp(extension.extensionName, name) == 0) {
            return true;
        }
    }
    return false;
}

bool choose_graphics_device()
{
    uint32_t device_count = 0u;
    if (vkEnumeratePhysicalDevices(g_instance, &device_count, nullptr) != VK_SUCCESS ||
        device_count == 0u) {
        return false;
    }
    std::vector<VkPhysicalDevice> devices(device_count);
    if (vkEnumeratePhysicalDevices(g_instance, &device_count, devices.data()) != VK_SUCCESS) {
        return false;
    }
    for (VkPhysicalDevice device : devices) {
        uint32_t queue_count = 0u;
        vkGetPhysicalDeviceQueueFamilyProperties(device, &queue_count, nullptr);
        std::vector<VkQueueFamilyProperties> queues(queue_count);
        vkGetPhysicalDeviceQueueFamilyProperties(device, &queue_count, queues.data());
        for (uint32_t i = 0u; i < queue_count; i++) {
            VkBool32 present_supported = VK_FALSE;
            (void)vkGetPhysicalDeviceSurfaceSupportKHR(device, i, g_surface, &present_supported);
            if ((queues[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0u && present_supported) {
                g_physical_device = device;
                g_graphics_queue_family = i;
                return true;
            }
        }
    }
    return false;
}

bool create_vulkan_device()
{
    if (!choose_graphics_device()) {
        return false;
    }
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queue_info{};
    queue_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue_info.queueFamilyIndex = g_graphics_queue_family;
    queue_info.queueCount = 1u;
    queue_info.pQueuePriorities = &priority;

    std::vector<const char *> extensions;
    extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
#ifdef VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME
    if (has_device_extension(g_physical_device, VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME)) {
        extensions.push_back(VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME);
    }
#endif

    VkDeviceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    info.queueCreateInfoCount = 1u;
    info.pQueueCreateInfos = &queue_info;
    info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    info.ppEnabledExtensionNames = extensions.empty() ? nullptr : extensions.data();
    if (vkCreateDevice(g_physical_device, &info, nullptr, &g_device) != VK_SUCCESS) {
        return false;
    }
    vkGetDeviceQueue(g_device, g_graphics_queue_family, 0u, &g_graphics_queue);
    return true;
}

bool create_vulkan_context()
{
    if (g_instance != VK_NULL_HANDLE) {
        return true;
    }
    if (SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        std::fprintf(stderr, "pc-enDjinn: SDL_InitSubSystem failed: %s\n", SDL_GetError());
        return false;
    }
    /* A Vulkan surface still needs an SDL window on macOS, even when the
     * packet stream is rendered into our opt-in readback image.  Keep that
     * implementation detail out of the user's desktop for replay capture:
     * ENJ_OFFSCREEN_CAPTURE never acquires/presents a swapchain drawable.
     * Normal interactive launches retain SDL's visible-window default. */
    const Uint32 window_flags = SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE |
        SDL_WINDOW_ALLOW_HIGHDPI |
        (offscreen_capture_requested() ? SDL_WINDOW_HIDDEN : 0u);
    g_window = SDL_CreateWindow(
        "pc-enDjinn",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        g_last_window_width,
        g_last_window_height,
        window_flags);
    if (g_window == nullptr) {
        std::fprintf(stderr, "pc-enDjinn: SDL_CreateWindow failed: %s\n", SDL_GetError());
        return false;
    }
    /* A Terminal-launched Vulkan acceptance run may otherwise remain behind
     * its launcher window on macOS, leaving CAMetalLayer::nextDrawable()
     * indefinitely blocked.  Keep normal window focus unchanged; the replay
     * raster gate opts in explicitly and still renders through the ordinary
     * shimmed PVR swapchain path. */
    const char *const raise_window = std::getenv("ENJ_RAISE_WINDOW");
    if (!offscreen_capture_requested() && raise_window != nullptr &&
        std::strcmp(raise_window, "1") == 0) {
        SDL_ShowWindow(g_window);
        SDL_RaiseWindow(g_window);
    }
    SDL_AddEventWatch(pc_endjinn_event_watch, nullptr);
    set_window_title("pc-enDjinn - creating Vulkan instance");

    unsigned int sdl_extension_count = 0u;
    if (!SDL_Vulkan_GetInstanceExtensions(g_window, &sdl_extension_count, nullptr)) {
        std::fprintf(stderr, "pc-enDjinn: SDL_Vulkan_GetInstanceExtensions failed: %s\n",
            SDL_GetError());
        return false;
    }
    std::vector<const char *> extensions(sdl_extension_count);
    if (!SDL_Vulkan_GetInstanceExtensions(g_window, &sdl_extension_count, extensions.data())) {
        std::fprintf(stderr, "pc-enDjinn: SDL_Vulkan_GetInstanceExtensions failed: %s\n",
            SDL_GetError());
        return false;
    }

    VkInstanceCreateFlags flags = 0u;
#ifdef VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME
    if (has_instance_extension(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {
        extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
#endif

    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "pc-enDjinn";
    app.pEngineName = "enDjinn";
    app.apiVersion = VK_API_VERSION_1_1;

    VkInstanceCreateInfo instance_info{};
    instance_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    instance_info.flags = flags;
    instance_info.pApplicationInfo = &app;
    instance_info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    instance_info.ppEnabledExtensionNames = extensions.data();
    const VkResult instance_result = vkCreateInstance(&instance_info, nullptr, &g_instance);
    if (instance_result != VK_SUCCESS) {
        std::fprintf(stderr, "pc-enDjinn: vkCreateInstance failed: %d\n",
            static_cast<int>(instance_result));
        char title[128];
        std::snprintf(
            title,
            sizeof(title),
            "pc-enDjinn - vkCreateInstance failed %d",
            static_cast<int>(instance_result));
        set_window_title(title);
        return false;
    }
    if (!SDL_Vulkan_CreateSurface(g_window, g_instance, &g_surface)) {
        std::fprintf(stderr, "pc-enDjinn: SDL_Vulkan_CreateSurface failed: %s\n", SDL_GetError());
        set_window_title("pc-enDjinn - SDL_Vulkan_CreateSurface failed");
        return false;
    }
    if (!create_vulkan_device()) {
        std::fprintf(stderr, "pc-enDjinn: Vulkan device creation failed\n");
        set_window_title("pc-enDjinn - Vulkan device creation failed");
        return false;
    }
    if (!create_draw_resources()) {
        std::fprintf(stderr, "pc-enDjinn: Vulkan draw resource creation failed\n");
        set_window_title("pc-enDjinn - Vulkan draw resource creation failed");
        return false;
    }
    set_window_title("pc-enDjinn - Vulkan ready");
    return true;
}

}  // namespace

namespace pc_endjinn {

vid_mode_t *video_mode() { return &g_vid_mode; }

void pvr_set_presort_mode(bool presort) { g_translucent_autosort = !presort; }

uint64_t timer_ns_gettime64(void)
{
    const uint64_t counter = SDL_GetPerformanceCounter();
    const uint64_t frequency = SDL_GetPerformanceFrequency();
    if (frequency == 0u) {
        return 0u;
    }
    return (counter / frequency) * 1000000000ull +
           ((counter % frequency) * 1000000000ull) / frequency;
}

void vid_border_color(uint8_t r, uint8_t g, uint8_t b)
{
    (void)r;
    (void)g;
    (void)b;
}

void vid_set_mode(vid_display_mode_generic_t display_mode, vid_pixel_mode_t pixel_mode)
{
    (void)display_mode;
    (void)pixel_mode;
    g_vid_mode.width = 640;
    g_vid_mode.height = 480;
}

void pvr_init(const pvr_init_params_t *params)
{
    g_translucent_autosort = params == nullptr || params->autosort_disabled == 0u;
    g_fsaa_enabled = params != nullptr && params->fsaa_enabled != 0;
    if (!create_vulkan_context()) {
        std::fprintf(stderr, "pc-enDjinn: pvr_init failed\n");
    }
}

void pvr_shutdown(void)
{
    if (g_device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(g_device);
        destroy_frame_resources();
        vkDestroyDevice(g_device, nullptr);
        g_device = VK_NULL_HANDLE;
    }
    g_graphics_queue = VK_NULL_HANDLE;
    g_physical_device = VK_NULL_HANDLE;
    if (g_surface != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(g_instance, g_surface, nullptr);
        g_surface = VK_NULL_HANDLE;
    }
    if (g_instance != VK_NULL_HANDLE) {
        vkDestroyInstance(g_instance, nullptr);
        g_instance = VK_NULL_HANDLE;
    }
    if (g_window != nullptr) {
        SDL_DelEventWatch(pc_endjinn_event_watch, nullptr);
        SDL_DestroyWindow(g_window);
        g_window = nullptr;
    }
    enj_host_input_shutdown();
}

void pvr_set_bg_color(float r, float g, float b)
{
    g_bg_color[0] = clamp01(r);
    g_bg_color[1] = clamp01(g);
    g_bg_color[2] = clamp01(b);
}

void pvr_wait_ready(void) {}
void pvr_scene_begin(void)
{
    enj_host_pvr::scene_begin();
}

void pvr_scene_finish(void)
{
    update_window_mode();
    if (g_device == VK_NULL_HANDLE) {
        return;
    }
    const uint64_t scene_start_ns = timing_now_ns();
    g_frame_timing_pending = enj_pc_frame_timing{};
    const FrameDrawData frame = pc_endjinn::build_frame_draw_data(
        g_vid_mode, g_fsaa_enabled, g_translucent_autosort);
    g_frame_timing_pending.build_ns = timing_now_ns() - scene_start_ns;
    g_frame_timing_pending.primitives = enj_host_pvr::primitives().size();
    g_frame_timing_pending.vertices = frame.vertices.size();
    const char *const sort_diagnostics =
        std::getenv("ENJ_TRANSLUCENT_SORT_DIAGNOSTICS");
    if (sort_diagnostics != nullptr && std::strcmp(sort_diagnostics, "1") == 0 &&
        (g_presented_frames % 60u) == 0u) {
        const enj_host_translucent_sort::Diagnostics &diagnostics =
            frame.translucent_sort;
        std::fprintf(
            stderr,
            "pc-enDjinn: translucent-sort frame=%llu primitives=%zu "
            "modifier-triangles=%zu candidates=%zu dependencies=%zu "
            "unordered=%zu cycle-breaks=%zu average-fallback=%s\n",
            static_cast<unsigned long long>(g_presented_frames),
            diagnostics.primitive_count,
            frame.translucent_modifiers.size(),
            diagnostics.candidate_pairs,
            diagnostics.dependency_edges,
            diagnostics.unordered_pairs,
            diagnostics.cycle_breaks,
            diagnostics.average_depth_fallback ? "yes" : "no");
    }
    (void)draw_frame(frame);
    g_frame_timing_pending.total_ns = timing_now_ns() - scene_start_ns;
    g_frame_timing = g_frame_timing_pending;
    g_presented_frames++;
    if (g_window != nullptr && (g_presented_frames <= 3u || (g_presented_frames % 30u) == 0u)) {
        char title[128];
        std::snprintf(
            title,
            sizeof(title),
            "pc-enDjinn - pvr primitives %zu - vk verts %zu",
            enj_host_pvr::primitives().size(),
            frame.vertices.size());
        SDL_SetWindowTitle(g_window, title);
    }
}

uint64_t pvr_presented_frame_count(void)
{
    return g_presented_frames;
}

void frame_timing_get(enj_pc_frame_timing *out)
{
    if (out != nullptr) {
        *out = g_frame_timing;
    }
}

bool capture_next_frame(const char *path)
{
    if (path == nullptr || *path == '\0') {
        return false;
    }
    load_screenshot_request_from_environment();
    if (g_screenshot_pending) {
        return false;
    }
    g_screenshot_path = path;
    g_screenshot_frame = g_presented_frames;
    g_screenshot_pending = true;
    return true;
}

void pvr_list_begin(pvr_list_t list) { enj_host_pvr::list_begin(list); }
void pvr_list_finish(void) {}
void pvr_wait_render_done(void) {}
void pvr_set_pal_format(pvr_palfmt_t mode) {
    enj_host_pvr::palette_format(mode);
}

void *pvr_dr_target(void)
{
    return enj_host_pvr::dr_target();
}

void pvr_dr_commit(void *ptr)
{
    enj_host_pvr::dr_commit(ptr);
}

}  // namespace pc_endjinn
