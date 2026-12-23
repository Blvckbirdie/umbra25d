#include "umbra/platform/Window.hpp"

#include "umbra/math/Math.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <mutex>

#if defined(UMBRA_HAS_GLFW) && UMBRA_HAS_GLFW
#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
#define GLFW_INCLUDE_VULKAN
#endif
#include <GLFW/glfw3.h>
#endif

namespace umbra::platform {

HeadlessWindow::HeadlessWindow(const WindowDesc& desc)
    : width_(desc.width > 0u ? desc.width : 1u),
      height_(desc.height > 0u ? desc.height : 1u),
      title_(desc.title) {}

bool HeadlessWindow::consume_resized() noexcept {
    const bool was_resized = resized_;
    resized_ = false;
    return was_resized;
}

WindowInputState HeadlessWindow::sample_input() noexcept {
    WindowInputState out = injected_input_;
    out.character.move_x = umbra::math::clamp(out.character.move_x, -1.0f, 1.0f);

    const bool curr_jump = out.character.jump_held;
    out.character.jump_pressed = out.character.jump_pressed || (curr_jump && !prev_jump_held_);
    out.character.jump_released = out.character.jump_released || (!curr_jump && prev_jump_held_);
    prev_jump_held_ = curr_jump;

    // Consume one-shot pulse edges so subsequent samples without re-injection do not duplicate events.
    injected_input_.character.jump_pressed = false;
    injected_input_.character.jump_released = false;
    injected_input_.character.attack_pressed = false;
    injected_input_.character.backdash_pressed = false;
    injected_input_.quit_requested = false;
    injected_input_.respawn_pressed = false;
    injected_input_.toggle_pause_pressed = false;
    injected_input_.toggle_debug_pressed = false;

    return out;
}

void HeadlessWindow::set_title(std::string_view title) {
    title_.assign(title.begin(), title.end());
}

bool HeadlessWindow::create_vulkan_surface(void* /*vk_instance*/, void* /*out_vk_surface*/) const {
    return false;
}

void HeadlessWindow::inject_headless_input(const WindowInputState& state) noexcept {
    injected_input_ = state;
}

void HeadlessWindow::simulate_resize(std::uint32_t width, std::uint32_t height) noexcept {
    if (width != width_ || height != height_) {
        width_ = width;
        height_ = height;
        resized_ = true;
    }
}

#if defined(UMBRA_HAS_GLFW) && UMBRA_HAS_GLFW

namespace {

std::mutex g_glfw_init_mutex;
std::int32_t g_glfw_ref_count = 0;

[[nodiscard]] bool acquire_glfw() noexcept {
    std::lock_guard<std::mutex> lock(g_glfw_init_mutex);
    if (g_glfw_ref_count == 0) {
        if (glfwInit() != GLFW_TRUE) {
            return false;
        }
    }
    ++g_glfw_ref_count;
    return true;
}

void release_glfw() noexcept {
    std::lock_guard<std::mutex> lock(g_glfw_init_mutex);
    if (g_glfw_ref_count > 0) {
        --g_glfw_ref_count;
        if (g_glfw_ref_count == 0) {
            glfwTerminate();
        }
    }
}

class GlfwWindow final : public IWindow {
public:
    [[nodiscard]] static std::unique_ptr<GlfwWindow> create(const WindowDesc& desc) {
        if (!acquire_glfw()) {
            return nullptr;
        }

        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        glfwWindowHint(GLFW_RESIZABLE, desc.resizable ? GLFW_TRUE : GLFW_FALSE);

        const int req_w = static_cast<int>(std::max<std::uint32_t>(desc.width, 1u));
        const int req_h = static_cast<int>(std::max<std::uint32_t>(desc.height, 1u));

        GLFWwindow* handle = glfwCreateWindow(req_w, req_h, desc.title.c_str(), nullptr, nullptr);
        if (handle == nullptr) {
            release_glfw();
            return nullptr;
        }

        return std::unique_ptr<GlfwWindow>(new GlfwWindow(handle));
    }

    ~GlfwWindow() override {
        if (window_ != nullptr) {
            glfwSetWindowUserPointer(window_, nullptr);
            glfwDestroyWindow(window_);
            window_ = nullptr;
            release_glfw();
        }
    }

    GlfwWindow(const GlfwWindow&) = delete;
    GlfwWindow& operator=(const GlfwWindow&) = delete;
    GlfwWindow(GlfwWindow&&) = delete;
    GlfwWindow& operator=(GlfwWindow&&) = delete;

    [[nodiscard]] std::string_view backend_name() const noexcept override { return "GLFW3"; }
    [[nodiscard]] bool is_headless() const noexcept override { return false; }

