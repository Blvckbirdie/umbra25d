#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace umbra::audio {

enum class AudioBusId : uint8_t {
    Master = 0,
    Music = 1,
    Sfx = 2,
    Ambience = 3,
    Ui = 4,
    Voice = 5,
    Count = 6
};

enum class ReverbPreset : uint8_t {
    Dry = 0,
    Forest = 1,
    Cathedral = 2,
    Cave = 3,
    Crypt = 4
};

struct BusState {
    float gain = 1.0f;
    float reverb_send = 0.0f;
    float lowpass_cutoff_hz = 20000.0f; // oclusão / distância
    bool mute = false;
    bool solo = false;
    float last_peak_l = 0.0f;
    float last_peak_r = 0.0f;
    float last_rms = 0.0f;
};

struct ReverbParams {
    float room_size = 0.78f;
    float damping = 0.35f;
    float wet = 0.28f;
    float dry = 0.90f;

    [[nodiscard]] static ReverbParams from_preset(ReverbPreset preset) noexcept;
};

/// Reverb estéreo algorítmico (4 comb + 2 allpass em série por canal, zero alocações no mix).
class StereoReverb {
public:
    StereoReverb() noexcept;

    void set_params(const ReverbParams& params) noexcept;
    void set_preset(ReverbPreset preset) noexcept { set_params(ReverbParams::from_preset(preset)); }
    void reset() noexcept;

    void process_inplace(std::span<float> interleaved_lr) noexcept;

private:
    static constexpr std::size_t kCombCount = 4u;
    static constexpr std::size_t kAllpassCount = 2u;
    static constexpr std::size_t kMaxDelay = 2048u;

    struct Comb {
        std::array<float, kMaxDelay> buf{};
        std::size_t len = 1024u;
        std::size_t idx = 0u;
        float filter_store = 0.0f;
    };
    struct Allpass {
        std::array<float, 1024u> buf{};
        std::size_t len = 340u;
        std::size_t idx = 0u;
    };

    ReverbParams params_{};
    std::array<Comb, kCombCount> comb_l_{};
    std::array<Comb, kCombCount> comb_r_{};
    std::array<Allpass, kAllpassCount> ap_l_{};
    std::array<Allpass, kAllpassCount> ap_r_{};
};

/// Mixer multi-bus com mute/solo, metering peak/RMS, sidechain ducking (ex.: rugido de chefe
/// reduz Music automaticamente), filtro lowpass de oclusão e reverb estéreo compartilhado.
class AudioMixerGraph {
public:
    AudioMixerGraph() noexcept;

    void set_bus_gain(AudioBusId bus, float gain) noexcept;
    void set_bus_mute(AudioBusId bus, bool mute) noexcept;
    void set_bus_solo(AudioBusId bus, bool solo) noexcept;
    void set_bus_reverb_send(AudioBusId bus, float send) noexcept;
    void set_bus_occlusion_lowpass(AudioBusId bus, float cutoff_hz) noexcept;
    void set_reverb_preset(ReverbPreset preset) noexcept {
        reverb_params_ = ReverbParams::from_preset(preset);
        reverb_preset_ = preset;
        reverb_.set_params(reverb_params_);
    }
    void set_reverb_params(const ReverbParams& params) noexcept {
        reverb_params_ = params;
        reverb_.set_params(params);
    }
    [[nodiscard]] ReverbPreset reverb_preset() const noexcept { return reverb_preset_; }
    [[nodiscard]] const ReverbParams& reverb_params() const noexcept { return reverb_params_; }

    /// Ativa ducking automático no barramento Music (ex.: gain_mult = 0.45f por 0.6s).
    void trigger_music_duck(float target_gain_mult, float hold_sec) noexcept;

    [[nodiscard]] const BusState& bus_state(AudioBusId bus) const noexcept;

    /// Processa um bloco de cada barramento e soma no buffer master estéreo (zero heap alloc).
    void process_master(
        std::array<std::span<const float>, static_cast<std::size_t>(AudioBusId::Count)> bus_inputs_lr,
        std::span<float> out_master_lr,
        uint32_t sample_rate) noexcept;

private:
    std::array<BusState, static_cast<std::size_t>(AudioBusId::Count)> buses_{};
    std::array<float, static_cast<std::size_t>(AudioBusId::Count)> lp_l_{};
    std::array<float, static_cast<std::size_t>(AudioBusId::Count)> lp_r_{};
    std::vector<float> reverb_bus_lr_{};
    StereoReverb reverb_{};
    ReverbPreset reverb_preset_ = ReverbPreset::Dry;
    ReverbParams reverb_params_{};

    float duck_target_ = 1.0f;
    float duck_current_ = 1.0f;
    float duck_hold_sec_ = 0.0f;
};

/// Ring-buffer lock-friendly de streaming em chunks com ponto de loop sem emenda (para trilhas longas).
class StreamingRingBuffer {
public:
    explicit StreamingRingBuffer(std::size_t capacity_floats = 65536u);

    std::size_t write(std::span<const float> samples) noexcept;
    std::size_t read(std::span<float> out) noexcept;
    void clear() noexcept;

    [[nodiscard]] std::size_t readable() const noexcept { return count_; }
    [[nodiscard]] std::size_t writable() const noexcept { return buffer_.size() - count_; }
    [[nodiscard]] std::size_t capacity() const noexcept { return buffer_.size(); }

private:
    std::vector<float> buffer_{};
    std::size_t read_pos_ = 0u;
    std::size_t write_pos_ = 0u;
    std::size_t count_ = 0u;
};

} // namespace umbra::audio
