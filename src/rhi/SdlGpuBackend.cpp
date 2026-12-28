#include "umbra/rhi/Rhi.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#if defined(UMBRA_HAS_SDL_GPU) && UMBRA_HAS_SDL_GPU
#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>
#endif

namespace umbra::rhi {

#if defined(UMBRA_HAS_SDL_GPU) && UMBRA_HAS_SDL_GPU
namespace {

struct alignas(16) SdlBackdropUBO {
    float cam_vh_time[4]{0.0f, 0.0f, 10.0f, 0.0f};
    float aspect_biome_atmo_vol[4]{16.0f / 9.0f, 0.0f, 1.0f, 0.85f};
    float hdri_fog_scat_refl[4]{1.0f, 0.75f, 0.80f, 0.0f};
    float fog_rgb_exposure[4]{0.08f, 0.11f, 0.18f, 1.08f};
    float grading[4]{1.04f, 1.05f, 0.0f, 0.36f};
};
static_assert(sizeof(SdlBackdropUBO) == 80U);

[[nodiscard]] SDL_GPUShaderFormat preferred_shader_formats() noexcept {
    SDL_GPUShaderFormat fmt = SDL_GPU_SHADERFORMAT_SPIRV;
#if defined(__APPLE__)
    fmt |= SDL_GPU_SHADERFORMAT_MSL;
#elif defined(_WIN32)
    fmt |= SDL_GPU_SHADERFORMAT_DXIL;
#endif
    return fmt;
}

[[nodiscard]] std::string resolve_shader_spv(std::string_view name) {
    if (const char* env_dir = std::getenv("UMBRA_SHADER_SPV_DIR"); env_dir != nullptr && env_dir[0] != '\0') {
        const auto p = std::filesystem::path(env_dir) / name;
        if (std::filesystem::exists(p)) return p.string();
    }
#if defined(UMBRA_SHADER_SPV_DIR)
    {
        const auto p = std::filesystem::path(UMBRA_SHADER_SPV_DIR) / name;
        if (std::filesystem::exists(p)) return p.string();
    }
#endif
    const auto fallback = std::filesystem::path("build/release/shaders") / name;
    if (std::filesystem::exists(fallback)) return fallback.string();
    return {};
}

[[nodiscard]] bool read_binary_file(const std::string& path, std::vector<uint8_t>& out) {
    if (path.empty()) return false;
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    out.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return !out.empty() && (out.size() % 4u) == 0u;
}

[[nodiscard]] bool ensure_sdl_video_init() noexcept {
    if ((SDL_WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) != 0u) {
        return true;
    }
    const char* disp = std::getenv("DISPLAY");
    const char* wayland = std::getenv("WAYLAND_DISPLAY");
    if ((disp == nullptr || disp[0] == '\0') && (wayland == nullptr || wayland[0] == '\0')) {
        (void)SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    }
    return SDL_InitSubSystem(SDL_INIT_VIDEO);
}

class SdlGpuBackend final : public IRenderBackend {
public:
    SdlGpuBackend(uint32_t width, uint32_t height)
        : video_ok_(ensure_sdl_video_init()),
          device_(video_ok_ ? SDL_CreateGPUDevice(preferred_shader_formats(), false, nullptr) : nullptr),
          fallback_(create_software_ref_backend(width, height)),
          width_(std::max(1u, width)),
          height_(std::max(1u, height)) {
        rgb8_.resize(static_cast<std::size_t>(width_) * height_ * 3u, 0u);
        if (device_ == nullptr) {
            return;
        }
        if (const char* drv = SDL_GetGPUDeviceDriver(device_); drv != nullptr) {
            driver_name_ = drv;
        }

        SDL_GPUTextureCreateInfo tex_info{};
        tex_info.type = SDL_GPU_TEXTURETYPE_2D;
        tex_info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        tex_info.width = width_;
        tex_info.height = height_;
        tex_info.layer_count_or_depth = 1u;
        tex_info.num_levels = 1u;
        tex_info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        color_target_ = SDL_CreateGPUTexture(device_, &tex_info);

        SDL_GPUTransferBufferCreateInfo tb_info{};
        tb_info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
        tb_info.size = width_ * height_ * 4u;
        download_buf_ = SDL_CreateGPUTransferBuffer(device_, &tb_info);

        pipeline_ready_ = build_backdrop_pipeline();
        if (pipeline_ready_) {
            backend_name_ = "SdlGpuBackend (SDL3_GPU Native Pipeline, driver=" + driver_name_ + ")";
        } else {
            backend_name_ = "SdlGpuBackend (SDL3_GPU Fallback Readback, driver=" + driver_name_ + ")";
        }
    }