    void poll_events() override {
        glfwPollEvents();
    }

    [[nodiscard]] bool should_close() const noexcept override {
        return close_requested_ || (window_ != nullptr && glfwWindowShouldClose(window_) != GLFW_FALSE);
    }

    void request_close() noexcept override {
        close_requested_ = true;
        if (window_ != nullptr) {
            glfwSetWindowShouldClose(window_, GLFW_TRUE);
        }
    }

    [[nodiscard]] std::uint32_t framebuffer_width() const noexcept override { return fb_width_; }
    [[nodiscard]] std::uint32_t framebuffer_height() const noexcept override { return fb_height_; }

    [[nodiscard]] bool consume_resized() noexcept override {
        const bool was_resized = resized_;
        resized_ = false;
        return was_resized;
    }

    [[nodiscard]] WindowInputState sample_input() noexcept override {
        WindowInputState out{};
        if (window_ == nullptr) {
            return out;
        }

        auto key_down = [this](int key) noexcept {
            return glfwGetKey(window_, key) == GLFW_PRESS;
        };

        const bool kb_left = key_down(GLFW_KEY_A) || key_down(GLFW_KEY_LEFT);
        const bool kb_right = key_down(GLFW_KEY_D) || key_down(GLFW_KEY_RIGHT);
        float move_x = (kb_right ? 1.0f : 0.0f) - (kb_left ? 1.0f : 0.0f);

        bool jump_held = key_down(GLFW_KEY_W) || key_down(GLFW_KEY_UP) || key_down(GLFW_KEY_SPACE);
        bool down_held = key_down(GLFW_KEY_S) || key_down(GLFW_KEY_DOWN);
        bool attack_held = key_down(GLFW_KEY_J) || key_down(GLFW_KEY_ENTER) ||
                           (glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS);
        bool backdash_held = key_down(GLFW_KEY_LEFT_SHIFT) || key_down(GLFW_KEY_RIGHT_SHIFT) ||
                             key_down(GLFW_KEY_K);
        bool quit_held = key_down(GLFW_KEY_ESCAPE);
        const bool respawn_held = key_down(GLFW_KEY_R);
        bool pause_held = key_down(GLFW_KEY_P);
        const bool debug_held = key_down(GLFW_KEY_F1);

        GLFWgamepadstate gp{};
        if (glfwJoystickIsGamepad(GLFW_JOYSTICK_1) == GLFW_TRUE &&
            glfwGetGamepadState(GLFW_JOYSTICK_1, &gp) == GLFW_TRUE) {
            constexpr float kAxisDeadzone = 0.20f;
            float gp_x = gp.axes[GLFW_GAMEPAD_AXIS_LEFT_X];
            if (std::abs(gp_x) < kAxisDeadzone) {
                gp_x = 0.0f;
            }
            if (gp.buttons[GLFW_GAMEPAD_BUTTON_DPAD_RIGHT] == GLFW_PRESS) {
                gp_x = 1.0f;
            } else if (gp.buttons[GLFW_GAMEPAD_BUTTON_DPAD_LEFT] == GLFW_PRESS) {
                gp_x = -1.0f;
            }
            move_x = umbra::math::clamp(move_x + gp_x, -1.0f, 1.0f);

            jump_held = jump_held || (gp.buttons[GLFW_GAMEPAD_BUTTON_A] == GLFW_PRESS);
            down_held = down_held ||
                        (gp.buttons[GLFW_GAMEPAD_BUTTON_DPAD_DOWN] == GLFW_PRESS) ||
                        (gp.axes[GLFW_GAMEPAD_AXIS_LEFT_Y] > 0.55f);
            attack_held = attack_held ||
                          (gp.buttons[GLFW_GAMEPAD_BUTTON_X] == GLFW_PRESS) ||
                          (gp.buttons[GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER] == GLFW_PRESS);
            backdash_held = backdash_held ||
                            (gp.buttons[GLFW_GAMEPAD_BUTTON_B] == GLFW_PRESS) ||
                            (gp.buttons[GLFW_GAMEPAD_BUTTON_LEFT_BUMPER] == GLFW_PRESS);
            quit_held = quit_held || (gp.buttons[GLFW_GAMEPAD_BUTTON_BACK] == GLFW_PRESS);
            pause_held = pause_held || (gp.buttons[GLFW_GAMEPAD_BUTTON_START] == GLFW_PRESS);
        }

        out.character.move_x = umbra::math::clamp(move_x, -1.0f, 1.0f);
        out.character.jump_held = jump_held;
        out.character.jump_pressed = jump_held && !prev_.jump;
        out.character.jump_released = !jump_held && prev_.jump;
        out.character.down_held = down_held;
        out.character.attack_pressed = attack_held && !prev_.attack;
        out.character.backdash_pressed = backdash_held && !prev_.backdash;

        out.quit_requested = quit_held && !prev_.quit;
        out.respawn_pressed = respawn_held && !prev_.respawn;
        out.toggle_pause_pressed = pause_held && !prev_.pause;
        out.toggle_debug_pressed = debug_held && !prev_.debug;

        prev_.jump = jump_held;
        prev_.attack = attack_held;
        prev_.backdash = backdash_held;
        prev_.quit = quit_held;
        prev_.respawn = respawn_held;
        prev_.pause = pause_held;
        prev_.debug = debug_held;

        return out;
    }

