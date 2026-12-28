#pragma once

#include "umbra/audio/Audio2D.hpp"
#include "umbra/audio/AudioDevice.hpp"
#include "umbra/audio/AudioMixerGraph.hpp"
#include "umbra/audio/BgmStreamer.hpp"

#include <cstdint>

namespace blood_song {

struct AudioEvents {
    bool slash = false;
    bool heavy_hit = false;
    bool dodge = false;
    bool perfect_dodge = false;
    bool boss_slam = false;
    bool hurt = false;
    bool potion = false;
    bool room_clear = false;

    void clear() noexcept { *this = AudioEvents{}; }
};

class BloodSongAudio {
public:
    BloodSongAudio() = default;
    ~BloodSongAudio();

    BloodSongAudio(const BloodSongAudio&) = delete;
    BloodSongAudio& operator=(const BloodSongAudio&) = delete;

    [[nodiscard]] bool init(bool prefer_null_device = true);
    [[nodiscard]] bool start();
    void stop() noexcept;
    void set_paused(bool paused) noexcept;
    void set_reverb_preset(umbra::audio::ReverbPreset preset) noexcept;
    void dispatch(const AudioEvents& ev, float player_x, float camera_x);
    void pump_deterministic(std::uint32_t frames = 512u);

    [[nodiscard]] bool ready() const noexcept { return initialized_; }
    [[nodiscard]] bool is_paused() const noexcept { return paused_; }
    [[nodiscard]] std::uint32_t sfx_played_count() const noexcept { return sfx_played_; }
    [[nodiscard]] umbra::audio::AudioMixerGraph& mixer_graph() noexcept { return mixer_graph_; }
    [[nodiscard]] const umbra::audio::AudioMixerGraph& mixer_graph() const noexcept { return mixer_graph_; }

private:
    bool initialized_ = false;
    bool paused_ = false;
    std::uint32_t sfx_played_ = 0u;
    umbra::audio::PositionalMixer2D mixer_{};
    umbra::audio::AudioMixerGraph mixer_graph_{};
    umbra::audio::BgmStreamer bgm_{48000u};
    umbra::audio::AudioDevice* device_ = nullptr;
};

} // namespace blood_song