    ~SdlGpuBackend() override {
        if (device_ != nullptr) {
            if (backdrop_pipeline_ != nullptr) {
                SDL_ReleaseGPUGraphicsPipeline(device_, backdrop_pipeline_);
                backdrop_pipeline_ = nullptr;
            }
            if (download_buf_ != nullptr) {
                SDL_ReleaseGPUTransferBuffer(device_, download_buf_);
                download_buf_ = nullptr;
            }
            if (color_target_ != nullptr) {
                SDL_ReleaseGPUTexture(device_, color_target_);
                color_target_ = nullptr;
            }
            SDL_DestroyGPUDevice(device_);
            device_ = nullptr;
        }
    }

    SdlGpuBackend(const SdlGpuBackend&) = delete;
    SdlGpuBackend& operator=(const SdlGpuBackend&) = delete;

    [[nodiscard]] bool valid() const noexcept { return device_ != nullptr; }
    [[nodiscard]] bool pipeline_ready() const noexcept { return pipeline_ready_; }
    [[nodiscard]] std::string_view driver() const noexcept { return driver_name_; }

    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return backend_name_;
    }

    void render_frame(const RenderScene25D& scene) override {
        const auto t0 = std::chrono::steady_clock::now();
        bool gpu_readback_ok = false;

        if (device_ != nullptr && color_target_ != nullptr && pipeline_ready_ && download_buf_ != nullptr) {
            SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device_);
            if (cmd != nullptr) {
                SDL_GPUColorTargetInfo target{};
                target.texture = color_target_;
                target.clear_color = {0.02f, 0.03f, 0.06f, 1.0f};
                target.load_op = SDL_GPU_LOADOP_CLEAR;
                target.store_op = SDL_GPU_STOREOP_STORE;

                SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &target, 1u, nullptr);
                if (pass != nullptr) {
                    const float aspect = static_cast<float>(width_) / static_cast<float>(std::max(height_, 1u));
                    SdlBackdropUBO ubo{};
                    ubo.cam_vh_time[0] = scene.camera_pos.x;
                    ubo.cam_vh_time[1] = scene.camera_pos.y;
                    ubo.cam_vh_time[2] = std::max(scene.viewport_world_height, 0.5f);
                    ubo.cam_vh_time[3] = scene.time_sec;

                    ubo.aspect_biome_atmo_vol[0] = aspect;
                    ubo.aspect_biome_atmo_vol[1] = (scene.biome == BiomeKind::ForestSwamp) ? 1.0f : 0.0f;
                    ubo.aspect_biome_atmo_vol[2] = scene.effects.atmosphere_density;
                    ubo.aspect_biome_atmo_vol[3] = scene.effects.volumetric_light_intensity;

                    ubo.hdri_fog_scat_refl[0] = scene.effects.hdri_intensity;
                    ubo.hdri_fog_scat_refl[1] = scene.effects.volumetric_fog_density;
                    ubo.hdri_fog_scat_refl[2] = scene.effects.light_scattering_strength;
                    ubo.hdri_fog_scat_refl[3] = scene.effects.planar_reflection_strength;

                    ubo.fog_rgb_exposure[0] = scene.fog_tint.x;
                    ubo.fog_rgb_exposure[1] = scene.fog_tint.y;
                    ubo.fog_rgb_exposure[2] = scene.fog_tint.z;
                    ubo.fog_rgb_exposure[3] = scene.effects.exposure;

                    ubo.grading[0] = scene.effects.contrast;
                    ubo.grading[1] = scene.effects.saturation;
                    ubo.grading[2] = scene.effects.temperature;
                    ubo.grading[3] = scene.effects.vignette_strength;

                    SDL_BindGPUGraphicsPipeline(pass, backdrop_pipeline_);
                    SDL_PushGPUFragmentUniformData(cmd, 0u, &ubo, sizeof(ubo));
                    SDL_DrawGPUPrimitives(pass, 3u, 1u, 0u, 0u);
                    SDL_EndGPURenderPass(pass);
                }

                SDL_GPUCopyPass* copy_pass = SDL_BeginGPUCopyPass(cmd);
                if (copy_pass != nullptr) {
                    SDL_GPUTextureRegion src_region{};
                    src_region.texture = color_target_;
                    src_region.w = width_;
                    src_region.h = height_;
                    src_region.d = 1u;

                    SDL_GPUTextureTransferInfo dst_info{};
                    dst_info.transfer_buffer = download_buf_;
                    dst_info.offset = 0u;
                    dst_info.pixels_per_row = width_;
                    dst_info.rows_per_layer = height_;

                    SDL_DownloadFromGPUTexture(copy_pass, &src_region, &dst_info);
                    SDL_EndGPUCopyPass(copy_pass);
                }

                SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
                if (fence != nullptr) {
                    if (SDL_WaitForGPUFences(device_, true, &fence, 1u)) {
                        if (void* mapped = SDL_MapGPUTransferBuffer(device_, download_buf_, false); mapped != nullptr) {
                            const auto* rgba = static_cast<const uint8_t*>(mapped);
                            const std::size_t px_count = static_cast<std::size_t>(width_) * height_;
                            for (std::size_t i = 0u; i < px_count; ++i) {
                                rgb8_[i * 3u + 0u] = rgba[i * 4u + 0u];
                                rgb8_[i * 3u + 1u] = rgba[i * 4u + 1u];
                                rgb8_[i * 3u + 2u] = rgba[i * 4u + 2u];
                            }
                            SDL_UnmapGPUTransferBuffer(device_, download_buf_);
                            gpu_readback_ok = true;
                        }
                    }
                    SDL_ReleaseGPUFence(device_, fence);
                }
            }
        }

