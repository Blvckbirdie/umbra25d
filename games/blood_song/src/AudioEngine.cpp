#include "blood_song/AudioEngine.hpp"

#include "umbra/audio/WavLoader.hpp"

#include <algorithm>
#include <cmath>

namespace blood_song {

namespace {
constexpr std::uint16_t kSfxSlash     = 0u;
constexpr std::uint16_t kSfxHeavy     = 1u;
constexpr std::uint16_t kSfxDodge     = 2u;
constexpr std::uint16_t kSfxChime     = 3u;
constexpr std::uint16_t kSfxSlam      = 4u;
constexpr std::uint16_t kSfxHurt      = 5u;
constexpr std::uint16_t kSfxPotion    = 6u;
constexpr std::uint16_t kSfxRoomClear = 7u;
constexpr std::uint16_t kSfxLevelUp   = 8u;
constexpr std::uint16_t kSfxFootstep  = 9u;

[[nodiscard]] float clamp_gain(float v) noexcept {
    if (!std::isfinite(v)) return 1.0f;
    return std::clamp(v, 0.0f, 1.0f);
}
} // namespace

BloodSongAudio::~BloodSongAudio() {
    if (device_ != nullptr) {
        device_->attach_mixer_graph(nullptr);
        device_->attach_bgm(nullptr);
        device_->stop();
        delete device_;
        device_ = nullptr;
    }
}

bool BloodSongAudio::init(bool prefer_null_device) {
    using namespace umbra::audio;

    const WavClip slash      = ProceduralSfxFactory::create_sword_slash(48000u);
    const WavClip heavy      = ProceduralSfxFactory::create_heavy_impact(48000u);
    const WavClip dodge      = ProceduralSfxFactory::create_backdash_whoosh(48000u);
    const WavClip chime      = ProceduralSfxFactory::create_perfect_dodge_chime(48000u);
    const WavClip slam       = ProceduralSfxFactory::create_warden_slam(48000u);
    const WavClip hurt       = ProceduralSfxFactory::create_hurt_thud(48000u);
    const WavClip potion     = ProceduralSfxFactory::create_potion_gulp(48000u);
    const WavClip room_clear = ProceduralSfxFactory::create_room_clear_fanfare(48000u);
    const WavClip level_up   = ProceduralSfxFactory::create_level_up_chord(48000u);
    const WavClip footstep   = ProceduralSfxFactory::create_footstep_stone(48000u);

    if (!mixer_.register_pcm_clip(kSfxSlash, slash.samples) ||
        !mixer_.register_pcm_clip(kSfxHeavy, heavy.samples) ||
        !mixer_.register_pcm_clip(kSfxDodge, dodge.samples) ||
        !mixer_.register_pcm_clip(kSfxChime, chime.samples) ||
        !mixer_.register_pcm_clip(kSfxSlam, slam.samples) ||
        !mixer_.register_pcm_clip(kSfxHurt, hurt.samples) ||
        !mixer_.register_pcm_clip(kSfxPotion, potion.samples) ||
        !mixer_.register_pcm_clip(kSfxRoomClear, room_clear.samples) ||
        !mixer_.register_pcm_clip(kSfxLevelUp, level_up.samples) ||
        !mixer_.register_pcm_clip(kSfxFootstep, footstep.samples)) {
        return false;
    }

    master_volume_ = 1.0f;
    music_volume_ = 0.72f;
    sfx_volume_ = 1.0f;
    mixer_graph_.set_bus_gain(AudioBusId::Master, master_volume_);
    mixer_graph_.set_bus_gain(AudioBusId::Music, music_volume_);
    mixer_graph_.set_bus_gain(AudioBusId::Sfx, sfx_volume_);
    mixer_graph_.set_bus_reverb_send(AudioBusId::Sfx, 0.25f);
    mixer_graph_.set_reverb_preset(ReverbPreset::Forest);

    bgm_.set_volume(0.45f);
    bgm_.load_procedural_forest_bgm(48000u, 0.0f);
    active_track_ = BloodSongTrack::Forest;

    AudioDeviceConfig cfg{};
    cfg.sample_rate = 48000u;
    cfg.frames_per_buffer = 256u;
    cfg.prefer_null_device = prefer_null_device;
    device_ = new AudioDevice(mixer_, cfg);
    device_->attach_bgm(&bgm_);
    device_->attach_mixer_graph(&mixer_graph_);
    initialized_ = true;
    paused_ = false;
    if (!prefer_null_device) {
        (void)start();
    }
    return true;
}

bool BloodSongAudio::start() {
    if (!initialized_ || device_ == nullptr) {
        return false;
    }
    return device_->start();
}

void BloodSongAudio::stop() noexcept {
    if (device_ != nullptr) {
        device_->attach_mixer_graph(nullptr);
        device_->attach_bgm(nullptr);
        device_->stop();
    }
}

void BloodSongAudio::set_paused(bool paused) noexcept {
    paused_ = paused;
    bgm_.set_paused(paused);
    mixer_graph_.set_bus_occlusion_lowpass(
        umbra::audio::AudioBusId::Music,
        paused ? 850.0f : 20000.0f);
}

void BloodSongAudio::set_reverb_preset(umbra::audio::ReverbPreset preset) noexcept {
    mixer_graph_.set_reverb_preset(preset);
}

void BloodSongAudio::set_master_volume(float vol) noexcept {
    master_volume_ = clamp_gain(vol);
    mixer_graph_.set_bus_gain(umbra::audio::AudioBusId::Master, master_volume_);
}

void BloodSongAudio::set_music_volume(float vol) noexcept {
    music_volume_ = clamp_gain(vol);
    mixer_graph_.set_bus_gain(umbra::audio::AudioBusId::Music, music_volume_);
}

void BloodSongAudio::set_sfx_volume(float vol) noexcept {
    sfx_volume_ = clamp_gain(vol);
    mixer_graph_.set_bus_gain(umbra::audio::AudioBusId::Sfx, sfx_volume_);
}

void BloodSongAudio::switch_track(BloodSongTrack track, float crossfade_sec) {
    if (!initialized_ || track == active_track_) {
        return;
    }
    active_track_ = track;
    switch (track) {
        case BloodSongTrack::Forest:
            bgm_.crossfade_to_procedural_forest(crossfade_sec, 48000u);
            mixer_graph_.set_reverb_preset(umbra::audio::ReverbPreset::Forest);
            break;
        case BloodSongTrack::Cathedral:
            bgm_.crossfade_to_procedural_cathedral(crossfade_sec, 48000u);
            mixer_graph_.set_reverb_preset(umbra::audio::ReverbPreset::Cathedral);
            break;
        case BloodSongTrack::Boss:
            bgm_.crossfade_to_procedural_boss(crossfade_sec, 48000u);
            mixer_graph_.set_reverb_preset(umbra::audio::ReverbPreset::Crypt);
            break;
    }
}

void BloodSongAudio::dispatch(const AudioEvents& ev, float player_x, float camera_x) {
    if (!initialized_) return;
    using namespace umbra::audio;
    (void)mixer_.submit(AudioCmd::set_listener(camera_x, 0.0f, 12.0f));

    auto play = [&](std::uint16_t clip_id, float gain, float pitch) {
        if (mixer_.submit(AudioCmd::play_pcm(clip_id, player_x, 0.0f, gain, pitch))) {
            sfx_played_++;
        }
    };

    if (ev.slash)         play(kSfxSlash, 0.72f, 1.0f);
    if (ev.heavy_hit) {
        play(kSfxHeavy, 0.90f, 0.94f);
        mixer_graph_.trigger_music_duck(0.65f, 0.25f);
    }
    if (ev.dodge)         play(kSfxDodge, 0.65f, 1.08f);
    if (ev.perfect_dodge) play(kSfxChime, 0.85f, 1.0f);
    if (ev.boss_slam) {
        play(kSfxSlam, 0.95f, 0.86f);
        mixer_graph_.trigger_music_duck(0.38f, 0.60f);
    }
    if (ev.hurt)          play(kSfxHurt, 0.82f, 1.0f);
    if (ev.potion)        play(kSfxPotion, 0.78f, 1.0f);
    if (ev.room_clear) {
        play(kSfxRoomClear, 0.86f, 1.0f);
        mixer_graph_.trigger_music_duck(0.48f, 0.55f);
    }
    if (ev.level_up) {
        play(kSfxLevelUp, 0.90f, 1.0f);
        mixer_graph_.trigger_music_duck(0.42f, 0.75f);
    }
    if (ev.footstep)      play(kSfxFootstep, 0.26f, 1.0f);
}

void BloodSongAudio::pump_deterministic(std::uint32_t frames) {
    if (!initialized_ || device_ == nullptr) return;
    (void)device_->pump_frames_deterministic(frames, nullptr);
}

} // namespace blood_song
