#pragma once

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace umbra::audio {

struct WavClip {
    uint32_t sample_rate = 48000;
    uint16_t channels = 1;
    std::vector<float> samples{};
};

[[nodiscard]] std::expected<WavClip, std::string> load_wav_from_memory(
    std::span<const uint8_t> bytes,
    uint32_t target_sample_rate = 48000,
    bool downmix_mono = true);

[[nodiscard]] std::expected<WavClip, std::string> load_wav_file(
    const std::string& path,
    uint32_t target_sample_rate = 48000,
    bool downmix_mono = true);

[[nodiscard]] std::expected<void, std::string> save_wav_16bit(
    const std::string& path,
    std::span<const float> samples,
    uint32_t sample_rate,
    uint16_t channels);

class ProceduralSfxFactory {
public:
    [[nodiscard]] static WavClip create_sword_slash(uint32_t sr = 48000);
    [[nodiscard]] static WavClip create_heavy_impact(uint32_t sr = 48000);
    [[nodiscard]] static WavClip create_perfect_dodge_chime(uint32_t sr = 48000);
    [[nodiscard]] static WavClip create_backdash_whoosh(uint32_t sr = 48000);
    [[nodiscard]] static WavClip create_warden_slam(uint32_t sr = 48000);
    [[nodiscard]] static WavClip create_hurt_thud(uint32_t sr = 48000);
    [[nodiscard]] static WavClip create_potion_gulp(uint32_t sr = 48000);
    [[nodiscard]] static WavClip create_room_clear_fanfare(uint32_t sr = 48000);
    [[nodiscard]] static WavClip create_level_up_chord(uint32_t sr = 48000);
    [[nodiscard]] static WavClip create_footstep_stone(uint32_t sr = 48000);
};

} // namespace umbra::audio
