#pragma once

#include "umbra/audio/Audio2D.hpp"
#include "umbra/audio/AudioDevice.hpp"
#include "umbra/audio/AudioMixerGraph.hpp"
#include "umbra/audio/BgmStreamer.hpp"

#include <cstdint>

namespace blood_song {

enum class BloodSongTrack : std::uint8_t {
    Forest = 0u,
    Cathedral = 1u,
    Boss = 2u
};

struct AudioEvents {
    bool slash = false;
    bool heavy_hit = false;
    bool dodge = false;
    bool perfect_dodge = false;
    bool boss_slam = false;
    bool hurt = false;
    bool potion = false;
    bool room_clear = false;
    bool level_up = false;
    bool footstep = false;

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
    void set_master_volume(float vol) noexcept;
    void set_music_volume(float vol) noexcept;
    void set_sfx_volume(float vol) noexcept;
    void switch_track(BloodSongTrack track, float crossfade_sec = 0.8f);
    void dispatch(const AudioEvents& ev, float player_x, float camera_x);
    void pump_deterministic(std::uint32_t frames = 512u);

    [[nodiscard]] bool ready() const noexcept { return initialized_; }
    [[nodiscard]] bool is_paused() const noexcept { return paused_; }
    [[nodiscard]] float master_volume() const noexcept { return master_volume_; }
    [[nodiscard]] float music_volume() const noexcept { return music_volume_; }
    [[nodiscard]] float sfx_volume() const noexcept { return sfx_volume_; }
    [[nodiscard]] umbra::audio::ReverbPreset reverb_preset() const noexcept { return mixer_graph_.reverb_preset(); }
    [[nodiscard]] BloodSongTrack active_track() const noexcept { return active_track_; }
    [[nodiscard]] std::uint32_t sfx_played_count() const noexcept { return sfx_played_; }
    [[nodiscard]] umbra::audio::AudioMixerGraph& mixer_graph() noexcept { return mixer_graph_; }
    [[nodiscard]] const umbra::audio::AudioMixerGraph& mixer_graph() const noexcept { return mixer_graph_; }

private:
    bool initialized_ = false;
    bool paused_ = false;
    float master_volume_ = 1.0f;
    float music_volume_ = 0.72f;
    float sfx_volume_ = 1.0f;
    BloodSongTrack active_track_ = BloodSongTrack::Forest;
    std::uint32_t sfx_played_ = 0u;
    umbra::audio::PositionalMixer2D mixer_{};
    umbra::audio::AudioMixerGraph mixer_graph_{};
    umbra::audio::BgmStreamer bgm_{48000u};
    umbra::audio::AudioDevice* device_ = nullptr;
};

} // namespace blood_song
