#include "umbra/rhi/Rhi.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#if defined(UMBRA_HAS_SDL_GPU) && UMBRA_HAS_SDL_GPU
#include <SDL3/SDL_gpu.h>
#endif

namespace umbra::rhi {

#if defined(UMBRA_HAS_SDL_GPU) && UMBRA_HAS_SDL_GPU
namespace {

class SdlGpuBackend final : public IRenderBackend {
public:
    SdlGpuBackend(uint32_t width, uint32_t height)
        : device_(SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr)),
          fallback_(create_software_ref_backend(width, height)) {}

    ~SdlGpuBackend() override {
        if (device_ != nullptr) {
            SDL_DestroyGPUDevice(device_);
            device_ = nullptr;
        }
    }

    SdlGpuBackend(const SdlGpuBackend&) = delete;
    SdlGpuBackend& operator=(const SdlGpuBackend&) = delete;

    [[nodiscard]] bool valid() const noexcept { return device_ != nullptr; }

    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "SdlGpuBackend (SDL3_GPU + SoftwareRef Headless Readback)";
    }

    void render_frame(const RenderScene25D& scene) override {
        fallback_->render_frame(scene);
    }

    [[nodiscard]] bool save_ppm(const std::string& path) const override {
        return fallback_->save_ppm(path);
    }

    [[nodiscard]] uint32_t width() const noexcept override { return fallback_->width(); }
    [[nodiscard]] uint32_t height() const noexcept override { return fallback_->height(); }
    [[nodiscard]] RenderStats stats() const noexcept override { return fallback_->stats(); }

    [[nodiscard]] std::span<const uint8_t> framebuffer_rgb8() const noexcept override {
        return fallback_->framebuffer_rgb8();
    }

private:
    SDL_GPUDevice* device_ = nullptr;
    std::unique_ptr<IRenderBackend> fallback_;
};

} // namespace

bool is_sdl_gpu_backend_available() noexcept {
    SDL_GPUDevice* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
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
