#pragma once

#include "descent/HunterCombat.hpp"
#include "umbra/assets/GltfLoader.hpp"
#include "umbra/rhi/Rhi.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::descent {

class DarkCartoonRenderer {
public:
    DarkCartoonRenderer() = default;
    ~DarkCartoonRenderer() = default;

    [[nodiscard]] bool initialize(std::string_view preferred_backend = "vulkan");

    void render_session_to_rgb8(const DescentPhaseSession& session,
                                std::uint32_t width,
                                std::uint32_t height,
                                std::vector<std::uint8_t>& out_rgb8);

    [[nodiscard]] bool save_ppm(const std::string& path,
                                std::uint32_t width,
                                std::uint32_t height,
                                const std::vector<std::uint8_t>& rgb8) const;

    [[nodiscard]] std::string_view active_backend_name() const noexcept;
    [[nodiscard]] const assets::GltfModel& hunter_model() const noexcept { return hunter_model_; }

private:
    void apply_dark_cartoon_ink_and_hud(const DescentPhaseSession& session,
                                        std::uint32_t width,
                                        std::uint32_t height,
                                        std::vector<std::uint8_t>& rgb8) const;

    std::unique_ptr<rhi::IRenderBackend> backend_{};
    assets::GltfModel hunter_model_{};
    bool initialized_ = false;
};

} // namespace umbra::descent