    void set_title(std::string_view title) override {
        if (window_ != nullptr) {
            const std::string owned(title);
            glfwSetWindowTitle(window_, owned.c_str());
        }
    }

    [[nodiscard]] void* native_handle() const noexcept override {
        return static_cast<void*>(window_);
    }

    [[nodiscard]] std::vector<const char*> required_vulkan_extensions() const override {
        std::uint32_t ext_count = 0u;
        const char** exts = glfwGetRequiredInstanceExtensions(&ext_count);
        if (exts == nullptr || ext_count == 0u) {
            return {};
        }
        return std::vector<const char*>(exts, exts + ext_count);
    }

    [[nodiscard]] bool create_vulkan_surface(void* vk_instance, void* out_vk_surface) const override {
#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
        if (window_ == nullptr || vk_instance == nullptr || out_vk_surface == nullptr) {
            return false;
        }
        auto instance = static_cast<VkInstance>(vk_instance);
        auto* surface_out = static_cast<VkSurfaceKHR*>(out_vk_surface);
        return glfwCreateWindowSurface(instance, window_, nullptr, surface_out) == VK_SUCCESS;
#else
        (void)vk_instance;
        (void)out_vk_surface;
        return false;
#endif
    }

private:
    struct PrevButtonState {
        bool jump = false;
        bool attack = false;
        bool backdash = false;
        bool quit = false;
        bool respawn = false;
        bool pause = false;
        bool debug = false;
    };

    explicit GlfwWindow(GLFWwindow* handle) noexcept
        : window_(handle) {
        int w = 0;
        int h = 0;
        glfwGetFramebufferSize(window_, &w, &h);
        fb_width_ = w > 0 ? static_cast<std::uint32_t>(w) : 0u;
        fb_height_ = h > 0 ? static_cast<std::uint32_t>(h) : 0u;

        glfwSetWindowUserPointer(window_, this);
        glfwSetFramebufferSizeCallback(window_, &GlfwWindow::framebuffer_size_callback);
    }

    static void framebuffer_size_callback(GLFWwindow* handle, int width, int height) noexcept {
        auto* self = static_cast<GlfwWindow*>(glfwGetWindowUserPointer(handle));
        if (self != nullptr) {
            self->fb_width_ = width > 0 ? static_cast<std::uint32_t>(width) : 0u;
            self->fb_height_ = height > 0 ? static_cast<std::uint32_t>(height) : 0u;
            self->resized_ = true;
        }
    }

    GLFWwindow* window_ = nullptr;
    std::uint32_t fb_width_ = 0u;
    std::uint32_t fb_height_ = 0u;
    bool close_requested_ = false;
    bool resized_ = false;
    PrevButtonState prev_{};
};

} // namespace

#endif // defined(UMBRA_HAS_GLFW) && UMBRA_HAS_GLFW

bool is_glfw_compiled() noexcept {
#if defined(UMBRA_HAS_GLFW) && UMBRA_HAS_GLFW
    return true;
#else
    return false;
#endif
}

bool has_desktop_display() noexcept {
#if defined(__linux__) || defined(__unix__)
    const char* display = std::getenv("DISPLAY");
    if (display != nullptr && display[0] != '\0') {
        return true;
    }
    const char* wayland = std::getenv("WAYLAND_DISPLAY");
    return wayland != nullptr && wayland[0] != '\0';
#elif defined(_WIN32) || defined(__APPLE__)
    return true;
#else
    return false;
#endif
}

std::unique_ptr<IWindow> create_window(const WindowDesc& desc, bool force_headless) {
#if defined(UMBRA_HAS_GLFW) && UMBRA_HAS_GLFW
    if (!force_headless && has_desktop_display()) {
        if (auto glfw_win = GlfwWindow::create(desc)) {
            return glfw_win;
        }
    }
#else
    (void)force_headless;
#endif
    return std::make_unique<HeadlessWindow>(desc);
}

} // namespace umbra::platform
