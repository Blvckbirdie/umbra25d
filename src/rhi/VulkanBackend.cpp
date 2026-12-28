#include "umbra/rhi/Rhi.hpp"
#include "umbra/vfx/GpuParticleSimulator.hpp"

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
constexpr uint32_t kMaxCachedFlipbookAtlases = 8U;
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
    VkDeviceSize size = 0;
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

void warn_legacy_texel_cap_once(
    uint32_t sprite_w,
    uint32_t sprite_h,
    uint32_t per_sprite_cap,
    uint32_t per_frame_cap) noexcept {
    static std::atomic<bool> s_warned{false};
    if (!s_warned.exchange(true, std::memory_order_relaxed)) {
        std::cerr << "[Umbra25D][VulkanBackend] WARNING: Legacy texel-by-texel sprite vertex cap hit ("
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

[[nodiscard]] bool find_graphics_queue_family(
    VkPhysicalDevice phys,
    uint32_t& out_family) noexcept {
    uint32_t count = 0U;
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &count, nullptr);
    if (count == 0U) {
        return false;
    }
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &count, families.data());
    for (uint32_t i = 0U; i < count; ++i) {
        if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0U) {
            out_family = i;
            return true;
        }
    }
    return false;
}

[[nodiscard]] int score_physical_device(
    VkPhysicalDevice phys,
    uint32_t& out_queue_family,
    std::string& out_device_name) {
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(phys, &props);
    if (props.apiVersion < VK_API_VERSION_1_3) {
        return -1;
    }

    VkPhysicalDeviceVulkan13Features vk13_features{};
    vk13_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;

    VkPhysicalDeviceFeatures2 features2{};
    features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    features2.pNext = &vk13_features;
    vkGetPhysicalDeviceFeatures2(phys, &features2);

    if (vk13_features.dynamicRendering != VK_TRUE ||
        vk13_features.synchronization2 != VK_TRUE) {
        return -1;
    }

    uint32_t queue_family = 0U;
    if (!find_graphics_queue_family(phys, queue_family)) {
        return -1;
    }

    out_queue_family = queue_family;
    out_device_name = props.deviceName;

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

[[nodiscard]] std::vector<std::filesystem::path> shader_search_directories() {
    std::vector<std::filesystem::path> dirs;
    if (const char* env_dir = std::getenv("UMBRA_SHADER_SPV_DIR");
        env_dir != nullptr && env_dir[0] != '\0') {
        dirs.emplace_back(env_dir);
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

    out_error = "SPIR-V shader '" + std::string(spv_filename) + "' not found in search paths (";
    for (std::size_t i = 0U; i < dirs.size(); ++i) {
        if (i > 0U) {
            out_error += ", ";
        }
        out_error += dirs[i].string();
    }
    out_error += ")";
    return false;
}

class VulkanBackend final : public IRenderBackend {
public:
    VulkanBackend(uint32_t width, uint32_t height)
        : width_(std::max(width, 1U)),
          height_(std::max(height, 1U)) {
        rgb8_.resize(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_) * 3U, 0U);
        mesh_verts_cpu_.reserve(32768U);
        vfx_verts_cpu_.reserve(8192U);
        skinned_tmp_pos_.reserve(2048U);
        skinned_tmp_nrm_.reserve(2048U);

        valid_ = init_vulkan();
    }

    ~VulkanBackend() override {
        gpu_particle_sim_.shutdown();
        shutdown_vulkan();
    }

    VulkanBackend(const VulkanBackend&) = delete;
    VulkanBackend& operator=(const VulkanBackend&) = delete;

    [[nodiscard]] bool valid() const noexcept { return valid_; }

    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return backend_name_;
    }

    void render_frame(const RenderScene25D& scene) override {
        if (!valid_) {
            return;
        }

        const auto start_tp = std::chrono::steady_clock::now();
        stats_ = RenderStats{};

        // 1. Wait for previous GPU frame (fence is reset immediately before vkQueueSubmit)
        if (vkWaitForFences(device_, 1U, &render_fence_, VK_TRUE, UINT64_MAX) != VK_SUCCESS) {
            return;
        }

        // 2. Build UBO, 2.5D/3D mesh geometry, and HDR VFX geometry on CPU
        const float aspect = static_cast<float>(width_) / static_cast<float>(height_);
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

        // Choose dominant foreground rim color/power (defaults to Shadow Hunter)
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
        stats_.lights_evaluated = active_lights;

        std::memcpy(ubo_buf_.mapped, &ubo, sizeof(SceneLightingUBO));

        frame_counter_ += 1U;
        legacy_texel_verts_frame_ = 0U;
        mesh_verts_cpu_.clear();
        shadow_verts_cpu_.clear();
        vfx_verts_cpu_.clear();
        sprite_verts_cpu_.clear();
        flipbook_batches_.clear();
        pending_atlas_uploads_.clear();

        append_platforms(scene, cam_aabb);
        append_contact_shadows(scene);
        append_sprites(scene, cam_aabb);
        append_skinned_meshes(scene);
        append_flipbook_sprites(scene, cam_aabb);
        append_vfx(scene, active_lights);

        if (!ensure_vertex_buffer_capacity(
                mesh_vb_,
                mesh_verts_cpu_.size() * sizeof(MeshVertex25D))) {
            return;
        }
        if (!ensure_vertex_buffer_capacity(
                shadow_vb_,
                shadow_verts_cpu_.size() * sizeof(VfxVertex25D))) {
            return;
        }
        if (!ensure_vertex_buffer_capacity(
                vfx_vb_,
                vfx_verts_cpu_.size() * sizeof(VfxVertex25D))) {
            return;
        }
        if (!ensure_vertex_buffer_capacity(
                sprite_vb_,
                sprite_verts_cpu_.size() * sizeof(SpriteVertex25D))) {
            return;
        }

        if (!mesh_verts_cpu_.empty()) {
            std::memcpy(
                mesh_vb_.mapped,
                mesh_verts_cpu_.data(),
                mesh_verts_cpu_.size() * sizeof(MeshVertex25D));
        }
        if (!shadow_verts_cpu_.empty()) {
            std::memcpy(
                shadow_vb_.mapped,
                shadow_verts_cpu_.data(),
                shadow_verts_cpu_.size() * sizeof(VfxVertex25D));
        }
        if (!vfx_verts_cpu_.empty()) {
            std::memcpy(
                vfx_vb_.mapped,
                vfx_verts_cpu_.data(),
                vfx_verts_cpu_.size() * sizeof(VfxVertex25D));
        }
        if (!sprite_verts_cpu_.empty()) {
            std::memcpy(
                sprite_vb_.mapped,
                sprite_verts_cpu_.data(),
                sprite_verts_cpu_.size() * sizeof(SpriteVertex25D));
        }

        // 3. Record 4 Vulkan 1.3 Dynamic Rendering passes + Synchronization2 barriers
        if (vkResetCommandBuffer(cmd_buf_, 0U) != VK_SUCCESS) {
            return;
        }
        VkCommandBufferBeginInfo begin_info{};
        begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if (vkBeginCommandBuffer(cmd_buf_, &begin_info) != VK_SUCCESS) {
            return;
        }

        const VkViewport viewport{
            0.0f,
            0.0f,
            static_cast<float>(width_),
            static_cast<float>(height_),
            0.0f,
            1.0f
        };
        const VkRect2D scissor{{0, 0}, {width_, height_}};

        // Barrier 1: Transition render targets from UNDEFINED -> ATTACHMENT_OPTIMAL
        {
            std::array<VkImageMemoryBarrier2, 3> barriers{};
            barriers[0] = make_image_barrier(
                hdr_img_.image,
                VK_IMAGE_ASPECT_COLOR_BIT,
                VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
                0U,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            barriers[1] = make_image_barrier(
                depth_img_.image,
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
                srgb_img_.image,
                VK_IMAGE_ASPECT_COLOR_BIT,
                VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
                0U,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

            VkDependencyInfo dep{};
            dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            dep.imageMemoryBarrierCount = static_cast<uint32_t>(barriers.size());
            dep.pImageMemoryBarriers = barriers.data();
            vkCmdPipelineBarrier2(cmd_buf_, &dep);
        }

        // ---- PASS 1: Gothic Parallax Backdrop -> HDR RGBA16F ----
        {
            VkRenderingAttachmentInfo color_att{};
            color_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_att.imageView = hdr_img_.view;
            color_att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_att.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingInfo ri{};
            ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            ri.renderArea = scissor;
            ri.layerCount = 1U;
            ri.colorAttachmentCount = 1U;
            ri.pColorAttachments = &color_att;

            vkCmdBeginRendering(cmd_buf_, &ri);
            vkCmdSetViewport(cmd_buf_, 0U, 1U, &viewport);
            vkCmdSetScissor(cmd_buf_, 0U, 1U, &scissor);
            vkCmdBindPipeline(cmd_buf_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_backdrop_);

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
                cmd_buf_,
                layout_backdrop_,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0U,
                sizeof(BackdropPushConstants),
                &pc);
            vkCmdDraw(cmd_buf_, 3U, 1U, 0U, 0U);
            vkCmdEndRendering(cmd_buf_);
            stats_.draw_calls += 1U;
        }

        // Barrier 1b: Pass 1 write -> Pass 2 LOAD_OP_LOAD read/write on HDR attachment
        {
            const VkImageMemoryBarrier2 barrier = make_image_barrier(
                hdr_img_.image,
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
            vkCmdPipelineBarrier2(cmd_buf_, &dep);
        }

        // ---- PASS 2: Unified 2.5D Geometry + 3D glTF Skinned Meshes -> HDR + D32_SFLOAT ----
        {
            VkRenderingAttachmentInfo color_att{};
            color_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_att.imageView = hdr_img_.view;
            color_att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingAttachmentInfo depth_att{};
            depth_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            depth_att.imageView = depth_img_.view;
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

            vkCmdBeginRendering(cmd_buf_, &ri);
            if (!mesh_verts_cpu_.empty()) {
                vkCmdSetViewport(cmd_buf_, 0U, 1U, &viewport);
                vkCmdSetScissor(cmd_buf_, 0U, 1U, &scissor);
                vkCmdBindPipeline(cmd_buf_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_mesh25d_);
                vkCmdBindDescriptorSets(
                    cmd_buf_,
                    VK_PIPELINE_BIND_POINT_GRAPHICS,
                    layout_mesh_,
                    0U,
                    1U,
                    &mesh_desc_set_,
                    0U,
                    nullptr);
                const VkDeviceSize vb_offset = 0U;
                vkCmdBindVertexBuffers(cmd_buf_, 0U, 1U, &mesh_vb_.buffer, &vb_offset);
                vkCmdDraw(
                    cmd_buf_,
                    static_cast<uint32_t>(mesh_verts_cpu_.size()),
                    1U,
                    0U,
                    0U);
                stats_.draw_calls += 1U;
            }
            vkCmdEndRendering(cmd_buf_);
        }

        // ---- PASS 2s: Alpha-Blended Elliptical Contact Shadows ----
        if (!shadow_verts_cpu_.empty() && pipe_shadow25d_ != VK_NULL_HANDLE) {
            std::array<VkImageMemoryBarrier2, 2> barriers{};
            barriers[0] = make_image_barrier(
                hdr_img_.image,
                VK_IMAGE_ASPECT_COLOR_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            barriers[1] = make_image_barrier(
                depth_img_.image,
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
            vkCmdPipelineBarrier2(cmd_buf_, &dep);

            VkRenderingAttachmentInfo color_att{};
            color_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_att.imageView = hdr_img_.view;
            color_att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingAttachmentInfo depth_att{};
            depth_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            depth_att.imageView = depth_img_.view;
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

            vkCmdBeginRendering(cmd_buf_, &ri);
            vkCmdSetViewport(cmd_buf_, 0U, 1U, &viewport);
            vkCmdSetScissor(cmd_buf_, 0U, 1U, &scissor);
            vkCmdBindPipeline(cmd_buf_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_shadow25d_);
            vkCmdBindDescriptorSets(
                cmd_buf_,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                layout_mesh_,
                0U,
                1U,
                &mesh_desc_set_,
                0U,
                nullptr);
            const VkDeviceSize vb_offset = 0U;
            vkCmdBindVertexBuffers(cmd_buf_, 0U, 1U, &shadow_vb_.buffer, &vb_offset);
            vkCmdDraw(
                cmd_buf_,
                static_cast<uint32_t>(shadow_verts_cpu_.size()),
                1U,
                0U,
                0U);
            vkCmdEndRendering(cmd_buf_);
            stats_.draw_calls += 1U;
        }

        // ---- PASS 2b: Flipbook 2D Textured Quads (6 verts/sprite, grouped by atlas) ----
        if (!flipbook_batches_.empty() && pipe_sprite25d_ != VK_NULL_HANDLE) {
            if (!pending_atlas_uploads_.empty()) {
                std::vector<VkImageMemoryBarrier2> to_dst;
                to_dst.reserve(pending_atlas_uploads_.size());
                for (const PendingAtlasUpload& up : pending_atlas_uploads_) {
                    VkImage target_img = up.is_normal
                        ? atlas_cache_[up.atlas_slot].normal_image.image
                        : atlas_cache_[up.atlas_slot].image.image;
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
                vkCmdPipelineBarrier2(cmd_buf_, &dep_dst);

                for (const PendingAtlasUpload& up : pending_atlas_uploads_) {
                    VkImage target_img = up.is_normal
                        ? atlas_cache_[up.atlas_slot].normal_image.image
                        : atlas_cache_[up.atlas_slot].image.image;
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
                        cmd_buf_,
                        atlas_staging_buf_.buffer,
                        target_img,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        1U,
                        &region);
                }

                std::vector<VkImageMemoryBarrier2> to_read;
                to_read.reserve(pending_atlas_uploads_.size());
                for (const PendingAtlasUpload& up : pending_atlas_uploads_) {
                    VkImage target_img = up.is_normal
                        ? atlas_cache_[up.atlas_slot].normal_image.image
                        : atlas_cache_[up.atlas_slot].image.image;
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
                vkCmdPipelineBarrier2(cmd_buf_, &dep_read);
            }

            // Sync HDR + Depth writes from Pass 2 before Pass 2b alpha-blended flipbook quads
            {
                std::array<VkImageMemoryBarrier2, 2> barriers{};
                barriers[0] = make_image_barrier(
                    hdr_img_.image,
                    VK_IMAGE_ASPECT_COLOR_BIT,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
                barriers[1] = make_image_barrier(
                    depth_img_.image,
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
                vkCmdPipelineBarrier2(cmd_buf_, &dep);
            }

            VkRenderingAttachmentInfo color_att{};
            color_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_att.imageView = hdr_img_.view;
            color_att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingAttachmentInfo depth_att{};
            depth_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            depth_att.imageView = depth_img_.view;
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

            vkCmdBeginRendering(cmd_buf_, &ri);
            vkCmdSetViewport(cmd_buf_, 0U, 1U, &viewport);
            vkCmdSetScissor(cmd_buf_, 0U, 1U, &scissor);
            vkCmdBindPipeline(cmd_buf_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_sprite25d_);

            SpritePushConstants spc{};
            spc.cam_pos[0] = scene.camera_pos.x;
            spc.cam_pos[1] = scene.camera_pos.y;
            spc.viewport_h = world_h;
            spc.aspect = aspect;
            vkCmdPushConstants(
                cmd_buf_,
                layout_sprite25d_,
                VK_SHADER_STAGE_VERTEX_BIT,
                0U,
                sizeof(SpritePushConstants),
                &spc);

            const VkDeviceSize vb_offset = 0U;
            vkCmdBindVertexBuffers(cmd_buf_, 0U, 1U, &sprite_vb_.buffer, &vb_offset);

            for (const FlipbookBatch& batch : flipbook_batches_) {
                if (batch.is_ui) {
                    continue;
                }
                const std::array<VkDescriptorSet, 2> sets = {
                    atlas_cache_[batch.atlas_slot].desc_set,
                    mesh_desc_set_
                };
                vkCmdBindDescriptorSets(
                    cmd_buf_,
                    VK_PIPELINE_BIND_POINT_GRAPHICS,
                    layout_sprite25d_,
                    0U,
                    static_cast<uint32_t>(sets.size()),
                    sets.data(),
                    0U,
                    nullptr);
                vkCmdDraw(cmd_buf_, batch.vertex_count, 1U, batch.first_vertex, 0U);
                stats_.atlas_binds += 1U;
                stats_.draw_calls += 1U;
            }
            vkCmdEndRendering(cmd_buf_);
        }

        // ---- PASS 3: Additive HDR VFX (Light Halos, Afterimages, Slash Ribbons, Sparks) ----
        if (!vfx_verts_cpu_.empty()) {
            // Barrier 1c: Pass 2 write -> Pass 3 LOAD_OP_LOAD + additive blend on HDR attachment
            {
                const VkImageMemoryBarrier2 barrier = make_image_barrier(
                    hdr_img_.image,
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
                vkCmdPipelineBarrier2(cmd_buf_, &dep);
            }

            VkRenderingAttachmentInfo color_att{};
            color_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_att.imageView = hdr_img_.view;
            color_att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingInfo ri{};
            ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            ri.renderArea = scissor;
            ri.layerCount = 1U;
            ri.colorAttachmentCount = 1U;
            ri.pColorAttachments = &color_att;

            vkCmdBeginRendering(cmd_buf_, &ri);
            vkCmdSetViewport(cmd_buf_, 0U, 1U, &viewport);
            vkCmdSetScissor(cmd_buf_, 0U, 1U, &scissor);
            vkCmdBindPipeline(cmd_buf_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_vfx25d_);
            vkCmdBindDescriptorSets(
                cmd_buf_,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                layout_mesh_,
                0U,
                1U,
                &mesh_desc_set_,
                0U,
                nullptr);
            const VkDeviceSize vb_offset = 0U;
            vkCmdBindVertexBuffers(cmd_buf_, 0U, 1U, &vfx_vb_.buffer, &vb_offset);
            vkCmdDraw(
                cmd_buf_,
                static_cast<uint32_t>(vfx_verts_cpu_.size()),
                1U,
                0U,
                0U);
            vkCmdEndRendering(cmd_buf_);
            stats_.draw_calls += 1U;
        }

        // ---- PASS 3b: UI/HUD Textured Quads (z_layer >= 7.0f) AFTER additive world VFX ----
        bool has_ui_batches = false;
        for (const FlipbookBatch& batch : flipbook_batches_) {
            if (batch.is_ui) {
                has_ui_batches = true;
                break;
            }
        }
        if (has_ui_batches && !sprite_verts_cpu_.empty() && pipe_sprite25d_ != VK_NULL_HANDLE) {
            const VkImageMemoryBarrier2 barrier = make_image_barrier(
                hdr_img_.image,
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
            vkCmdPipelineBarrier2(cmd_buf_, &dep);

            VkRenderingAttachmentInfo color_att{};
            color_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_att.imageView = hdr_img_.view;
            color_att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingAttachmentInfo depth_att{};
            depth_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            depth_att.imageView = depth_img_.view;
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

            vkCmdBeginRendering(cmd_buf_, &ri);
            vkCmdSetViewport(cmd_buf_, 0U, 1U, &viewport);
            vkCmdSetScissor(cmd_buf_, 0U, 1U, &scissor);
            vkCmdBindPipeline(cmd_buf_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_sprite25d_);

            SpritePushConstants spc{};
            spc.cam_pos[0] = scene.camera_pos.x;
            spc.cam_pos[1] = scene.camera_pos.y;
            spc.viewport_h = world_h;
            spc.aspect = aspect;
            vkCmdPushConstants(
                cmd_buf_,
                layout_sprite25d_,
                VK_SHADER_STAGE_VERTEX_BIT,
                0U,
                sizeof(SpritePushConstants),
                &spc);

            const VkDeviceSize vb_offset = 0U;
            vkCmdBindVertexBuffers(cmd_buf_, 0U, 1U, &sprite_vb_.buffer, &vb_offset);

            for (const FlipbookBatch& batch : flipbook_batches_) {
                if (!batch.is_ui) {
                    continue;
                }
                const std::array<VkDescriptorSet, 2> sets = {
                    atlas_cache_[batch.atlas_slot].desc_set,
                    mesh_desc_set_
                };
                vkCmdBindDescriptorSets(
                    cmd_buf_,
                    VK_PIPELINE_BIND_POINT_GRAPHICS,
                    layout_sprite25d_,
                    0U,
                    static_cast<uint32_t>(sets.size()),
                    sets.data(),
                    0U,
                    nullptr);
                vkCmdDraw(cmd_buf_, batch.vertex_count, 1U, batch.first_vertex, 0U);
                stats_.atlas_binds += 1U;
                stats_.draw_calls += 1U;
            }
            vkCmdEndRendering(cmd_buf_);
        }

        // Barrier 2: HDR image COLOR_ATTACHMENT_OPTIMAL -> SHADER_READ_ONLY_OPTIMAL
        {
            const VkImageMemoryBarrier2 barrier = make_image_barrier(
                hdr_img_.image,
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
            vkCmdPipelineBarrier2(cmd_buf_, &dep);
        }

        // ---- PASS 4: Multi-Ring Bloom + ACES Filmic Tonemap + Vignette + sRGB -> RGBA8 ----
        {
            VkRenderingAttachmentInfo color_att{};
            color_att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_att.imageView = srgb_img_.view;
            color_att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_att.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingInfo ri{};
            ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            ri.renderArea = scissor;
            ri.layerCount = 1U;
            ri.colorAttachmentCount = 1U;
            ri.pColorAttachments = &color_att;

            vkCmdBeginRendering(cmd_buf_, &ri);
            vkCmdSetViewport(cmd_buf_, 0U, 1U, &viewport);
            vkCmdSetScissor(cmd_buf_, 0U, 1U, &scissor);
            vkCmdBindPipeline(cmd_buf_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_tonemap_);
            vkCmdBindDescriptorSets(
                cmd_buf_,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                layout_tonemap_,
                0U,
                1U,
                &tonemap_desc_set_,
                0U,
                nullptr);

            TonemapPushConstants tpc{};
            tpc.texel_size[0] = 1.0f / static_cast<float>(width_);
            tpc.texel_size[1] = 1.0f / static_cast<float>(height_);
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
                cmd_buf_,
                layout_tonemap_,
                VK_SHADER_STAGE_FRAGMENT_BIT,
                0U,
                sizeof(TonemapPushConstants),
                &tpc);

            vkCmdDraw(cmd_buf_, 3U, 1U, 0U, 0U);
            vkCmdEndRendering(cmd_buf_);
            stats_.draw_calls += 1U;
        }

        // Barrier 3: sRGB image COLOR_ATTACHMENT_OPTIMAL -> TRANSFER_SRC_OPTIMAL
        {
            const VkImageMemoryBarrier2 barrier = make_image_barrier(
                srgb_img_.image,
                VK_IMAGE_ASPECT_COLOR_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COPY_BIT,
                VK_ACCESS_2_TRANSFER_READ_BIT,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);

            VkDependencyInfo dep{};
            dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            dep.imageMemoryBarrierCount = 1U;
            dep.pImageMemoryBarriers = &barrier;
            vkCmdPipelineBarrier2(cmd_buf_, &dep);
        }

        // Copy sRGB image -> host-visible readback staging buffer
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
            region.imageExtent = {width_, height_, 1U};

            vkCmdCopyImageToBuffer(
                cmd_buf_,
                srgb_img_.image,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                readback_buf_.buffer,
                1U,
                &region);
        }

        // Barrier 4: Transfer write -> Host read
        {
            VkBufferMemoryBarrier2 buf_barrier{};
            buf_barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2;
            buf_barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
            buf_barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            buf_barrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
            buf_barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
            buf_barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            buf_barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            buf_barrier.buffer = readback_buf_.buffer;
            buf_barrier.offset = 0U;
            buf_barrier.size = VK_WHOLE_SIZE;

            VkDependencyInfo dep{};
            dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            dep.bufferMemoryBarrierCount = 1U;
            dep.pBufferMemoryBarriers = &buf_barrier;
            vkCmdPipelineBarrier2(cmd_buf_, &dep);
        }

        if (vkEndCommandBuffer(cmd_buf_) != VK_SUCCESS) {
            return;
        }

        // 4. Reset fence immediately before confirmed submission & wait for GPU completion
        VkSubmitInfo submit_info{};
        submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit_info.commandBufferCount = 1U;
        submit_info.pCommandBuffers = &cmd_buf_;

        if (vkResetFences(device_, 1U, &render_fence_) != VK_SUCCESS) {
            return;
        }
        if (vkQueueSubmit(graphics_queue_, 1U, &submit_info, render_fence_) != VK_SUCCESS) {
            return;
        }
        if (vkWaitForFences(device_, 1U, &render_fence_, VK_TRUE, UINT64_MAX) != VK_SUCCESS) {
            return;
        }

        // 5. Unpack RGBA8 staging readback into tightly packed RGB8 framebuffer
        const auto* src_rgba = static_cast<const uint8_t*>(readback_buf_.mapped);
        const std::size_t pixel_count =
            static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_);
        for (std::size_t i = 0U; i < pixel_count; ++i) {
            rgb8_[i * 3U + 0U] = src_rgba[i * 4U + 0U];
            rgb8_[i * 3U + 1U] = src_rgba[i * 4U + 1U];
            rgb8_[i * 3U + 2U] = src_rgba[i * 4U + 2U];
        }

        const auto end_tp = std::chrono::steady_clock::now();
        stats_.render_ms =
            std::chrono::duration<double, std::milli>(end_tp - start_tp).count();
    }

    [[nodiscard]] bool save_ppm(const std::string& path) const override {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return false;
        }
        const std::string header =
            "P6\n" + std::to_string(width_) + " " + std::to_string(height_) + "\n255\n";
        out.write(header.data(), static_cast<std::streamsize>(header.size()));
        out.write(
            reinterpret_cast<const char*>(rgb8_.data()),
            static_cast<std::streamsize>(rgb8_.size()));
        return out.good();
    }

    [[nodiscard]] uint32_t width() const noexcept override { return width_; }
    [[nodiscard]] uint32_t height() const noexcept override { return height_; }
    [[nodiscard]] RenderStats stats() const noexcept override { return stats_; }

    [[nodiscard]] std::span<const uint8_t> framebuffer_rgb8() const noexcept override {
        return rgb8_;
    }

private:
    // =========================================================================
    // Vulkan 1.3 Initialization & Resource Creation
    // =========================================================================
    [[nodiscard]] static VkImageMemoryBarrier2 make_image_barrier(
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

    [[nodiscard]] bool find_memory_type(
        uint32_t type_filter,
        VkMemoryPropertyFlags required_props,
        uint32_t& out_index) const noexcept {
        VkPhysicalDeviceMemoryProperties mem_props{};
        vkGetPhysicalDeviceMemoryProperties(phys_device_, &mem_props);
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

        if (vkCreateBuffer(device_, &bci, nullptr, &out.buffer) != VK_SUCCESS) {
            return false;
        }

        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(device_, out.buffer, &req);

        uint32_t mem_idx = 0U;
        if (!find_memory_type(req.memoryTypeBits, mem_props, mem_idx)) {
            destroy_buffer(out);
            return false;
        }

        VkMemoryAllocateInfo mai{};
        mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = mem_idx;

        if (vkAllocateMemory(device_, &mai, nullptr, &out.memory) != VK_SUCCESS) {
            destroy_buffer(out);
            return false;
        }
        if (vkBindBufferMemory(device_, out.buffer, out.memory, 0U) != VK_SUCCESS) {
            destroy_buffer(out);
            return false;
        }
        if (map_memory) {
            if (vkMapMemory(device_, out.memory, 0U, bci.size, 0U, &out.mapped) != VK_SUCCESS) {
                destroy_buffer(out);
                return false;
            }
        }
        out.size = bci.size;
        return true;
    }

    void destroy_buffer(VkBufferResource& res) noexcept {
        if (device_ == VK_NULL_HANDLE) {
            return;
        }
        if (res.mapped != nullptr && res.memory != VK_NULL_HANDLE) {
            vkUnmapMemory(device_, res.memory);
            res.mapped = nullptr;
        }
        if (res.buffer != VK_NULL_HANDLE) {
            vkDestroyBuffer(device_, res.buffer, nullptr);
            res.buffer = VK_NULL_HANDLE;
        }
        if (res.memory != VK_NULL_HANDLE) {
            vkFreeMemory(device_, res.memory, nullptr);
            res.memory = VK_NULL_HANDLE;
        }
        res.size = 0U;
    }

    [[nodiscard]] bool ensure_vertex_buffer_capacity(
        VkBufferResource& vb,
        std::size_t required_bytes) noexcept {
        if (required_bytes <= static_cast<std::size_t>(vb.size)) {
            return true;
        }
        vkDeviceWaitIdle(device_);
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

    [[nodiscard]] bool ensure_staging_buffer_capacity(
        VkBufferResource& buf,
        std::size_t required_bytes) noexcept {
        if (required_bytes <= static_cast<std::size_t>(buf.size)) {
            return true;
        }
        vkDeviceWaitIdle(device_);
        destroy_buffer(buf);
        const VkDeviceSize new_size = static_cast<VkDeviceSize>(
            std::max<std::size_t>(required_bytes, 65536U));
        return create_buffer(
            new_size,
            VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            true,
            buf);
    }

    [[nodiscard]] bool create_image_2d(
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

        if (vkCreateImage(device_, &ici, nullptr, &out.image) != VK_SUCCESS) {
            return false;
        }

        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(device_, out.image, &req);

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

        if (vkAllocateMemory(device_, &mai, nullptr, &out.memory) != VK_SUCCESS) {
            destroy_image(out);
            return false;
        }
        if (vkBindImageMemory(device_, out.image, out.memory, 0U) != VK_SUCCESS) {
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

        if (vkCreateImageView(device_, &ivci, nullptr, &out.view) != VK_SUCCESS) {
            destroy_image(out);
            return false;
        }
        out.format = format;
        return true;
    }

    [[nodiscard]] bool create_image(
        VkFormat format,
        VkImageUsageFlags usage,
        VkImageAspectFlags aspect,
        VkImageResource& out) noexcept {
        return create_image_2d(width_, height_, format, usage, aspect, out);
    }

    void destroy_image(VkImageResource& res) noexcept {
        if (device_ == VK_NULL_HANDLE) {
            return;
        }
        if (res.view != VK_NULL_HANDLE) {
            vkDestroyImageView(device_, res.view, nullptr);
            res.view = VK_NULL_HANDLE;
        }
        if (res.image != VK_NULL_HANDLE) {
            vkDestroyImage(device_, res.image, nullptr);
            res.image = VK_NULL_HANDLE;
        }
        if (res.memory != VK_NULL_HANDLE) {
            vkFreeMemory(device_, res.memory, nullptr);
            res.memory = VK_NULL_HANDLE;
        }
    }

    [[nodiscard]] VkShaderModule load_shader_module(std::string_view spv_filename) const {
        std::vector<uint32_t> code;
        std::string err;
        if (!read_spirv_file(spv_filename, code, err)) {
            std::cerr << "[Umbra25D][VulkanBackend] " << err << "\n";
            return VK_NULL_HANDLE;
        }
        VkShaderModuleCreateInfo smci{};
        smci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        smci.codeSize = code.size() * sizeof(uint32_t);
        smci.pCode = code.data();

        VkShaderModule mod = VK_NULL_HANDLE;
        if (vkCreateShaderModule(device_, &smci, nullptr, &mod) != VK_SUCCESS) {
            std::cerr << "[Umbra25D][VulkanBackend] vkCreateShaderModule failed for "
                      << spv_filename << "\n";
            return VK_NULL_HANDLE;
        }
        return mod;
    }

    [[nodiscard]] bool init_vulkan() {
        // 1. Create Vulkan 1.3 Instance
        VkApplicationInfo app_info{};
        app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        app_info.pApplicationName = "Umbra25D";
        app_info.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
        app_info.pEngineName = "Umbra25D";
        app_info.engineVersion = VK_MAKE_VERSION(0, 1, 0);
        app_info.apiVersion = VK_API_VERSION_1_3;

        VkInstanceCreateInfo ici{};
        ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        ici.pApplicationInfo = &app_info;

        if (vkCreateInstance(&ici, nullptr, &instance_) != VK_SUCCESS) {
            return false;
        }

        // 2. Select Best Vulkan 1.3 Physical Device (Discrete > Integrated > Virtual > CPU)
        uint32_t dev_count = 0U;
        if (vkEnumeratePhysicalDevices(instance_, &dev_count, nullptr) != VK_SUCCESS ||
            dev_count == 0U) {
            return false;
        }
        std::vector<VkPhysicalDevice> devices(dev_count);
        if (vkEnumeratePhysicalDevices(instance_, &dev_count, devices.data()) != VK_SUCCESS) {
            return false;
        }

        int best_score = -1;
        std::string best_name;
        for (VkPhysicalDevice candidate : devices) {
            uint32_t qf = 0U;
            std::string dev_name;
            const int score = score_physical_device(candidate, qf, dev_name);
            if (score > best_score) {
                best_score = score;
                phys_device_ = candidate;
                graphics_family_ = qf;
                best_name = std::move(dev_name);
            }
        }
        if (phys_device_ == VK_NULL_HANDLE) {
            return false;
        }
        backend_name_ = "Vulkan 1.3 (" + best_name + ")";

        // 3. Create Logical Device with Vulkan 1.3 Dynamic Rendering & Synchronization2
        const float queue_priority = 1.0f;
        VkDeviceQueueCreateInfo qci{};
        qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        qci.queueFamilyIndex = graphics_family_;
        qci.queueCount = 1U;
        qci.pQueuePriorities = &queue_priority;

        VkPhysicalDeviceVulkan13Features vk13{};
        vk13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
        vk13.dynamicRendering = VK_TRUE;
        vk13.synchronization2 = VK_TRUE;

        VkDeviceCreateInfo dci{};
        dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        dci.pNext = &vk13;
        dci.queueCreateInfoCount = 1U;
        dci.pQueueCreateInfos = &qci;

        if (vkCreateDevice(phys_device_, &dci, nullptr, &device_) != VK_SUCCESS) {
            return false;
        }
        vkGetDeviceQueue(device_, graphics_family_, 0U, &graphics_queue_);

        // 4. Command Pool, Command Buffer, Fence
        VkCommandPoolCreateInfo cpci{};
        cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        cpci.queueFamilyIndex = graphics_family_;
        if (vkCreateCommandPool(device_, &cpci, nullptr, &cmd_pool_) != VK_SUCCESS) {
            return false;
        }

        VkCommandBufferAllocateInfo cbai{};
        cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cbai.commandPool = cmd_pool_;
        cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cbai.commandBufferCount = 1U;
        if (vkAllocateCommandBuffers(device_, &cbai, &cmd_buf_) != VK_SUCCESS) {
            return false;
        }

        VkFenceCreateInfo fci{};
        fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        if (vkCreateFence(device_, &fci, nullptr, &render_fence_) != VK_SUCCESS) {
            return false;
        }

        // 5. Offscreen Images (HDR RGBA16F, Depth D32_SFLOAT, sRGB RGBA8_UNORM) & Sampler
        if (!create_image(
                VK_FORMAT_R16G16B16A16_SFLOAT,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                VK_IMAGE_ASPECT_COLOR_BIT,
                hdr_img_)) {
            return false;
        }
        if (!create_image(
                VK_FORMAT_D32_SFLOAT,
                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                VK_IMAGE_ASPECT_DEPTH_BIT,
                depth_img_)) {
            return false;
        }
        if (!create_image(
                VK_FORMAT_R8G8B8A8_UNORM,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                VK_IMAGE_ASPECT_COLOR_BIT,
                srgb_img_)) {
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
        if (vkCreateSampler(device_, &sci, nullptr, &linear_sampler_) != VK_SUCCESS) {
            return false;
        }

        // 6. Host-Visible Buffers (UBO, Dynamic Mesh VB, Dynamic VFX VB, Readback Staging)
        constexpr VkMemoryPropertyFlags kHostCoherent =
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

        if (!create_buffer(
                sizeof(SceneLightingUBO),
                VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                kHostCoherent,
                true,
                ubo_buf_)) {
            return false;
        }
        if (!create_buffer(
                65536U * sizeof(MeshVertex25D),
                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                kHostCoherent,
                true,
                mesh_vb_)) {
            return false;
        }
        if (!create_buffer(
                16384U * sizeof(VfxVertex25D),
                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                kHostCoherent,
                true,
                vfx_vb_)) {
            return false;
        }
        if (!create_buffer(
                4096U * sizeof(SpriteVertex25D),
                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                kHostCoherent,
                true,
                sprite_vb_)) {
            return false;
        }
        if (!create_buffer(
                4096U * sizeof(VfxVertex25D),
                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                kHostCoherent,
                true,
                shadow_vb_)) {
            return false;
        }
        const VkDeviceSize readback_bytes =
            static_cast<VkDeviceSize>(width_) * static_cast<VkDeviceSize>(height_) * 4U;
        if (!create_buffer(
                readback_bytes,
                VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                kHostCoherent,
                true,
                readback_buf_)) {
            return false;
        }

        if (!create_flat_normal_texture()) {
            return false;
        }

        // 7. Descriptor Set Layouts, Pool, and Descriptor Sets
        if (!create_descriptors()) {
            return false;
        }

        // 8. Load SPIR-V Shaders & Create the 4 Vulkan 1.3 Dynamic Rendering Pipelines
        if (!create_pipelines()) {
            return false;
        }

        return true;
    }

    [[nodiscard]] bool create_descriptors() noexcept {
        // Mesh + VFX UBO Descriptor Set Layout (set=0, binding=0)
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
            if (vkCreateDescriptorSetLayout(device_, &info, nullptr, &mesh_dsl_) != VK_SUCCESS) {
                return false;
            }
        }

        // Tonemap Combined Image Sampler Layout (set=0, binding=0)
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
            if (vkCreateDescriptorSetLayout(device_, &info, nullptr, &tonemap_dsl_) != VK_SUCCESS) {
                return false;
            }
        }

        // Sprite25D Combined Image Sampler Layout (set=0, binding=0 albedo + binding=1 normal)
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
            if (vkCreateDescriptorSetLayout(device_, &info, nullptr, &sprite_dsl_) != VK_SUCCESS) {
                return false;
            }
        }

        // Descriptor Pool (mesh UBO + tonemap sampler + 8 cached flipbook atlas albedo+normal samplers)
        std::array<VkDescriptorPoolSize, 2> pool_sizes{};
        pool_sizes[0] = {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1U};
        pool_sizes[1] = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1U + kMaxCachedFlipbookAtlases * 2U};

        VkDescriptorPoolCreateInfo dpci{};
        dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        dpci.maxSets = 2U + kMaxCachedFlipbookAtlases;
        dpci.poolSizeCount = static_cast<uint32_t>(pool_sizes.size());
        dpci.pPoolSizes = pool_sizes.data();
        if (vkCreateDescriptorPool(device_, &dpci, nullptr, &desc_pool_) != VK_SUCCESS) {
            return false;
        }

        const std::array<VkDescriptorSetLayout, 2> layouts = {mesh_dsl_, tonemap_dsl_};
        std::array<VkDescriptorSet, 2> sets{};
        VkDescriptorSetAllocateInfo dsai{};
        dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        dsai.descriptorPool = desc_pool_;
        dsai.descriptorSetCount = static_cast<uint32_t>(layouts.size());
        dsai.pSetLayouts = layouts.data();
        if (vkAllocateDescriptorSets(device_, &dsai, sets.data()) != VK_SUCCESS) {
            return false;
        }
        mesh_desc_set_ = sets[0];
        tonemap_desc_set_ = sets[1];

        std::array<VkDescriptorSetLayout, kMaxCachedFlipbookAtlases> atlas_layouts{};
        atlas_layouts.fill(sprite_dsl_);
        std::array<VkDescriptorSet, kMaxCachedFlipbookAtlases> atlas_sets{};
        VkDescriptorSetAllocateInfo atlas_dsai{};
        atlas_dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        atlas_dsai.descriptorPool = desc_pool_;
        atlas_dsai.descriptorSetCount = kMaxCachedFlipbookAtlases;
        atlas_dsai.pSetLayouts = atlas_layouts.data();
        if (vkAllocateDescriptorSets(device_, &atlas_dsai, atlas_sets.data()) != VK_SUCCESS) {
            return false;
        }
        for (uint32_t i = 0U; i < kMaxCachedFlipbookAtlases; ++i) {
            atlas_cache_[i].desc_set = atlas_sets[i];
        }

        // Update descriptors once
        VkDescriptorBufferInfo ubo_info{};
        ubo_info.buffer = ubo_buf_.buffer;
        ubo_info.offset = 0U;
        ubo_info.range = sizeof(SceneLightingUBO);

        VkDescriptorImageInfo hdr_info{};
        hdr_info.sampler = linear_sampler_;
        hdr_info.imageView = hdr_img_.view;
        hdr_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        std::array<VkWriteDescriptorSet, 2> writes{};
        writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[0].dstSet = mesh_desc_set_;
        writes[0].dstBinding = 0U;
        writes[0].descriptorCount = 1U;
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[0].pBufferInfo = &ubo_info;

        writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[1].dstSet = tonemap_desc_set_;
        writes[1].dstBinding = 0U;
        writes[1].descriptorCount = 1U;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[1].pImageInfo = &hdr_info;

        vkUpdateDescriptorSets(
            device_,
            static_cast<uint32_t>(writes.size()),
            writes.data(),
            0U,
            nullptr);
        return true;
    }

    [[nodiscard]] bool create_pipelines() {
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
            if (vkCreatePipelineLayout(device_, &plci, nullptr, &layout_backdrop_) != VK_SUCCESS) {
                return false;
            }
        }
        {
            VkPipelineLayoutCreateInfo plci{};
            plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
            plci.setLayoutCount = 1U;
            plci.pSetLayouts = &mesh_dsl_;
            if (vkCreatePipelineLayout(device_, &plci, nullptr, &layout_mesh_) != VK_SUCCESS) {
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
            plci.pSetLayouts = &tonemap_dsl_;
            plci.pushConstantRangeCount = 1U;
            plci.pPushConstantRanges = &pcr;
            if (vkCreatePipelineLayout(device_, &plci, nullptr, &layout_tonemap_) != VK_SUCCESS) {
                return false;
            }
        }
        {
            VkPushConstantRange pcr{};
            pcr.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
            pcr.offset = 0U;
            pcr.size = sizeof(SpritePushConstants);

            const std::array<VkDescriptorSetLayout, 2> dsls = {sprite_dsl_, mesh_dsl_};
            VkPipelineLayoutCreateInfo plci{};
            plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
            plci.setLayoutCount = static_cast<uint32_t>(dsls.size());
            plci.pSetLayouts = dsls.data();
            plci.pushConstantRangeCount = 1U;
            plci.pPushConstantRanges = &pcr;
            if (vkCreatePipelineLayout(device_, &plci, nullptr, &layout_sprite25d_) != VK_SUCCESS) {
                return false;
            }
        }

        // Load all 8 SPIR-V shader modules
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
                    vkDestroyShaderModule(device_, m, nullptr);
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

        // Shared dynamic viewport/scissor, input assembly, and multisample state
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

        // ---- Pipeline 1: Backdrop (fullscreen, no vertex input, HDR RGBA16F) ----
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

            const VkFormat hdr_fmt = hdr_img_.format;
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
            gpci.layout = layout_backdrop_;

            if (vkCreateGraphicsPipelines(
                    device_, VK_NULL_HANDLE, 1U, &gpci, nullptr, &pipe_backdrop_) != VK_SUCCESS) {
                cleanup_modules();
                return false;
            }
        }

        // ---- Pipeline 2: Unified 2.5D/3D Mesh (HDR RGBA16F + D32_SFLOAT depth test) ----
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

            const VkFormat hdr_fmt = hdr_img_.format;
            VkPipelineRenderingCreateInfo prci{};
            prci.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
            prci.colorAttachmentCount = 1U;
            prci.pColorAttachmentFormats = &hdr_fmt;
            prci.depthAttachmentFormat = depth_img_.format;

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
            gpci.layout = layout_mesh_;

            if (vkCreateGraphicsPipelines(
                    device_, VK_NULL_HANDLE, 1U, &gpci, nullptr, &pipe_mesh25d_) != VK_SUCCESS) {
                cleanup_modules();
                return false;
            }
        }

        // ---- Pipeline 3: Additive HDR VFX (SRC_ALPHA, ONE) -> HDR RGBA16F ----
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

            const VkFormat hdr_fmt = hdr_img_.format;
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
            gpci.layout = layout_mesh_;

            if (vkCreateGraphicsPipelines(
                    device_, VK_NULL_HANDLE, 1U, &gpci, nullptr, &pipe_vfx25d_) != VK_SUCCESS) {
                cleanup_modules();
                return false;
            }
        }

        // ---- Pipeline 4: Bloom + ACES Tonemap -> RGBA8_UNORM ----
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

            const VkFormat srgb_fmt = srgb_img_.format;
            VkPipelineRenderingCreateInfo prci{};
            prci.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
            prci.colorAttachmentCount = 1U;
            prci.pColorAttachmentFormats = &srgb_fmt;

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
            gpci.layout = layout_tonemap_;

            if (vkCreateGraphicsPipelines(
                    device_, VK_NULL_HANDLE, 1U, &gpci, nullptr, &pipe_tonemap_) != VK_SUCCESS) {
                cleanup_modules();
                return false;
            }
        }

        // ---- Pipeline 5: Flipbook 2D Textured Quads (HDR RGBA16F + Depth Test, Alpha Blend) ----
        {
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

                const VkFormat hdr_fmt = hdr_img_.format;
                VkPipelineRenderingCreateInfo prci{};
                prci.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
                prci.colorAttachmentCount = 1U;
                prci.pColorAttachmentFormats = &hdr_fmt;
                prci.depthAttachmentFormat = depth_img_.format;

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
                gpci.layout = layout_sprite25d_;

                if (vkCreateGraphicsPipelines(
                        device_, VK_NULL_HANDLE, 1U, &gpci, nullptr, &pipe_sprite25d_) != VK_SUCCESS) {
                    pipe_sprite25d_ = VK_NULL_HANDLE;
                }
            }
            if (sm_sp_v != VK_NULL_HANDLE) {
                vkDestroyShaderModule(device_, sm_sp_v, nullptr);
            }
            if (sm_sp_f != VK_NULL_HANDLE) {
                vkDestroyShaderModule(device_, sm_sp_f, nullptr);
            }
        }

        // ---- Pipeline 6: Alpha-Blended Elliptical Contact Shadows (HDR RGBA16F + Depth Test, SRC_ALPHA) ----
        {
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

                const VkFormat hdr_fmt = hdr_img_.format;
                VkPipelineRenderingCreateInfo prci{};
                prci.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
                prci.colorAttachmentCount = 1U;
                prci.pColorAttachmentFormats = &hdr_fmt;
                prci.depthAttachmentFormat = depth_img_.format;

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
                gpci.layout = layout_mesh_;

                if (vkCreateGraphicsPipelines(
                        device_, VK_NULL_HANDLE, 1U, &gpci, nullptr, &pipe_shadow25d_) != VK_SUCCESS) {
                    pipe_shadow25d_ = VK_NULL_HANDLE;
                }
            }
            if (sm_sh_f != VK_NULL_HANDLE) {
                vkDestroyShaderModule(device_, sm_sh_f, nullptr);
            }
        }

        cleanup_modules();
        return true;
    }

    void shutdown_vulkan() noexcept {
        if (device_ != VK_NULL_HANDLE) {
            vkDeviceWaitIdle(device_);

            if (pipe_shadow25d_ != VK_NULL_HANDLE) {
                vkDestroyPipeline(device_, pipe_shadow25d_, nullptr);
            }
            if (pipe_sprite25d_ != VK_NULL_HANDLE) {
                vkDestroyPipeline(device_, pipe_sprite25d_, nullptr);
            }
            if (pipe_tonemap_ != VK_NULL_HANDLE) {
                vkDestroyPipeline(device_, pipe_tonemap_, nullptr);
            }
            if (pipe_vfx25d_ != VK_NULL_HANDLE) {
                vkDestroyPipeline(device_, pipe_vfx25d_, nullptr);
            }
            if (pipe_mesh25d_ != VK_NULL_HANDLE) {
                vkDestroyPipeline(device_, pipe_mesh25d_, nullptr);
            }
            if (pipe_backdrop_ != VK_NULL_HANDLE) {
                vkDestroyPipeline(device_, pipe_backdrop_, nullptr);
            }

            if (layout_sprite25d_ != VK_NULL_HANDLE) {
                vkDestroyPipelineLayout(device_, layout_sprite25d_, nullptr);
            }
            if (layout_tonemap_ != VK_NULL_HANDLE) {
                vkDestroyPipelineLayout(device_, layout_tonemap_, nullptr);
            }
            if (layout_mesh_ != VK_NULL_HANDLE) {
                vkDestroyPipelineLayout(device_, layout_mesh_, nullptr);
            }
            if (layout_backdrop_ != VK_NULL_HANDLE) {
                vkDestroyPipelineLayout(device_, layout_backdrop_, nullptr);
            }

            for (CachedAtlasSlot& slot : atlas_cache_) {
                destroy_image(slot.normal_image);
                destroy_image(slot.image);
                slot.has_normal = false;
                slot.in_use = false;
                slot.uploaded = false;
            }
            destroy_image(flat_normal_img_);

            if (desc_pool_ != VK_NULL_HANDLE) {
                vkDestroyDescriptorPool(device_, desc_pool_, nullptr);
            }
            if (sprite_dsl_ != VK_NULL_HANDLE) {
                vkDestroyDescriptorSetLayout(device_, sprite_dsl_, nullptr);
            }
            if (tonemap_dsl_ != VK_NULL_HANDLE) {
                vkDestroyDescriptorSetLayout(device_, tonemap_dsl_, nullptr);
            }
            if (mesh_dsl_ != VK_NULL_HANDLE) {
                vkDestroyDescriptorSetLayout(device_, mesh_dsl_, nullptr);
            }

            if (linear_sampler_ != VK_NULL_HANDLE) {
                vkDestroySampler(device_, linear_sampler_, nullptr);
            }

            destroy_image(srgb_img_);
            destroy_image(depth_img_);
            destroy_image(hdr_img_);

            destroy_buffer(atlas_staging_buf_);
            destroy_buffer(shadow_vb_);
            destroy_buffer(sprite_vb_);
            destroy_buffer(readback_buf_);
            destroy_buffer(vfx_vb_);
            destroy_buffer(mesh_vb_);
            destroy_buffer(ubo_buf_);

            if (render_fence_ != VK_NULL_HANDLE) {
                vkDestroyFence(device_, render_fence_, nullptr);
            }
            if (cmd_pool_ != VK_NULL_HANDLE) {
                vkDestroyCommandPool(device_, cmd_pool_, nullptr);
            }
            vkDestroyDevice(device_, nullptr);
            device_ = VK_NULL_HANDLE;
        }

        if (instance_ != VK_NULL_HANDLE) {
            vkDestroyInstance(instance_, nullptr);
            instance_ = VK_NULL_HANDLE;
        }
    }

    // =========================================================================
    // Scene Geometry & VFX Batch Builders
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

        mesh_verts_cpu_.push_back(bl);
        mesh_verts_cpu_.push_back(br);
        mesh_verts_cpu_.push_back(tr);
        mesh_verts_cpu_.push_back(bl);
        mesh_verts_cpu_.push_back(tr);
        mesh_verts_cpu_.push_back(tl);
    }

    void append_platforms(const RenderScene25D& scene, const Aabb2D& cam_aabb) {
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

            // Main body (negative rim_mask enables world-space ashlar masonry in vk_mesh25d.frag)
            push_mesh_quad_ccw(
                {plat.bounds.min_x, plat.bounds.min_y},
                {plat.bounds.max_x, plat.bounds.max_y},
                z,
                {0.0f, 0.0f, 1.0f},
                base_albedo,
                drmo,
                {0.0f, 0.0f, 0.0f},
                -0.45f);

            // Top beveled cornice strip catching moonlight and point lights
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

        shadow_verts_cpu_.push_back(bl);
        shadow_verts_cpu_.push_back(br);
        shadow_verts_cpu_.push_back(tr);
        shadow_verts_cpu_.push_back(bl);
        shadow_verts_cpu_.push_back(tr);
        shadow_verts_cpu_.push_back(tl);
    }

    void append_contact_shadows(const RenderScene25D& scene) {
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
            if (cmd.model == nullptr || cmd.model->primitives.empty() || cmd.world_scale <= 1e-4f) {
                continue;
            }
            append_contact_shadow_at(cmd.world_pos, 0.62f * cmd.world_scale, scene.platforms);
        }
    }

    void append_sprites(const RenderScene25D& scene, const Aabb2D& cam_aabb) {
        for (const SpriteDrawCmd& cmd : scene.sprites) {
            if (cmd.atlas != nullptr || cmd.is_ghost || !is_sprite_valid(cmd.sprite) || cmd.alpha <= 0.01f) {
                continue;
            }
            const Aabb2D sprite_aabb = Aabb2D::from_center_extents(
                cmd.world_pos,
                {cmd.world_size.x * 0.55f, cmd.world_size.y * 0.55f});
            if (!sprite_aabb.overlaps(cam_aabb)) {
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
                    const std::size_t idx =
                        static_cast<std::size_t>(sy) * sp.width + sample_x;
                    const Vec4 alb_s = sp.albedo_rgba[idx];
                    const float eff_a = alb_s.w * mat.albedo_tint.w * cmd.alpha;
                    if (eff_a < 0.35f) {
                        continue;
                    }

                    if (sprite_verts + 6U > kLegacyTexelMaxVerticesPerSprite ||
                        legacy_texel_verts_frame_ + 6U > kLegacyTexelMaxVerticesPerFrame) {
                        stats_.legacy_texel_cap_hits += 1U;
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
                    legacy_texel_verts_frame_ += 6U;
                    stats_.legacy_texel_vertices += 6U;
                }
            }
            if (sprite_verts > 0U) {
                stats_.sprites_drawn += 1U;
            }
        }
    }

    [[nodiscard]] bool create_flat_normal_texture() noexcept {
        if (!create_image_2d(
                1U,
                1U,
                VK_FORMAT_R8G8B8A8_UNORM,
                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                VK_IMAGE_ASPECT_COLOR_BIT,
                flat_normal_img_)) {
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

        vkResetCommandBuffer(cmd_buf_, 0U);
        VkCommandBufferBeginInfo bi{};
        bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if (vkBeginCommandBuffer(cmd_buf_, &bi) != VK_SUCCESS) {
            destroy_buffer(staging);
            return false;
        }

        const VkImageMemoryBarrier2 to_dst = make_image_barrier(
            flat_normal_img_.image,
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
        vkCmdPipelineBarrier2(cmd_buf_, &dep_dst);

        VkBufferImageCopy region{};
        region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.imageSubresource.layerCount = 1U;
        region.imageExtent = {1U, 1U, 1U};
        vkCmdCopyBufferToImage(
            cmd_buf_,
            staging.buffer,
            flat_normal_img_.image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            1U,
            &region);

        const VkImageMemoryBarrier2 to_read = make_image_barrier(
            flat_normal_img_.image,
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
        vkCmdPipelineBarrier2(cmd_buf_, &dep_read);

        if (vkEndCommandBuffer(cmd_buf_) != VK_SUCCESS) {
            destroy_buffer(staging);
            return false;
        }
        VkSubmitInfo si{};
        si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        si.commandBufferCount = 1U;
        si.pCommandBuffers = &cmd_buf_;
        if (vkQueueSubmit(graphics_queue_, 1U, &si, VK_NULL_HANDLE) != VK_SUCCESS) {
            destroy_buffer(staging);
            return false;
        }
        vkQueueWaitIdle(graphics_queue_);
        destroy_buffer(staging);
        return true;
    }

    void write_atlas_descriptors(const CachedAtlasSlot& slot) noexcept {
        std::array<VkDescriptorImageInfo, 2> infos{};
        infos[0].sampler = linear_sampler_;
        infos[0].imageView = slot.image.view;
        infos[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        infos[1].sampler = linear_sampler_;
        infos[1].imageView = slot.has_normal ? slot.normal_image.view : flat_normal_img_.view;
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
            device_,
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

        // 1. Check for existing resident slot with matching atlas_id
        for (uint32_t i = 0U; i < kMaxCachedFlipbookAtlases; ++i) {
            CachedAtlasSlot& slot = atlas_cache_[i];
            if (slot.in_use && slot.atlas_id == atlas.atlas_id) {
                slot.last_used_frame = frame_counter_;
                if (slot.uploaded &&
                    slot.content_version == atlas.content_version &&
                    slot.width == atlas.width &&
                    slot.height == atlas.height &&
                    slot.has_normal == want_normal) {
                    out_slot = i;
                    return true;
                }
                // Content or dimensions changed: wait GPU idle and re-upload into same slot
                vkDeviceWaitIdle(device_);
                destroy_image(slot.normal_image);
                destroy_image(slot.image);
                slot.has_normal = false;
                if (!create_image_2d(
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
                    if (!create_image_2d(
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

        // 2. Find an unused slot or evict least-recently-used slot from a prior frame
        uint32_t chosen = kMaxCachedFlipbookAtlases;
        for (uint32_t i = 0U; i < kMaxCachedFlipbookAtlases; ++i) {
            if (!atlas_cache_[i].in_use) {
                chosen = i;
                break;
            }
        }
        if (chosen == kMaxCachedFlipbookAtlases) {
            uint64_t oldest_frame = frame_counter_;
            for (uint32_t i = 0U; i < kMaxCachedFlipbookAtlases; ++i) {
                if (atlas_cache_[i].last_used_frame < oldest_frame) {
                    oldest_frame = atlas_cache_[i].last_used_frame;
                    chosen = i;
                }
            }
        }
        if (chosen == kMaxCachedFlipbookAtlases) {
            return false;
        }

        CachedAtlasSlot& slot = atlas_cache_[chosen];
        if (slot.in_use) {
            vkDeviceWaitIdle(device_);
            destroy_image(slot.normal_image);
            destroy_image(slot.image);
            slot.has_normal = false;
            slot.in_use = false;
            slot.uploaded = false;
        }
        if (!create_image_2d(
                atlas.width,
                atlas.height,
                VK_FORMAT_R8G8B8A8_SRGB,
                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                VK_IMAGE_ASPECT_COLOR_BIT,
                slot.image)) {
            return false;
        }
        if (want_normal) {
            if (!create_image_2d(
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
        slot.last_used_frame = frame_counter_;
        slot.in_use = true;
        slot.uploaded = true;
        upload_queue.emplace_back(chosen, &atlas);
        out_slot = chosen;
        return true;
    }

    void append_flipbook_sprites(const RenderScene25D& scene, const Aabb2D& cam_aabb) {
        if (pipe_sprite25d_ == VK_NULL_HANDLE) {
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

        // Preserve back-to-front z_layer painter's order, using atlas_id as batch tie-breaker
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

            const uint32_t first_v = static_cast<uint32_t>(sprite_verts_cpu_.size());
            const SpriteVertex25D bl = mk(min_x, min_y, u0, v1);
            const SpriteVertex25D br = mk(max_x, min_y, u1, v1);
            const SpriteVertex25D tr = mk(max_x, max_y, u1, v0);
            const SpriteVertex25D tl = mk(min_x, max_y, u0, v0);

            sprite_verts_cpu_.push_back(bl);
            sprite_verts_cpu_.push_back(br);
            sprite_verts_cpu_.push_back(tr);
            sprite_verts_cpu_.push_back(bl);
            sprite_verts_cpu_.push_back(tr);
            sprite_verts_cpu_.push_back(tl);

            if (!flipbook_batches_.empty() &&
                flipbook_batches_.back().atlas_slot == slot_idx &&
                flipbook_batches_.back().is_ui == cmd_is_ui) {
                flipbook_batches_.back().vertex_count += 6U;
            } else {
                flipbook_batches_.push_back(FlipbookBatch{slot_idx, first_v, 6U, cmd_is_ui});
            }

            queued_sprites += 1U;
        }

        if (!upload_queue.empty()) {
            VkDeviceSize total_bytes = 0U;
            for (const auto& [slot_idx, atlas_ptr] : upload_queue) {
                const VkDeviceSize bytes = static_cast<VkDeviceSize>(atlas_ptr->albedo_rgba8.size());
                total_bytes = ((total_bytes + 15U) & ~static_cast<VkDeviceSize>(15U)) + bytes;
                if (atlas_cache_[slot_idx].has_normal) {
                    const VkDeviceSize n_bytes = static_cast<VkDeviceSize>(atlas_ptr->normal_rgba8.size());
                    total_bytes = ((total_bytes + 15U) & ~static_cast<VkDeviceSize>(15U)) + n_bytes;
                }
            }
            if (!ensure_staging_buffer_capacity(
                    atlas_staging_buf_,
                    static_cast<std::size_t>(total_bytes))) {
                for (const auto& [slot_idx, atlas_ptr] : upload_queue) {
                    (void)atlas_ptr;
                    atlas_cache_[slot_idx].uploaded = false;
                }
                flipbook_batches_.clear();
                sprite_verts_cpu_.clear();
                return;
            }
            VkDeviceSize offset = 0U;
            auto* dst_base = static_cast<uint8_t*>(atlas_staging_buf_.mapped);
            for (const auto& [slot_idx, atlas_ptr] : upload_queue) {
                offset = (offset + 15U) & ~static_cast<VkDeviceSize>(15U);
                const std::size_t bytes = atlas_ptr->albedo_rgba8.size();
                std::memcpy(dst_base + offset, atlas_ptr->albedo_rgba8.data(), bytes);
                pending_atlas_uploads_.push_back(PendingAtlasUpload{
                    slot_idx,
                    atlas_ptr->width,
                    atlas_ptr->height,
                    offset,
                    false
                });
                offset += static_cast<VkDeviceSize>(bytes);

                if (atlas_cache_[slot_idx].has_normal) {
                    offset = (offset + 15U) & ~static_cast<VkDeviceSize>(15U);
                    const std::size_t n_bytes = atlas_ptr->normal_rgba8.size();
                    std::memcpy(dst_base + offset, atlas_ptr->normal_rgba8.data(), n_bytes);
                    pending_atlas_uploads_.push_back(PendingAtlasUpload{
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

        stats_.flipbook_sprites_drawn += queued_sprites;
        stats_.flipbook_vertices += queued_sprites * 6U;
        stats_.sprites_drawn += queued_sprites;
    }

    void append_skinned_meshes(const RenderScene25D& scene) {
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

                // Skin all vertices in primitive once (LBS 4-bone)
                skinned_tmp_pos_.resize(prim.vertices.size());
                skinned_tmp_nrm_.resize(prim.vertices.size());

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

                    skinned_tmp_pos_[vi] = {
                        cmd.world_pos.x + posed_pos.x * cmd.world_scale,
                        cmd.world_pos.y + posed_pos.y * cmd.world_scale,
                        cmd.z_layer + 0.20f + posed_pos.z * cmd.world_scale * 0.25f
                    };
                    skinned_tmp_nrm_[vi] = posed_nrm;
                }

                // Emit indexed triangles into dynamic Vulkan vertex buffer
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
                        const Vec3& wp = skinned_tmp_pos_[vi];
                        const Vec3& wn = skinned_tmp_nrm_[vi];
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
                        mesh_verts_cpu_.push_back(mv);
                    }
                }
                drew_any = true;
            }

            if (drew_any) {
                stats_.sprites_drawn += 1U;
            }
        }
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

        vfx_verts_cpu_.push_back(v0);
        vfx_verts_cpu_.push_back(v1);
        vfx_verts_cpu_.push_back(v2);
        vfx_verts_cpu_.push_back(v0);
        vfx_verts_cpu_.push_back(v2);
        vfx_verts_cpu_.push_back(v3);
    }

    void append_vfx(const RenderScene25D& scene, uint32_t active_lights) {
        // 1. Volumetric Point-Light Atmospheric Scatter Halos (mode = 0)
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

        // 2. Symphony of the Night Afterimages (legacy sprite path: atlas == nullptr, is_ghost == true)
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
                        legacy_texel_verts_frame_ + 6U > kLegacyTexelMaxVerticesPerFrame) {
                        stats_.legacy_texel_cap_hits += 1U;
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
                    legacy_texel_verts_frame_ += 6U;
                    stats_.legacy_texel_vertices += 6U;
                }
            }
            if (sprite_verts > 0U) {
                stats_.sprites_drawn += 1U;
            }
        }

        // 3. HDR Luminous Slash Ribbon Trail (mode = 1)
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

        // 4. HDR Motion-Streaked Combat Sparks (mode = 2)
        for (const SparkDrawCmd& sp : scene.sparks) {
            const float alpha = saturate(sp.alpha);
            if (alpha <= 0.005f || sp.radius <= 1e-5f) {
                continue;
            }
            const float half_w = sp.radius * 2.4f;
            Vec2 dir = sp.world_pos - sp.prev_world_pos;
            const float len = length(dir);
            Vec2 fwd = len > 1e-4f ? Vec2{dir.x / len, dir.y / len} : Vec2{1.0f, 0.0f};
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

        // 5. #5 GPU Compute Particles (shared VkDevice/VkQueue) & #15 Ambient HDR Particles
        if (scene.effects.gpu_particles_enabled || scene.effects.ambient_particles_enabled) {
            constexpr uint32_t kAmbientCount = 96u;
            const float world_h = std::max(scene.viewport_world_height, 0.5f);
            const float aspect = static_cast<float>(width_) / static_cast<float>(std::max(height_, 1u));
            const float world_w = world_h * aspect;
            const bool is_forest = (scene.biome == BiomeKind::ForestSwamp);

            auto hash01 = [](uint32_t x) noexcept -> float {
                uint32_t s = x * 747796405u + 2891336453u;
                uint32_t w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
                return static_cast<float>(((w >> 22u) ^ w) & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
            };

            if (gpu_particles_cpu_.size() != kAmbientCount) {
                gpu_particles_cpu_.resize(kAmbientCount);
                for (uint32_t i = 0u; i < kAmbientCount; ++i) {
                    const float px = scene.camera_pos.x + (hash01(i * 1973u + 17u) - 0.5f) * world_w * 1.05f;
                    const float py = scene.camera_pos.y + (hash01(i * 9277u + 31u) - 0.48f) * world_h * 0.92f;
                    auto& p = gpu_particles_cpu_[i];
                    p.pos = {px, py};
                    p.prev_pos = p.pos;
                    p.vel = {(hash01(i * 4099u + 7u) - 0.5f) * 0.7f, 0.25f + hash01(i * 7919u + 53u) * 0.55f};
                    p.life = 1.2f + hash01(i * 3571u + 11u) * 2.8f;
                    p.max_life = 4.0f;
                    p.size_start = 0.065f + hash01(i * 6151u + 23u) * 0.085f;
                    p.size_end = 0.025f;
                    p.angular_vel = 0.8f;
                }
            }

            bool ran_gpu = false;
            if (scene.effects.gpu_particles_enabled) {
                if (!gpu_particles_tried_init_) {
                    gpu_particles_tried_init_ = true;
                    (void)gpu_particle_sim_.initialize_shared(
                        reinterpret_cast<void*>(phys_device_),
                        reinterpret_cast<void*>(device_),
                        reinterpret_cast<void*>(graphics_queue_),
                        graphics_family_);
                }
                if (gpu_particle_sim_.is_ready()) {
                    umbra::vfx::GpuSimPushConstants spc{};
                    spc.dt = 1.0f / 60.0f;
                    spc.gravity = is_forest ? 0.08f : 0.22f;
                    spc.drag = 0.15f;
                    spc.floor_y = scene.camera_pos.y - world_h * 0.55f;
                    spc.restitution = 0.45f;
                    spc.count = kAmbientCount;
                    spc.frame_seed = static_cast<uint32_t>(frame_counter_ & 0xFFFFFFFFu);
                    spc.flags = 3u; // bit0=bounce jitter, bit1=curl-noise turbulence
                    ran_gpu = gpu_particle_sim_.dispatch_step(gpu_particles_cpu_, spc).has_value();
                }
            }

            for (uint32_t i = 0u; i < kAmbientCount; ++i) {
                auto& p = gpu_particles_cpu_[i];
                if (!ran_gpu) {
                    p.prev_pos = p.pos;
                    const float fi = static_cast<float>(i);
                    p.pos.x += std::sin(scene.time_sec * 0.9f + fi) * 0.012f;
                    p.pos.y += (0.008f + hash01(i * 1013u) * 0.010f);
                    p.life -= 1.0f / 60.0f;
                }
                if (p.life <= 0.0f || p.pos.y > scene.camera_pos.y + world_h * 0.58f) {
                    const uint32_t salt = static_cast<uint32_t>(frame_counter_ * 131u) + i;
                    p.pos.x = scene.camera_pos.x + (hash01(salt * 1973u + 17u) - 0.5f) * world_w;
                    p.pos.y = scene.camera_pos.y - world_h * 0.46f;
                    p.prev_pos = p.pos;
                    p.vel = {(hash01(salt * 4099u + 7u) - 0.5f) * 0.7f, 0.35f};
                    p.life = 3.5f;
                }
                const float r = std::max(0.055f, p.size_start * 1.45f);
                const float pulse = 0.60f + 0.40f * std::sin(scene.time_sec * 3.8f + static_cast<float>(i) * 1.3f);
                const Vec3 pcol = is_forest
                    ? ((i % 3u == 0u) ? Vec3{0.42f, 1.95f, 0.95f} : Vec3{0.92f, 1.65f, 0.58f})
                    : ((i % 3u == 0u) ? Vec3{2.10f, 0.88f, 0.35f} : Vec3{0.85f, 1.28f, 2.15f});
                push_vfx_quad(
                    {p.pos.x - r, p.pos.y - r, 0.85f}, {-1.0f, -1.0f},
                    {p.pos.x + r, p.pos.y - r, 0.85f}, { 1.0f, -1.0f},
                    {p.pos.x + r, p.pos.y + r, 0.85f}, { 1.0f,  1.0f},
                    {p.pos.x - r, p.pos.y + r, 0.85f}, {-1.0f,  1.0f},
                    {pcol.x, pcol.y, pcol.z, 0.58f * pulse},
                    0.0f);
            }
        }
    }

    // =========================================================================
    // Vulkan 1.3 State
    // =========================================================================
    uint32_t width_ = 1U;
    uint32_t height_ = 1U;
    bool valid_ = false;
    std::string backend_name_ = "Vulkan 1.3 (Uninitialized)";

    VkInstance instance_ = VK_NULL_HANDLE;
    VkPhysicalDevice phys_device_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    uint32_t graphics_family_ = 0U;
    VkQueue graphics_queue_ = VK_NULL_HANDLE;

    VkCommandPool cmd_pool_ = VK_NULL_HANDLE;
    VkCommandBuffer cmd_buf_ = VK_NULL_HANDLE;
    VkFence render_fence_ = VK_NULL_HANDLE;

    VkImageResource hdr_img_{};
    VkImageResource depth_img_{};
    VkImageResource srgb_img_{};
    VkImageResource flat_normal_img_{};
    VkSampler linear_sampler_ = VK_NULL_HANDLE;

    VkBufferResource ubo_buf_{};
    VkBufferResource mesh_vb_{};
    VkBufferResource vfx_vb_{};
    VkBufferResource sprite_vb_{};
    VkBufferResource shadow_vb_{};
    VkBufferResource atlas_staging_buf_{};
    VkBufferResource readback_buf_{};

    VkDescriptorSetLayout mesh_dsl_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout tonemap_dsl_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout sprite_dsl_ = VK_NULL_HANDLE;
    VkDescriptorPool desc_pool_ = VK_NULL_HANDLE;
    VkDescriptorSet mesh_desc_set_ = VK_NULL_HANDLE;
    VkDescriptorSet tonemap_desc_set_ = VK_NULL_HANDLE;

    VkPipelineLayout layout_backdrop_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_mesh_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_tonemap_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_sprite25d_ = VK_NULL_HANDLE;

    VkPipeline pipe_backdrop_ = VK_NULL_HANDLE;
    VkPipeline pipe_mesh25d_ = VK_NULL_HANDLE;
    VkPipeline pipe_vfx25d_ = VK_NULL_HANDLE;
    VkPipeline pipe_tonemap_ = VK_NULL_HANDLE;
    VkPipeline pipe_sprite25d_ = VK_NULL_HANDLE;
    VkPipeline pipe_shadow25d_ = VK_NULL_HANDLE;

    std::array<CachedAtlasSlot, kMaxCachedFlipbookAtlases> atlas_cache_{};
    uint64_t frame_counter_ = 0U;
    uint32_t legacy_texel_verts_frame_ = 0U;
    umbra::vfx::GpuParticleSimulator gpu_particle_sim_{256u};
    std::vector<umbra::vfx::GpuParticleLayout> gpu_particles_cpu_{};
    bool gpu_particles_tried_init_ = false;

    std::vector<MeshVertex25D> mesh_verts_cpu_;
    std::vector<VfxVertex25D> shadow_verts_cpu_;
    std::vector<VfxVertex25D> vfx_verts_cpu_;
    std::vector<SpriteVertex25D> sprite_verts_cpu_;
    std::vector<FlipbookBatch> flipbook_batches_;
    std::vector<PendingAtlasUpload> pending_atlas_uploads_;
    std::vector<Vec3> skinned_tmp_pos_;
    std::vector<Vec3> skinned_tmp_nrm_;
    std::vector<uint8_t> rgb8_;
    RenderStats stats_{};
};

} // namespace

bool is_vulkan_backend_available() noexcept {
    VkApplicationInfo app_info{};
    app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app_info.pApplicationName = "Umbra25DProbe";
    app_info.apiVersion = VK_API_VERSION_1_3;

    VkInstanceCreateInfo create_info{};
    create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    create_info.pApplicationInfo = &app_info;

    VkInstance instance = VK_NULL_HANDLE;
    if (vkCreateInstance(&create_info, nullptr, &instance) != VK_SUCCESS) {
        return false;
    }

    uint32_t device_count = 0U;
    bool ok = false;
    if (vkEnumeratePhysicalDevices(instance, &device_count, nullptr) == VK_SUCCESS &&
        device_count > 0U) {
        std::vector<VkPhysicalDevice> devices(device_count);
        if (vkEnumeratePhysicalDevices(instance, &device_count, devices.data()) == VK_SUCCESS) {
            for (VkPhysicalDevice dev : devices) {
                uint32_t qf = 0U;
                std::string name;
                if (score_physical_device(dev, qf, name) >= 0) {
                    ok = true;
                    break;
                }
            }
        }
    }

    vkDestroyInstance(instance, nullptr);
    return ok;
}

std::unique_ptr<IRenderBackend> create_vulkan_backend(uint32_t width, uint32_t height) {
    auto backend = std::make_unique<VulkanBackend>(width, height);
    if (!backend->valid()) {
        return create_software_ref_backend(width, height);
    }
    return backend;
}

#else

bool is_vulkan_backend_available() noexcept {
    return false;
}

std::unique_ptr<IRenderBackend> create_vulkan_backend(uint32_t width, uint32_t height) {
    return create_software_ref_backend(width, height);
}

#endif

} // namespace umbra::rhi
