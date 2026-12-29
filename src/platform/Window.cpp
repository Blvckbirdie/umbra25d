#include "umbra/platform/Window.hpp"

#include "umbra/math/Math.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <mutex>

#if defined(UMBRA_HAS_GLFW) && UMBRA_HAS_GLFW
#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
#define GLFW_INCLUDE_VULKAN
#endif
#include <GLFW/glfw3.h>
#endif

namespace umbra::platform {

namespace {

[[nodiscard]] bool has_non_empty_env(const char* name) noexcept {
    if (name == nullptr) {
        return false;
    }
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t len = 0u;
    const errno_t err = ::_dupenv_s(&value, &len, name);
    const bool non_empty = (err == 0 && value != nullptr && value[0] != '\0');
    std::free(value);
    return non_empty;
#else
    const char* value = std::getenv(name);
    return value != nullptr && value[0] != '\0';
#endif
}

} // namespace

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

    const bool curr_mouse_left = out.mouse_left_held;
    out.mouse_left_pressed = out.mouse_left_pressed || (curr_mouse_left && !prev_mouse_left_held_);
    prev_mouse_left_held_ = curr_mouse_left;

    const bool curr_move_up = out.move_up_held;
    out.move_up_pressed = out.move_up_pressed || (curr_move_up && !prev_move_up_held_);
    prev_move_up_held_ = curr_move_up;

    const bool curr_move_down = out.move_down_held;
    out.move_down_pressed = out.move_down_pressed || (curr_move_down && !prev_move_down_held_);
    prev_move_down_held_ = curr_move_down;

    // Consume one-shot pulse edges so subsequent samples without re-injection do not duplicate events.
    injected_input_.character.jump_pressed = false;
    injected_input_.character.jump_released = false;
    injected_input_.character.attack_pressed = false;
    injected_input_.character.backdash_pressed = false;
    injected_input_.quit_requested = false;
    injected_input_.respawn_pressed = false;
    injected_input_.toggle_pause_pressed = false;
    injected_input_.toggle_debug_pressed = false;
    injected_input_.mouse_left_pressed = false;
    injected_input_.save_pressed = false;
    injected_input_.move_up_pressed = false;
    injected_input_.move_down_pressed = false;
    injected_input_.slot1_pressed = false;
    injected_input_.slot2_pressed = false;
    injected_input_.slot3_pressed = false;
    injected_input_.slot4_pressed = false;
    injected_input_.potion_pressed = false;
    injected_input_.confirm_pressed = false;
    injected_input_.cancel_pressed = false;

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