        if (!gpu_readback_ok) {
            fallback_->render_frame(scene);
            last_stats_ = fallback_->stats();
        } else {
            last_stats_ = {};
            last_stats_.draw_calls = 1u;
            last_stats_.lights_evaluated = static_cast<uint32_t>(scene.lights.size());
        }
        using_gpu_readback_ = gpu_readback_ok;
        const auto t1 = std::chrono::steady_clock::now();
        last_stats_.render_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    }

    [[nodiscard]] bool save_ppm(const std::string& path) const override {
        if (!using_gpu_readback_) {
            return fallback_->save_ppm(path);
        }
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << "P6\n" << width_ << " " << height_ << "\n255\n";
        out.write(reinterpret_cast<const char*>(rgb8_.data()), static_cast<std::streamsize>(rgb8_.size()));
        return out.good();
    }

    [[nodiscard]] uint32_t width() const noexcept override { return width_; }
    [[nodiscard]] uint32_t height() const noexcept override { return height_; }
    [[nodiscard]] RenderStats stats() const noexcept override { return last_stats_; }

    [[nodiscard]] std::span<const uint8_t> framebuffer_rgb8() const noexcept override {
        return using_gpu_readback_ ? std::span<const uint8_t>(rgb8_) : fallback_->framebuffer_rgb8();
    }

