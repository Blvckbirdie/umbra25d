#include "umbra/rhi/VulkanSwapchain.hpp"
#include "umbra/platform/Window.hpp"
#include "umbra/vfx/AmbientGpuParticles.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
#include <vulkan/vulkan.h>
#endif

namespace umbra::rhi {

// =============================================================================
// Pure, headless-testable Swapchain selection helpers (always compiled)
// =============================================================================

PresentModeKind choose_present_mode(
    std::span<const PresentModeKind> available,
    bool vsync) noexcept {
    if (vsync) {
        return PresentModeKind::Fifo;
    }
    bool has_immediate = false;
    for (const PresentModeKind mode : available) {
        if (mode == PresentModeKind::Mailbox) {
            return PresentModeKind::Mailbox;
        }
        if (mode == PresentModeKind::Immediate) {
            has_immediate = true;
        }
    }
    return has_immediate ? PresentModeKind::Immediate : PresentModeKind::Fifo;
}

std::pair<uint32_t, uint32_t> choose_swapchain_extent(
    uint32_t desired_w,
    uint32_t desired_h,
    uint32_t min_w,
    uint32_t min_h,
    uint32_t max_w,
    uint32_t max_h) noexcept {
    const uint32_t clamped_max_w = std::max(min_w, max_w);
    const uint32_t clamped_max_h = std::max(min_h, max_h);
    return {
        std::clamp(desired_w, min_w, clamped_max_w),
        std::clamp(desired_h, min_h, clamped_max_h)
    };
}

uint32_t choose_swapchain_image_count(
    uint32_t min_images,
    uint32_t max_images) noexcept {
    const uint32_t desired = min_images + 1U;
    if (max_images > 0U && desired > max_images) {
        return max_images;
    }
    return std::max(desired, 1U);
}

#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN

namespace {

using umbra::math::Aabb2D;
using umbra::math::Mat4;
using umbra::math::Vec2;
using umbra::math::Vec3;
using umbra::math::Vec4;
using umbra::math::clamp;
using umbra::math::kDegToRad;
using umbra::math::length;
using umbra::math::lerp;
using umbra::math::normalize;
using umbra::math::saturate;

// kMaxGpuPointLights defined in umbra::rhi (Rhi.hpp)
constexpr uint32_t kMaxCachedFlipbookAtlases = 16U;
constexpr uint32_t kLegacyTexelMaxVerticesPerSprite = 12000U; // 2,000 quads
constexpr uint32_t kLegacyTexelMaxVerticesPerFrame = 60000U;  // 10,000 quads

// Uses canonical BackdropPushConstants (64B) and TonemapPushConstants (64B) from Rhi.hpp.

struct alignas(16) SpritePushConstants {
    float cam_pos[2]{0.0f, 0.0f};
    float viewport_h = 10.0f;
    float aspect = 16.0f / 9.0f;
};
static_assert(sizeof(SpritePushConstants) == 16U);

// Uses canonical umbra::rhi::GpuPointLight (32B) and umbra::rhi::SceneLightingUBO (336B) from Rhi.hpp.

struct MeshVertex25D {
    float pos[3]{0.0f, 0.0f, 0.0f};
    float normal[3]{0.0f, 0.0f, 1.0f};
    float albedo_alpha[4]{1.0f, 1.0f, 1.0f, 1.0f};
    float drmo[4]{0.5f, 0.5f, 0.0f, 1.0f};
    float emissive[3]{0.0f, 0.0f, 0.0f};
    float rim_mask = 1.0f;
};
static_assert(sizeof(MeshVertex25D) == 72U);

struct SpriteVertex25D {
    float pos[3]{0.0f, 0.0f, 0.0f};
    float uv[2]{0.0f, 0.0f};
    float tint[4]{1.0f, 1.0f, 1.0f, 1.0f};
    float extra[4]{0.0f, 0.0f, 0.0f, 0.0f};
};
static_assert(sizeof(SpriteVertex25D) == 52U);

struct VfxVertex25D {
    float pos[3]{0.0f, 0.0f, 0.0f};
    float uv[2]{0.0f, 0.0f};
    float color_alpha[4]{1.0f, 1.0f, 1.0f, 1.0f};
    float vfx_mode = 0.0f;
};
static_assert(sizeof(VfxVertex25D) == 40U);

struct VkBufferResource {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* mapped = nullptr;
    VkDeviceSize size = 0U;
};

struct VkImageResource {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
};

struct CachedAtlasSlot {
    uint64_t atlas_id = 0U;
    uint64_t content_version = 0U;
    uint32_t width = 0U;
    uint32_t height = 0U;
    uint64_t last_used_frame = 0U;
    VkImageResource image{};
    VkImageResource normal_image{};
    VkDescriptorSet desc_set = VK_NULL_HANDLE;
    bool has_normal = false;
    bool uploaded = false;
    bool in_use = false;
};

struct FlipbookBatch {
    uint32_t atlas_slot = 0U;
    uint32_t first_vertex = 0U;
    uint32_t vertex_count = 0U;
    bool is_ui = false;
};

struct PendingAtlasUpload {
    uint32_t atlas_slot = 0U;
    uint32_t width = 0U;
    uint32_t height = 0U;
    VkDeviceSize staging_offset = 0U;
    bool is_normal = false;
};

struct FrameSyncData {
    VkCommandBuffer cmd_buf = VK_NULL_HANDLE;
    VkSemaphore image_available = VK_NULL_HANDLE;
    VkFence in_flight = VK_NULL_HANDLE;
    VkBufferResource ubo_buf{};
    VkDescriptorSet mesh_desc_set = VK_NULL_HANDLE;
    VkDescriptorSet tonemap_desc_set = VK_NULL_HANDLE;
    VkDescriptorSet hud_desc_set = VK_NULL_HANDLE;
    VkBufferResource mesh_vb{};
    VkBufferResource shadow_vb{};
    VkBufferResource vfx_vb{};
    VkBufferResource sprite_vb{};
    VkBufferResource atlas_staging{};
    VkBufferResource hud_staging{};
    VkImageResource hdr_img{};
    VkImageResource depth_img{};
    VkImageResource hud_img{};
    bool timestamps_written = false;
};

void warn_legacy_texel_cap_once(
    uint32_t sprite_w,
    uint32_t sprite_h,
    uint32_t per_sprite_cap,
    uint32_t per_frame_cap) noexcept {
    static std::atomic<bool> s_warned{false};
    if (!s_warned.exchange(true, std::memory_order_relaxed)) {
        std::cerr << "[Umbra25D][VulkanSwapchain] WARNING: Legacy texel-by-texel sprite vertex cap hit ("
                  << sprite_w << "x" << sprite_h
                  << ", caps: " << per_sprite_cap << " verts/sprite, "
                  << per_frame_cap << " verts/frame). "
                  << "Use FlipbookAtlas for large 2D sprites (6 verts/sprite).\n";
    }
}

[[nodiscard]] bool is_sprite_valid(const umbra::art::MultiLayerSprite25D* sprite) noexcept {
    if (sprite == nullptr || sprite->width == 0U || sprite->height == 0U) {
        return false;
    }
    const std::size_t expected =
        static_cast<std::size_t>(sprite->width) * static_cast<std::size_t>(sprite->height);
    return sprite->albedo_rgba.size() == expected &&
           sprite->normal_xyz.size() == expected &&
           sprite->drmo.size() == expected &&
           sprite->emissive_rgb.size() == expected;
}

[[nodiscard]] bool device_supports_swapchain_ext(VkPhysicalDevice phys) {
    uint32_t ext_count = 0U;
    if (vkEnumerateDeviceExtensionProperties(phys, nullptr, &ext_count, nullptr) != VK_SUCCESS ||
        ext_count == 0U) {
        return false;
    }
    std::vector<VkExtensionProperties> exts(ext_count);
    if (vkEnumerateDeviceExtensionProperties(phys, nullptr, &ext_count, exts.data()) != VK_SUCCESS) {
        return false;
    }
    for (const VkExtensionProperties& ext : exts) {
        if (std::strcmp(ext.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool find_queue_families(
    VkPhysicalDevice phys,
    VkSurfaceKHR surface,
    uint32_t& out_graphics,
    uint32_t& out_present) {
    uint32_t count = 0U;
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &count, nullptr);
    if (count == 0U) {
        return false;
    }
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &count, families.data());

    bool found_graphics = false;
    bool found_present = false;
    for (uint32_t i = 0U; i < count; ++i) {
        const bool has_graphics = (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0U;
        VkBool32 has_present = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(phys, i, surface, &has_present);

        if (has_graphics && has_present == VK_TRUE) {
            out_graphics = i;
            out_present = i;
            return true;
        }
        if (has_graphics && !found_graphics) {
            out_graphics = i;
            found_graphics = true;
        }
        if (has_present == VK_TRUE && !found_present) {
            out_present = i;
            found_present = true;
        }
    }
    return found_graphics && found_present;
}

[[nodiscard]] int score_swapchain_device(
    VkPhysicalDevice phys,
    VkSurfaceKHR surface,
    uint32_t& out_graphics,
    uint32_t& out_present,
    std::string& out_name) {
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(phys, &props);
    if (props.apiVersion < VK_API_VERSION_1_3) {
        return -1;
    }

    VkPhysicalDeviceVulkan13Features vk13{};
    vk13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    VkPhysicalDeviceFeatures2 f2{};
    f2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    f2.pNext = &vk13;
    vkGetPhysicalDeviceFeatures2(phys, &f2);
    if (vk13.dynamicRendering != VK_TRUE || vk13.synchronization2 != VK_TRUE) {
        return -1;
    }

    if (!device_supports_swapchain_ext(phys)) {
        return -1;
    }

    uint32_t gfx = 0U;
    uint32_t pres = 0U;
    if (!find_queue_families(phys, surface, gfx, pres)) {
        return -1;
    }

    uint32_t fmt_count = 0U;
    uint32_t mode_count = 0U;
    vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface, &fmt_count, nullptr);
    vkGetPhysicalDeviceSurfacePresentModesKHR(phys, surface, &mode_count, nullptr);
    if (fmt_count == 0U || mode_count == 0U) {
        return -1;
    }

    out_graphics = gfx;
    out_present = pres;
    out_name = props.deviceName;

    switch (props.deviceType) {
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
            return 1000;
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
            return 500;
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
            return 250;
        case VK_PHYSICAL_DEVICE_TYPE_CPU:
            return 100;
        default:
            return 50;
    }
}

[[nodiscard]] std::string read_env_var(const char* name) {
#if defined(_MSC_VER)
    char* raw = nullptr;
    std::size_t len = 0U;
    if (_dupenv_s(&raw, &len, name) == 0 && raw != nullptr) {
        std::string value(raw);
        std::free(raw);
        return value;
    }
    return {};
#else
    if (const char* val = std::getenv(name); val != nullptr) {
        return std::string(val);
    }
    return {};
#endif
}

[[nodiscard]] std::vector<std::filesystem::path> shader_search_directories() {
    std::vector<std::filesystem::path> dirs;
    if (std::string env_dir = read_env_var("UMBRA_SHADER_SPV_DIR"); !env_dir.empty()) {
        dirs.emplace_back(std::move(env_dir));
    }
#if defined(UMBRA_SHADER_SPV_DIR)
    {
        const std::string_view compiled_dir(UMBRA_SHADER_SPV_DIR);
        if (!compiled_dir.empty()) {
            dirs.emplace_back(compiled_dir);
        }
    }
#endif
    dirs.emplace_back("./shaders");
    dirs.emplace_back("./build/release/shaders");
    dirs.emplace_back("./build/debug/shaders");
    dirs.emplace_back("./build/debug-asan/shaders");
    dirs.emplace_back("../shaders");
    dirs.emplace_back("../../shaders");
    return dirs;
}

[[nodiscard]] bool read_spirv_file(
    std::string_view spv_filename,
    std::vector<uint32_t>& out_words,
    std::string& out_error) {
    const auto dirs = shader_search_directories();
    for (const auto& dir : dirs) {
        const std::filesystem::path candidate = dir / std::string(spv_filename);
        std::error_code ec;
        if (!std::filesystem::is_regular_file(candidate, ec)) {
            continue;
        }
        std::ifstream file(candidate, std::ios::binary | std::ios::ate);
        if (!file.is_open()) {
            continue;
        }
        const std::streamsize byte_size = file.tellg();
        if (byte_size <= 0 || (byte_size % 4) != 0) {
            out_error = "Invalid SPIR-V size in " + candidate.string();
            return false;
        }
        out_words.resize(static_cast<std::size_t>(byte_size / 4));
        file.seekg(0, std::ios::beg);
        if (!file.read(reinterpret_cast<char*>(out_words.data()), byte_size)) {
            out_error = "Failed reading SPIR-V file " + candidate.string();
            return false;
        }
        return true;
    }

    out_error = "SPIR-V shader '" + std::string(spv_filename) + "' not found in search paths";
    return false;
}

[[nodiscard]] VkPresentModeKHR to_vk_present_mode(PresentModeKind kind) noexcept {
    switch (kind) {
        case PresentModeKind::Mailbox:
            return VK_PRESENT_MODE_MAILBOX_KHR;
        case PresentModeKind::Immediate:
            return VK_PRESENT_MODE_IMMEDIATE_KHR;
        case PresentModeKind::Fifo:
            return VK_PRESENT_MODE_FIFO_KHR;
    }
    return VK_PRESENT_MODE_FIFO_KHR;
}

[[nodiscard]] std::string_view to_present_mode_name(PresentModeKind kind) noexcept {
    switch (kind) {
        case PresentModeKind::Mailbox:
            return "MAILBOX";
        case PresentModeKind::Immediate:
            return "IMMEDIATE";
        case PresentModeKind::Fifo:
            return "FIFO";
    }
    return "FIFO";
}

[[nodiscard]] bool is_unorm_surface_format(VkFormat fmt) noexcept {
    switch (fmt) {
        case VK_FORMAT_B8G8R8A8_UNORM:
        case VK_FORMAT_R8G8B8A8_UNORM:
        case VK_FORMAT_A8B8G8R8_UNORM_PACK32:
        case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
        case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
        case VK_FORMAT_R8G8B8_UNORM:
        case VK_FORMAT_B8G8R8_UNORM:
        case VK_FORMAT_R5G6B5_UNORM_PACK16:
        case VK_FORMAT_B5G6R5_UNORM_PACK16:
            return true;
        default:
            return false;
    }
}

[[nodiscard]] VkCompositeAlphaFlagBitsKHR choose_composite_alpha(
    VkCompositeAlphaFlagsKHR supported) noexcept {
    if ((supported & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) != 0U) {
        return VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    }
    if ((supported & VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR) != 0U) {
        return VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR;
    }
    if ((supported & VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR) != 0U) {
        return VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR;
    }
    return VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
}

[[nodiscard]] VkImageMemoryBarrier2 make_image_barrier(
    VkImage image,
    VkImageAspectFlags aspect_mask,
    VkPipelineStageFlags2 src_stage,
    VkAccessFlags2 src_access,
    VkPipelineStageFlags2 dst_stage,
    VkAccessFlags2 dst_access,
    VkImageLayout old_layout,
    VkImageLayout new_layout) noexcept {
    VkImageMemoryBarrier2 b{};
    b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    b.srcStageMask = src_stage;
    b.srcAccessMask = src_access;
    b.dstStageMask = dst_stage;
    b.dstAccessMask = dst_access;
    b.oldLayout = old_layout;
    b.newLayout = new_layout;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange.aspectMask = aspect_mask;
    b.subresourceRange.baseMipLevel = 0U;
    b.subresourceRange.levelCount = 1U;
    b.subresourceRange.baseArrayLayer = 0U;
    b.subresourceRange.layerCount = 1U;
    return b;
}

} // namespace

struct VulkanWindowRenderer::Impl {
    platform::IWindow* window = nullptr;
    SwapchainConfig config{};
    bool initialized = false;
    std::string device_name_str{};
    std::string present_mode_str = "NONE";
    std::string last_error_str{};
    RenderStats last_stats{};

    VkInstance instance = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice phys_device = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    uint32_t graphics_family = 0U;
    uint32_t present_family = 0U;
    VkQueue graphics_queue = VK_NULL_HANDLE;
    VkQueue present_queue = VK_NULL_HANDLE;

    VkCommandPool cmd_pool = VK_NULL_HANDLE;
    VkSampler linear_sampler = VK_NULL_HANDLE;

    VkDescriptorSetLayout mesh_dsl = VK_NULL_HANDLE;
    VkDescriptorSetLayout tonemap_dsl = VK_NULL_HANDLE;
    VkDescriptorSetLayout sprite_dsl = VK_NULL_HANDLE;
    VkDescriptorPool desc_pool = VK_NULL_HANDLE;

    VkPipelineLayout layout_backdrop = VK_NULL_HANDLE;
    VkPipelineLayout layout_mesh = VK_NULL_HANDLE;
    VkPipelineLayout layout_tonemap = VK_NULL_HANDLE;
    VkPipelineLayout layout_hud = VK_NULL_HANDLE;
    VkPipelineLayout layout_sprite25d = VK_NULL_HANDLE;

    VkPipeline pipe_backdrop = VK_NULL_HANDLE;
    VkPipeline pipe_mesh25d = VK_NULL_HANDLE;
    VkPipeline pipe_vfx25d = VK_NULL_HANDLE;
    VkPipeline pipe_tonemap = VK_NULL_HANDLE;
    VkPipeline pipe_hud = VK_NULL_HANDLE;
    VkPipeline pipe_sprite25d = VK_NULL_HANDLE;
    VkPipeline pipe_shadow25d = VK_NULL_HANDLE;

    VkImageResource flat_normal_img{};

    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkFormat swapchain_format = VK_FORMAT_UNDEFINED;
    VkExtent2D swapchain_extent{0U, 0U};
    std::vector<VkImage> swapchain_images{};
    std::vector<VkImageView> swapchain_views{};
    std::vector<VkSemaphore> render_finished_sems{};
    std::vector<VkFence> images_in_flight{};

    std::vector<FrameSyncData> frames{};
    uint32_t current_frame = 0U;

    std::array<CachedAtlasSlot, kMaxCachedFlipbookAtlases> atlas_cache{};
    uint64_t frame_counter = 0U;
    uint32_t legacy_texel_verts_frame = 0U;
    umbra::vfx::AmbientGpuParticles ambient_particles{96u};
    std::vector<SparkDrawCmd> ambient_sparks_tmp{};
    static constexpr uint32_t kTimestampsPerFrame = 4U;
    VkQueryPool timestamp_pool = VK_NULL_HANDLE;
    GpuFrameTimings last_gpu_timings{};

    std::vector<MeshVertex25D> mesh_verts_cpu{};
    std::vector<VfxVertex25D> shadow_verts_cpu{};
    std::vector<VfxVertex25D> vfx_verts_cpu{};
    std::vector<SpriteVertex25D> sprite_verts_cpu{};
    std::vector<FlipbookBatch> flipbook_batches{};
    std::vector<PendingAtlasUpload> pending_atlas_uploads{};
    std::vector<Vec3> skinned_tmp_pos{};
    std::vector<Vec3> skinned_tmp_nrm{};
    std::vector<uint8_t> hud_rgba8_cpu{};

    [[nodiscard]] bool find_memory_type(
        uint32_t type_filter,
        VkMemoryPropertyFlags required_props,
        uint32_t& out_index) const noexcept {
        VkPhysicalDeviceMemoryProperties mem_props{};
        vkGetPhysicalDeviceMemoryProperties(phys_device, &mem_props);
        for (uint32_t i = 0U; i < mem_props.memoryTypeCount; ++i) {
            if (((type_filter & (1U << i)) != 0U) &&
                ((mem_props.memoryTypes[i].propertyFlags & required_props) == required_props)) {
                out_index = i;
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] bool create_buffer(
        VkDeviceSize size,
        VkBufferUsageFlags usage,
        VkMemoryPropertyFlags mem_props,
        bool map_memory,
        VkBufferResource& out) noexcept {
        VkBufferCreateInfo bci{};
        bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bci.size = std::max(size, static_cast<VkDeviceSize>(64U));
        bci.usage = usage;
        bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vkCreateBuffer(device, &bci, nullptr, &out.buffer) != VK_SUCCESS) {
            return false;
        }

        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(device, out.buffer, &req);

        uint32_t mem_idx = 0U;
        if (!find_memory_type(req.memoryTypeBits, mem_props, mem_idx)) {
            destroy_buffer(out);
            return false;
        }

        VkMemoryAllocateInfo mai{};
        mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = mem_idx;
        if (vkAllocateMemory(device, &mai, nullptr, &out.memory) != VK_SUCCESS) {
            destroy_buffer(out);
            return false;
        }
        if (vkBindBufferMemory(device, out.buffer, out.memory, 0U) != VK_SUCCESS) {
            destroy_buffer(out);
            return false;
        }
        if (map_memory) {
            if (vkMapMemory(device, out.memory, 0U, bci.size, 0U, &out.mapped) != VK_SUCCESS) {
                destroy_buffer(out);
                return false;
            }
        }
        out.size = bci.size;
        return true;
    }

    void destroy_buffer(VkBufferResource& res) noexcept {
        if (device == VK_NULL_HANDLE) {
            return;
        }
        if (res.mapped != nullptr && res.memory != VK_NULL_HANDLE) {
            vkUnmapMemory(device, res.memory);
            res.mapped = nullptr;
        }
        if (res.buffer != VK_NULL_HANDLE) {
            vkDestroyBuffer(device, res.buffer, nullptr);
            res.buffer = VK_NULL_HANDLE;
        }
        if (res.memory != VK_NULL_HANDLE) {
            vkFreeMemory(device, res.memory, nullptr);
            res.memory = VK_NULL_HANDLE;
        }
        res.size = 0U;
    }

    [[nodiscard]] bool ensure_vb_capacity(
        VkBufferResource& vb,
        std::size_t required_bytes) noexcept {
        if (required_bytes <= static_cast<std::size_t>(vb.size)) {
            return true;
        }
        destroy_buffer(vb);
        const VkDeviceSize new_size = static_cast<VkDeviceSize>(
            std::max<std::size_t>(required_bytes * 2U, 65536U));
        return create_buffer(
            new_size,
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            true,
            vb);
    }

    [[nodiscard]] bool create_image(
        uint32_t w,
        uint32_t h,
        VkFormat format,
        VkImageUsageFlags usage,
        VkImageAspectFlags aspect,
        VkImageResource& out) noexcept {
        VkImageCreateInfo ici{};
        ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = format;
        ici.extent = {std::max(w, 1U), std::max(h, 1U), 1U};
        ici.mipLevels = 1U;
        ici.arrayLayers = 1U;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = usage;
        ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vkCreateImage(device, &ici, nullptr, &out.image) != VK_SUCCESS) {
            return false;
        }

        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(device, out.image, &req);

        uint32_t mem_idx = 0U;
        if (!find_memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, mem_idx) &&
            !find_memory_type(req.memoryTypeBits, 0U, mem_idx)) {
            destroy_image(out);
            return false;
        }

        VkMemoryAllocateInfo mai{};
        mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = mem_idx;
        if (vkAllocateMemory(device, &mai, nullptr, &out.memory) != VK_SUCCESS) {
            destroy_image(out);
            return false;
        }
        if (vkBindImageMemory(device, out.image, out.memory, 0U) != VK_SUCCESS) {
            destroy_image(out);
            return false;
        }

        VkImageViewCreateInfo ivci{};
        ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        ivci.image = out.image;
        ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        ivci.format = format;
        ivci.subresourceRange.aspectMask = aspect;
        ivci.subresourceRange.baseMipLevel = 0U;
        ivci.subresourceRange.levelCount = 1U;
        ivci.subresourceRange.baseArrayLayer = 0U;
        ivci.subresourceRange.layerCount = 1U;
        if (vkCreateImageView(device, &ivci, nullptr, &out.view) != VK_SUCCESS) {
            destroy_image(out);
            return false;
        }
        out.format = format;
        return true;
    }

    void destroy_image(VkImageResource& res) noexcept {
        if (device == VK_NULL_HANDLE) {
            return;
        }
        if (res.view != VK_NULL_HANDLE) {
            vkDestroyImageView(device, res.view, nullptr);
            res.view = VK_NULL_HANDLE;
        }
        if (res.image != VK_NULL_HANDLE) {
            vkDestroyImage(device, res.image, nullptr);
            res.image = VK_NULL_HANDLE;
        }
        if (res.memory != VK_NULL_HANDLE) {
            vkFreeMemory(device, res.memory, nullptr);
            res.memory = VK_NULL_HANDLE;
        }
    }

    [[nodiscard]] VkShaderModule load_shader_module(std::string_view spv_filename) {
        std::vector<uint32_t> code;
        std::string err;
        if (!read_spirv_file(spv_filename, code, err)) {
            last_error_str = err;
            return VK_NULL_HANDLE;
        }
        VkShaderModuleCreateInfo smci{};
        smci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        smci.codeSize = code.size() * sizeof(uint32_t);
        smci.pCode = code.data();

        VkShaderModule mod = VK_NULL_HANDLE;
        if (vkCreateShaderModule(device, &smci, nullptr, &mod) != VK_SUCCESS) {
            last_error_str = "vkCreateShaderModule failed for " + std::string(spv_filename);
            return VK_NULL_HANDLE;
        }
        return mod;
    }

    [[nodiscard]] bool ensure_hud_staging_capacity(
        VkBufferResource& staging,
        std::size_t required_bytes) noexcept {
        if (required_bytes <= static_cast<std::size_t>(staging.size)) {
            return true;
        }
        destroy_buffer(staging);
        return create_buffer(
            static_cast<VkDeviceSize>(std::max<std::size_t>(required_bytes, 4096U)),
            VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            true,
            staging);
    }

    void destroy_pipelines() noexcept {
        if (device == VK_NULL_HANDLE) {
            return;
        }
        if (pipe_shadow25d != VK_NULL_HANDLE) {
            vkDestroyPipeline(device, pipe_shadow25d, nullptr);
            pipe_shadow25d = VK_NULL_HANDLE;
        }
        if (pipe_sprite25d != VK_NULL_HANDLE) {
            vkDestroyPipeline(device, pipe_sprite25d, nullptr);
            pipe_sprite25d = VK_NULL_HANDLE;
        }
        if (pipe_hud != VK_NULL_HANDLE) {
            vkDestroyPipeline(device, pipe_hud, nullptr);
            pipe_hud = VK_NULL_HANDLE;
        }
        if (pipe_tonemap != VK_NULL_HANDLE) {
            vkDestroyPipeline(device, pipe_tonemap, nullptr);
            pipe_tonemap = VK_NULL_HANDLE;
        }
        if (pipe_vfx25d != VK_NULL_HANDLE) {
            vkDestroyPipeline(device, pipe_vfx25d, nullptr);
            pipe_vfx25d = VK_NULL_HANDLE;
        }
        if (pipe_mesh25d != VK_NULL_HANDLE) {
            vkDestroyPipeline(device, pipe_mesh25d, nullptr);
            pipe_mesh25d = VK_NULL_HANDLE;
        }
        if (pipe_backdrop != VK_NULL_HANDLE) {
            vkDestroyPipeline(device, pipe_backdrop, nullptr);
            pipe_backdrop = VK_NULL_HANDLE;
        }
    }

    void destroy_swapchain_dependent() noexcept {
        if (device == VK_NULL_HANDLE) {
            return;
        }
        for (FrameSyncData& f : frames) {
            destroy_image(f.hud_img);
            destroy_image(f.depth_img);
            destroy_image(f.hdr_img);
        }

        images_in_flight.clear();

        for (VkSemaphore sem : render_finished_sems) {
            if (sem != VK_NULL_HANDLE) {
                vkDestroySemaphore(device, sem, nullptr);
            }
        }
        render_finished_sems.clear();

        for (VkImageView view : swapchain_views) {
            if (view != VK_NULL_HANDLE) {
                vkDestroyImageView(device, view, nullptr);
            }
        }
        swapchain_views.clear();
        swapchain_images.clear();
    }

    [[nodiscard]] bool create_pipelines() {
        destroy_pipelines();

        const VkShaderModule sm_back_v = load_shader_module("vk_backdrop.vert.spv");
        const VkShaderModule sm_back_f = load_shader_module("vk_backdrop.frag.spv");
        const VkShaderModule sm_mesh_v = load_shader_module("vk_mesh25d.vert.spv");
        const VkShaderModule sm_mesh_f = load_shader_module("vk_mesh25d.frag.spv");
        const VkShaderModule sm_vfx_v = load_shader_module("vk_vfx25d.vert.spv");
        const VkShaderModule sm_vfx_f = load_shader_module("vk_vfx25d.frag.spv");
        const VkShaderModule sm_tone_v = load_shader_module("vk_tonemap.vert.spv");
        const VkShaderModule sm_tone_f = load_shader_module("vk_tonemap.frag.spv");

        auto cleanup_modules = [&]() noexcept {
            const std::array<VkShaderModule, 8> mods = {
                sm_back_v, sm_back_f, sm_mesh_v, sm_mesh_f,
                sm_vfx_v, sm_vfx_f, sm_tone_v, sm_tone_f
            };
            for (VkShaderModule m : mods) {
                if (m != VK_NULL_HANDLE) {
                    vkDestroyShaderModule(device, m, nullptr);
                }
            }
        };

        if (sm_back_v == VK_NULL_HANDLE || sm_back_f == VK_NULL_HANDLE ||
            sm_mesh_v == VK_NULL_HANDLE || sm_mesh_f == VK_NULL_HANDLE ||
            sm_vfx_v == VK_NULL_HANDLE || sm_vfx_f == VK_NULL_HANDLE ||
            sm_tone_v == VK_NULL_HANDLE || sm_tone_f == VK_NULL_HANDLE) {
            cleanup_modules();
            return false;
        }

        const std::array<VkDynamicState, 2> dyn_states = {
            VK_DYNAMIC_STATE_VIEWPORT,
            VK_DYNAMIC_STATE_SCISSOR
        };
        VkPipelineDynamicStateCreateInfo dyn_info{};
        dyn_info.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dyn_info.dynamicStateCount = static_cast<uint32_t>(dyn_states.size());
        dyn_info.pDynamicStates = dyn_states.data();

        VkPipelineViewportStateCreateInfo vp_info{};
        vp_info.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        vp_info.viewportCount = 1U;
        vp_info.scissorCount = 1U;

        VkPipelineInputAssemblyStateCreateInfo ia_info{};
        ia_info.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        ia_info.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

        VkPipelineMultisampleStateCreateInfo ms_info{};
        ms_info.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        ms_info.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        auto make_stages = [](VkShaderModule vs, VkShaderModule fs) noexcept {
            std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
            stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
            stages[0].module = vs;
            stages[0].pName = "main";
            stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
            stages[1].module = fs;
            stages[1].pName = "main";
            return stages;
        };

        const VkFormat hdr_fmt = VK_FORMAT_R16G16B16A16_SFLOAT;

        // 1. Backdrop Pipeline
        {
            const auto stages = make_stages(sm_back_v, sm_back_f);
            VkPipelineVertexInputStateCreateInfo vi{};
            vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

            VkPipelineRasterizationStateCreateInfo rs{};
            rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
            rs.polygonMode = VK_POLYGON_MODE_FILL;
            rs.cullMode = VK_CULL_MODE_NONE;
            rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
            rs.lineWidth = 1.0f;

            VkPipelineColorBlendAttachmentState cba{};
            cba.colorWriteMask =
                VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
            VkPipelineColorBlendStateCreateInfo cb{};
            cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
            cb.attachmentCount = 1U;
            cb.pAttachments = &cba;

            VkPipelineRenderingCreateInfo prci{};
            prci.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
            prci.colorAttachmentCount = 1U;
            prci.pColorAttachmentFormats = &hdr_fmt;

            VkGraphicsPipelineCreateInfo gpci{};
            gpci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
            gpci.pNext = &prci;
            gpci.stageCount = static_cast<uint32_t>(stages.size());
            gpci.pStages = stages.data();
            gpci.pVertexInputState = &vi;
            gpci.pInputAssemblyState = &ia_info;
            gpci.pViewportState = &vp_info;
            gpci.pRasterizationState = &rs;
            gpci.pMultisampleState = &ms_info;
            gpci.pColorBlendState = &cb;
            gpci.pDynamicState = &dyn_info;
            gpci.layout = layout_backdrop;

            if (vkCreateGraphicsPipelines(
                    device, VK_NULL_HANDLE, 1U, &gpci, nullptr, &pipe_backdrop) != VK_SUCCESS) {
                last_error_str = "Failed to create vk_backdrop graphics pipeline";
                cleanup_modules();
                return false;
            }
        }

        // 2. Unified 2.5D/3D Mesh Pipeline
        {
            const auto stages = make_stages(sm_mesh_v, sm_mesh_f);

            VkVertexInputBindingDescription binding{};
            binding.binding = 0U;
            binding.stride = sizeof(MeshVertex25D);
            binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

            std::array<VkVertexInputAttributeDescription, 6> attrs{};
            attrs[0] = {0U, 0U, VK_FORMAT_R32G32B32_SFLOAT, offsetof(MeshVertex25D, pos)};
            attrs[1] = {1U, 0U, VK_FORMAT_R32G32B32_SFLOAT, offsetof(MeshVertex25D, normal)};
            attrs[2] = {2U, 0U, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(MeshVertex25D, albedo_alpha)};
            attrs[3] = {3U, 0U, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(MeshVertex25D, drmo)};
            attrs[4] = {4U, 0U, VK_FORMAT_R32G32B32_SFLOAT, offsetof(MeshVertex25D, emissive)};
            attrs[5] = {5U, 0U, VK_FORMAT_R32_SFLOAT, offsetof(MeshVertex25D, rim_mask)};

            VkPipelineVertexInputStateCreateInfo vi{};
            vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
            vi.vertexBindingDescriptionCount = 1U;
            vi.pVertexBindingDescriptions = &binding;
            vi.vertexAttributeDescriptionCount = static_cast<uint32_t>(attrs.size());
            vi.pVertexAttributeDescriptions = attrs.data();

            VkPipelineRasterizationStateCreateInfo rs{};
            rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
            rs.polygonMode = VK_POLYGON_MODE_FILL;
            rs.cullMode = VK_CULL_MODE_BACK_BIT;
            rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
            rs.lineWidth = 1.0f;

            VkPipelineDepthStencilStateCreateInfo ds{};
            ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
            ds.depthTestEnable = VK_TRUE;
            ds.depthWriteEnable = VK_TRUE;
            ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

            VkPipelineColorBlendAttachmentState cba{};
            cba.colorWriteMask =
                VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
            VkPipelineColorBlendStateCreateInfo cb{};
            cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
            cb.attachmentCount = 1U;
            cb.pAttachments = &cba;

            VkPipelineRenderingCreateInfo prci{};
            prci.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
            prci.colorAttachmentCount = 1U;
            prci.pColorAttachmentFormats = &hdr_fmt;
            prci.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;

            VkGraphicsPipelineCreateInfo gpci{};
            gpci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
            gpci.pNext = &prci;
            gpci.stageCount = static_cast<uint32_t>(stages.size());
            gpci.pStages = stages.data();
            gpci.pVertexInputState = &vi;
            gpci.pInputAssemblyState = &ia_info;
            gpci.pViewportState = &vp_info;
            gpci.pRasterizationState = &rs;
            gpci.pMultisampleState = &ms_info;
            gpci.pDepthStencilState = &ds;
            gpci.pColorBlendState = &cb;
            gpci.pDynamicState = &dyn_info;
            gpci.layout = layout_mesh;

            if (vkCreateGraphicsPipelines(
                    device, VK_NULL_HANDLE, 1U, &gpci, nullptr, &pipe_mesh25d) != VK_SUCCESS) {
                last_error_str = "Failed to create vk_mesh25d graphics pipeline";
                cleanup_modules();
                return false;
            }
        }

        // 3. Additive HDR VFX Pipeline
        {
            const auto stages = make_stages(sm_vfx_v, sm_vfx_f);

            VkVertexInputBindingDescription binding{};
            binding.binding = 0U;
            binding.stride = sizeof(VfxVertex25D);
            binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

            std::array<VkVertexInputAttributeDescription, 4> attrs{};
            attrs[0] = {0U, 0U, VK_FORMAT_R32G32B32_SFLOAT, offsetof(VfxVertex25D, pos)};
            attrs[1] = {1U, 0U, VK_FORMAT_R32G32_SFLOAT, offsetof(VfxVertex25D, uv)};
            attrs[2] = {2U, 0U, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(VfxVertex25D, color_alpha)};
            attrs[3] = {3U, 0U, VK_FORMAT_R32_SFLOAT, offsetof(VfxVertex25D, vfx_mode)};

            VkPipelineVertexInputStateCreateInfo vi{};
            vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
            vi.vertexBindingDescriptionCount = 1U;
            vi.pVertexBindingDescriptions = &binding;
            vi.vertexAttributeDescriptionCount = static_cast<uint32_t>(attrs.size());
            vi.pVertexAttributeDescriptions = attrs.data();

            VkPipelineRasterizationStateCreateInfo rs{};
            rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
            rs.polygonMode = VK_POLYGON_MODE_FILL;
            rs.cullMode = VK_CULL_MODE_NONE;
            rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
            rs.lineWidth = 1.0f;

            VkPipelineColorBlendAttachmentState cba{};
            cba.blendEnable = VK_TRUE;
            cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
            cba.colorBlendOp = VK_BLEND_OP_ADD;
            cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            cba.alphaBlendOp = VK_BLEND_OP_ADD;
            cba.colorWriteMask =
                VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

            VkPipelineColorBlendStateCreateInfo cb{};
            cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
            cb.attachmentCount = 1U;
            cb.pAttachments = &cba;

            VkPipelineRenderingCreateInfo prci{};
            prci.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
            prci.colorAttachmentCount = 1U;
            prci.pColorAttachmentFormats = &hdr_fmt;

            VkGraphicsPipelineCreateInfo gpci{};
            gpci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
            gpci.pNext = &prci;
            gpci.stageCount = static_cast<uint32_t>(stages.size());
            gpci.pStages = stages.data();
            gpci.pVertexInputState = &vi;
            gpci.pInputAssemblyState = &ia_info;
            gpci.pViewportState = &vp_info;
            gpci.pRasterizationState = &rs;
            gpci.pMultisampleState = &ms_info;
            gpci.pColorBlendState = &cb;
            gpci.pDynamicState = &dyn_info;
            gpci.layout = layout_mesh;

            if (vkCreateGraphicsPipelines(
                    device, VK_NULL_HANDLE, 1U, &gpci, nullptr, &pipe_vfx25d) != VK_SUCCESS) {
                last_error_str = "Failed to create vk_vfx25d graphics pipeline";
                cleanup_modules();
                return false;
            }
        }

        // 4. Bloom + ACES Tonemap Pipeline (renders directly into Swapchain surface format!)
        {
            const auto stages = make_stages(sm_tone_v, sm_tone_f);
            VkPipelineVertexInputStateCreateInfo vi{};
            vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

            VkPipelineRasterizationStateCreateInfo rs{};
            rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
            rs.polygonMode = VK_POLYGON_MODE_FILL;
            rs.cullMode = VK_CULL_MODE_NONE;
            rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
            rs.lineWidth = 1.0f;

            VkPipelineColorBlendAttachmentState cba{};
            cba.colorWriteMask =
                VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
            VkPipelineColorBlendStateCreateInfo cb{};
            cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
            cb.attachmentCount = 1U;
            cb.pAttachments = &cba;

            const VkFormat sc_fmt = swapchain_format;
            VkPipelineRenderingCreateInfo prci{};
            prci.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
            prci.colorAttachmentCount = 1U;
            prci.pColorAttachmentFormats = &sc_fmt;

            VkGraphicsPipelineCreateInfo gpci{};
            gpci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
            gpci.pNext = &prci;
            gpci.stageCount = static_cast<uint32_t>(stages.size());
            gpci.pStages = stages.data();
            gpci.pVertexInputState = &vi;
            gpci.pInputAssemblyState = &ia_info;
            gpci.pViewportState = &vp_info;
            gpci.pRasterizationState = &rs;
            gpci.pMultisampleState = &ms_info;
            gpci.pColorBlendState = &cb;
            gpci.pDynamicState = &dyn_info;
            gpci.layout = layout_tonemap;

            if (vkCreateGraphicsPipelines(
                    device, VK_NULL_HANDLE, 1U, &gpci, nullptr, &pipe_tonemap) != VK_SUCCESS) {
                last_error_str = "Failed to create vk_tonemap graphics pipeline";
                cleanup_modules();
                return false;
            }
        }

        // 5. Optional Live HUD & RGBA8 Overlay Pipeline (clean fallback if vk_hud.*.spv is absent)
        {
            const std::string saved_err = last_error_str;
            const VkShaderModule sm_hud_v = load_shader_module("vk_hud.vert.spv");
            const VkShaderModule sm_hud_f = load_shader_module("vk_hud.frag.spv");

            if (sm_hud_v != VK_NULL_HANDLE && sm_hud_f != VK_NULL_HANDLE) {
                const auto stages = make_stages(sm_hud_v, sm_hud_f);
                VkPipelineVertexInputStateCreateInfo vi{};
                vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

                VkPipelineRasterizationStateCreateInfo rs{};
                rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
                rs.polygonMode = VK_POLYGON_MODE_FILL;
                rs.cullMode = VK_CULL_MODE_NONE;
                rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
                rs.lineWidth = 1.0f;

                VkPipelineColorBlendAttachmentState cba{};
                cba.blendEnable = VK_TRUE;
                cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
                cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                cba.colorBlendOp = VK_BLEND_OP_ADD;
                cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                cba.alphaBlendOp = VK_BLEND_OP_ADD;
                cba.colorWriteMask =
                    VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                    VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

                VkPipelineColorBlendStateCreateInfo cb{};
                cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
                cb.attachmentCount = 1U;
                cb.pAttachments = &cba;

                const VkFormat sc_fmt = swapchain_format;
                VkPipelineRenderingCreateInfo prci{};
                prci.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
                prci.colorAttachmentCount = 1U;
                prci.pColorAttachmentFormats = &sc_fmt;

                VkGraphicsPipelineCreateInfo gpci{};
                gpci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
                gpci.pNext = &prci;
                gpci.stageCount = static_cast<uint32_t>(stages.size());
                gpci.pStages = stages.data();
                gpci.pVertexInputState = &vi;
                gpci.pInputAssemblyState = &ia_info;
                gpci.pViewportState = &vp_info;
                gpci.pRasterizationState = &rs;
                gpci.pMultisampleState = &ms_info;
                gpci.pColorBlendState = &cb;
                gpci.pDynamicState = &dyn_info;
                gpci.layout = layout_hud;

                if (vkCreateGraphicsPipelines(
                        device, VK_NULL_HANDLE, 1U, &gpci, nullptr, &pipe_hud) != VK_SUCCESS) {
                    pipe_hud = VK_NULL_HANDLE;
                }
            } else {
                // Keep core 4-pass swapchain healthy even if optional vk_hud shaders are missing
                last_error_str = saved_err;
            }

            if (sm_hud_v != VK_NULL_HANDLE) {
                vkDestroyShaderModule(device, sm_hud_v, nullptr);
            }
            if (sm_hud_f != VK_NULL_HANDLE) {
                vkDestroyShaderModule(device, sm_hud_f, nullptr);
            }
        }

        // 6. Flipbook 2D Textured Quads Pipeline (HDR RGBA16F + Depth Test, Alpha Blend)
        {
            const std::string saved_err = last_error_str;
            const VkShaderModule sm_sp_v = load_shader_module("vk_sprite25d.vert.spv");
            const VkShaderModule sm_sp_f = load_shader_module("vk_sprite25d.frag.spv");

            if (sm_sp_v != VK_NULL_HANDLE && sm_sp_f != VK_NULL_HANDLE) {
                const auto stages = make_stages(sm_sp_v, sm_sp_f);

                VkVertexInputBindingDescription binding{};
                binding.binding = 0U;
                binding.stride = sizeof(SpriteVertex25D);
                binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

                std::array<VkVertexInputAttributeDescription, 4> attrs{};
                attrs[0] = {0U, 0U, VK_FORMAT_R32G32B32_SFLOAT, offsetof(SpriteVertex25D, pos)};
                attrs[1] = {1U, 0U, VK_FORMAT_R32G32_SFLOAT, offsetof(SpriteVertex25D, uv)};
                attrs[2] = {2U, 0U, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SpriteVertex25D, tint)};
                attrs[3] = {3U, 0U, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SpriteVertex25D, extra)};

                VkPipelineVertexInputStateCreateInfo vi{};
                vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
                vi.vertexBindingDescriptionCount = 1U;
                vi.pVertexBindingDescriptions = &binding;
                vi.vertexAttributeDescriptionCount = static_cast<uint32_t>(attrs.size());
                vi.pVertexAttributeDescriptions = attrs.data();

                VkPipelineRasterizationStateCreateInfo rs{};
                rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
                rs.polygonMode = VK_POLYGON_MODE_FILL;
                rs.cullMode = VK_CULL_MODE_NONE;
                rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
                rs.lineWidth = 1.0f;

                VkPipelineDepthStencilStateCreateInfo ds{};
                ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
                ds.depthTestEnable = VK_TRUE;
                ds.depthWriteEnable = VK_FALSE;
                ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

                VkPipelineColorBlendAttachmentState cba{};
                cba.blendEnable = VK_TRUE;
                cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
                cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                cba.colorBlendOp = VK_BLEND_OP_ADD;
                cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                cba.alphaBlendOp = VK_BLEND_OP_ADD;
                cba.colorWriteMask =
                    VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                    VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

                VkPipelineColorBlendStateCreateInfo cb{};
                cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
                cb.attachmentCount = 1U;
                cb.pAttachments = &cba;

                VkPipelineRenderingCreateInfo prci{};
                prci.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
                prci.colorAttachmentCount = 1U;
                prci.pColorAttachmentFormats = &hdr_fmt;
                prci.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;

                VkGraphicsPipelineCreateInfo gpci{};
                gpci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
                gpci.pNext = &prci;
                gpci.stageCount = static_cast<uint32_t>(stages.size());
                gpci.pStages = stages.data();
                gpci.pVertexInputState = &vi;
                gpci.pInputAssemblyState = &ia_info;
                gpci.pViewportState = &vp_info;
                gpci.pRasterizationState = &rs;
                gpci.pMultisampleState = &ms_info;
                gpci.pDepthStencilState = &ds;
                gpci.pColorBlendState = &cb;
                gpci.pDynamicState = &dyn_info;
                gpci.layout = layout_sprite25d;

                if (vkCreateGraphicsPipelines(
                        device, VK_NULL_HANDLE, 1U, &gpci, nullptr, &pipe_sprite25d) != VK_SUCCESS) {
                    pipe_sprite25d = VK_NULL_HANDLE;
                }
            } else {
                last_error_str = saved_err;
            }

            if (sm_sp_v != VK_NULL_HANDLE) {
                vkDestroyShaderModule(device, sm_sp_v, nullptr);
            }
            if (sm_sp_f != VK_NULL_HANDLE) {
                vkDestroyShaderModule(device, sm_sp_f, nullptr);
            }
        }