    [[nodiscard]] bool is_focused() const noexcept override {
        if (window_ == nullptr) {
            return true;
        }
        return focused_ && (glfwGetWindowAttrib(window_, GLFW_FOCUSED) == GLFW_TRUE);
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

        double cursor_x = 0.0;
        double cursor_y = 0.0;
        glfwGetCursorPos(window_, &cursor_x, &cursor_y);
        out.mouse_x = static_cast<float>(cursor_x);
        out.mouse_y = static_cast<float>(cursor_y);

        const bool mouse_left_held = (glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS);
        const bool ctrl_held = key_down(GLFW_KEY_LEFT_CONTROL) || key_down(GLFW_KEY_RIGHT_CONTROL);
        const bool save_held = (ctrl_held && key_down(GLFW_KEY_S)) || key_down(GLFW_KEY_F5);

        bool jump_held = key_down(GLFW_KEY_W) || key_down(GLFW_KEY_UP) || key_down(GLFW_KEY_SPACE);
        bool down_held = (!ctrl_held && key_down(GLFW_KEY_S)) || key_down(GLFW_KEY_DOWN);
        bool attack_held = key_down(GLFW_KEY_J) || key_down(GLFW_KEY_ENTER) || mouse_left_held;
        bool backdash_held = key_down(GLFW_KEY_LEFT_SHIFT) || key_down(GLFW_KEY_RIGHT_SHIFT) ||
                             key_down(GLFW_KEY_K);
        bool quit_held = key_down(GLFW_KEY_ESCAPE);
        const bool respawn_held = key_down(GLFW_KEY_R);
        bool pause_held = key_down(GLFW_KEY_P);
        const bool debug_held = key_down(GLFW_KEY_F1);

        bool move_up_held = key_down(GLFW_KEY_W) || key_down(GLFW_KEY_UP);
        bool move_down_held = down_held;
        bool slot1_held = key_down(GLFW_KEY_1) || key_down(GLFW_KEY_U);
        bool slot2_held = key_down(GLFW_KEY_2) || key_down(GLFW_KEY_I);
        bool slot3_held = key_down(GLFW_KEY_3) || key_down(GLFW_KEY_O);
        bool slot4_held = key_down(GLFW_KEY_4) || key_down(GLFW_KEY_L);
        bool potion_held = key_down(GLFW_KEY_Q) || key_down(GLFW_KEY_E);
        bool confirm_held = key_down(GLFW_KEY_ENTER);
        bool cancel_held = key_down(GLFW_KEY_ESCAPE) || key_down(GLFW_KEY_BACKSPACE);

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
                          (gp.buttons[GLFW_GAMEPAD_BUTTON_X] == GLFW_PRESS);
            backdash_held = backdash_held ||
                            (gp.buttons[GLFW_GAMEPAD_BUTTON_B] == GLFW_PRESS);
            quit_held = quit_held || (gp.buttons[GLFW_GAMEPAD_BUTTON_BACK] == GLFW_PRESS);
            pause_held = pause_held || (gp.buttons[GLFW_GAMEPAD_BUTTON_START] == GLFW_PRESS);

            move_up_held = move_up_held ||
                           (gp.buttons[GLFW_GAMEPAD_BUTTON_DPAD_UP] == GLFW_PRESS) ||
                           (gp.axes[GLFW_GAMEPAD_AXIS_LEFT_Y] < -0.55f);
            move_down_held = down_held;
            slot1_held = slot1_held || (gp.buttons[GLFW_GAMEPAD_BUTTON_LEFT_BUMPER] == GLFW_PRESS);
            slot2_held = slot2_held || (gp.buttons[GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER] == GLFW_PRESS);
            slot3_held = slot3_held || (gp.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] > 0.5f);
            slot4_held = slot4_held || (gp.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] > 0.5f);
            potion_held = potion_held || (gp.buttons[GLFW_GAMEPAD_BUTTON_Y] == GLFW_PRESS);
            confirm_held = confirm_held || (gp.buttons[GLFW_GAMEPAD_BUTTON_A] == GLFW_PRESS);
            cancel_held = cancel_held || (gp.buttons[GLFW_GAMEPAD_BUTTON_B] == GLFW_PRESS);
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
        out.mouse_left_held = mouse_left_held;
        out.mouse_left_pressed = mouse_left_held && !prev_.mouse_left;
        out.save_pressed = save_held && !prev_.save;

        out.move_up_held = move_up_held;
        out.move_up_pressed = move_up_held && !prev_.move_up;
        out.move_down_held = move_down_held;
        out.move_down_pressed = move_down_held && !prev_.move_down;
        out.slot1_pressed = slot1_held && !prev_.slot1;
        out.slot2_pressed = slot2_held && !prev_.slot2;
        out.slot3_pressed = slot3_held && !prev_.slot3;
        out.slot4_pressed = slot4_held && !prev_.slot4;
        out.potion_pressed = potion_held && !prev_.potion;
        out.confirm_pressed = confirm_held && !prev_.confirm;
        out.cancel_pressed = cancel_held && !prev_.cancel;
        out.focused = is_focused();

        prev_.jump = jump_held;
        prev_.attack = attack_held;
        prev_.backdash = backdash_held;
        prev_.quit = quit_held;
        prev_.respawn = respawn_held;
        prev_.pause = pause_held;
        prev_.debug = debug_held;
        prev_.mouse_left = mouse_left_held;
        prev_.save = save_held;
        prev_.move_up = move_up_held;
        prev_.move_down = move_down_held;
        prev_.slot1 = slot1_held;
        prev_.slot2 = slot2_held;
        prev_.slot3 = slot3_held;
        prev_.slot4 = slot4_held;
        prev_.potion = potion_held;
        prev_.confirm = confirm_held;
        prev_.cancel = cancel_held;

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
        bool mouse_left = false;
        bool save = false;
        bool move_up = false;
        bool move_down = false;
        bool slot1 = false;
        bool slot2 = false;
        bool slot3 = false;
        bool slot4 = false;
        bool potion = false;
        bool confirm = false;
        bool cancel = false;
    };

    explicit GlfwWindow(GLFWwindow* handle) noexcept
        : window_(handle) {
        int w = 0;
        int h = 0;
        glfwGetFramebufferSize(window_, &w, &h);
        fb_width_ = w > 0 ? static_cast<std::uint32_t>(w) : 0u;
        fb_height_ = h > 0 ? static_cast<std::uint32_t>(h) : 0u;
        focused_ = (glfwGetWindowAttrib(window_, GLFW_FOCUSED) == GLFW_TRUE);

        glfwSetWindowUserPointer(window_, this);
        glfwSetFramebufferSizeCallback(window_, &GlfwWindow::framebuffer_size_callback);
        glfwSetWindowFocusCallback(window_, &GlfwWindow::window_focus_callback);
    }

    static void framebuffer_size_callback(GLFWwindow* handle, int width, int height) noexcept {
        auto* self = static_cast<GlfwWindow*>(glfwGetWindowUserPointer(handle));
        if (self != nullptr) {
            self->fb_width_ = width > 0 ? static_cast<std::uint32_t>(width) : 0u;
            self->fb_height_ = height > 0 ? static_cast<std::uint32_t>(height) : 0u;
            self->resized_ = true;
        }
    }

    static void window_focus_callback(GLFWwindow* handle, int focused) noexcept {
        auto* self = static_cast<GlfwWindow*>(glfwGetWindowUserPointer(handle));
        if (self != nullptr) {
            self->focused_ = (focused == GLFW_TRUE);
        }
    }

    GLFWwindow* window_ = nullptr;
    std::uint32_t fb_width_ = 0u;
    std::uint32_t fb_height_ = 0u;
    bool close_requested_ = false;
    bool resized_ = false;
    bool focused_ = true;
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
    if (has_non_empty_env("UMBRA_HEADLESS")) {
        return false;
    }
#if defined(_WIN32)
    return !has_non_empty_env("CI");
#elif defined(__linux__) || defined(__unix__)
    return has_non_empty_env("DISPLAY") || has_non_empty_env("WAYLAND_DISPLAY");
#elif defined(__APPLE__)
    return !has_non_empty_env("CI");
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
