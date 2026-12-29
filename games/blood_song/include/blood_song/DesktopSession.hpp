#pragma once

#include "blood_song/AudioEngine.hpp"
#include "blood_song/GameWorld.hpp"
#include "umbra/game/GameSystems.hpp"
#include "umbra/input/SemanticInput.hpp"
#include "umbra/platform/Window.hpp"

#include <cstdint>
#include <string>

namespace blood_song {

[[nodiscard]] FrameInput map_window_input_to_frame_input(
    const umbra::platform::WindowInputState& win_in) noexcept;

[[nodiscard]] umbra::input::SemanticInputState map_window_input_to_semantic(
    const umbra::platform::WindowInputState& win_in) noexcept;

class DesktopSession {
public:
    explicit DesktopSession(GameWorld& world, std::string save_path = "blood_song.usave");

    [[nodiscard]] bool load_save();
    [[nodiscard]] bool save_now() const;
    [[nodiscard]] bool load_settings();
    [[nodiscard]] bool save_settings() const;

    void handle_window_input(
        const umbra::platform::WindowInputState& win_in,
        BloodSongAudio* audio = nullptr);

    void set_save_path(std::string path) { save_path_ = std::move(path); }
    [[nodiscard]] const std::string& save_path() const noexcept { return save_path_; }
    [[nodiscard]] std::string settings_path() const { return save_path_.empty() ? std::string{} : (save_path_ + ".cfg"); }

    // Audio UX controls (persisted in sidecar .cfg so SaveData v2 stays untouched)
    void set_master_volume(float vol) noexcept;
    void set_music_volume(float vol) noexcept;
    void set_sfx_volume(float vol) noexcept;
    void set_reverb_preset(umbra::audio::ReverbPreset preset) noexcept { reverb_preset_ = preset; }
    void apply_audio_settings(BloodSongAudio* audio) const noexcept;
    [[nodiscard]] float master_volume() const noexcept { return master_volume_; }
    [[nodiscard]] float music_volume() const noexcept { return music_volume_; }
    [[nodiscard]] float sfx_volume() const noexcept { return sfx_volume_; }
    [[nodiscard]] umbra::audio::ReverbPreset reverb_preset() const noexcept { return reverb_preset_; }

    // Control rebinding UX (conflict-swap via InputBindings, persisted in sidecar .cfg)
    [[nodiscard]] umbra::input::InputBindings& bindings() noexcept { return bindings_; }
    [[nodiscard]] const umbra::input::InputBindings& bindings() const noexcept { return bindings_; }
    bool rebind_keyboard_swap(umbra::input::SemanticAction action, std::uint32_t new_key_code) noexcept {
        return bindings_.rebind_keyboard_swap(action, new_key_code);
    }
    bool rebind_gamepad_swap(umbra::input::SemanticAction action, std::uint32_t new_pad_code) noexcept {
        return bindings_.rebind_gamepad_swap(action, new_pad_code);
    }
    void reset_bindings_to_defaults() noexcept { bindings_.reset_to_defaults(); }

    [[nodiscard]] bool quit_requested() const noexcept { return quit_requested_; }
    [[nodiscard]] bool auto_paused_by_focus() const noexcept { return auto_paused_by_focus_; }
    [[nodiscard]] std::uint32_t cleared_stages_mask() const noexcept { return cleared_stages_mask_; }
    [[nodiscard]] float checkpoint_x() const noexcept { return checkpoint_x_; }
    [[nodiscard]] float checkpoint_y() const noexcept { return checkpoint_y_; }
    [[nodiscard]] const std::string& locale() const noexcept { return locale_; }

private:
    void reset_defaults() noexcept;

    GameWorld& world_;
    std::string save_path_;
    std::string locale_ = "pt-BR";
    std::uint32_t cleared_stages_mask_ = 0u;
    std::uint32_t last_room_index_ = 1u;
    float checkpoint_x_ = 2.6f;
    float checkpoint_y_ = 0.0f;
    float master_volume_ = 1.0f;
    float music_volume_ = 0.72f;
    float sfx_volume_ = 1.0f;
    umbra::audio::ReverbPreset reverb_preset_ = umbra::audio::ReverbPreset::Forest;
    umbra::input::InputBindings bindings_ = umbra::input::InputBindings::defaults();
    bool auto_paused_by_focus_ = false;
    bool quit_requested_ = false;
    bool victory_saved_for_stage_ = false;
};

} // namespace blood_song