        // 7. Alpha-Blended Elliptical Contact Shadows Pipeline (HDR RGBA16F + Depth Test, SRC_ALPHA)
        {
            const std::string saved_err = last_error_str;
            const VkShaderModule sm_sh_f = load_shader_module("vk_shadow25d.frag.spv");

            if (sm_vfx_v != VK_NULL_HANDLE && sm_sh_f != VK_NULL_HANDLE) {
                const auto stages = make_stages(sm_vfx_v, sm_sh_f);

                VkVertexInputBindingDescription binding{};
                binding.binding = 0U;
                binding.stride = sizeof(VfxVertex25D);
                binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

                std::array<VkVertexInputAttributeDescription, 4> attrs{};
                attrs[0] = {0U, 0U, VK_FORMAT_R32G32B32_SFLOAT, offsetof(VfxVertex25D, pos)};
                attrs[1] = {1U, 0U, VK_FORMAT_R32G32_SFLOAT, offsetof(VfxVertex25D, uv)};
                attrs[2] = {2U, 0U, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(VfxVertex25D, color_alpha)};
                attrs[3] = {3U, 0U, VK_FORMAT_R32_SFLOAT, offsetof(VfxVertex25D, vfx_mode)};

                VkPipelineVertexInputStateCreateInfo vi{};
                vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
                vi.vertexBindingDescriptionCount = 1U;
                vi.pVertexBindingDescriptions = &binding;
                vi.vertexAttributeDescriptionCount = static_cast<uint32_t>(attrs.size());
                vi.pVertexAttributeDescriptions = attrs.data();

                VkPipelineRasterizationStateCreateInfo rs{};
                rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
                rs.polygonMode = VK_POLYGON_MODE_FILL;
                rs.cullMode = VK_CULL_MODE_NONE;
                rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
                rs.lineWidth = 1.0f;

                VkPipelineDepthStencilStateCreateInfo ds{};
                ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
                ds.depthTestEnable = VK_TRUE;
                ds.depthWriteEnable = VK_FALSE;
                ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

                VkPipelineColorBlendAttachmentState cba{};
                cba.blendEnable = VK_TRUE;
                cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
                cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                cba.colorBlendOp = VK_BLEND_OP_ADD;
                cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                cba.alphaBlendOp = VK_BLEND_OP_ADD;
                cba.colorWriteMask =
                    VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                    VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

                VkPipelineColorBlendStateCreateInfo cb{};
                cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
                cb.attachmentCount = 1U;
                cb.pAttachments = &cba;

                VkPipelineRenderingCreateInfo prci{};
                prci.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
                prci.colorAttachmentCount = 1U;
                prci.pColorAttachmentFormats = &hdr_fmt;
                prci.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;

                VkGraphicsPipelineCreateInfo gpci{};
                gpci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
                gpci.pNext = &prci;
                gpci.stageCount = static_cast<uint32_t>(stages.size());
                gpci.pStages = stages.data();
                gpci.pVertexInputState = &vi;
                gpci.pInputAssemblyState = &ia_info;
                gpci.pViewportState = &vp_info;
                gpci.pRasterizationState = &rs;
                gpci.pMultisampleState = &ms_info;
                gpci.pDepthStencilState = &ds;
                gpci.pColorBlendState = &cb;
                gpci.pDynamicState = &dyn_info;
                gpci.layout = layout_mesh;

                if (vkCreateGraphicsPipelines(
                        device, VK_NULL_HANDLE, 1U, &gpci, nullptr, &pipe_shadow25d) != VK_SUCCESS) {
                    pipe_shadow25d = VK_NULL_HANDLE;
                }
            } else {
                last_error_str = saved_err;
            }

            if (sm_sh_f != VK_NULL_HANDLE) {
                vkDestroyShaderModule(device, sm_sh_f, nullptr);
            }
        }

