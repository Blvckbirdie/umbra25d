#pragma once

#include "umbra/physics/Physics2D.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::platform {

struct WindowDesc {
    std::uint32_t width = 1280u;
    std::uint32_t height = 720u;
    std::string title = "Umbra25D Engine";
    bool vsync = true;
    bool resizable = true;
};

struct WindowInputState {
    physics::CharacterInput character{};
    bool quit_requested = false;       // Esc
    bool respawn_pressed = false;      // R
    bool toggle_pause_pressed = false; // P
    bool toggle_debug_pressed = false; // F1
    float mouse_x = 0.0f;
    float mouse_y = 0.0f;
    bool mouse_left_held = false;
    bool mouse_left_pressed = false;
    bool save_pressed = false;         // Ctrl+S or F5
};

class IWindow {
public:
    virtual ~IWindow() = default;

    [[nodiscard]] virtual std::string_view backend_name() const noexcept = 0;
    [[nodiscard]] virtual bool is_headless() const noexcept = 0;

    virtual void poll_events() = 0;
    [[nodiscard]] virtual bool should_close() const noexcept = 0;
    virtual void request_close() noexcept = 0;

    [[nodiscard]] virtual std::uint32_t framebuffer_width() const noexcept = 0;
    [[nodiscard]] virtual std::uint32_t framebuffer_height() const noexcept = 0;
    [[nodiscard]] virtual bool consume_resized() noexcept = 0;

    [[nodiscard]] virtual WindowInputState sample_input() noexcept = 0;
    virtual void set_title(std::string_view title) = 0;

    [[nodiscard]] virtual void* native_handle() const noexcept = 0;
    [[nodiscard]] virtual std::vector<const char*> required_vulkan_extensions() const = 0;
    [[nodiscard]] virtual bool create_vulkan_surface(void* vk_instance, void* out_vk_surface) const = 0;

    virtual void inject_headless_input(const WindowInputState&) noexcept {}
};

class HeadlessWindow final : public IWindow {
public:
    explicit HeadlessWindow(const WindowDesc& desc = {});
    ~HeadlessWindow() override = default;

    [[nodiscard]] std::string_view backend_name() const noexcept override { return "Headless"; }
    [[nodiscard]] bool is_headless() const noexcept override { return true; }

    void poll_events() override {}
    [[nodiscard]] bool should_close() const noexcept override { return close_requested_; }
    void request_close() noexcept override { close_requested_ = true; }

    [[nodiscard]] std::uint32_t framebuffer_width() const noexcept override { return width_; }
    [[nodiscard]] std::uint32_t framebuffer_height() const noexcept override { return height_; }
    [[nodiscard]] bool consume_resized() noexcept override;

    [[nodiscard]] WindowInputState sample_input() noexcept override;
    void set_title(std::string_view title) override;

    [[nodiscard]] void* native_handle() const noexcept override { return nullptr; }
    [[nodiscard]] std::vector<const char*> required_vulkan_extensions() const override { return {}; }
    [[nodiscard]] bool create_vulkan_surface(void* vk_instance, void* out_vk_surface) const override;

    void inject_headless_input(const WindowInputState& state) noexcept override;
    void simulate_resize(std::uint32_t width, std::uint32_t height) noexcept;

    [[nodiscard]] std::string_view title() const noexcept { return title_; }

private:
    std::uint32_t width_ = 1280u;
    std::uint32_t height_ = 720u;
    std::string title_;
    bool close_requested_ = false;
    bool resized_ = false;
    bool prev_jump_held_ = false;
    bool prev_mouse_left_held_ = false;
    WindowInputState injected_input_{};
};

[[nodiscard]] bool is_glfw_compiled() noexcept;
[[nodiscard]] bool has_desktop_display() noexcept;
[[nodiscard]] std::unique_ptr<IWindow> create_window(
    const WindowDesc& desc = {},
    bool force_headless = false);

} // namespace umbra::platform