private:
    [[nodiscard]] bool build_backdrop_pipeline() {
        const SDL_GPUShaderFormat supported = SDL_GetGPUShaderFormats(device_);
        if ((supported & SDL_GPU_SHADERFORMAT_SPIRV) == 0u) {
            return false;
        }
        std::vector<uint8_t> vert_spv;
        std::vector<uint8_t> frag_spv;
        if (!read_binary_file(resolve_shader_spv("sdl_backdrop.vert.spv"), vert_spv) ||
            !read_binary_file(resolve_shader_spv("sdl_backdrop.frag.spv"), frag_spv)) {
            return false;
        }

        SDL_GPUShaderCreateInfo vs_ci{};
        vs_ci.code_size = vert_spv.size();
        vs_ci.code = vert_spv.data();
        vs_ci.entrypoint = "main";
        vs_ci.format = SDL_GPU_SHADERFORMAT_SPIRV;
        vs_ci.stage = SDL_GPU_SHADERSTAGE_VERTEX;

        SDL_GPUShaderCreateInfo fs_ci{};
        fs_ci.code_size = frag_spv.size();
        fs_ci.code = frag_spv.data();
        fs_ci.entrypoint = "main";
        fs_ci.format = SDL_GPU_SHADERFORMAT_SPIRV;
        fs_ci.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        fs_ci.num_uniform_buffers = 1u;

        SDL_GPUShader* vs = SDL_CreateGPUShader(device_, &vs_ci);
        SDL_GPUShader* fs = SDL_CreateGPUShader(device_, &fs_ci);
        if (vs == nullptr || fs == nullptr) {
            if (vs != nullptr) SDL_ReleaseGPUShader(device_, vs);
            if (fs != nullptr) SDL_ReleaseGPUShader(device_, fs);
            return false;
        }

        SDL_GPUColorTargetDescription color_desc{};
        color_desc.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

        SDL_GPUGraphicsPipelineCreateInfo pci{};
        pci.vertex_shader = vs;
        pci.fragment_shader = fs;
        pci.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pci.target_info.color_target_descriptions = &color_desc;
        pci.target_info.num_color_targets = 1u;
        pci.target_info.has_depth_stencil_target = false;

        backdrop_pipeline_ = SDL_CreateGPUGraphicsPipeline(device_, &pci);
        SDL_ReleaseGPUShader(device_, vs);
        SDL_ReleaseGPUShader(device_, fs);
        return backdrop_pipeline_ != nullptr;
    }

    bool video_ok_ = false;
    SDL_GPUDevice* device_ = nullptr;
    SDL_GPUTexture* color_target_ = nullptr;
    SDL_GPUTransferBuffer* download_buf_ = nullptr;
    SDL_GPUGraphicsPipeline* backdrop_pipeline_ = nullptr;
    bool pipeline_ready_ = false;
    bool using_gpu_readback_ = false;
    std::string driver_name_{"unknown"};
    std::string backend_name_{"SdlGpuBackend (SDL3_GPU)"};
    std::unique_ptr<IRenderBackend> fallback_;
    std::vector<uint8_t> rgb8_{};
    uint32_t width_ = 0u;
    uint32_t height_ = 0u;
    RenderStats last_stats_{};
};

} // namespace

bool is_sdl_gpu_backend_available() noexcept {
    if (!ensure_sdl_video_init()) {
        return false;
    }
    SDL_GPUDevice* device = SDL_CreateGPUDevice(preferred_shader_formats(), false, nullptr);
    if (device == nullptr) {
        return false;
    }
    SDL_DestroyGPUDevice(device);
    return true;
}

std::unique_ptr<IRenderBackend> create_sdl_gpu_backend(uint32_t width, uint32_t height) {
    auto backend = std::make_unique<SdlGpuBackend>(width, height);
    if (!backend->valid()) {
        return create_software_ref_backend(width, height);
    }
    return backend;
}

#else

bool is_sdl_gpu_backend_available() noexcept {
    return false;
}

std::unique_ptr<IRenderBackend> create_sdl_gpu_backend(uint32_t width, uint32_t height) {
    return create_software_ref_backend(width, height);
}

#endif

} // namespace umbra::rhi