        cleanup_modules();
        return true;
    }

    [[nodiscard]] bool create_or_recreate_swapchain(uint32_t req_w, uint32_t req_h) {
        if (device == VK_NULL_HANDLE || surface == VK_NULL_HANDLE) {
            initialized = false;
            return false;
        }
        vkDeviceWaitIdle(device);

        auto fail_recreate = [&](std::string msg) noexcept {
            last_error_str = std::move(msg);
            initialized = false;
            return false;
        };

        VkSurfaceCapabilitiesKHR caps{};
        if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys_device, surface, &caps) != VK_SUCCESS) {
            return fail_recreate("vkGetPhysicalDeviceSurfaceCapabilitiesKHR failed");
        }

        VkExtent2D new_extent{};
        if (caps.currentExtent.width != std::numeric_limits<uint32_t>::max()) {
            new_extent = caps.currentExtent;
        } else {
            const auto [ew, eh] = choose_swapchain_extent(
                req_w,
                req_h,
                caps.minImageExtent.width,
                caps.minImageExtent.height,
                caps.maxImageExtent.width,
                caps.maxImageExtent.height);
            new_extent = {ew, eh};
        }

        // Minimized window (0x0 framebuffer): keep swapchain idle until restored
        if (new_extent.width == 0U || new_extent.height == 0U) {
            swapchain_extent = {0U, 0U};
            return true;
        }

        uint32_t fmt_count = 0U;
        vkGetPhysicalDeviceSurfaceFormatsKHR(phys_device, surface, &fmt_count, nullptr);
        if (fmt_count == 0U) {
            return fail_recreate("No Vulkan surface formats available");
        }
        std::vector<VkSurfaceFormatKHR> formats(fmt_count);
        vkGetPhysicalDeviceSurfaceFormatsKHR(phys_device, surface, &fmt_count, formats.data());

        // Prefer UNORM formats because vk_tonemap.frag already applies sRGB encoding;
        // avoid falling back to *_SRGB (double-gamma) whenever any UNORM surface format exists.
        VkSurfaceFormatKHR chosen_fmt = formats[0];
        bool found_preferred = false;
        for (const VkSurfaceFormatKHR& f : formats) {
            if (f.format == VK_FORMAT_B8G8R8A8_UNORM &&
                f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                chosen_fmt = f;
                found_preferred = true;
                break;
            }
        }
        if (!found_preferred) {
            for (const VkSurfaceFormatKHR& f : formats) {
                if (f.format == VK_FORMAT_R8G8B8A8_UNORM &&
                    f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                    chosen_fmt = f;
                    found_preferred = true;
                    break;
                }
            }
        }
        if (!found_preferred) {
            for (const VkSurfaceFormatKHR& f : formats) {
                if (is_unorm_surface_format(f.format) &&
                    f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                    chosen_fmt = f;
                    found_preferred = true;
                    break;
                }
            }
        }
        if (!found_preferred) {
            for (const VkSurfaceFormatKHR& f : formats) {
                if (is_unorm_surface_format(f.format)) {
                    chosen_fmt = f;
                    break;
                }
            }
        }

        uint32_t mode_count = 0U;
        vkGetPhysicalDeviceSurfacePresentModesKHR(phys_device, surface, &mode_count, nullptr);
        std::vector<VkPresentModeKHR> vk_modes(mode_count);
        if (mode_count > 0U) {
            vkGetPhysicalDeviceSurfacePresentModesKHR(
                phys_device, surface, &mode_count, vk_modes.data());
        }

        std::vector<PresentModeKind> avail_modes;
        avail_modes.reserve(vk_modes.size());
        for (const VkPresentModeKHR m : vk_modes) {
            if (m == VK_PRESENT_MODE_FIFO_KHR) {
                avail_modes.push_back(PresentModeKind::Fifo);
            } else if (m == VK_PRESENT_MODE_MAILBOX_KHR) {
                avail_modes.push_back(PresentModeKind::Mailbox);
            } else if (m == VK_PRESENT_MODE_IMMEDIATE_KHR) {
                avail_modes.push_back(PresentModeKind::Immediate);
            }
        }
        const PresentModeKind chosen_kind = choose_present_mode(avail_modes, config.vsync);
        const VkPresentModeKHR vk_mode = to_vk_present_mode(chosen_kind);
        present_mode_str = std::string(to_present_mode_name(chosen_kind));

        const uint32_t image_count =
            choose_swapchain_image_count(caps.minImageCount, caps.maxImageCount);

        const VkSwapchainKHR old_swapchain = swapchain;
        const VkFormat prev_format = swapchain_format;
        destroy_swapchain_dependent();

        VkSwapchainCreateInfoKHR sci{};
        sci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
        sci.surface = surface;
        sci.minImageCount = image_count;
        sci.imageFormat = chosen_fmt.format;
        sci.imageColorSpace = chosen_fmt.colorSpace;
        sci.imageExtent = new_extent;
        sci.imageArrayLayers = 1U;
        sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        sci.preTransform = caps.currentTransform;
        sci.compositeAlpha = choose_composite_alpha(caps.supportedCompositeAlpha);
        sci.presentMode = vk_mode;
        sci.clipped = VK_TRUE;
        sci.oldSwapchain = old_swapchain;

        const std::array<uint32_t, 2> queue_indices = {graphics_family, present_family};
        if (graphics_family != present_family) {
            sci.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
            sci.queueFamilyIndexCount = 2U;
            sci.pQueueFamilyIndices = queue_indices.data();
        } else {
            sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        }

        VkSwapchainKHR new_swapchain = VK_NULL_HANDLE;
        if (vkCreateSwapchainKHR(device, &sci, nullptr, &new_swapchain) != VK_SUCCESS) {
            if (old_swapchain != VK_NULL_HANDLE) {
                vkDestroySwapchainKHR(device, old_swapchain, nullptr);
                swapchain = VK_NULL_HANDLE;
            }
            return fail_recreate("vkCreateSwapchainKHR failed");
        }
        if (old_swapchain != VK_NULL_HANDLE) {
            vkDestroySwapchainKHR(device, old_swapchain, nullptr);
        }

        swapchain = new_swapchain;
        swapchain_format = chosen_fmt.format;
        swapchain_extent = new_extent;

        uint32_t actual_count = 0U;
        vkGetSwapchainImagesKHR(device, swapchain, &actual_count, nullptr);
        swapchain_images.resize(actual_count);
        vkGetSwapchainImagesKHR(device, swapchain, &actual_count, swapchain_images.data());

        swapchain_views.resize(actual_count, VK_NULL_HANDLE);
        render_finished_sems.resize(actual_count, VK_NULL_HANDLE);
        images_in_flight.assign(actual_count, VK_NULL_HANDLE);

        for (uint32_t i = 0U; i < actual_count; ++i) {
            VkImageViewCreateInfo ivci{};
            ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            ivci.image = swapchain_images[i];
            ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
            ivci.format = swapchain_format;
            ivci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            ivci.subresourceRange.baseMipLevel = 0U;
            ivci.subresourceRange.levelCount = 1U;
            ivci.subresourceRange.baseArrayLayer = 0U;
            ivci.subresourceRange.layerCount = 1U;
            if (vkCreateImageView(device, &ivci, nullptr, &swapchain_views[i]) != VK_SUCCESS) {
                return fail_recreate("vkCreateImageView failed for swapchain image");
            }

            VkSemaphoreCreateInfo sem_ci{};
            sem_ci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            if (vkCreateSemaphore(device, &sem_ci, nullptr, &render_finished_sems[i]) != VK_SUCCESS) {
                return fail_recreate("vkCreateSemaphore failed for render_finished");
            }
        }

        // Create per-frame-in-flight HDR RGBA16F, Depth D32_SFLOAT, and HUD RGBA8 targets
        // so overlapping frames never race on shared offscreen images.
        std::vector<VkDescriptorImageInfo> img_infos;
        img_infos.reserve(frames.size() * 2U);
        std::vector<VkWriteDescriptorSet> writes;
        writes.reserve(frames.size() * 2U);

        for (FrameSyncData& f : frames) {
            if (!create_image(
                    swapchain_extent.width,
                    swapchain_extent.height,
                    VK_FORMAT_R16G16B16A16_SFLOAT,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                    VK_IMAGE_ASPECT_COLOR_BIT,
                    f.hdr_img)) {
                return fail_recreate("Failed to create per-frame HDR RGBA16F image for swapchain");
            }
            if (!create_image(
                    swapchain_extent.width,
                    swapchain_extent.height,
                    VK_FORMAT_D32_SFLOAT,
                    VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                    VK_IMAGE_ASPECT_DEPTH_BIT,
                    f.depth_img)) {
                return fail_recreate("Failed to create per-frame Depth D32_SFLOAT image for swapchain");
            }
            if (!create_image(
                    swapchain_extent.width,
                    swapchain_extent.height,
                    VK_FORMAT_R8G8B8A8_UNORM,
                    VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                    VK_IMAGE_ASPECT_COLOR_BIT,
                    f.hud_img)) {
                return fail_recreate("Failed to create per-frame RGBA8 HUD overlay image for swapchain");
            }

            VkDescriptorImageInfo hdr_info{};
            hdr_info.sampler = linear_sampler;
            hdr_info.imageView = f.hdr_img.view;
            hdr_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            img_infos.push_back(hdr_info);

            VkWriteDescriptorSet hdr_write{};
            hdr_write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            hdr_write.dstSet = f.tonemap_desc_set;
            hdr_write.dstBinding = 0U;
            hdr_write.descriptorCount = 1U;
            hdr_write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            hdr_write.pImageInfo = &img_infos.back();
            writes.push_back(hdr_write);

            VkDescriptorImageInfo hud_info{};
            hud_info.sampler = linear_sampler;
            hud_info.imageView = f.hud_img.view;
            hud_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            img_infos.push_back(hud_info);

            VkWriteDescriptorSet hud_write{};
            hud_write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            hud_write.dstSet = f.hud_desc_set;
            hud_write.dstBinding = 0U;
            hud_write.descriptorCount = 1U;
            hud_write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            hud_write.pImageInfo = &img_infos.back();
            writes.push_back(hud_write);
        }

        if (!writes.empty()) {
            vkUpdateDescriptorSets(
                device,
                static_cast<uint32_t>(writes.size()),
                writes.data(),
                0U,
                nullptr);
        }

        // Create (or recreate if format changed) the graphics pipelines
        if (pipe_tonemap == VK_NULL_HANDLE || prev_format != swapchain_format) {
            if (!create_pipelines()) {
                initialized = false;
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] bool init(platform::IWindow& win, const SwapchainConfig& cfg) {
        shutdown();
        window = &win;
        config = cfg;
        config.max_frames_in_flight = std::clamp(cfg.max_frames_in_flight, 1U, 3U);

        if (win.is_headless()) {
            last_error_str = "Window is headless; interactive Vulkan swapchain disabled";
            return false;
        }

        const std::vector<const char*> win_exts = win.required_vulkan_extensions();
        if (win_exts.empty()) {
            last_error_str = "Window reported no required Vulkan surface extensions";
            return false;
        }

        // 1. Create Vulkan 1.3 Instance with window surface extensions
        VkApplicationInfo app_info{};
        app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        app_info.pApplicationName = "Umbra25D";
        app_info.applicationVersion = VK_MAKE_VERSION(0, 2, 0);
        app_info.pEngineName = "Umbra25D";
        app_info.engineVersion = VK_MAKE_VERSION(0, 2, 0);
        app_info.apiVersion = VK_API_VERSION_1_3;

        VkInstanceCreateInfo ici{};
        ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        ici.pApplicationInfo = &app_info;
        ici.enabledExtensionCount = static_cast<uint32_t>(win_exts.size());
        ici.ppEnabledExtensionNames = win_exts.data();

        if (vkCreateInstance(&ici, nullptr, &instance) != VK_SUCCESS) {
            last_error_str = "vkCreateInstance (Vulkan 1.3) failed";
            return false;
        }

        // 2. Create VkSurfaceKHR via platform::IWindow
        if (!win.create_vulkan_surface(
                static_cast<void*>(instance),
                static_cast<void*>(&surface)) ||
            surface == VK_NULL_HANDLE) {
            last_error_str = "IWindow::create_vulkan_surface failed";
            shutdown();
            return false;
        }

        // 3. Select Vulkan 1.3 Physical Device supporting Dynamic Rendering, Sync2, and Swapchain
        uint32_t dev_count = 0U;
        if (vkEnumeratePhysicalDevices(instance, &dev_count, nullptr) != VK_SUCCESS ||
            dev_count == 0U) {
            last_error_str = "No Vulkan physical devices found";
            shutdown();
            return false;
        }
        std::vector<VkPhysicalDevice> devices(dev_count);
        vkEnumeratePhysicalDevices(instance, &dev_count, devices.data());

        int best_score = -1;
        std::string best_name;
        for (VkPhysicalDevice candidate : devices) {
            uint32_t gfx = 0U;
            uint32_t pres = 0U;
            std::string name;
            const int score = score_swapchain_device(candidate, surface, gfx, pres, name);
            if (score > best_score) {
                best_score = score;
                phys_device = candidate;
                graphics_family = gfx;
                present_family = pres;
                best_name = std::move(name);
            }
        }
        if (phys_device == VK_NULL_HANDLE) {
            last_error_str = "No Vulkan 1.3 device supports Dynamic Rendering, Sync2, and Swapchain";
            shutdown();
            return false;
        }
        device_name_str = "Vulkan 1.3 Swapchain (" + best_name + ")";

        // 4. Create Logical Device with VK_KHR_swapchain + Vulkan 1.3 Features
        const float priority = 1.0f;
        std::vector<VkDeviceQueueCreateInfo> queue_cis;
        {
            VkDeviceQueueCreateInfo qci{};
            qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
            qci.queueFamilyIndex = graphics_family;
            qci.queueCount = 1U;
            qci.pQueuePriorities = &priority;
            queue_cis.push_back(qci);
        }
        if (present_family != graphics_family) {
            VkDeviceQueueCreateInfo qci{};
            qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
            qci.queueFamilyIndex = present_family;
            qci.queueCount = 1U;
            qci.pQueuePriorities = &priority;
            queue_cis.push_back(qci);
        }

        const char* swapchain_ext = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        VkPhysicalDeviceVulkan13Features vk13{};
        vk13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
        vk13.dynamicRendering = VK_TRUE;
        vk13.synchronization2 = VK_TRUE;

        VkDeviceCreateInfo dci{};
        dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        dci.pNext = &vk13;
        dci.queueCreateInfoCount = static_cast<uint32_t>(queue_cis.size());
        dci.pQueueCreateInfos = queue_cis.data();
        dci.enabledExtensionCount = 1U;
        dci.ppEnabledExtensionNames = &swapchain_ext;

        if (vkCreateDevice(phys_device, &dci, nullptr, &device) != VK_SUCCESS) {
            last_error_str = "vkCreateDevice failed";
            shutdown();
            return false;
        }
        vkGetDeviceQueue(device, graphics_family, 0U, &graphics_queue);
        vkGetDeviceQueue(device, present_family, 0U, &present_queue);

        // 5. Command Pool & Linear Sampler
        VkCommandPoolCreateInfo cpci{};
        cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        cpci.queueFamilyIndex = graphics_family;
        if (vkCreateCommandPool(device, &cpci, nullptr, &cmd_pool) != VK_SUCCESS) {
            last_error_str = "vkCreateCommandPool failed";
            shutdown();
            return false;
        }

        VkSamplerCreateInfo sci{};
        sci.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sci.magFilter = VK_FILTER_LINEAR;
        sci.minFilter = VK_FILTER_LINEAR;
        sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        if (vkCreateSampler(device, &sci, nullptr, &linear_sampler) != VK_SUCCESS) {
            last_error_str = "vkCreateSampler failed";
            shutdown();
            return false;
        }

        // 6. Flat Normal Fallback + Descriptor Set Layouts, Pool, and Pipeline Layouts
        if (!create_flat_normal_texture()) {
            shutdown();
            return false;
        }
        if (!create_static_descriptors_and_layouts()) {
            shutdown();
            return false;
        }

        // 7. Per-Frame-in-Flight Command Buffers, Sync Primitives, UBOs, Dynamic VBs
        if (!create_frame_resources()) {
            shutdown();
            return false;
        }

        // 7b. Optional GPU Timestamp Query Pool (4 markers/frame: start, after backdrop, after scene, end)
        {
            VkPhysicalDeviceProperties dev_props{};
            vkGetPhysicalDeviceProperties(phys_device, &dev_props);
            uint32_t qf_count = 0U;
            vkGetPhysicalDeviceQueueFamilyProperties(phys_device, &qf_count, nullptr);
            std::vector<VkQueueFamilyProperties> qfs(qf_count);
            if (qf_count > 0U) {
                vkGetPhysicalDeviceQueueFamilyProperties(phys_device, &qf_count, qfs.data());
            }
            const bool ts_ok = (dev_props.limits.timestampPeriod > 0.0f) &&
                               (graphics_family < qfs.size()) &&
                               (qfs[graphics_family].timestampValidBits > 0U) &&
                               !frames.empty();
            last_gpu_timings = {};
            last_gpu_timings.timestamp_period_ns = static_cast<double>(dev_props.limits.timestampPeriod);
            if (ts_ok) {
                VkQueryPoolCreateInfo qpci{};
                qpci.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
                qpci.queryType = VK_QUERY_TYPE_TIMESTAMP;
                qpci.queryCount = kTimestampsPerFrame * static_cast<uint32_t>(frames.size());
                if (vkCreateQueryPool(device, &qpci, nullptr, &timestamp_pool) == VK_SUCCESS) {
                    last_gpu_timings.supported = true;
                }
            }
        }

        // 8. Swapchain, HDR/Depth Targets, and 4 SPIR-V Graphics Pipelines
        const uint32_t fb_w = win.framebuffer_width() > 0U ? win.framebuffer_width() : config.width;
        const uint32_t fb_h = win.framebuffer_height() > 0U ? win.framebuffer_height() : config.height;
        if (!create_or_recreate_swapchain(fb_w, fb_h)) {
            shutdown();
            return false;
        }

        mesh_verts_cpu.reserve(32768U);
        vfx_verts_cpu.reserve(8192U);
        skinned_tmp_pos.reserve(2048U);
        skinned_tmp_nrm.reserve(2048U);

        last_error_str.clear();
        initialized = true;
        return true;
    }

    [[nodiscard]] bool create_static_descriptors_and_layouts() noexcept {
        // Mesh + VFX UBO Descriptor Set Layout
        {
            VkDescriptorSetLayoutBinding b{};
            b.binding = 0U;
            b.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            b.descriptorCount = 1U;
            b.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

            VkDescriptorSetLayoutCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
            info.bindingCount = 1U;
            info.pBindings = &b;
            if (vkCreateDescriptorSetLayout(device, &info, nullptr, &mesh_dsl) != VK_SUCCESS) {
                last_error_str = "vkCreateDescriptorSetLayout(mesh) failed";
                return false;
            }
        }
        // Tonemap Combined Image Sampler Descriptor Set Layout
        {
            VkDescriptorSetLayoutBinding b{};
            b.binding = 0U;
            b.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            b.descriptorCount = 1U;
            b.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

            VkDescriptorSetLayoutCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
            info.bindingCount = 1U;
            info.pBindings = &b;
            if (vkCreateDescriptorSetLayout(device, &info, nullptr, &tonemap_dsl) != VK_SUCCESS) {
                last_error_str = "vkCreateDescriptorSetLayout(tonemap) failed";
                return false;
            }
        }
        // Sprite25D Combined Image Sampler Layout (binding 0 = albedo, binding 1 = normal)
        {
            std::array<VkDescriptorSetLayoutBinding, 2> bindings{};
            bindings[0].binding = 0U;
            bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            bindings[0].descriptorCount = 1U;
            bindings[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

            bindings[1].binding = 1U;
            bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            bindings[1].descriptorCount = 1U;
            bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

            VkDescriptorSetLayoutCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
            info.bindingCount = static_cast<uint32_t>(bindings.size());
            info.pBindings = bindings.data();
            if (vkCreateDescriptorSetLayout(device, &info, nullptr, &sprite_dsl) != VK_SUCCESS) {
                last_error_str = "vkCreateDescriptorSetLayout(sprite25d) failed";
                return false;
            }
        }

        // Pool sized for per-frame UBO sets + per-frame tonemap & HUD sampler sets + 8 cached flipbook atlases (albedo + normal)
        std::array<VkDescriptorPoolSize, 2> pool_sizes{};
        pool_sizes[0] = {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, config.max_frames_in_flight};
        pool_sizes[1] = {
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            config.max_frames_in_flight * 2U + kMaxCachedFlipbookAtlases * 2U
        };

        VkDescriptorPoolCreateInfo dpci{};
        dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        dpci.maxSets = config.max_frames_in_flight * 3U + kMaxCachedFlipbookAtlases;
        dpci.poolSizeCount = static_cast<uint32_t>(pool_sizes.size());
        dpci.pPoolSizes = pool_sizes.data();
        if (vkCreateDescriptorPool(device, &dpci, nullptr, &desc_pool) != VK_SUCCESS) {
            last_error_str = "vkCreateDescriptorPool failed";
            return false;
        }

        std::array<VkDescriptorSetLayout, kMaxCachedFlipbookAtlases> atlas_layouts{};
        atlas_layouts.fill(sprite_dsl);
        std::array<VkDescriptorSet, kMaxCachedFlipbookAtlases> atlas_sets{};
        VkDescriptorSetAllocateInfo atlas_dsai{};
        atlas_dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        atlas_dsai.descriptorPool = desc_pool;
        atlas_dsai.descriptorSetCount = kMaxCachedFlipbookAtlases;
        atlas_dsai.pSetLayouts = atlas_layouts.data();
        if (vkAllocateDescriptorSets(device, &atlas_dsai, atlas_sets.data()) != VK_SUCCESS) {
            last_error_str = "vkAllocateDescriptorSets(flipbook atlases) failed";
            return false;
        }
        for (uint32_t i = 0U; i < kMaxCachedFlipbookAtlases; ++i) {
            atlas_cache[i].desc_set = atlas_sets[i];
        }

        // Pipeline Layouts
        {
            VkPushConstantRange pcr{};
            pcr.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
            pcr.offset = 0U;
            pcr.size = sizeof(BackdropPushConstants);
            VkPipelineLayoutCreateInfo plci{};
            plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
            plci.pushConstantRangeCount = 1U;
            plci.pPushConstantRanges = &pcr;
            if (vkCreatePipelineLayout(device, &plci, nullptr, &layout_backdrop) != VK_SUCCESS) {
                last_error_str = "vkCreatePipelineLayout(backdrop) failed";
                return false;
            }
        }
        {
            VkPipelineLayoutCreateInfo plci{};
            plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
            plci.setLayoutCount = 1U;
            plci.pSetLayouts = &mesh_dsl;
            if (vkCreatePipelineLayout(device, &plci, nullptr, &layout_mesh) != VK_SUCCESS) {
                last_error_str = "vkCreatePipelineLayout(mesh) failed";
                return false;
            }
        }
        {
            VkPushConstantRange pcr{};
            pcr.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
            pcr.offset = 0U;
            pcr.size = sizeof(TonemapPushConstants);
            VkPipelineLayoutCreateInfo plci{};
            plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
            plci.setLayoutCount = 1U;
            plci.pSetLayouts = &tonemap_dsl;
            plci.pushConstantRangeCount = 1U;
            plci.pPushConstantRanges = &pcr;
            if (vkCreatePipelineLayout(device, &plci, nullptr, &layout_tonemap) != VK_SUCCESS) {
                last_error_str = "vkCreatePipelineLayout(tonemap) failed";
                return false;
            }
        }
        {
            VkPipelineLayoutCreateInfo plci{};
            plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
            plci.setLayoutCount = 1U;
            plci.pSetLayouts = &tonemap_dsl;
            if (vkCreatePipelineLayout(device, &plci, nullptr, &layout_hud) != VK_SUCCESS) {
                last_error_str = "vkCreatePipelineLayout(hud) failed";
                return false;
            }
        }
        {
            VkPushConstantRange pcr{};
            pcr.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
            pcr.offset = 0U;
            pcr.size = sizeof(SpritePushConstants);
            const std::array<VkDescriptorSetLayout, 2> dsls = {sprite_dsl, mesh_dsl};
            VkPipelineLayoutCreateInfo plci{};
            plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
            plci.setLayoutCount = static_cast<uint32_t>(dsls.size());
            plci.pSetLayouts = dsls.data();
            plci.pushConstantRangeCount = 1U;
            plci.pPushConstantRanges = &pcr;
            if (vkCreatePipelineLayout(device, &plci, nullptr, &layout_sprite25d) != VK_SUCCESS) {
                last_error_str = "vkCreatePipelineLayout(sprite25d) failed";
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] bool create_frame_resources() {
        frames.resize(config.max_frames_in_flight);

        std::vector<VkCommandBuffer> cbs(config.max_frames_in_flight, VK_NULL_HANDLE);
        VkCommandBufferAllocateInfo cbai{};
        cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cbai.commandPool = cmd_pool;
        cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cbai.commandBufferCount = config.max_frames_in_flight;
        if (vkAllocateCommandBuffers(device, &cbai, cbs.data()) != VK_SUCCESS) {
            last_error_str = "vkAllocateCommandBuffers failed";
            return false;
        }

        constexpr VkMemoryPropertyFlags kHostCoherent =
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

        for (uint32_t i = 0U; i < config.max_frames_in_flight; ++i) {
            FrameSyncData& f = frames[i];
            f.cmd_buf = cbs[i];

            VkSemaphoreCreateInfo sci{};
            sci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            if (vkCreateSemaphore(device, &sci, nullptr, &f.image_available) != VK_SUCCESS) {
                last_error_str = "vkCreateSemaphore(image_available) failed";
                return false;
            }

            VkFenceCreateInfo fci{};
            fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
            fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
            if (vkCreateFence(device, &fci, nullptr, &f.in_flight) != VK_SUCCESS) {
                last_error_str = "vkCreateFence(in_flight) failed";
                return false;
            }

            if (!create_buffer(
                    sizeof(SceneLightingUBO),
                    VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                    kHostCoherent,
                    true,
                    f.ubo_buf) ||
                !create_buffer(
                    65536U * sizeof(MeshVertex25D),
                    VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                    kHostCoherent,
                    true,
                    f.mesh_vb) ||
                !create_buffer(
                    16384U * sizeof(VfxVertex25D),
                    VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                    kHostCoherent,
                    true,
                    f.vfx_vb) ||
                !create_buffer(
                    4096U * sizeof(SpriteVertex25D),
                    VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                    kHostCoherent,
                    true,
                    f.sprite_vb) ||
                !create_buffer(
                    4096U * sizeof(VfxVertex25D),
                    VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                    kHostCoherent,
                    true,
                    f.shadow_vb)) {
                last_error_str = "Failed to create per-frame host-visible Vulkan buffers";
                return false;
            }

            const std::array<VkDescriptorSetLayout, 3> frame_layouts = {
                mesh_dsl, tonemap_dsl, tonemap_dsl
            };
            std::array<VkDescriptorSet, 3> frame_sets{};
            VkDescriptorSetAllocateInfo dsai{};
            dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
            dsai.descriptorPool = desc_pool;
            dsai.descriptorSetCount = static_cast<uint32_t>(frame_layouts.size());
            dsai.pSetLayouts = frame_layouts.data();
            if (vkAllocateDescriptorSets(device, &dsai, frame_sets.data()) != VK_SUCCESS) {
                last_error_str = "vkAllocateDescriptorSets(per-frame) failed";
                return false;
            }
            f.mesh_desc_set = frame_sets[0];
            f.tonemap_desc_set = frame_sets[1];
            f.hud_desc_set = frame_sets[2];

            VkDescriptorBufferInfo ubo_info{};
            ubo_info.buffer = f.ubo_buf.buffer;
            ubo_info.offset = 0U;
            ubo_info.range = sizeof(SceneLightingUBO);

            VkWriteDescriptorSet write{};
            write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write.dstSet = f.mesh_desc_set;
            write.dstBinding = 0U;
            write.descriptorCount = 1U;
            write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            write.pBufferInfo = &ubo_info;
            vkUpdateDescriptorSets(device, 1U, &write, 0U, nullptr);
        }

        current_frame = 0U;
        return true;
    }

    void shutdown() noexcept {
        initialized = false;
        if (device != VK_NULL_HANDLE) {
            vkDeviceWaitIdle(device);

            destroy_pipelines();
            destroy_swapchain_dependent();

            if (swapchain != VK_NULL_HANDLE) {
                vkDestroySwapchainKHR(device, swapchain, nullptr);
                swapchain = VK_NULL_HANDLE;
            }

            for (CachedAtlasSlot& slot : atlas_cache) {
                destroy_image(slot.normal_image);
                destroy_image(slot.image);
                slot.has_normal = false;
                slot.in_use = false;
                slot.uploaded = false;
                slot.desc_set = VK_NULL_HANDLE;
            }
            destroy_image(flat_normal_img);

            for (FrameSyncData& f : frames) {
                destroy_buffer(f.hud_staging);
                destroy_buffer(f.atlas_staging);
                destroy_buffer(f.shadow_vb);
                destroy_buffer(f.sprite_vb);
                destroy_buffer(f.vfx_vb);
                destroy_buffer(f.mesh_vb);
                destroy_buffer(f.ubo_buf);
                if (f.in_flight != VK_NULL_HANDLE) {
                    vkDestroyFence(device, f.in_flight, nullptr);
                    f.in_flight = VK_NULL_HANDLE;
                }
                if (f.image_available != VK_NULL_HANDLE) {
                    vkDestroySemaphore(device, f.image_available, nullptr);
                    f.image_available = VK_NULL_HANDLE;
                }
            }
            frames.clear();

            if (layout_sprite25d != VK_NULL_HANDLE) {
                vkDestroyPipelineLayout(device, layout_sprite25d, nullptr);
                layout_sprite25d = VK_NULL_HANDLE;
            }
            if (layout_hud != VK_NULL_HANDLE) {
                vkDestroyPipelineLayout(device, layout_hud, nullptr);
                layout_hud = VK_NULL_HANDLE;
            }
            if (layout_tonemap != VK_NULL_HANDLE) {
                vkDestroyPipelineLayout(device, layout_tonemap, nullptr);
                layout_tonemap = VK_NULL_HANDLE;
            }
            if (layout_mesh != VK_NULL_HANDLE) {
                vkDestroyPipelineLayout(device, layout_mesh, nullptr);
                layout_mesh = VK_NULL_HANDLE;
            }
            if (layout_backdrop != VK_NULL_HANDLE) {
                vkDestroyPipelineLayout(device, layout_backdrop, nullptr);
                layout_backdrop = VK_NULL_HANDLE;
            }

            if (desc_pool != VK_NULL_HANDLE) {
                vkDestroyDescriptorPool(device, desc_pool, nullptr);
                desc_pool = VK_NULL_HANDLE;
            }
            if (sprite_dsl != VK_NULL_HANDLE) {
                vkDestroyDescriptorSetLayout(device, sprite_dsl, nullptr);
                sprite_dsl = VK_NULL_HANDLE;
            }
            if (tonemap_dsl != VK_NULL_HANDLE) {
                vkDestroyDescriptorSetLayout(device, tonemap_dsl, nullptr);
                tonemap_dsl = VK_NULL_HANDLE;
            }
            if (mesh_dsl != VK_NULL_HANDLE) {
                vkDestroyDescriptorSetLayout(device, mesh_dsl, nullptr);
                mesh_dsl = VK_NULL_HANDLE;
            }

            if (linear_sampler != VK_NULL_HANDLE) {
                vkDestroySampler(device, linear_sampler, nullptr);
                linear_sampler = VK_NULL_HANDLE;
            }
            if (cmd_pool != VK_NULL_HANDLE) {
                vkDestroyCommandPool(device, cmd_pool, nullptr);
                cmd_pool = VK_NULL_HANDLE;
            }

            if (timestamp_pool != VK_NULL_HANDLE) {
                vkDestroyQueryPool(device, timestamp_pool, nullptr);
                timestamp_pool = VK_NULL_HANDLE;
            }
            ambient_particles.shutdown();
            vkDestroyDevice(device, nullptr);
            device = VK_NULL_HANDLE;
        }

        if (instance != VK_NULL_HANDLE) {
            if (surface != VK_NULL_HANDLE) {
                vkDestroySurfaceKHR(instance, surface, nullptr);
                surface = VK_NULL_HANDLE;
            }
            vkDestroyInstance(instance, nullptr);
            instance = VK_NULL_HANDLE;
        }

        phys_device = VK_NULL_HANDLE;
        graphics_queue = VK_NULL_HANDLE;
        present_queue = VK_NULL_HANDLE;
        swapchain_extent = {0U, 0U};
        swapchain_format = VK_FORMAT_UNDEFINED;
        window = nullptr;
    }

    // =========================================================================
    // Scene Geometry & VFX Batching (identical layout to VulkanBackend)
    // =========================================================================
    void push_mesh_quad_ccw(
        Vec2 min_xy,
        Vec2 max_xy,
        float z,
        Vec3 normal,
        Vec4 albedo_alpha,
        Vec4 drmo,
        Vec3 emissive,
        float rim_mask) {
        auto mk = [&](float x, float y) noexcept {
            MeshVertex25D v{};
            v.pos[0] = x;
            v.pos[1] = y;
            v.pos[2] = z;
            v.normal[0] = normal.x;
            v.normal[1] = normal.y;
            v.normal[2] = normal.z;
            v.albedo_alpha[0] = albedo_alpha.x;
            v.albedo_alpha[1] = albedo_alpha.y;
            v.albedo_alpha[2] = albedo_alpha.z;
            v.albedo_alpha[3] = albedo_alpha.w;
            v.drmo[0] = drmo.x;
            v.drmo[1] = drmo.y;
            v.drmo[2] = drmo.z;
            v.drmo[3] = drmo.w;
            v.emissive[0] = emissive.x;
            v.emissive[1] = emissive.y;
            v.emissive[2] = emissive.z;
            v.rim_mask = rim_mask;
            return v;
        };

        const MeshVertex25D bl = mk(min_xy.x, min_xy.y);
        const MeshVertex25D br = mk(max_xy.x, min_xy.y);
        const MeshVertex25D tr = mk(max_xy.x, max_xy.y);
        const MeshVertex25D tl = mk(min_xy.x, max_xy.y);

        mesh_verts_cpu.push_back(bl);
        mesh_verts_cpu.push_back(br);
        mesh_verts_cpu.push_back(tr);
        mesh_verts_cpu.push_back(bl);
        mesh_verts_cpu.push_back(tr);
        mesh_verts_cpu.push_back(tl);
    }

    void push_vfx_quad(
        Vec3 p0, Vec2 uv0,
        Vec3 p1, Vec2 uv1,
        Vec3 p2, Vec2 uv2,
        Vec3 p3, Vec2 uv3,
        Vec4 color_alpha,
        float mode) {
        auto mk = [&](Vec3 p, Vec2 uv) noexcept {
            VfxVertex25D v{};
            v.pos[0] = p.x;
            v.pos[1] = p.y;
            v.pos[2] = p.z;
            v.uv[0] = uv.x;
            v.uv[1] = uv.y;
            v.color_alpha[0] = color_alpha.x;
            v.color_alpha[1] = color_alpha.y;
            v.color_alpha[2] = color_alpha.z;
            v.color_alpha[3] = color_alpha.w;
            v.vfx_mode = mode;
            return v;
        };

        const VfxVertex25D v0 = mk(p0, uv0);
        const VfxVertex25D v1 = mk(p1, uv1);
        const VfxVertex25D v2 = mk(p2, uv2);
        const VfxVertex25D v3 = mk(p3, uv3);

        vfx_verts_cpu.push_back(v0);
        vfx_verts_cpu.push_back(v1);
        vfx_verts_cpu.push_back(v2);
        vfx_verts_cpu.push_back(v0);
        vfx_verts_cpu.push_back(v2);
        vfx_verts_cpu.push_back(v3);
    }

    void append_contact_shadow_at(
        Vec2 feet_pos,
        float half_w,
        const std::vector<PlatformDrawCmd>& platforms) {
        float best_gap = 2.6f;
        const PlatformDrawCmd* ground = nullptr;
        for (const PlatformDrawCmd& plat : platforms) {
            if (feet_pos.x + half_w < plat.bounds.min_x ||
                feet_pos.x - half_w > plat.bounds.max_x) {
                continue;
            }
            const float gap = feet_pos.y - plat.bounds.max_y;
            if (gap >= -0.35f && gap < best_gap) {
                best_gap = gap;
                ground = &plat;
            }
        }
        if (ground == nullptr) {
            return;
        }
        const float height_fade = 1.0f - saturate(std::max(best_gap, 0.0f) / 2.6f);
        const float rx = std::max(half_w * lerp(0.55f, 1.05f, height_fade), 0.15f);
        const float ry = 0.12f;
        const float cy = ground->bounds.max_y - 0.04f;
        const float shadow_z = (ground->one_way ? -0.05f : -0.10f) + 0.012f;
        const float shadow_alpha = 0.72f * height_fade;

        auto mk = [&](float x, float y, float u, float v) noexcept {
            VfxVertex25D sv{};
            sv.pos[0] = x;
            sv.pos[1] = y;
            sv.pos[2] = shadow_z;
            sv.uv[0] = u;
            sv.uv[1] = v;
            sv.color_alpha[0] = 0.015f;
            sv.color_alpha[1] = 0.018f;
            sv.color_alpha[2] = 0.028f;
            sv.color_alpha[3] = shadow_alpha;
            sv.vfx_mode = 0.0f;
            return sv;
        };

        const VfxVertex25D bl = mk(feet_pos.x - rx, cy - ry, -1.0f, -1.0f);
        const VfxVertex25D br = mk(feet_pos.x + rx, cy - ry,  1.0f, -1.0f);
        const VfxVertex25D tr = mk(feet_pos.x + rx, cy + ry,  1.0f,  1.0f);
        const VfxVertex25D tl = mk(feet_pos.x - rx, cy + ry, -1.0f,  1.0f);

        shadow_verts_cpu.push_back(bl);
        shadow_verts_cpu.push_back(br);
        shadow_verts_cpu.push_back(tr);
        shadow_verts_cpu.push_back(bl);
        shadow_verts_cpu.push_back(tr);
        shadow_verts_cpu.push_back(tl);
    }

    [[nodiscard]] bool create_flat_normal_texture() noexcept {
        if (!create_image(
                1U,
                1U,
                VK_FORMAT_R8G8B8A8_UNORM,
                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                VK_IMAGE_ASPECT_COLOR_BIT,
                flat_normal_img)) {
            return false;
        }

        VkBufferResource staging{};
        if (!create_buffer(
                64U,
                VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                true,
                staging)) {
            return false;
        }
        const std::array<uint8_t, 4> flat_normal = {128U, 128U, 255U, 255U};
        std::memcpy(staging.mapped, flat_normal.data(), flat_normal.size());

        VkCommandBuffer cb = VK_NULL_HANDLE;
        VkCommandBufferAllocateInfo cbai{};
        cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cbai.commandPool = cmd_pool;
        cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cbai.commandBufferCount = 1U;
        if (vkAllocateCommandBuffers(device, &cbai, &cb) != VK_SUCCESS) {
            destroy_buffer(staging);
            return false;
        }

        VkCommandBufferBeginInfo bi{};
        bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if (vkBeginCommandBuffer(cb, &bi) != VK_SUCCESS) {
            vkFreeCommandBuffers(device, cmd_pool, 1U, &cb);
            destroy_buffer(staging);
            return false;
        }

        const VkImageMemoryBarrier2 to_dst = make_image_barrier(
            flat_normal_img.image,
            VK_IMAGE_ASPECT_COLOR_BIT,
            VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
            0U,
            VK_PIPELINE_STAGE_2_COPY_BIT,
            VK_ACCESS_2_TRANSFER_WRITE_BIT,
            VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkDependencyInfo dep_dst{};
        dep_dst.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dep_dst.imageMemoryBarrierCount = 1U;
        dep_dst.pImageMemoryBarriers = &to_dst;
        vkCmdPipelineBarrier2(cb, &dep_dst);

        VkBufferImageCopy region{};
        region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.imageSubresource.layerCount = 1U;
        region.imageExtent = {1U, 1U, 1U};
        vkCmdCopyBufferToImage(
            cb,
            staging.buffer,
            flat_normal_img.image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            1U,
            &region);

        const VkImageMemoryBarrier2 to_read = make_image_barrier(
            flat_normal_img.image,
            VK_IMAGE_ASPECT_COLOR_BIT,
            VK_PIPELINE_STAGE_2_COPY_BIT,
            VK_ACCESS_2_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        VkDependencyInfo dep_read{};
        dep_read.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dep_read.imageMemoryBarrierCount = 1U;
        dep_read.pImageMemoryBarriers = &to_read;
        vkCmdPipelineBarrier2(cb, &dep_read);

        if (vkEndCommandBuffer(cb) != VK_SUCCESS) {
            vkFreeCommandBuffers(device, cmd_pool, 1U, &cb);
            destroy_buffer(staging);
            return false;
        }
        VkSubmitInfo si{};
        si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        si.commandBufferCount = 1U;
        si.pCommandBuffers = &cb;
        if (vkQueueSubmit(graphics_queue, 1U, &si, VK_NULL_HANDLE) != VK_SUCCESS) {
            vkFreeCommandBuffers(device, cmd_pool, 1U, &cb);
            destroy_buffer(staging);
            return false;
        }
        vkQueueWaitIdle(graphics_queue);
        vkFreeCommandBuffers(device, cmd_pool, 1U, &cb);
        destroy_buffer(staging);
        return true;
    }

    void write_atlas_descriptors(const CachedAtlasSlot& slot) noexcept {
        std::array<VkDescriptorImageInfo, 2> infos{};
        infos[0].sampler = linear_sampler;
        infos[0].imageView = slot.image.view;
        infos[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        infos[1].sampler = linear_sampler;
        infos[1].imageView = slot.has_normal ? slot.normal_image.view : flat_normal_img.view;
        infos[1].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        std::array<VkWriteDescriptorSet, 2> writes{};
        for (uint32_t b = 0U; b < 2U; ++b) {
            writes[b].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[b].dstSet = slot.desc_set;
            writes[b].dstBinding = b;
            writes[b].descriptorCount = 1U;
            writes[b].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[b].pImageInfo = &infos[b];
        }
        vkUpdateDescriptorSets(
            device,
            static_cast<uint32_t>(writes.size()),
            writes.data(),
            0U,
            nullptr);
    }

    [[nodiscard]] bool acquire_cached_atlas_slot(
        const umbra::art::FlipbookAtlas& atlas,
        std::vector<std::pair<uint32_t, const umbra::art::FlipbookAtlas*>>& upload_queue,
        uint32_t& out_slot) {
        const bool want_normal =
            !atlas.normal_rgba8.empty() &&
            atlas.normal_rgba8.size() == atlas.albedo_rgba8.size();

        for (uint32_t i = 0U; i < kMaxCachedFlipbookAtlases; ++i) {
            CachedAtlasSlot& slot = atlas_cache[i];
            if (slot.in_use && slot.atlas_id == atlas.atlas_id) {
                slot.last_used_frame = frame_counter;
                if (slot.uploaded &&
                    slot.content_version == atlas.content_version &&
                    slot.width == atlas.width &&
                    slot.height == atlas.height &&
                    slot.has_normal == want_normal) {
                    out_slot = i;
                    return true;
                }
                vkDeviceWaitIdle(device);
                destroy_image(slot.normal_image);
                destroy_image(slot.image);
                slot.has_normal = false;
                if (!create_image(
                        atlas.width,
                        atlas.height,
                        VK_FORMAT_R8G8B8A8_SRGB,
                        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT,
                        slot.image)) {
                    slot.in_use = false;
                    slot.uploaded = false;
                    return false;
                }
                if (want_normal) {
                    if (!create_image(
                            atlas.width,
                            atlas.height,
                            VK_FORMAT_R8G8B8A8_UNORM,
                            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT,
                            slot.normal_image)) {
                        destroy_image(slot.image);
                        slot.in_use = false;
                        slot.uploaded = false;
                        return false;
                    }
                    slot.has_normal = true;
                }
                write_atlas_descriptors(slot);

                slot.content_version = atlas.content_version;
                slot.width = atlas.width;
                slot.height = atlas.height;
                slot.uploaded = true;
                upload_queue.emplace_back(i, &atlas);
                out_slot = i;
                return true;
            }
        }

        uint32_t chosen = kMaxCachedFlipbookAtlases;
        for (uint32_t i = 0U; i < kMaxCachedFlipbookAtlases; ++i) {
            if (!atlas_cache[i].in_use) {
                chosen = i;
                break;
            }
        }
        if (chosen == kMaxCachedFlipbookAtlases) {
            uint64_t oldest_frame = frame_counter;
            for (uint32_t i = 0U; i < kMaxCachedFlipbookAtlases; ++i) {
                if (atlas_cache[i].last_used_frame < oldest_frame) {
                    oldest_frame = atlas_cache[i].last_used_frame;
                    chosen = i;
                }
            }
        }
        if (chosen == kMaxCachedFlipbookAtlases) {
            return false;
        }

        CachedAtlasSlot& slot = atlas_cache[chosen];
        if (slot.in_use) {
            vkDeviceWaitIdle(device);
            destroy_image(slot.normal_image);
            destroy_image(slot.image);
            slot.has_normal = false;
            slot.in_use = false;
            slot.uploaded = false;
        }
        if (!create_image(
                atlas.width,
                atlas.height,
                VK_FORMAT_R8G8B8A8_SRGB,
                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                VK_IMAGE_ASPECT_COLOR_BIT,
                slot.image)) {
            return false;
        }
        if (want_normal) {
            if (!create_image(
                    atlas.width,
                    atlas.height,
                    VK_FORMAT_R8G8B8A8_UNORM,
                    VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                    VK_IMAGE_ASPECT_COLOR_BIT,
                    slot.normal_image)) {
                destroy_image(slot.image);
                return false;
            }
            slot.has_normal = true;
        }
        write_atlas_descriptors(slot);

        slot.atlas_id = atlas.atlas_id;
        slot.content_version = atlas.content_version;
        slot.width = atlas.width;
        slot.height = atlas.height;
        slot.last_used_frame = frame_counter;
        slot.in_use = true;
        slot.uploaded = true;
        upload_queue.emplace_back(chosen, &atlas);
        out_slot = chosen;
        return true;
    }

    void build_flipbook_batches(
        const RenderScene25D& scene,
        const Aabb2D& cam_aabb,
        FrameSyncData& frame) {
        sprite_verts_cpu.clear();
        flipbook_batches.clear();
        pending_atlas_uploads.clear();
        if (pipe_sprite25d == VK_NULL_HANDLE) {
            return;
        }

        std::vector<std::size_t> indices;
        indices.reserve(scene.sprites.size());
        for (std::size_t i = 0U; i < scene.sprites.size(); ++i) {
            const SpriteDrawCmd& cmd = scene.sprites[i];
            if (cmd.atlas == nullptr || !cmd.atlas->valid() || cmd.alpha <= 0.01f) {
                continue;
            }
            const Vec2 center = umbra::art::flipbook_world_center(
                cmd.world_pos, cmd.world_size, cmd.pivot, cmd.flip_x);
            const Aabb2D sp_aabb = Aabb2D::from_center_extents(
                center,
                {cmd.world_size.x * 0.55f, cmd.world_size.y * 0.55f});
            if (!sp_aabb.overlaps(cam_aabb)) {
                continue;
            }
            indices.push_back(i);
        }
        if (indices.empty()) {
            return;
        }

        std::stable_sort(
            indices.begin(),
            indices.end(),
            [&](std::size_t a, std::size_t b) noexcept {
                const SpriteDrawCmd& ca = scene.sprites[a];
                const SpriteDrawCmd& cb = scene.sprites[b];
                if (ca.z_layer != cb.z_layer) {
                    return ca.z_layer < cb.z_layer;
                }
                return ca.atlas->atlas_id < cb.atlas->atlas_id;
            });

        std::vector<std::pair<uint32_t, const umbra::art::FlipbookAtlas*>> upload_queue;
        uint32_t queued_sprites = 0U;

        for (const std::size_t cmd_idx : indices) {
            const SpriteDrawCmd& cmd = scene.sprites[cmd_idx];
            uint32_t slot_idx = 0U;
            if (!acquire_cached_atlas_slot(*cmd.atlas, upload_queue, slot_idx)) {
                continue;
            }

            const Vec2 center = umbra::art::flipbook_world_center(
                cmd.world_pos, cmd.world_size, cmd.pivot, cmd.flip_x);
            const float half_w = cmd.world_size.x * 0.5f;
            const float half_h = cmd.world_size.y * 0.5f;
            const float min_x = center.x - half_w;
            const float max_x = center.x + half_w;
            const float min_y = center.y - half_h;
            const float max_y = center.y + half_h;

            float u0 = cmd.uv_rect.u;
            float u1 = cmd.uv_rect.u + cmd.uv_rect.w;
            if (cmd.flip_x) {
                std::swap(u0, u1);
            }
            const float v0 = cmd.uv_rect.v;
            const float v1 = cmd.uv_rect.v + cmd.uv_rect.h;

            Vec4 tint{};
            float hit_flash = 0.0f;
            float is_ghost = 0.0f;
            float rim_strength = 0.0f;
            if (cmd.is_ghost) {
                tint = {
                    cmd.ghost_tint.x,
                    cmd.ghost_tint.y,
                    cmd.ghost_tint.z,
                    saturate(cmd.tint.w * cmd.alpha)
                };
                is_ghost = 1.0f;
            } else {
                tint = {
                    cmd.tint.x * cmd.material.albedo_tint.x,
                    cmd.tint.y * cmd.material.albedo_tint.y,
                    cmd.tint.z * cmd.material.albedo_tint.z,
                    saturate(cmd.tint.w * cmd.material.albedo_tint.w * cmd.alpha)
                };
                hit_flash = saturate(cmd.material.hit_flash);
                rim_strength = std::max(cmd.material.rim_intensity, 0.0f);
            }

            const bool cmd_is_ui = (cmd.z_layer >= 7.0f);
            const bool is_unlit_ui = cmd_is_ui;
            const float signed_normal_strength = is_unlit_ui
                ? 0.0f
                : ((cmd.flip_x ? -1.0f : 1.0f) * std::clamp(cmd.material.normal_strength, 0.002f, 2.0f));

            auto mk = [&](float x, float y, float u, float v) noexcept {
                SpriteVertex25D sv{};
                sv.pos[0] = x;
                sv.pos[1] = y;
                sv.pos[2] = cmd.z_layer;
                sv.uv[0] = u;
                sv.uv[1] = v;
                sv.tint[0] = tint.x;
                sv.tint[1] = tint.y;
                sv.tint[2] = tint.z;
                sv.tint[3] = tint.w;
                sv.extra[0] = hit_flash;
                sv.extra[1] = is_ghost;
                sv.extra[2] = is_unlit_ui ? 0.0f : rim_strength;
                sv.extra[3] = signed_normal_strength;
                return sv;
            };

            const float rot = cmd.rotation_rad;
            const bool has_rot = std::fabs(rot) > 1e-5f;
            const float cos_r = has_rot ? std::cos(rot) : 1.0f;
            const float sin_r = has_rot ? std::sin(rot) : 0.0f;
            const float pivot_x = cmd.world_pos.x;
            const float pivot_y = cmd.world_pos.y;
            auto mk_rot = [&](float x, float y, float u, float v) noexcept {
                if (has_rot) {
                    const float dx = x - pivot_x;
                    const float dy = y - pivot_y;
                    x = pivot_x + dx * cos_r - dy * sin_r;
                    y = pivot_y + dx * sin_r + dy * cos_r;
                }
                return mk(x, y, u, v);
            };

            const uint32_t first_v = static_cast<uint32_t>(sprite_verts_cpu.size());
            const SpriteVertex25D bl = mk_rot(min_x, min_y, u0, v1);
            const SpriteVertex25D br = mk_rot(max_x, min_y, u1, v1);
            const SpriteVertex25D tr = mk_rot(max_x, max_y, u1, v0);
            const SpriteVertex25D tl = mk_rot(min_x, max_y, u0, v0);

            sprite_verts_cpu.push_back(bl);
            sprite_verts_cpu.push_back(br);
            sprite_verts_cpu.push_back(tr);
            sprite_verts_cpu.push_back(bl);
            sprite_verts_cpu.push_back(tr);
            sprite_verts_cpu.push_back(tl);

            if (!flipbook_batches.empty() &&
                flipbook_batches.back().atlas_slot == slot_idx &&
                flipbook_batches.back().is_ui == cmd_is_ui) {
                flipbook_batches.back().vertex_count += 6U;
            } else {
                flipbook_batches.push_back(FlipbookBatch{slot_idx, first_v, 6U, cmd_is_ui});
            }
            queued_sprites += 1U;
        }

        if (!upload_queue.empty()) {
            VkDeviceSize total_bytes = 0U;
            for (const auto& [slot_idx, atlas_ptr] : upload_queue) {
                const VkDeviceSize bytes = static_cast<VkDeviceSize>(atlas_ptr->albedo_rgba8.size());
                total_bytes = ((total_bytes + 15U) & ~static_cast<VkDeviceSize>(15U)) + bytes;
                if (atlas_cache[slot_idx].has_normal) {
                    const VkDeviceSize n_bytes = static_cast<VkDeviceSize>(atlas_ptr->normal_rgba8.size());
                    total_bytes = ((total_bytes + 15U) & ~static_cast<VkDeviceSize>(15U)) + n_bytes;
                }
            }
            if (!ensure_hud_staging_capacity(
                    frame.atlas_staging,
                    static_cast<std::size_t>(total_bytes))) {
                for (const auto& [slot_idx, atlas_ptr] : upload_queue) {
                    (void)atlas_ptr;
                    atlas_cache[slot_idx].uploaded = false;
                }
                flipbook_batches.clear();
                sprite_verts_cpu.clear();
                return;
            }
            VkDeviceSize offset = 0U;
            auto* dst_base = static_cast<uint8_t*>(frame.atlas_staging.mapped);
            for (const auto& [slot_idx, atlas_ptr] : upload_queue) {
                offset = (offset + 15U) & ~static_cast<VkDeviceSize>(15U);
                const std::size_t bytes = atlas_ptr->albedo_rgba8.size();
                std::memcpy(dst_base + offset, atlas_ptr->albedo_rgba8.data(), bytes);
                pending_atlas_uploads.push_back(PendingAtlasUpload{
                    slot_idx,
                    atlas_ptr->width,
                    atlas_ptr->height,
                    offset,
                    false
                });
                offset += static_cast<VkDeviceSize>(bytes);

                if (atlas_cache[slot_idx].has_normal) {
                    offset = (offset + 15U) & ~static_cast<VkDeviceSize>(15U);
                    const std::size_t n_bytes = atlas_ptr->normal_rgba8.size();
                    std::memcpy(dst_base + offset, atlas_ptr->normal_rgba8.data(), n_bytes);
                    pending_atlas_uploads.push_back(PendingAtlasUpload{
                        slot_idx,
                        atlas_ptr->width,
                        atlas_ptr->height,
                        offset,
                        true
                    });
                    offset += static_cast<VkDeviceSize>(n_bytes);
                }
            }
        }

        last_stats.flipbook_sprites_drawn += queued_sprites;
        last_stats.flipbook_vertices += queued_sprites * 6U;
        last_stats.sprites_drawn += queued_sprites;
    }

    void build_scene_batches(
        const RenderScene25D& scene,
        const Aabb2D& cam_aabb,
        uint32_t active_lights,
        FrameSyncData& frame) {
        frame_counter += 1U;
        legacy_texel_verts_frame = 0U;
        mesh_verts_cpu.clear();
        shadow_verts_cpu.clear();
        vfx_verts_cpu.clear();

        // 1. Platforms
        for (const PlatformDrawCmd& plat : scene.platforms) {
            if (!plat.bounds.overlaps(cam_aabb)) {
                continue;
            }
            const float z = plat.one_way ? -0.05f : -0.10f;
            const Vec4 base_albedo = plat.one_way
                ? Vec4{0.15f, 0.17f, 0.23f, 1.0f}
                : Vec4{0.15f, 0.16f, 0.21f, 1.0f};
            const Vec4 drmo = plat.one_way
                ? Vec4{0.5f, 0.42f, 0.48f, 1.0f}
                : Vec4{0.5f, 0.78f, 0.08f, 1.0f};

            push_mesh_quad_ccw(
                {plat.bounds.min_x, plat.bounds.min_y},
                {plat.bounds.max_x, plat.bounds.max_y},
                z,
                {0.0f, 0.0f, 1.0f},
                base_albedo,
                drmo,
                {0.0f, 0.0f, 0.0f},
                -0.45f);

            const float bevel_h = std::min(
                plat.one_way ? 0.09f : 0.16f,
                (plat.bounds.max_y - plat.bounds.min_y) * 0.4f);
            if (bevel_h > 1e-4f) {
                push_mesh_quad_ccw(
                    {plat.bounds.min_x, plat.bounds.max_y - bevel_h},
                    {plat.bounds.max_x, plat.bounds.max_y},
                    z + 0.005f,
                    normalize(Vec3{0.0f, 0.78f, 0.62f}),
                    {base_albedo.x * 1.35f, base_albedo.y * 1.35f, base_albedo.z * 1.40f, 1.0f},
                    {0.5f, plat.one_way ? 0.30f : 0.62f, plat.one_way ? 0.65f : 0.12f, 1.0f},
                    {0.0f, 0.0f, 0.0f},
                    -0.65f);
            }
        }

        // 2. Contact Shadows
        for (const SpriteDrawCmd& cmd : scene.sprites) {
            if (cmd.is_ghost || cmd.alpha <= 0.05f) {
                continue;
            }
            if (cmd.atlas != nullptr && cmd.atlas->valid()) {
                const Vec2 center = umbra::art::flipbook_world_center(
                    cmd.world_pos, cmd.world_size, cmd.pivot, cmd.flip_x);
                append_contact_shadow_at(
                    {center.x, center.y - cmd.world_size.y * 0.5f},
                    cmd.world_size.x * 0.42f,
                    scene.platforms);
            } else if (cmd.atlas == nullptr && is_sprite_valid(cmd.sprite)) {
                append_contact_shadow_at(
                    {cmd.world_pos.x, cmd.world_pos.y - cmd.world_size.y * 0.5f},
                    cmd.world_size.x * 0.42f,
                    scene.platforms);
            }
        }
        for (const SkinnedMeshDrawCmd& cmd : scene.skinned_meshes) {
            if (cmd.model != nullptr && !cmd.model->primitives.empty() && cmd.world_scale > 1e-4f) {
                append_contact_shadow_at(cmd.world_pos, 0.62f * cmd.world_scale, scene.platforms);
            }
        }

        // 3. Multi-Layer 2.5D Sprites (legacy path: atlas == nullptr, capped per sprite & per frame)
        for (const SpriteDrawCmd& cmd : scene.sprites) {
            if (cmd.atlas != nullptr || cmd.is_ghost || !is_sprite_valid(cmd.sprite) || cmd.alpha <= 0.01f) {
                continue;
            }
            const Aabb2D sp_aabb = Aabb2D::from_center_extents(
                cmd.world_pos,
                {cmd.world_size.x * 0.55f, cmd.world_size.y * 0.55f});
            if (!sp_aabb.overlaps(cam_aabb)) {
                continue;
            }

            const umbra::art::MultiLayerSprite25D& sp = *cmd.sprite;
            const umbra::art::Material25D& mat = cmd.material;
            const uint32_t step = (sp.width >= 48U && sp.height >= 48U) ? 2U : 1U;
            const float cell_w = cmd.world_size.x / static_cast<float>(sp.width) * static_cast<float>(step);
            const float cell_h = cmd.world_size.y / static_cast<float>(sp.height) * static_cast<float>(step);
            const float base_x = cmd.world_pos.x - cmd.world_size.x * 0.5f;
            const float top_y = cmd.world_pos.y + cmd.world_size.y * 0.5f;
            const float flash = saturate(mat.hit_flash);

            uint32_t sprite_verts = 0U;
            bool cap_hit = false;
            for (uint32_t sy = 0U; sy < sp.height && !cap_hit; sy += step) {
                for (uint32_t sx = 0U; sx < sp.width; sx += step) {
                    const uint32_t sample_x = cmd.flip_x ? (sp.width - 1U - sx) : sx;
                    const std::size_t idx = static_cast<std::size_t>(sy) * sp.width + sample_x;
                    const Vec4 alb_s = sp.albedo_rgba[idx];
                    const float eff_a = alb_s.w * mat.albedo_tint.w * cmd.alpha;
                    if (eff_a < 0.35f) {
                        continue;
                    }
                    if (sprite_verts + 6U > kLegacyTexelMaxVerticesPerSprite ||
                        legacy_texel_verts_frame + 6U > kLegacyTexelMaxVerticesPerFrame) {
                        last_stats.legacy_texel_cap_hits += 1U;
                        warn_legacy_texel_cap_once(
                            sp.width,
                            sp.height,
                            kLegacyTexelMaxVerticesPerSprite,
                            kLegacyTexelMaxVerticesPerFrame);
                        cap_hit = true;
                        break;
                    }

                    Vec3 alb{
                        alb_s.x * mat.albedo_tint.x,
                        alb_s.y * mat.albedo_tint.y,
                        alb_s.z * mat.albedo_tint.z
                    };
                    Vec3 n = sp.normal_xyz[idx];
                    if (cmd.flip_x) {
                        n.x = -n.x;
                    }
                    n = normalize(lerp(Vec3{0.0f, 0.0f, 1.0f}, n, mat.normal_strength));

                    const Vec4 drmo_s = sp.drmo[idx];
                    const float roughness = clamp(lerp(drmo_s.y, mat.roughness, 0.35f), 0.05f, 0.98f);
                    const float metallic = saturate(drmo_s.z * (0.45f + 0.55f * mat.metallic));
                    const float ao = clamp(drmo_s.w, 0.1f, 1.0f);

                    const Vec3 em_s = sp.emissive_rgb[idx];
                    const float e_max = std::max({em_s.x, em_s.y, em_s.z});
                    const float e_min = std::min({em_s.x, em_s.y, em_s.z});
                    const float e_sat = e_max > 1e-4f ? (e_max - e_min) / e_max : 0.0f;
                    Vec3 emissive =
                        lerp(em_s * mat.emissive_color, em_s, e_sat) * mat.emissive_intensity;
                    if (flash > 0.001f) {
                        alb = lerp(alb, Vec3{1.0f, 0.94f, 0.85f}, flash * 0.85f);
                        emissive += Vec3{1.8f, 1.5f, 1.15f} * flash;
                    }

                    const float x0 = base_x + static_cast<float>(sx) * (cmd.world_size.x / static_cast<float>(sp.width));
                    const float y1 = top_y - static_cast<float>(sy) * (cmd.world_size.y / static_cast<float>(sp.height));
                    const float z = cmd.z_layer + drmo_s.x * 0.45f;

                    push_mesh_quad_ccw(
                        {x0, y1 - cell_h},
                        {x0 + cell_w, y1},
                        z,
                        n,
                        {alb.x, alb.y, alb.z, eff_a},
                        {drmo_s.x, roughness, metallic, ao},
                        emissive,
                        mat.rim_intensity);
                    sprite_verts += 6U;
                    legacy_texel_verts_frame += 6U;
                    last_stats.legacy_texel_vertices += 6U;
                }
            }
            if (sprite_verts > 0U) {
                last_stats.sprites_drawn += 1U;
            }
        }

        // 3b. Flipbook 2D Sprites (6 vertices/sprite, grouped by atlas_id)
        build_flipbook_batches(scene, cam_aabb, frame);

        // 4. 3D Skinned Meshes (glTF 2.0 LBS 4-bone)
        for (const SkinnedMeshDrawCmd& cmd : scene.skinned_meshes) {
            if (cmd.model == nullptr || cmd.model->primitives.empty() || cmd.world_scale <= 1e-4f) {
                continue;
            }
            const assets::GltfModel& model = *cmd.model;
            const art::Material25D& mat25d = cmd.material;
            const Mat4 rot = Mat4::multiply(
                Mat4::rotation_x(cmd.pitch_degrees * kDegToRad),
                Mat4::rotation_y(cmd.yaw_degrees * kDegToRad));
            const float flash = saturate(mat25d.hit_flash);
            const bool apply_normal_strength = std::abs(mat25d.normal_strength - 1.0f) > 1e-3f;
            const bool has_bones = !cmd.bone_palette.empty();
            bool drew_any = false;

            for (const assets::MeshPrimitive& prim : model.primitives) {
                if (prim.vertices.empty() || prim.indices.size() < 3U) {
                    continue;
                }
                assets::PbrMaterial pbr_mat{};
                if (prim.material_index >= 0 &&
                    static_cast<std::size_t>(prim.material_index) < model.materials.size()) {
                    pbr_mat = model.materials[static_cast<std::size_t>(prim.material_index)];
                }
                const float mat_alpha = pbr_mat.base_color.w * mat25d.albedo_tint.w;
                if (mat_alpha < 0.2f) {
                    continue;
                }

                const Vec3 mat_albedo{
                    pbr_mat.base_color.x * mat25d.albedo_tint.x,
                    pbr_mat.base_color.y * mat25d.albedo_tint.y,
                    pbr_mat.base_color.z * mat25d.albedo_tint.z
                };
                const float roughness = clamp(pbr_mat.roughness, 0.04f, 0.98f);
                const float metallic = saturate(pbr_mat.metallic);
                Vec3 emissive = pbr_mat.emissive * std::max(mat25d.emissive_intensity, 0.0f);
                if (flash > 0.001f) {
                    emissive += Vec3{1.8f, 1.5f, 1.15f} * flash;
                }
                const float rim_mask = saturate(pbr_mat.rim_mask) * mat25d.rim_intensity;

                skinned_tmp_pos.resize(prim.vertices.size());
                skinned_tmp_nrm.resize(prim.vertices.size());

                for (std::size_t vi = 0U; vi < prim.vertices.size(); ++vi) {
                    const assets::SkinnedVertex& sv = prim.vertices[vi];
                    Vec3 local_pos = sv.position;
                    Vec3 local_nrm = sv.normal;

                    if (has_bones) {
                        const std::array<float, 4> ws = {
                            sv.weights.x, sv.weights.y, sv.weights.z, sv.weights.w
                        };
                        Vec3 p_acc{0.0f, 0.0f, 0.0f};
                        Vec3 n_acc{0.0f, 0.0f, 0.0f};
                        float w_sum = 0.0f;

                        for (std::size_t b = 0U; b < 4U; ++b) {
                            const float wb = ws[b];
                            if (wb <= 1e-6f) {
                                continue;
                            }
                            const std::size_t j = static_cast<std::size_t>(sv.joints[b]);
                            if (j < cmd.bone_palette.size()) {
                                p_acc += cmd.bone_palette[j].transform_point(sv.position) * wb;
                                n_acc += cmd.bone_palette[j].transform_dir(sv.normal) * wb;
                            } else {
                                p_acc += sv.position * wb;
                                n_acc += sv.normal * wb;
                            }
                            w_sum += wb;
                        }
                        if (w_sum > 1e-6f) {
                            const float inv_w = 1.0f / w_sum;
                            local_pos = p_acc * inv_w;
                            local_nrm = n_acc * inv_w;
                        }
                    }

                    Vec3 posed_pos = rot.transform_point(local_pos);
                    Vec3 posed_nrm = normalize(rot.transform_dir(local_nrm));
                    if (cmd.flip_x) {
                        posed_pos.x = -posed_pos.x;
                        posed_nrm.x = -posed_nrm.x;
                    }
                    if (apply_normal_strength) {
                        posed_nrm = normalize(lerp(Vec3{0.0f, 0.0f, 1.0f}, posed_nrm, mat25d.normal_strength));
                    }

                    skinned_tmp_pos[vi] = {
                        cmd.world_pos.x + posed_pos.x * cmd.world_scale,
                        cmd.world_pos.y + posed_pos.y * cmd.world_scale,
                        cmd.z_layer + 0.20f + posed_pos.z * cmd.world_scale * 0.25f
                    };
                    skinned_tmp_nrm[vi] = posed_nrm;
                }

                const std::size_t vcount = prim.vertices.size();
                for (std::size_t ti = 0U; ti + 2U < prim.indices.size(); ti += 3U) {
                    const uint32_t i0 = prim.indices[ti + 0U];
                    uint32_t i1 = prim.indices[ti + 1U];
                    uint32_t i2 = prim.indices[ti + 2U];
                    if (i0 >= vcount || i1 >= vcount || i2 >= vcount) {
                        continue;
                    }
                    if (cmd.flip_x) {
                        std::swap(i1, i2);
                    }
                    const std::array<uint32_t, 3> tri = {i0, i1, i2};
                    for (const uint32_t vi : tri) {
                        const Vec3& wp = skinned_tmp_pos[vi];
                        const Vec3& wn = skinned_tmp_nrm[vi];
                        const Vec4& vc = prim.vertices[vi].color;

                        Vec3 alb{
                            mat_albedo.x * vc.x,
                            mat_albedo.y * vc.y,
                            mat_albedo.z * vc.z
                        };
                        if (flash > 0.001f) {
                            alb = lerp(alb, Vec3{1.0f, 0.94f, 0.85f}, flash * 0.85f);
                        }
                        const float ao = clamp(0.72f + 0.28f * (wn.y * 0.5f + 0.5f), 0.55f, 1.0f);

                        MeshVertex25D mv{};
                        mv.pos[0] = wp.x;
                        mv.pos[1] = wp.y;
                        mv.pos[2] = wp.z;
                        mv.normal[0] = wn.x;
                        mv.normal[1] = wn.y;
                        mv.normal[2] = wn.z;
                        mv.albedo_alpha[0] = alb.x;
                        mv.albedo_alpha[1] = alb.y;
                        mv.albedo_alpha[2] = alb.z;
                        mv.albedo_alpha[3] = mat_alpha * vc.w;
                        mv.drmo[0] = 0.5f;
                        mv.drmo[1] = roughness;
                        mv.drmo[2] = metallic;
                        mv.drmo[3] = ao;
                        mv.emissive[0] = emissive.x;
                        mv.emissive[1] = emissive.y;
                        mv.emissive[2] = emissive.z;
                        mv.rim_mask = rim_mask;
                        mesh_verts_cpu.push_back(mv);
                    }
                }
                drew_any = true;
            }
            if (drew_any) {
                last_stats.sprites_drawn += 1U;
            }
        }

        // 5. Additive HDR VFX (Light Halos, Afterimages, Slash Ribbons, Sparks)
        uint32_t emitted_halos = 0U;
        for (const PointLight25D& pl : scene.lights) {
            if (emitted_halos >= active_lights) {
                break;
            }
            if (pl.intensity <= 0.001f || pl.radius <= 0.01f) {
                continue;
            }
            const float r = pl.radius;
            const Vec3 col = pl.color * (0.11f * pl.intensity);
            push_vfx_quad(
                {pl.pos.x - r, pl.pos.y - r, 0.5f}, {-1.0f, -1.0f},
                {pl.pos.x + r, pl.pos.y - r, 0.5f}, { 1.0f, -1.0f},
                {pl.pos.x + r, pl.pos.y + r, 0.5f}, { 1.0f,  1.0f},
                {pl.pos.x - r, pl.pos.y + r, 0.5f}, {-1.0f,  1.0f},
                {col.x, col.y, col.z, 1.0f},
                0.0f);
            emitted_halos += 1U;
        }

        for (const SpriteDrawCmd& cmd : scene.sprites) {
            if (cmd.atlas != nullptr || !cmd.is_ghost || !is_sprite_valid(cmd.sprite) || cmd.alpha <= 0.01f) {
                continue;
            }
            const umbra::art::MultiLayerSprite25D& sp = *cmd.sprite;
            const uint32_t step = (sp.width >= 32U && sp.height >= 32U) ? 2U : 1U;
            const float cell_w = cmd.world_size.x / static_cast<float>(sp.width) * static_cast<float>(step);
            const float cell_h = cmd.world_size.y / static_cast<float>(sp.height) * static_cast<float>(step);
            const float base_x = cmd.world_pos.x - cmd.world_size.x * 0.5f;
            const float top_y = cmd.world_pos.y + cmd.world_size.y * 0.5f;

            uint32_t sprite_verts = 0U;
            bool cap_hit = false;
            for (uint32_t sy = 0U; sy < sp.height && !cap_hit; sy += step) {
                for (uint32_t sx = 0U; sx < sp.width; sx += step) {
                    const uint32_t sample_x = cmd.flip_x ? (sp.width - 1U - sx) : sx;
                    const std::size_t idx = static_cast<std::size_t>(sy) * sp.width + sample_x;
                    const float a = sp.albedo_rgba[idx].w * cmd.alpha;
                    if (a <= 0.05f) {
                        continue;
                    }
                    if (sprite_verts + 6U > kLegacyTexelMaxVerticesPerSprite ||
                        legacy_texel_verts_frame + 6U > kLegacyTexelMaxVerticesPerFrame) {
                        last_stats.legacy_texel_cap_hits += 1U;
                        warn_legacy_texel_cap_once(
                            sp.width,
                            sp.height,
                            kLegacyTexelMaxVerticesPerSprite,
                            kLegacyTexelMaxVerticesPerFrame);
                        cap_hit = true;
                        break;
                    }
                    const float edge = std::pow(1.0f - saturate(std::abs(sp.normal_xyz[idx].z)), 1.6f);
                    const Vec3 ghost_col = cmd.ghost_tint * (0.45f + 1.45f * edge);
                    const float x0 = base_x + static_cast<float>(sx) * (cmd.world_size.x / static_cast<float>(sp.width));
                    const float y1 = top_y - static_cast<float>(sy) * (cmd.world_size.y / static_cast<float>(sp.height));
                    push_vfx_quad(
                        {x0, y1 - cell_h, cmd.z_layer}, {0.0f, 0.0f},
                        {x0 + cell_w, y1 - cell_h, cmd.z_layer}, {1.0f, 0.0f},
                        {x0 + cell_w, y1, cmd.z_layer}, {1.0f, 1.0f},
                        {x0, y1, cmd.z_layer}, {0.0f, 1.0f},
                        {ghost_col.x, ghost_col.y, ghost_col.z, saturate(a * 0.65f)},
                        3.0f);
                    sprite_verts += 6U;
                    legacy_texel_verts_frame += 6U;
                    last_stats.legacy_texel_vertices += 6U;
                }
            }
            if (sprite_verts > 0U) {
                last_stats.sprites_drawn += 1U;
            }
        }

        for (std::size_t i = 0U; i + 1U < scene.slash_points.size(); ++i) {
            const auto& p0 = scene.slash_points[i];
            const auto& p1 = scene.slash_points[i + 1U];
            const float life0 = p0.lifetime > 1e-4f ? saturate(1.0f - p0.age / p0.lifetime) : 0.0f;
            const float life1 = p1.lifetime > 1e-4f ? saturate(1.0f - p1.age / p1.lifetime) : 0.0f;
            if (life0 <= 0.01f && life1 <= 0.01f) {
                continue;
            }
            push_vfx_quad(
                {p0.base.x, p0.base.y, 0.8f}, {0.0f, life0},
                {p0.tip.x, p0.tip.y, 0.8f}, {1.0f, life0},
                {p1.tip.x, p1.tip.y, 0.8f}, {1.0f, life1},
                {p1.base.x, p1.base.y, 0.8f}, {0.0f, life1},
                {1.0f, 1.0f, 1.0f, 1.0f},
                1.0f);
        }

        for (const SparkDrawCmd& sp : scene.sparks) {
            const float alpha = saturate(sp.alpha);
            if (alpha <= 0.005f || sp.radius <= 1e-5f) {
                continue;
            }
            const float half_w = sp.radius * 2.4f;
            const Vec2 dir = sp.world_pos - sp.prev_world_pos;
            const float len = length(dir);
            const Vec2 fwd = len > 1e-4f ? Vec2{dir.x / len, dir.y / len} : Vec2{1.0f, 0.0f};
            const Vec2 perp{-fwd.y * half_w, fwd.x * half_w};
            const Vec2 tail = sp.prev_world_pos - fwd * (half_w * 0.65f);
            const Vec2 head = sp.world_pos + fwd * (half_w * 0.65f);

            push_vfx_quad(
                {tail.x - perp.x, tail.y - perp.y, 0.9f}, {0.0f, -1.0f},
                {head.x - perp.x, head.y - perp.y, 0.9f}, {1.0f, -1.0f},
                {head.x + perp.x, head.y + perp.y, 0.9f}, {1.0f,  1.0f},
                {tail.x + perp.x, tail.y + perp.y, 0.9f}, {0.0f,  1.0f},
                {sp.hdr_color.x, sp.hdr_color.y, sp.hdr_color.z, alpha},
                2.0f);
        }

        // #5 Shared-device GPU compute particles (curl noise) & #15 ambient HDR particles
        ambient_particles.step_and_build(
            scene,
            std::max(swapchain_extent.width, 1u),
            std::max(swapchain_extent.height, 1u),
            frame_counter,
            reinterpret_cast<void*>(phys_device),
            reinterpret_cast<void*>(device),
            reinterpret_cast<void*>(graphics_queue),
            graphics_family,
            ambient_sparks_tmp);
        for (const SparkDrawCmd& p : ambient_sparks_tmp) {
            const float r = p.radius;
            push_vfx_quad(
                {p.world_pos.x - r, p.world_pos.y - r, 0.85f}, {-1.0f, -1.0f},
                {p.world_pos.x + r, p.world_pos.y - r, 0.85f}, { 1.0f, -1.0f},
                {p.world_pos.x + r, p.world_pos.y + r, 0.85f}, { 1.0f,  1.0f},
                {p.world_pos.x - r, p.world_pos.y + r, 0.85f}, {-1.0f,  1.0f},
                {p.hdr_color.x, p.hdr_color.y, p.hdr_color.z, p.alpha},
                0.0f);
        }
    }

    [[nodiscard]] bool render_and_present(
        const RenderScene25D& scene,
        const HudState* hud,
        std::span<const uint8_t> custom_rgba8_overlay) {
        if (!initialized || window == nullptr) {
            return false;
        }

        if (window->consume_resized()) {
            if (!create_or_recreate_swapchain(
                    window->framebuffer_width(),
                    window->framebuffer_height())) {
                return false;
            }
        }

        // Recover cleanly from minimized state (0x0 extent) once framebuffer becomes non-zero
        if (swapchain == VK_NULL_HANDLE || swapchain_extent.width == 0U || swapchain_extent.height == 0U) {
            const uint32_t cur_w = window->framebuffer_width();
            const uint32_t cur_h = window->framebuffer_height();
            if (cur_w == 0U || cur_h == 0U) {
                return true;
            }
            if (!create_or_recreate_swapchain(cur_w, cur_h)) {
                return false;
            }
            if (swapchain == VK_NULL_HANDLE || swapchain_extent.width == 0U || swapchain_extent.height == 0U) {
                return true;
            }
        }

        const auto start_tp = std::chrono::steady_clock::now();
        last_stats = RenderStats{};

        FrameSyncData& frame = frames[current_frame];

        if (vkWaitForFences(device, 1U, &frame.in_flight, VK_TRUE, UINT64_MAX) != VK_SUCCESS) {
            last_error_str = "vkWaitForFences failed";
            return false;
        }
        if (timestamp_pool != VK_NULL_HANDLE && frame.timestamps_written) {
            uint64_t ts[kTimestampsPerFrame]{};
            const uint32_t base_q = current_frame * kTimestampsPerFrame;
            const VkResult qres = vkGetQueryPoolResults(
                device, timestamp_pool, base_q, kTimestampsPerFrame,
                sizeof(ts), ts, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT);
            if (qres == VK_SUCCESS && ts[3] >= ts[0]) {
                const double to_ms = last_gpu_timings.timestamp_period_ns * 1e-6;
                last_gpu_timings.valid = true;
                last_gpu_timings.total_gpu_ms = static_cast<double>(ts[3] - ts[0]) * to_ms;
                last_gpu_timings.backdrop_ms = ts[1] >= ts[0] ? static_cast<double>(ts[1] - ts[0]) * to_ms : 0.0;
                last_gpu_timings.scene_ms = ts[2] >= ts[1] ? static_cast<double>(ts[2] - ts[1]) * to_ms : 0.0;
                last_gpu_timings.tonemap_hud_ms = ts[3] >= ts[2] ? static_cast<double>(ts[3] - ts[2]) * to_ms : 0.0;
            }
            frame.timestamps_written = false;
        }

        // Upload per-frame UBO & dynamic vertex buffers (before acquiring swapchain image
        // and before resetting frame.in_flight so allocation errors never leak sync state)
        const uint32_t w = swapchain_extent.width;
        const uint32_t h = swapchain_extent.height;
        const float aspect = static_cast<float>(w) / static_cast<float>(h);
        const float world_h = std::max(scene.viewport_world_height, 0.5f);
        const float world_w = world_h * aspect;
        const Aabb2D cam_aabb = Aabb2D::from_center_extents(
            scene.camera_pos,
            {world_w * 0.55f, world_h * 0.55f});

        SceneLightingUBO ubo{};
        ubo.camera_info[0] = scene.camera_pos.x;
        ubo.camera_info[1] = scene.camera_pos.y;
        ubo.camera_info[2] = world_h;
        ubo.camera_info[3] = aspect;
        ubo.sun_dir_int[0] = scene.sun.dir.x;
        ubo.sun_dir_int[1] = scene.sun.dir.y;
        ubo.sun_dir_int[2] = scene.sun.dir.z;
        ubo.sun_dir_int[3] = scene.sun.intensity;
        ubo.sun_color_time[0] = scene.sun.color.x;
        ubo.sun_color_time[1] = scene.sun.color.y;
        ubo.sun_color_time[2] = scene.sun.color.z;
        ubo.sun_color_time[3] = scene.time_sec;

        Vec3 rim_col{0.42f, 0.62f, 1.0f};
        float rim_pow = 3.2f;
        if (!scene.skinned_meshes.empty()) {
            rim_col = scene.skinned_meshes[0].material.rim_color;
            rim_pow = scene.skinned_meshes[0].material.rim_power;
        } else {
            for (const SpriteDrawCmd& sp : scene.sprites) {
                if (!sp.is_ghost) {
                    rim_col = sp.material.rim_color;
                    rim_pow = sp.material.rim_power;
                    break;
                }
            }
        }
        ubo.rim_color_power[0] = rim_col.x;
        ubo.rim_color_power[1] = rim_col.y;
        ubo.rim_color_power[2] = rim_col.z;
        ubo.rim_color_power[3] = std::max(rim_pow, 0.5f);

        uint32_t active_lights = 0U;
        for (const PointLight25D& pl : scene.lights) {
            if (active_lights >= kMaxGpuPointLights) {
                break;
            }
            if (pl.intensity <= 0.001f || pl.radius <= 0.01f) {
                continue;
            }
            GpuPointLight& dst = ubo.lights[active_lights];
            dst.pos_radius[0] = pl.pos.x;
            dst.pos_radius[1] = pl.pos.y;
            dst.pos_radius[2] = pl.pos.z;
            dst.pos_radius[3] = pl.radius;
            dst.color_intensity[0] = pl.color.x;
            dst.color_intensity[1] = pl.color.y;
            dst.color_intensity[2] = pl.color.z;
            dst.color_intensity[3] = pl.intensity;
            active_lights += 1U;
        }
        ubo.fog_color_count[0] = 0.10f;
        ubo.fog_color_count[1] = 0.14f;
        ubo.fog_color_count[2] = 0.24f;
        ubo.fog_color_count[3] = static_cast<float>(active_lights);
        last_stats.lights_evaluated = active_lights;

        std::memcpy(frame.ubo_buf.mapped, &ubo, sizeof(SceneLightingUBO));
        build_scene_batches(scene, cam_aabb, active_lights, frame);

        if (!ensure_vb_capacity(frame.mesh_vb, mesh_verts_cpu.size() * sizeof(MeshVertex25D)) ||
            !ensure_vb_capacity(frame.shadow_vb, shadow_verts_cpu.size() * sizeof(VfxVertex25D)) ||
            !ensure_vb_capacity(frame.vfx_vb, vfx_verts_cpu.size() * sizeof(VfxVertex25D)) ||
            !ensure_vb_capacity(frame.sprite_vb, sprite_verts_cpu.size() * sizeof(SpriteVertex25D))) {
            last_error_str = "Failed resizing dynamic vertex buffers";
            return false;
        }
        if (!mesh_verts_cpu.empty()) {
            std::memcpy(
                frame.mesh_vb.mapped,
                mesh_verts_cpu.data(),
                mesh_verts_cpu.size() * sizeof(MeshVertex25D));
        }
        if (!shadow_verts_cpu.empty()) {
            std::memcpy(
                frame.shadow_vb.mapped,
                shadow_verts_cpu.data(),
                shadow_verts_cpu.size() * sizeof(VfxVertex25D));
        }
        if (!vfx_verts_cpu.empty()) {
            std::memcpy(
                frame.vfx_vb.mapped,
                vfx_verts_cpu.data(),
                vfx_verts_cpu.size() * sizeof(VfxVertex25D));
        }
        if (!sprite_verts_cpu.empty()) {
            std::memcpy(
                frame.sprite_vb.mapped,
                sprite_verts_cpu.data(),
                sprite_verts_cpu.size() * sizeof(SpriteVertex25D));
        }

        // Prepare optional Pass 5 RGBA8 HUD / custom overlay staging upload
        const std::size_t overlay_bytes =
            static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4U;
        const bool has_custom_overlay = custom_rgba8_overlay.size() >= overlay_bytes;
        const bool want_hud_pass =
            (pipe_hud != VK_NULL_HANDLE) &&
            (frame.hud_img.image != VK_NULL_HANDLE) &&
            (hud != nullptr || has_custom_overlay);

        if (want_hud_pass) {
            if (!ensure_hud_staging_capacity(frame.hud_staging, overlay_bytes)) {
                last_error_str = "Failed allocating per-frame HUD staging buffer";
                return false;
            }
            if (hud != nullptr && !has_custom_overlay) {
                hud_rgba8_cpu.resize(overlay_bytes);
                HudRenderer::rasterize_rgba8(hud_rgba8_cpu, w, h, *hud);
                std::memcpy(frame.hud_staging.mapped, hud_rgba8_cpu.data(), overlay_bytes);
            } else if (hud == nullptr && has_custom_overlay) {
                std::memcpy(frame.hud_staging.mapped, custom_rgba8_overlay.data(), overlay_bytes);
            } else {
                // Both SoTN HUD and custom overlay (e.g., EditorOverlay): composite custom over HUD
                hud_rgba8_cpu.resize(overlay_bytes);
                HudRenderer::rasterize_rgba8(hud_rgba8_cpu, w, h, *hud);
                const std::size_t px_count =
                    static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
                for (std::size_t i = 0U; i < px_count; ++i) {
                    const std::size_t off = i * 4U;
                    const uint32_t sa = custom_rgba8_overlay[off + 3U];
                    if (sa == 0U) {
                        continue;
                    }
                    if (sa == 255U) {
                        hud_rgba8_cpu[off + 0U] = custom_rgba8_overlay[off + 0U];
                        hud_rgba8_cpu[off + 1U] = custom_rgba8_overlay[off + 1U];
                        hud_rgba8_cpu[off + 2U] = custom_rgba8_overlay[off + 2U];
                        hud_rgba8_cpu[off + 3U] = 255U;
                        continue;
                    }
                    const uint32_t da = hud_rgba8_cpu[off + 3U];
                    const uint32_t dc = (da * (255U - sa) + 127U) / 255U;
                    const uint32_t oa = std::min(255U, sa + dc);
                    if (oa > 0U) {
                        hud_rgba8_cpu[off + 0U] = static_cast<uint8_t>(std::min(
                            255U,
                            (custom_rgba8_overlay[off + 0U] * sa + hud_rgba8_cpu[off + 0U] * dc + oa / 2U) / oa));
                        hud_rgba8_cpu[off + 1U] = static_cast<uint8_t>(std::min(
                            255U,
                            (custom_rgba8_overlay[off + 1U] * sa + hud_rgba8_cpu[off + 1U] * dc + oa / 2U) / oa));
                        hud_rgba8_cpu[off + 2U] = static_cast<uint8_t>(std::min(
                            255U,
                            (custom_rgba8_overlay[off + 2U] * sa + hud_rgba8_cpu[off + 2U] * dc + oa / 2U) / oa));
                        hud_rgba8_cpu[off + 3U] = static_cast<uint8_t>(oa);
                    }
                }
                std::memcpy(frame.hud_staging.mapped, hud_rgba8_cpu.data(), overlay_bytes);
            }
        }

        // Acquire next swapchain image and wait if an earlier frame-in-flight still owns it
        uint32_t image_index = 0U;
        const VkResult acquire_res = vkAcquireNextImageKHR(
            device,
            swapchain,
            UINT64_MAX,
            frame.image_available,
            VK_NULL_HANDLE,
            &image_index);

        if (acquire_res == VK_ERROR_OUT_OF_DATE_KHR) {
            return create_or_recreate_swapchain(
                window->framebuffer_width(),
                window->framebuffer_height());
        }
        if (acquire_res != VK_SUCCESS && acquire_res != VK_SUBOPTIMAL_KHR) {
            last_error_str = "vkAcquireNextImageKHR failed";
            return false;
        }

        if (image_index < images_in_flight.size() &&
            images_in_flight[image_index] != VK_NULL_HANDLE &&
            images_in_flight[image_index] != frame.in_flight) {
            if (vkWaitForFences(
                    device, 1U, &images_in_flight[image_index], VK_TRUE, UINT64_MAX) != VK_SUCCESS) {
                last_error_str = "vkWaitForFences(image_in_flight) failed";
                return false;
            }
        }

        if (vkResetCommandBuffer(frame.cmd_buf, 0U) != VK_SUCCESS) {
            last_error_str = "Failed resetting command buffer";
            return false;
        }

        // Record 4 (+ optional 5th HUD) Dynamic Rendering passes into swapchain_views[image_index]
        VkCommandBufferBeginInfo begin_info{};
        begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if (vkBeginCommandBuffer(frame.cmd_buf, &begin_info) != VK_SUCCESS) {
            last_error_str = "vkBeginCommandBuffer failed";
            return false;
        }
        const uint32_t ts_base = current_frame * kTimestampsPerFrame;
        if (timestamp_pool != VK_NULL_HANDLE) {
            vkCmdResetQueryPool(frame.cmd_buf, timestamp_pool, ts_base, kTimestampsPerFrame);
            vkCmdWriteTimestamp(frame.cmd_buf, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, timestamp_pool, ts_base + 0U);
        }

        const VkViewport viewport{
            0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), 0.0f, 1.0f
        };
        const VkRect2D scissor{{0, 0}, {w, h}};
        const VkImage sc_image = swapchain_images[image_index];
        const VkImageView sc_view = swapchain_views[image_index];

        // Barrier 1: Transition per-frame HDR + Depth + acquired Swapchain target -> ATTACHMENT_OPTIMAL
        // sc_image uses srcStageMask=COLOR_ATTACHMENT_OUTPUT_BIT to chain after wait_info semaphore.
        {
            std::array<VkImageMemoryBarrier2, 3> barriers{};
            barriers[0] = make_image_barrier(
                frame.hdr_img.image,
                VK_IMAGE_ASPECT_COLOR_BIT,
                VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
                0U,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            barriers[1] = make_image_barrier(
                frame.depth_img.image,
                VK_IMAGE_ASPECT_DEPTH_BIT,
                VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
                0U,
                VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                    VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
            barriers[2] = make_image_barrier(
                sc_image,
                VK_IMAGE_ASPECT_COLOR_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                0U,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

            VkDependencyInfo dep{};
            dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            dep.imageMemoryBarrierCount = static_cast<uint32_t>(barriers.size());
            dep.pImageMemoryBarriers = barriers.data();
            vkCmdPipelineBarrier2(frame.cmd_buf, &dep);
        }

        // Pass 1: Gothic Parallax Backdrop -> per-frame HDR RGBA16F
        {
            VkRenderingAttachmentInfo color_att{};
            color_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_att.imageView = frame.hdr_img.view;
            color_att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_att.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingInfo ri{};
            ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            ri.renderArea = scissor;
            ri.layerCount = 1U;
            ri.colorAttachmentCount = 1U;
            ri.pColorAttachments = &color_att;

            vkCmdBeginRendering(frame.cmd_buf, &ri);
            vkCmdSetViewport(frame.cmd_buf, 0U, 1U, &viewport);
            vkCmdSetScissor(frame.cmd_buf, 0U, 1U, &scissor);
            vkCmdBindPipeline(frame.cmd_buf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_backdrop);

            BackdropPushConstants pc{};
            pc.camera_pos[0] = scene.camera_pos.x;
            pc.camera_pos[1] = scene.camera_pos.y;
            pc.viewport_world_height = world_h;
            pc.time_sec = scene.time_sec;
            pc.aspect = aspect;
            pc.biome_id = (scene.biome == BiomeKind::ForestSwamp) ? 1.0f : 0.0f;
            pc.atmosphere_density = scene.effects.atmosphere_density;
            pc.volumetric_light = scene.effects.volumetric_light_intensity;
            pc.hdri_intensity = scene.effects.hdri_intensity;
            pc.volumetric_fog = scene.effects.volumetric_fog_density;
            pc.light_scatter = scene.effects.light_scattering_strength;
            pc.sun_dir_x = scene.sun.dir.x;
            pc.sun_dir_y = scene.sun.dir.y;
            pc.fog_tint[0] = scene.fog_tint.x;
            pc.fog_tint[1] = scene.fog_tint.y;
            pc.fog_tint[2] = scene.fog_tint.z;
            vkCmdPushConstants(
                frame.cmd_buf,
                layout_backdrop,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0U,
                sizeof(BackdropPushConstants),
                &pc);
            vkCmdDraw(frame.cmd_buf, 3U, 1U, 0U, 0U);
            vkCmdEndRendering(frame.cmd_buf);
            last_stats.draw_calls += 1U;
        }

        // Barrier 1b: Pass 1 write -> Pass 2 LOAD_OP_LOAD read/write on per-frame HDR attachment
        {
            const VkImageMemoryBarrier2 barrier = make_image_barrier(
                frame.hdr_img.image,
                VK_IMAGE_ASPECT_COLOR_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

            VkDependencyInfo dep{};
            dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            dep.imageMemoryBarrierCount = 1U;
            dep.pImageMemoryBarriers = &barrier;
            vkCmdPipelineBarrier2(frame.cmd_buf, &dep);
        }

        if (timestamp_pool != VK_NULL_HANDLE) {
            vkCmdWriteTimestamp(frame.cmd_buf, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestamp_pool, ts_base + 1U);
        }
        // Pass 2: Unified 2.5D + 3D Skinned Geometry -> per-frame HDR + D32_SFLOAT
        {
            VkRenderingAttachmentInfo color_att{};
            color_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_att.imageView = frame.hdr_img.view;
            color_att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingAttachmentInfo depth_att{};
            depth_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            depth_att.imageView = frame.depth_img.view;
            depth_att.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            depth_att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            depth_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            depth_att.clearValue.depthStencil = {1.0f, 0U};

            VkRenderingInfo ri{};
            ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            ri.renderArea = scissor;
            ri.layerCount = 1U;
            ri.colorAttachmentCount = 1U;
            ri.pColorAttachments = &color_att;
            ri.pDepthAttachment = &depth_att;

            vkCmdBeginRendering(frame.cmd_buf, &ri);
            if (!mesh_verts_cpu.empty()) {
                vkCmdSetViewport(frame.cmd_buf, 0U, 1U, &viewport);
                vkCmdSetScissor(frame.cmd_buf, 0U, 1U, &scissor);
                vkCmdBindPipeline(frame.cmd_buf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_mesh25d);
                vkCmdBindDescriptorSets(
                    frame.cmd_buf,
                    VK_PIPELINE_BIND_POINT_GRAPHICS,
                    layout_mesh,
                    0U,
                    1U,
                    &frame.mesh_desc_set,
                    0U,
                    nullptr);
                const VkDeviceSize vb_off = 0U;
                vkCmdBindVertexBuffers(frame.cmd_buf, 0U, 1U, &frame.mesh_vb.buffer, &vb_off);
                vkCmdDraw(frame.cmd_buf, static_cast<uint32_t>(mesh_verts_cpu.size()), 1U, 0U, 0U);
                last_stats.draw_calls += 1U;
            }
            vkCmdEndRendering(frame.cmd_buf);
        }

        // Pass 2s: Alpha-Blended Elliptical Contact Shadows -> per-frame HDR
        if (!shadow_verts_cpu.empty() && pipe_shadow25d != VK_NULL_HANDLE) {
            std::array<VkImageMemoryBarrier2, 2> barriers{};
            barriers[0] = make_image_barrier(
                frame.hdr_img.image,
                VK_IMAGE_ASPECT_COLOR_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            barriers[1] = make_image_barrier(
                frame.depth_img.image,
                VK_IMAGE_ASPECT_DEPTH_BIT,
                VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                    VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                    VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT,
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);

            VkDependencyInfo dep{};
            dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            dep.imageMemoryBarrierCount = static_cast<uint32_t>(barriers.size());
            dep.pImageMemoryBarriers = barriers.data();
            vkCmdPipelineBarrier2(frame.cmd_buf, &dep);

            VkRenderingAttachmentInfo color_att{};
            color_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_att.imageView = frame.hdr_img.view;
            color_att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingAttachmentInfo depth_att{};
            depth_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            depth_att.imageView = frame.depth_img.view;
            depth_att.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            depth_att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            depth_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingInfo ri{};
            ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            ri.renderArea = scissor;
            ri.layerCount = 1U;
            ri.colorAttachmentCount = 1U;
            ri.pColorAttachments = &color_att;
            ri.pDepthAttachment = &depth_att;

            vkCmdBeginRendering(frame.cmd_buf, &ri);
            vkCmdSetViewport(frame.cmd_buf, 0U, 1U, &viewport);
            vkCmdSetScissor(frame.cmd_buf, 0U, 1U, &scissor);
            vkCmdBindPipeline(frame.cmd_buf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_shadow25d);
            vkCmdBindDescriptorSets(
                frame.cmd_buf,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                layout_mesh,
                0U,
                1U,
                &frame.mesh_desc_set,
                0U,
                nullptr);
            const VkDeviceSize vb_off = 0U;
            vkCmdBindVertexBuffers(frame.cmd_buf, 0U, 1U, &frame.shadow_vb.buffer, &vb_off);
            vkCmdDraw(frame.cmd_buf, static_cast<uint32_t>(shadow_verts_cpu.size()), 1U, 0U, 0U);
            vkCmdEndRendering(frame.cmd_buf);
            last_stats.draw_calls += 1U;
        }

        // Pass 2b: Flipbook 2D Textured Quads (6 verts/sprite, grouped by atlas) -> per-frame HDR
        if (!flipbook_batches.empty() && pipe_sprite25d != VK_NULL_HANDLE) {
            if (!pending_atlas_uploads.empty()) {
                std::vector<VkImageMemoryBarrier2> to_dst;
                to_dst.reserve(pending_atlas_uploads.size());
                for (const PendingAtlasUpload& up : pending_atlas_uploads) {
                    VkImage target_img = up.is_normal
                        ? atlas_cache[up.atlas_slot].normal_image.image
                        : atlas_cache[up.atlas_slot].image.image;
                    to_dst.push_back(make_image_barrier(
                        target_img,
                        VK_IMAGE_ASPECT_COLOR_BIT,
                        VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
                        0U,
                        VK_PIPELINE_STAGE_2_COPY_BIT,
                        VK_ACCESS_2_TRANSFER_WRITE_BIT,
                        VK_IMAGE_LAYOUT_UNDEFINED,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL));
                }
                VkDependencyInfo dep_dst{};
                dep_dst.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
                dep_dst.imageMemoryBarrierCount = static_cast<uint32_t>(to_dst.size());
                dep_dst.pImageMemoryBarriers = to_dst.data();
                vkCmdPipelineBarrier2(frame.cmd_buf, &dep_dst);

                for (const PendingAtlasUpload& up : pending_atlas_uploads) {
                    VkImage target_img = up.is_normal
                        ? atlas_cache[up.atlas_slot].normal_image.image
                        : atlas_cache[up.atlas_slot].image.image;
                    VkBufferImageCopy region{};
                    region.bufferOffset = up.staging_offset;
                    region.bufferRowLength = 0U;
                    region.bufferImageHeight = 0U;
                    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                    region.imageSubresource.mipLevel = 0U;
                    region.imageSubresource.baseArrayLayer = 0U;
                    region.imageSubresource.layerCount = 1U;
                    region.imageOffset = {0, 0, 0};
                    region.imageExtent = {up.width, up.height, 1U};

                    vkCmdCopyBufferToImage(
                        frame.cmd_buf,
                        frame.atlas_staging.buffer,
                        target_img,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        1U,
                        &region);
                }

                std::vector<VkImageMemoryBarrier2> to_read;
                to_read.reserve(pending_atlas_uploads.size());
                for (const PendingAtlasUpload& up : pending_atlas_uploads) {
                    VkImage target_img = up.is_normal
                        ? atlas_cache[up.atlas_slot].normal_image.image
                        : atlas_cache[up.atlas_slot].image.image;
                    to_read.push_back(make_image_barrier(
                        target_img,
                        VK_IMAGE_ASPECT_COLOR_BIT,
                        VK_PIPELINE_STAGE_2_COPY_BIT,
                        VK_ACCESS_2_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL));
                }
                VkDependencyInfo dep_read{};
                dep_read.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
                dep_read.imageMemoryBarrierCount = static_cast<uint32_t>(to_read.size());
                dep_read.pImageMemoryBarriers = to_read.data();
                vkCmdPipelineBarrier2(frame.cmd_buf, &dep_read);
            }

            // Sync HDR + Depth writes from Pass 2 before Pass 2b alpha-blended flipbook quads
            {
                std::array<VkImageMemoryBarrier2, 2> barriers{};
                barriers[0] = make_image_barrier(
                    frame.hdr_img.image,
                    VK_IMAGE_ASPECT_COLOR_BIT,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
                barriers[1] = make_image_barrier(
                    frame.depth_img.image,
                    VK_IMAGE_ASPECT_DEPTH_BIT,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                        VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                        VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT,
                    VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);

                VkDependencyInfo dep{};
                dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
                dep.imageMemoryBarrierCount = static_cast<uint32_t>(barriers.size());
                dep.pImageMemoryBarriers = barriers.data();
                vkCmdPipelineBarrier2(frame.cmd_buf, &dep);
            }

            VkRenderingAttachmentInfo color_att{};
            color_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_att.imageView = frame.hdr_img.view;
            color_att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingAttachmentInfo depth_att{};
            depth_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            depth_att.imageView = frame.depth_img.view;
            depth_att.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            depth_att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            depth_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingInfo ri{};
            ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            ri.renderArea = scissor;
            ri.layerCount = 1U;
            ri.colorAttachmentCount = 1U;
            ri.pColorAttachments = &color_att;
            ri.pDepthAttachment = &depth_att;

            vkCmdBeginRendering(frame.cmd_buf, &ri);
            vkCmdSetViewport(frame.cmd_buf, 0U, 1U, &viewport);
            vkCmdSetScissor(frame.cmd_buf, 0U, 1U, &scissor);
            vkCmdBindPipeline(frame.cmd_buf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_sprite25d);

            SpritePushConstants spc{};
            spc.cam_pos[0] = scene.camera_pos.x;
            spc.cam_pos[1] = scene.camera_pos.y;
            spc.viewport_h = world_h;
            spc.aspect = aspect;
            vkCmdPushConstants(
                frame.cmd_buf,
                layout_sprite25d,
                VK_SHADER_STAGE_VERTEX_BIT,
                0U,
                sizeof(SpritePushConstants),
                &spc);

            const VkDeviceSize vb_off = 0U;
            vkCmdBindVertexBuffers(frame.cmd_buf, 0U, 1U, &frame.sprite_vb.buffer, &vb_off);

            for (const FlipbookBatch& batch : flipbook_batches) {
                if (batch.is_ui) {
                    continue;
                }
                const std::array<VkDescriptorSet, 2> sets = {
                    atlas_cache[batch.atlas_slot].desc_set,
                    frame.mesh_desc_set
                };
                vkCmdBindDescriptorSets(
                    frame.cmd_buf,
                    VK_PIPELINE_BIND_POINT_GRAPHICS,
                    layout_sprite25d,
                    0U,
                    static_cast<uint32_t>(sets.size()),
                    sets.data(),
                    0U,
                    nullptr);
                vkCmdDraw(frame.cmd_buf, batch.vertex_count, 1U, batch.first_vertex, 0U);
                last_stats.atlas_binds += 1U;
                last_stats.draw_calls += 1U;
            }
            vkCmdEndRendering(frame.cmd_buf);
        }

        // Pass 3: Additive HDR VFX -> per-frame HDR RGBA16F
        if (!vfx_verts_cpu.empty()) {
            // Barrier 1c: Pass 2 write -> Pass 3 LOAD_OP_LOAD + additive blend on HDR attachment
            {
                const VkImageMemoryBarrier2 barrier = make_image_barrier(
                    frame.hdr_img.image,
                    VK_IMAGE_ASPECT_COLOR_BIT,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

                VkDependencyInfo dep{};
                dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
                dep.imageMemoryBarrierCount = 1U;
                dep.pImageMemoryBarriers = &barrier;
                vkCmdPipelineBarrier2(frame.cmd_buf, &dep);
            }

            VkRenderingAttachmentInfo color_att{};
            color_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_att.imageView = frame.hdr_img.view;
            color_att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingInfo ri{};
            ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            ri.renderArea = scissor;
            ri.layerCount = 1U;
            ri.colorAttachmentCount = 1U;
            ri.pColorAttachments = &color_att;

            vkCmdBeginRendering(frame.cmd_buf, &ri);
            vkCmdSetViewport(frame.cmd_buf, 0U, 1U, &viewport);
            vkCmdSetScissor(frame.cmd_buf, 0U, 1U, &scissor);
            vkCmdBindPipeline(frame.cmd_buf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_vfx25d);
            vkCmdBindDescriptorSets(
                frame.cmd_buf,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                layout_mesh,
                0U,
                1U,
                &frame.mesh_desc_set,
                0U,
                nullptr);
            const VkDeviceSize vb_off = 0U;
            vkCmdBindVertexBuffers(frame.cmd_buf, 0U, 1U, &frame.vfx_vb.buffer, &vb_off);
            vkCmdDraw(frame.cmd_buf, static_cast<uint32_t>(vfx_verts_cpu.size()), 1U, 0U, 0U);
            vkCmdEndRendering(frame.cmd_buf);
            last_stats.draw_calls += 1U;
        }

        // Pass 3b: UI/HUD Textured Quads (z_layer >= 7.0f) -> AFTER Pass 3 additive world VFX
        // so point-light halos, sparks, and slash ribbons never wash out menus/HUD contrast.
        bool has_ui_batches = false;
        for (const FlipbookBatch& batch : flipbook_batches) {
            if (batch.is_ui) {
                has_ui_batches = true;
                break;
            }
        }
        if (has_ui_batches && !sprite_verts_cpu.empty() && pipe_sprite25d != VK_NULL_HANDLE) {
            const VkImageMemoryBarrier2 barrier = make_image_barrier(
                frame.hdr_img.image,
                VK_IMAGE_ASPECT_COLOR_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            VkDependencyInfo dep{};
            dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            dep.imageMemoryBarrierCount = 1U;
            dep.pImageMemoryBarriers = &barrier;
            vkCmdPipelineBarrier2(frame.cmd_buf, &dep);

            VkRenderingAttachmentInfo color_att{};
            color_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_att.imageView = frame.hdr_img.view;
            color_att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingAttachmentInfo depth_att{};
            depth_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            depth_att.imageView = frame.depth_img.view;
            depth_att.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            depth_att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            depth_att.storeOp = VK_ATTACHMENT_STORE_OP_NONE;

            VkRenderingInfo ri{};
            ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            ri.renderArea = scissor;
            ri.layerCount = 1U;
            ri.colorAttachmentCount = 1U;
            ri.pColorAttachments = &color_att;
            ri.pDepthAttachment = &depth_att;

            vkCmdBeginRendering(frame.cmd_buf, &ri);
            vkCmdSetViewport(frame.cmd_buf, 0U, 1U, &viewport);
            vkCmdSetScissor(frame.cmd_buf, 0U, 1U, &scissor);
            vkCmdBindPipeline(frame.cmd_buf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_sprite25d);

            SpritePushConstants spc{};
            spc.cam_pos[0] = scene.camera_pos.x;
            spc.cam_pos[1] = scene.camera_pos.y;
            spc.viewport_h = world_h;
            spc.aspect = aspect;
            vkCmdPushConstants(
                frame.cmd_buf,
                layout_sprite25d,
                VK_SHADER_STAGE_VERTEX_BIT,
                0U,
                sizeof(SpritePushConstants),
                &spc);

            const VkDeviceSize vb_off = 0U;
            vkCmdBindVertexBuffers(frame.cmd_buf, 0U, 1U, &frame.sprite_vb.buffer, &vb_off);

            for (const FlipbookBatch& batch : flipbook_batches) {
                if (!batch.is_ui) {
                    continue;
                }
                const std::array<VkDescriptorSet, 2> sets = {
                    atlas_cache[batch.atlas_slot].desc_set,
                    frame.mesh_desc_set
                };
                vkCmdBindDescriptorSets(
                    frame.cmd_buf,
                    VK_PIPELINE_BIND_POINT_GRAPHICS,
                    layout_sprite25d,
                    0U,
                    static_cast<uint32_t>(sets.size()),
                    sets.data(),
                    0U,
                    nullptr);
                vkCmdDraw(frame.cmd_buf, batch.vertex_count, 1U, batch.first_vertex, 0U);
                last_stats.atlas_binds += 1U;
                last_stats.draw_calls += 1U;
            }
            vkCmdEndRendering(frame.cmd_buf);
        }

        // Barrier 2: Per-frame HDR image COLOR_ATTACHMENT_OPTIMAL -> SHADER_READ_ONLY_OPTIMAL
        {
            const VkImageMemoryBarrier2 barrier = make_image_barrier(
                frame.hdr_img.image,
                VK_IMAGE_ASPECT_COLOR_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

            VkDependencyInfo dep{};
            dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            dep.imageMemoryBarrierCount = 1U;
            dep.pImageMemoryBarriers = &barrier;
            vkCmdPipelineBarrier2(frame.cmd_buf, &dep);
        }

        if (timestamp_pool != VK_NULL_HANDLE) {
            vkCmdWriteTimestamp(frame.cmd_buf, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestamp_pool, ts_base + 2U);
        }
        // Pass 4: Bloom + ACES Tonemap -> DIRECTLY into Swapchain Image
        {
            VkRenderingAttachmentInfo color_att{};
            color_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_att.imageView = sc_view;
            color_att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_att.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingInfo ri{};
            ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            ri.renderArea = scissor;
            ri.layerCount = 1U;
            ri.colorAttachmentCount = 1U;
            ri.pColorAttachments = &color_att;

            vkCmdBeginRendering(frame.cmd_buf, &ri);
            vkCmdSetViewport(frame.cmd_buf, 0U, 1U, &viewport);
            vkCmdSetScissor(frame.cmd_buf, 0U, 1U, &scissor);
            vkCmdBindPipeline(frame.cmd_buf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_tonemap);
            vkCmdBindDescriptorSets(
                frame.cmd_buf,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                layout_tonemap,
                0U,
                1U,
                &frame.tonemap_desc_set,
                0U,
                nullptr);

            TonemapPushConstants tpc{};
            tpc.texel_size[0] = 1.0f / static_cast<float>(w);
            tpc.texel_size[1] = 1.0f / static_cast<float>(h);
            tpc.exposure = scene.effects.exposure;
            tpc.bloom_strength = scene.effects.bloom_strength;
            tpc.motion_vel[0] = scene.effects.motion_velocity.x;
            tpc.motion_vel[1] = scene.effects.motion_velocity.y;
            tpc.motion_blur_strength = scene.effects.motion_blur_strength;
            tpc.planar_reflection_strength = scene.effects.planar_reflection_strength;
            tpc.reflection_line_v = scene.effects.reflection_line_v;
            tpc.time_sec = scene.time_sec;
            tpc.contrast = scene.effects.contrast;
            tpc.saturation = scene.effects.saturation;
            tpc.temperature = scene.effects.temperature;
            tpc.vignette_strength = scene.effects.vignette_strength;
            tpc.light_scatter = scene.effects.screen_scatter;
            tpc.chromatic_aberration = scene.effects.chromatic_aberration;
            vkCmdPushConstants(
                frame.cmd_buf,
                layout_tonemap,
                VK_SHADER_STAGE_FRAGMENT_BIT,
                0U,
                sizeof(TonemapPushConstants),
                &tpc);
            vkCmdDraw(frame.cmd_buf, 3U, 1U, 0U, 0U);
            vkCmdEndRendering(frame.cmd_buf);
            last_stats.draw_calls += 1U;
        }

        // Pass 5 (Optional): Live RGBA8 HUD / Editor Overlay directly over Swapchain Image
        if (want_hud_pass) {
            // Transition per-frame hud_img UNDEFINED -> TRANSFER_DST_OPTIMAL
            {
                const VkImageMemoryBarrier2 barrier = make_image_barrier(
                    frame.hud_img.image,
                    VK_IMAGE_ASPECT_COLOR_BIT,
                    VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
                    0U,
                    VK_PIPELINE_STAGE_2_COPY_BIT,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT,
                    VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

                VkDependencyInfo dep{};
                dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
                dep.imageMemoryBarrierCount = 1U;
                dep.pImageMemoryBarriers = &barrier;
                vkCmdPipelineBarrier2(frame.cmd_buf, &dep);
            }

            // Copy RGBA8 staging buffer -> per-frame hud_img
            {
                VkBufferImageCopy region{};
                region.bufferOffset = 0U;
                region.bufferRowLength = 0U;
                region.bufferImageHeight = 0U;
                region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                region.imageSubresource.mipLevel = 0U;
                region.imageSubresource.baseArrayLayer = 0U;
                region.imageSubresource.layerCount = 1U;
                region.imageOffset = {0, 0, 0};
                region.imageExtent = {w, h, 1U};

                vkCmdCopyBufferToImage(
                    frame.cmd_buf,
                    frame.hud_staging.buffer,
                    frame.hud_img.image,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    1U,
                    &region);
            }

            // Transition per-frame hud_img TRANSFER_DST -> SHADER_READ_ONLY + sync sc_image write -> read/write blend
            {
                std::array<VkImageMemoryBarrier2, 2> barriers{};
                barriers[0] = make_image_barrier(
                    frame.hud_img.image,
                    VK_IMAGE_ASPECT_COLOR_BIT,
                    VK_PIPELINE_STAGE_2_COPY_BIT,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                barriers[1] = make_image_barrier(
                    sc_image,
                    VK_IMAGE_ASPECT_COLOR_BIT,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

                VkDependencyInfo dep{};
                dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
                dep.imageMemoryBarrierCount = static_cast<uint32_t>(barriers.size());
                dep.pImageMemoryBarriers = barriers.data();
                vkCmdPipelineBarrier2(frame.cmd_buf, &dep);
            }

            VkRenderingAttachmentInfo color_att{};
            color_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_att.imageView = sc_view;
            color_att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingInfo ri{};
            ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            ri.renderArea = scissor;
            ri.layerCount = 1U;
            ri.colorAttachmentCount = 1U;
            ri.pColorAttachments = &color_att;

            vkCmdBeginRendering(frame.cmd_buf, &ri);
            vkCmdSetViewport(frame.cmd_buf, 0U, 1U, &viewport);
            vkCmdSetScissor(frame.cmd_buf, 0U, 1U, &scissor);
            vkCmdBindPipeline(frame.cmd_buf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_hud);
            vkCmdBindDescriptorSets(
                frame.cmd_buf,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                layout_hud,
                0U,
                1U,
                &frame.hud_desc_set,
                0U,
                nullptr);
            vkCmdDraw(frame.cmd_buf, 3U, 1U, 0U, 0U);
            vkCmdEndRendering(frame.cmd_buf);
            last_stats.draw_calls += 1U;
        }

        // Barrier 3: Swapchain Image COLOR_ATTACHMENT_OPTIMAL -> PRESENT_SRC_KHR
        // dstStageMask=ALL_GRAPHICS_BIT aligns cleanly with signal_info.stageMask=ALL_GRAPHICS_BIT.
        {
            const VkImageMemoryBarrier2 barrier = make_image_barrier(
                sc_image,
                VK_IMAGE_ASPECT_COLOR_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT,
                0U,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);

            VkDependencyInfo dep{};
            dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            dep.imageMemoryBarrierCount = 1U;
            dep.pImageMemoryBarriers = &barrier;
            vkCmdPipelineBarrier2(frame.cmd_buf, &dep);
        }

        if (timestamp_pool != VK_NULL_HANDLE) {
            vkCmdWriteTimestamp(frame.cmd_buf, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestamp_pool, ts_base + 3U);
            frame.timestamps_written = true;
        }
        if (vkEndCommandBuffer(frame.cmd_buf) != VK_SUCCESS) {
            last_error_str = "vkEndCommandBuffer failed";
            return false;
        }

        // Reset fence immediately before confirmed submission to avoid deadlock on any earlier failure
        if (vkResetFences(device, 1U, &frame.in_flight) != VK_SUCCESS) {
            last_error_str = "vkResetFences failed";
            return false;
        }

        // Submit via Synchronization2 vkQueueSubmit2
        const VkSemaphore render_finished = render_finished_sems[image_index];

        VkSemaphoreSubmitInfo wait_info{};
        wait_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
        wait_info.semaphore = frame.image_available;
        wait_info.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;

        VkCommandBufferSubmitInfo cmd_info{};
        cmd_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
        cmd_info.commandBuffer = frame.cmd_buf;

        VkSemaphoreSubmitInfo signal_info{};
        signal_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
        signal_info.semaphore = render_finished;
        signal_info.stageMask = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT;

        VkSubmitInfo2 submit2{};
        submit2.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
        submit2.waitSemaphoreInfoCount = 1U;
        submit2.pWaitSemaphoreInfos = &wait_info;
        submit2.commandBufferInfoCount = 1U;
        submit2.pCommandBufferInfos = &cmd_info;
        submit2.signalSemaphoreInfoCount = 1U;
        submit2.pSignalSemaphoreInfos = &signal_info;

        if (vkQueueSubmit2(graphics_queue, 1U, &submit2, frame.in_flight) != VK_SUCCESS) {
            last_error_str = "vkQueueSubmit2 failed";
            return false;
        }
        if (image_index < images_in_flight.size()) {
            images_in_flight[image_index] = frame.in_flight;
        }

        // Present acquired image to Swapchain
        VkPresentInfoKHR present_info{};
        present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        present_info.waitSemaphoreCount = 1U;
        present_info.pWaitSemaphores = &render_finished;
        present_info.swapchainCount = 1U;
        present_info.pSwapchains = &swapchain;
        present_info.pImageIndices = &image_index;

        const VkResult present_res = vkQueuePresentKHR(present_queue, &present_info);
        current_frame = (current_frame + 1U) % static_cast<uint32_t>(frames.size());

        if (present_res == VK_ERROR_OUT_OF_DATE_KHR ||
            present_res == VK_SUBOPTIMAL_KHR ||
            acquire_res == VK_SUBOPTIMAL_KHR) {
            if (!create_or_recreate_swapchain(
                    window->framebuffer_width(),
                    window->framebuffer_height())) {
                return false;
            }
        } else if (present_res != VK_SUCCESS) {
            last_error_str = "vkQueuePresentKHR failed";
            return false;
        }

        const auto end_tp = std::chrono::steady_clock::now();
        last_stats.render_ms =
            std::chrono::duration<double, std::milli>(end_tp - start_tp).count();
        return true;
    }
};

#else // !UMBRA_HAS_VULKAN

struct VulkanWindowRenderer::Impl {
    bool initialized = false;
    std::string device_name_str{};
    std::string present_mode_str = "NONE";
    std::string last_error_str = "Vulkan backend not compiled (UMBRA_HAS_VULKAN=0)";
    RenderStats last_stats{};

    [[nodiscard]] bool init(platform::IWindow& window, const SwapchainConfig&) {
        if (window.is_headless()) {
            last_error_str = "Window is headless and Vulkan SDK is not compiled";
        } else {
            last_error_str = "Vulkan SDK is not compiled (UMBRA_HAS_VULKAN=0)";
        }
        initialized = false;
        return false;
    }

    [[nodiscard]] bool render_and_present(
        const RenderScene25D&,
        const HudState*,
        std::span<const uint8_t>) noexcept {
        return false;
    }

    [[nodiscard]] bool create_or_recreate_swapchain(uint32_t, uint32_t) noexcept {
        return false;
    }

    void shutdown() noexcept {
        initialized = false;
    }
};

#endif

// =============================================================================
// VulkanWindowRenderer PIMPL Forwarding Methods
// =============================================================================

VulkanWindowRenderer::VulkanWindowRenderer()
    : impl_(std::make_unique<Impl>()) {}

VulkanWindowRenderer::~VulkanWindowRenderer() {
    if (impl_ != nullptr) {
        impl_->shutdown();
    }
}

VulkanWindowRenderer::VulkanWindowRenderer(VulkanWindowRenderer&&) noexcept = default;
VulkanWindowRenderer& VulkanWindowRenderer::operator=(VulkanWindowRenderer&&) noexcept = default;

bool VulkanWindowRenderer::initialize(
    platform::IWindow& window,
    const SwapchainConfig& config) {
    if (impl_ == nullptr) {
        impl_ = std::make_unique<Impl>();
    }
    return impl_->init(window, config);
}

bool VulkanWindowRenderer::render_and_present(
    const RenderScene25D& scene,
    const HudState* hud,
    std::span<const uint8_t> custom_rgba8_overlay) {
    return impl_ != nullptr && impl_->render_and_present(scene, hud, custom_rgba8_overlay);
}

bool VulkanWindowRenderer::resize(uint32_t width, uint32_t height) {
    if (impl_ == nullptr || !impl_->initialized) {
        return false;
    }
    return impl_->create_or_recreate_swapchain(width, height);
}

void VulkanWindowRenderer::shutdown() noexcept {
    if (impl_ != nullptr) {
        impl_->shutdown();
    }
}

bool VulkanWindowRenderer::is_initialized() const noexcept {
    return impl_ != nullptr && impl_->initialized;
}

std::string_view VulkanWindowRenderer::device_name() const noexcept {
    return impl_ != nullptr ? std::string_view(impl_->device_name_str) : std::string_view{};
}

std::string_view VulkanWindowRenderer::present_mode_name() const noexcept {
    return impl_ != nullptr ? std::string_view(impl_->present_mode_str) : std::string_view{};
}

std::string_view VulkanWindowRenderer::last_error() const noexcept {
    return impl_ != nullptr ? std::string_view(impl_->last_error_str) : std::string_view{};
}

const RenderStats& VulkanWindowRenderer::stats() const noexcept {
    static const RenderStats kEmptyStats{};
    return impl_ != nullptr ? impl_->last_stats : kEmptyStats;
}

const GpuFrameTimings& VulkanWindowRenderer::gpu_timings() const noexcept {
    static const GpuFrameTimings kEmptyTimings{};
#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
    return impl_ != nullptr ? impl_->last_gpu_timings : kEmptyTimings;
#else
    return kEmptyTimings;
#endif
}

} // namespace umbra::rhi
