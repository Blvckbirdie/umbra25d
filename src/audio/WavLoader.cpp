#include "umbra/audio/WavLoader.hpp"
#include "umbra/math/Math.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <string_view>

namespace umbra::audio {

namespace {

[[nodiscard]] constexpr uint16_t read_u16_le(std::span<const uint8_t> data, std::size_t offset) noexcept {
    return static_cast<uint16_t>(
        static_cast<uint16_t>(data[offset]) |
        static_cast<uint16_t>(static_cast<uint16_t>(data[offset + 1u]) << 8u));
}

[[nodiscard]] constexpr uint32_t read_u32_le(std::span<const uint8_t> data, std::size_t offset) noexcept {
    return static_cast<uint32_t>(data[offset]) |
           (static_cast<uint32_t>(data[offset + 1u]) << 8u) |
           (static_cast<uint32_t>(data[offset + 2u]) << 16u) |
           (static_cast<uint32_t>(data[offset + 3u]) << 24u);
}

[[nodiscard]] constexpr int16_t read_i16_le(std::span<const uint8_t> data, std::size_t offset) noexcept {
    return static_cast<int16_t>(read_u16_le(data, offset));
}

[[nodiscard]] constexpr int32_t read_i24_le(std::span<const uint8_t> data, std::size_t offset) noexcept {
    uint32_t raw = static_cast<uint32_t>(data[offset]) |
                   (static_cast<uint32_t>(data[offset + 1u]) << 8u) |
                   (static_cast<uint32_t>(data[offset + 2u]) << 16u);
    if ((raw & 0x00800000u) != 0u) {
        raw |= 0xFF000000u;
    }
    return static_cast<int32_t>(raw);
}

[[nodiscard]] float read_f32_le(std::span<const uint8_t> data, std::size_t offset) noexcept {
    const uint32_t bits = read_u32_le(data, offset);
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(float));
    return std::isfinite(value) ? umbra::math::clamp(value, -1.0f, 1.0f) : 0.0f;
}

[[nodiscard]] constexpr bool match_fourcc(
    std::span<const uint8_t> data,
    std::size_t offset,
    std::string_view tag) noexcept {
    return data[offset] == static_cast<uint8_t>(tag[0]) &&
           data[offset + 1u] == static_cast<uint8_t>(tag[1]) &&
           data[offset + 2u] == static_cast<uint8_t>(tag[2]) &&
           data[offset + 3u] == static_cast<uint8_t>(tag[3]);
}

void write_u16_le(std::array<uint8_t, 44>& header, std::size_t offset, uint16_t value) noexcept {
    header[offset] = static_cast<uint8_t>(value & 0xFFu);
    header[offset + 1u] = static_cast<uint8_t>((value >> 8u) & 0xFFu);
}

void write_u32_le(std::array<uint8_t, 44>& header, std::size_t offset, uint32_t value) noexcept {
    header[offset] = static_cast<uint8_t>(value & 0xFFu);
    header[offset + 1u] = static_cast<uint8_t>((value >> 8u) & 0xFFu);
    header[offset + 2u] = static_cast<uint8_t>((value >> 16u) & 0xFFu);
    header[offset + 3u] = static_cast<uint8_t>((value >> 24u) & 0xFFu);
}

void write_fourcc(std::array<uint8_t, 44>& header, std::size_t offset, std::string_view tag) noexcept {
    header[offset] = static_cast<uint8_t>(tag[0]);
    header[offset + 1u] = static_cast<uint8_t>(tag[1]);
    header[offset + 2u] = static_cast<uint8_t>(tag[2]);
    header[offset + 3u] = static_cast<uint8_t>(tag[3]);
}

[[nodiscard]] constexpr float next_noise(uint32_t& rng) noexcept {
    uint32_t x = rng;
    if (x == 0u) {
        x = 0x9E3779B9u;
    }
    x ^= x << 13u;
    x ^= x >> 17u;
    x ^= x << 5u;
    rng = x;
    const float u01 = static_cast<float>(x >> 8u) * (1.0f / 16777216.0f);
    return u01 * 2.0f - 1.0f;
}

void normalize_and_fade_tail(std::vector<float>& samples, float peak_target, std::size_t fade_samples) noexcept {
    if (samples.empty()) {
        return;
    }

    float max_abs = 0.0f;
    for (float s : samples) {
        max_abs = std::max(max_abs, std::abs(s));
    }
    if (max_abs > 1e-6f) {
        const float scale = peak_target / max_abs;
        for (float& s : samples) {
            s = umbra::math::clamp(s * scale, -1.0f, 1.0f);
        }
    }

    const std::size_t fade = std::min(fade_samples, samples.size());
    for (std::size_t i = 0; i < fade; ++i) {
        const float t = static_cast<float>(fade - i) / static_cast<float>(fade);
        samples[samples.size() - fade + i] *= t;
    }
}

[[nodiscard]] uint32_t sanitize_sr(uint32_t sr) noexcept {
    return sr >= 8000u ? sr : 48000u;
}

} // namespace

std::expected<WavClip, std::string> load_wav_from_memory(
    std::span<const uint8_t> bytes,
    uint32_t target_sample_rate,
    bool downmix_mono) {
    if (bytes.size() < 12u) {
        return std::unexpected("WAV buffer too small (< 12 bytes)");
    }
    if (!match_fourcc(bytes, 0u, "RIFF") || !match_fourcc(bytes, 8u, "WAVE")) {
        return std::unexpected("Invalid WAV header: missing RIFF/WAVE signature");
    }

    bool found_fmt = false;
    bool found_data = false;

    uint16_t audio_format = 0u;
    uint16_t src_channels = 0u;
    uint32_t src_sample_rate = 0u;
    uint16_t bits_per_sample = 0u;
    std::span<const uint8_t> pcm_data{};

    std::size_t offset = 12u;
    while (offset + 8u <= bytes.size()) {
        const uint32_t chunk_size = read_u32_le(bytes, offset + 4u);
        const std::size_t payload_offset = offset + 8u;
        if (static_cast<std::size_t>(chunk_size) > bytes.size() - payload_offset) {
            return std::unexpected("Truncated WAV chunk exceeds buffer bounds");
        }

        const std::span<const uint8_t> payload = bytes.subspan(payload_offset, chunk_size);
        if (match_fourcc(bytes, offset, "fmt ")) {
            if (chunk_size < 16u) {
                return std::unexpected("WAV fmt chunk smaller than 16 bytes");
            }
            audio_format = read_u16_le(payload, 0u);
            src_channels = read_u16_le(payload, 2u);
            src_sample_rate = read_u32_le(payload, 4u);
            bits_per_sample = read_u16_le(payload, 14u);

            // Handle WAVE_FORMAT_EXTENSIBLE by inspecting SubFormat GUID first two bytes
            if (audio_format == 0xFFFEu && chunk_size >= 40u) {
                audio_format = read_u16_le(payload, 24u);
            }
            found_fmt = true;
        } else if (match_fourcc(bytes, offset, "data")) {
            pcm_data = payload;
            found_data = true;
        }

        // RIFF chunks are padded to an even byte boundary
        const std::size_t padded_size = static_cast<std::size_t>(chunk_size) + (chunk_size & 1u);
        if (padded_size > bytes.size() - payload_offset) {
            break;
        }
        offset = payload_offset + padded_size;
    }

    if (!found_fmt) {
        return std::unexpected("WAV missing fmt chunk");
    }
    if (!found_data) {
        return std::unexpected("WAV missing data chunk");
    }
    if (src_channels == 0u || src_channels > 8u) {
        return std::unexpected("Unsupported WAV channel count");
    }
    if (src_sample_rate == 0u) {
        return std::unexpected("Invalid WAV sample rate (0 Hz)");
    }

    const bool valid_pcm16 = (audio_format == 1u && bits_per_sample == 16u);
    const bool valid_pcm24 = (audio_format == 1u && bits_per_sample == 24u);
    const bool valid_float32 = (audio_format == 3u && bits_per_sample == 32u);
    if (!valid_pcm16 && !valid_pcm24 && !valid_float32) {
        return std::unexpected("Unsupported WAV encoding (supported: 16/24-bit PCM, 32-bit IEEE float)");
    }

    const std::size_t bytes_per_sample = static_cast<std::size_t>(bits_per_sample / 8u);
    const std::size_t frame_bytes = bytes_per_sample * static_cast<std::size_t>(src_channels);
    const std::size_t src_frames = frame_bytes > 0u ? (pcm_data.size() / frame_bytes) : 0u;

    const uint16_t out_channels = (downmix_mono && src_channels > 1u) ? uint16_t{1} : src_channels;
    std::vector<float> decoded;
    decoded.resize(src_frames * static_cast<std::size_t>(out_channels), 0.0f);

    const float inv_channels = 1.0f / static_cast<float>(src_channels);
    for (std::size_t f = 0; f < src_frames; ++f) {
        const std::size_t frame_off = f * frame_bytes;
        if (downmix_mono && src_channels > 1u) {
            float sum = 0.0f;
            for (uint16_t c = 0; c < src_channels; ++c) {
                const std::size_t sample_off = frame_off + static_cast<std::size_t>(c) * bytes_per_sample;
                float s = 0.0f;
                if (valid_pcm16) {
                    s = static_cast<float>(read_i16_le(pcm_data, sample_off)) * (1.0f / 32768.0f);
                } else if (valid_pcm24) {
                    s = static_cast<float>(read_i24_le(pcm_data, sample_off)) * (1.0f / 8388608.0f);
                } else {
                    s = read_f32_le(pcm_data, sample_off);
                }
                sum += s;
            }
            decoded[f] = umbra::math::clamp(sum * inv_channels, -1.0f, 1.0f);
        } else {
            for (uint16_t c = 0; c < src_channels; ++c) {
                const std::size_t sample_off = frame_off + static_cast<std::size_t>(c) * bytes_per_sample;
                float s = 0.0f;
                if (valid_pcm16) {
                    s = static_cast<float>(read_i16_le(pcm_data, sample_off)) * (1.0f / 32768.0f);
                } else if (valid_pcm24) {
                    s = static_cast<float>(read_i24_le(pcm_data, sample_off)) * (1.0f / 8388608.0f);
                } else {
                    s = read_f32_le(pcm_data, sample_off);
                }
                decoded[f * static_cast<std::size_t>(out_channels) + c] =
                    umbra::math::clamp(s, -1.0f, 1.0f);
            }
        }
    }

    const uint32_t out_sample_rate = (target_sample_rate > 0u) ? target_sample_rate : src_sample_rate;
    if (out_sample_rate != src_sample_rate && src_frames > 0u) {
        const double ratio = static_cast<double>(src_sample_rate) / static_cast<double>(out_sample_rate);
        const double scaled_len =
            static_cast<double>(src_frames) * static_cast<double>(out_sample_rate) /
            static_cast<double>(src_sample_rate);
        const std::size_t out_frames = std::max<std::size_t>(
            1u,
            static_cast<std::size_t>(std::llround(scaled_len)));

        std::vector<float> resampled(out_frames * static_cast<std::size_t>(out_channels), 0.0f);
        for (std::size_t i = 0; i < out_frames; ++i) {
            const double src_pos = static_cast<double>(i) * ratio;
            const double base = std::floor(src_pos);
            const std::size_t idx0 = std::min(static_cast<std::size_t>(base), src_frames - 1u);
            const std::size_t idx1 = std::min(idx0 + 1u, src_frames - 1u);
            const float frac = static_cast<float>(src_pos - base);

            for (uint16_t c = 0; c < out_channels; ++c) {
                const float s0 = decoded[idx0 * static_cast<std::size_t>(out_channels) + c];
                const float s1 = decoded[idx1 * static_cast<std::size_t>(out_channels) + c];
                resampled[i * static_cast<std::size_t>(out_channels) + c] =
                    umbra::math::lerp(s0, s1, frac);
            }
        }
        decoded = std::move(resampled);
    }

    return WavClip{out_sample_rate, out_channels, std::move(decoded)};
}

std::expected<WavClip, std::string> load_wav_file(
    const std::string& path,
    uint32_t target_sample_rate,
    bool downmix_mono) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        return std::unexpected("Failed to open WAV file: " + path);
    }

    const std::streampos end_pos = file.tellg();
    if (end_pos < 0) {
        return std::unexpected("Failed to determine WAV file size: " + path);
    }

    const auto file_size = static_cast<std::size_t>(end_pos);
    file.seekg(0, std::ios::beg);

    std::vector<uint8_t> buffer(file_size);
    if (file_size > 0u) {
        file.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(file_size));
        if (!file) {
            return std::unexpected("Failed to read WAV file bytes: " + path);
        }
    }

    return load_wav_from_memory(buffer, target_sample_rate, downmix_mono);
}

std::expected<void, std::string> save_wav_16bit(
    const std::string& path,
    std::span<const float> samples,
    uint32_t sample_rate,
    uint16_t channels) {
    if (sample_rate == 0u) {
        return std::unexpected("Cannot save WAV with sample_rate == 0");
    }
    if (channels == 0u) {
        return std::unexpected("Cannot save WAV with channels == 0");
    }
    if ((samples.size() % static_cast<std::size_t>(channels)) != 0u) {
        return std::unexpected("Sample count is not divisible by channel count");
    }

    const uint64_t data_bytes_64 = static_cast<uint64_t>(samples.size()) * 2u;
    if (data_bytes_64 > static_cast<uint64_t>(std::numeric_limits<uint32_t>::max() - 36u)) {
        return std::unexpected("WAV data exceeds 4 GiB RIFF limit");
    }

    const auto data_bytes = static_cast<uint32_t>(data_bytes_64);
    const uint16_t block_align = static_cast<uint16_t>(channels * 2u);
    const uint32_t byte_rate = sample_rate * static_cast<uint32_t>(block_align);

    std::array<uint8_t, 44> header{};
    write_fourcc(header, 0u, "RIFF");
    write_u32_le(header, 4u, 36u + data_bytes);
    write_fourcc(header, 8u, "WAVE");
    write_fourcc(header, 12u, "fmt ");
    write_u32_le(header, 16u, 16u);
    write_u16_le(header, 20u, 1u); // PCM
    write_u16_le(header, 22u, channels);
    write_u32_le(header, 24u, sample_rate);
    write_u32_le(header, 28u, byte_rate);
    write_u16_le(header, 32u, block_align);
    write_u16_le(header, 34u, 16u);
    write_fourcc(header, 36u, "data");
    write_u32_le(header, 40u, data_bytes);

    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file.is_open()) {
        return std::unexpected("Failed to open WAV output file: " + path);
    }

    file.write(reinterpret_cast<const char*>(header.data()), static_cast<std::streamsize>(header.size()));

    std::vector<uint8_t> pcm_bytes(data_bytes);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const float clamped = std::isfinite(samples[i]) ? umbra::math::clamp(samples[i], -1.0f, 1.0f) : 0.0f;
        const long quantized = std::lround(clamped * 32767.0f);
        const auto s16 = static_cast<int16_t>(std::clamp(quantized, -32768L, 32767L));
        const auto u16 = static_cast<uint16_t>(s16);
        pcm_bytes[i * 2u] = static_cast<uint8_t>(u16 & 0xFFu);
        pcm_bytes[i * 2u + 1u] = static_cast<uint8_t>((u16 >> 8u) & 0xFFu);
    }

    if (!pcm_bytes.empty()) {
        file.write(
            reinterpret_cast<const char*>(pcm_bytes.data()),
            static_cast<std::streamsize>(pcm_bytes.size()));
    }

    if (!file.good()) {
        return std::unexpected("Failed while writing WAV file: " + path);
    }
    return {};
}

WavClip ProceduralSfxFactory::create_sword_slash(uint32_t sr) {
    const uint32_t rate = sanitize_sr(sr);
    const float duration = 0.16f;
    const auto count = static_cast<std::size_t>(std::lround(static_cast<float>(rate) * duration));
    const float inv_sr = 1.0f / static_cast<float>(rate);

    WavClip clip{rate, 1u, std::vector<float>(count, 0.0f)};
    uint32_t rng = 0x51A54C0Du;
    float lp = 0.0f;
    float hp_prev_in = 0.0f;
    float hp_prev_out = 0.0f;

    for (std::size_t i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) * inv_sr;
        const float norm = t / duration;

        // Fast swooshing envelope with crisp leading transient
        const float attack = umbra::math::saturate(t / 0.012f);
        const float decay = std::exp(-norm * 4.8f);
        const float whoosh_env = attack * decay;

        // Band-shaped noise sweeping downward through the arc
        const float noise = next_noise(rng);
        const float lp_alpha = umbra::math::lerp(0.62f, 0.12f, norm);
        lp += lp_alpha * (noise - lp);
        const float hp = 0.88f * (hp_prev_out + lp - hp_prev_in);
        hp_prev_in = lp;
        hp_prev_out = hp;

        // Metallic blade glint partials (rising shimmer then rapid fade)
        const float blade_env = umbra::math::saturate(t / 0.004f) * std::exp(-norm * 7.5f);
        const float glint =
            0.45f * std::sin(umbra::math::kTwoPi * (1420.0f - 280.0f * norm) * t) +
            0.35f * std::sin(umbra::math::kTwoPi * (2390.0f - 450.0f * norm) * t) +
            0.20f * std::sin(umbra::math::kTwoPi * 3680.0f * t);

        clip.samples[i] = hp * whoosh_env * 0.90f + glint * blade_env * 0.42f;
    }

    normalize_and_fade_tail(clip.samples, 0.90f, rate / 200u);
    return clip;
}

WavClip ProceduralSfxFactory::create_heavy_impact(uint32_t sr) {
    const uint32_t rate = sanitize_sr(sr);
    const float duration = 0.24f;
    const auto count = static_cast<std::size_t>(std::lround(static_cast<float>(rate) * duration));
    const float inv_sr = 1.0f / static_cast<float>(rate);

    WavClip clip{rate, 1u, std::vector<float>(count, 0.0f)};
    uint32_t rng = 0xB4551A7Eu;
    float sub_phase = 0.0f;
    float lp = 0.0f;

    for (std::size_t i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) * inv_sr;
        const float norm = t / duration;

        // Sub-bass punch with exponential pitch drop (140 Hz -> 38 Hz)
        const float sub_freq = 38.0f + 102.0f * std::exp(-t * 28.0f);
        sub_phase += sub_freq * inv_sr;
        const float sub_env = umbra::math::saturate(t / 0.002f) * std::exp(-t * 14.0f);
        const float sub = std::sin(umbra::math::kTwoPi * sub_phase) * sub_env;

        // Sharp metallic transient crunch
        const float noise = next_noise(rng);
        lp += 0.35f * (noise - lp);
        const float crunch_env = std::exp(-t * 36.0f);
        const float clang =
            0.40f * std::sin(umbra::math::kTwoPi * 520.0f * t) +
            0.35f * std::sin(umbra::math::kTwoPi * 835.0f * t) +
            0.25f * std::sin(umbra::math::kTwoPi * 1245.0f * t);

        const float raw = sub * 0.95f + (lp * 0.65f + clang * 0.45f) * crunch_env * (1.0f - 0.3f * norm);
        clip.samples[i] = std::tanh(raw * 1.35f);
    }

    normalize_and_fade_tail(clip.samples, 0.94f, rate / 160u);
    return clip;
}

WavClip ProceduralSfxFactory::create_perfect_dodge_chime(uint32_t sr) {
    const uint32_t rate = sanitize_sr(sr);
    const float duration = 0.36f;
    const auto count = static_cast<std::size_t>(std::lround(static_cast<float>(rate) * duration));
    const float inv_sr = 1.0f / static_cast<float>(rate);

    // SoTN-inspired gothic crystalline chime chord (D5, A5, E6, A6 with micro-arpeggio)
    constexpr std::array<float, 4> kFreqs = {587.33f, 880.00f, 1318.51f, 1760.00f};
    constexpr std::array<float, 4> kDelays = {0.000f, 0.012f, 0.024f, 0.036f};
    constexpr std::array<float, 4> kWeights = {0.36f, 0.30f, 0.22f, 0.16f};

    WavClip clip{rate, 1u, std::vector<float>(count, 0.0f)};

    for (std::size_t i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) * inv_sr;
        float sample = 0.0f;

        for (std::size_t n = 0; n < kFreqs.size(); ++n) {
            const float lt = t - kDelays[n];
            if (lt < 0.0f) {
                continue;
            }
            const float attack = umbra::math::saturate(lt / 0.003f);
            const float env = attack * std::exp(-lt * (7.5f + static_cast<float>(n) * 1.4f));
            // Gentle bell FM shimmer
            const float fm = 0.18f * std::exp(-lt * 18.0f) *
                             std::sin(umbra::math::kTwoPi * kFreqs[n] * 2.0f * lt);
            const float tone = std::sin(umbra::math::kTwoPi * kFreqs[n] * lt + fm);
            const float overtone = 0.25f * std::sin(umbra::math::kTwoPi * kFreqs[n] * 3.0f * lt) *
                                   std::exp(-lt * 16.0f);
            sample += (tone + overtone) * env * kWeights[n];
        }

        clip.samples[i] = sample;
    }

    normalize_and_fade_tail(clip.samples, 0.85f, rate / 100u);
    return clip;
}

WavClip ProceduralSfxFactory::create_backdash_whoosh(uint32_t sr) {
    const uint32_t rate = sanitize_sr(sr);
    const float duration = 0.18f;
    const auto count = static_cast<std::size_t>(std::lround(static_cast<float>(rate) * duration));
    const float inv_sr = 1.0f / static_cast<float>(rate);

    WavClip clip{rate, 1u, std::vector<float>(count, 0.0f)};
    uint32_t rng = 0xDA54C10Au;
    float lp1 = 0.0f;
    float lp2 = 0.0f;
    float breath_phase = 0.0f;

    for (std::size_t i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) * inv_sr;
        const float norm = t / duration;

        // Smooth airy cape-sweep bell envelope
        const float env = std::sin(umbra::math::kPi * std::pow(norm, 0.65f)) * std::exp(-norm * 1.6f);

        // Two-stage low-pass noise for silky wind character
        const float noise = next_noise(rng);
        const float cutoff = umbra::math::lerp(0.28f, 0.07f, norm);
        lp1 += cutoff * (noise - lp1);
        lp2 += cutoff * (lp1 - lp2);

        // Subtle ghostly pitch glide (420 Hz -> 160 Hz)
        const float freq = umbra::math::lerp(420.0f, 160.0f, norm);
        breath_phase += freq * inv_sr;
        const float whisper = std::sin(umbra::math::kTwoPi * breath_phase) * 0.22f;

        clip.samples[i] = (lp2 * 1.35f + whisper) * env;
    }

    normalize_and_fade_tail(clip.samples, 0.82f, rate / 180u);
    return clip;
}

WavClip ProceduralSfxFactory::create_warden_slam(uint32_t sr) {
    const uint32_t rate = sanitize_sr(sr);
    const float duration = 0.48f;
    const auto count = static_cast<std::size_t>(std::lround(static_cast<float>(rate) * duration));
    const float inv_sr = 1.0f / static_cast<float>(rate);

    std::vector<float> dry(count, 0.0f);
    uint32_t rng = 0x7A2DE401u;
    float sub_phase = 0.0f;
    float lp = 0.0f;

    for (std::size_t i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) * inv_sr;

        // Massive boss sub-drop (95 Hz -> 26 Hz)
        const float sub_freq = 26.0f + 69.0f * std::exp(-t * 16.0f);
        sub_phase += sub_freq * inv_sr;
        const float sub_env = umbra::math::saturate(t / 0.003f) * std::exp(-t * 6.5f);
        const float sub = std::sin(umbra::math::kTwoPi * sub_phase) * sub_env;

        // Stone/iron shatter rumble
        const float noise = next_noise(rng);
        lp += 0.18f * (noise - lp);
        const float rumble_env = std::exp(-t * 9.5f);
        const float anvil =
            0.35f * std::sin(umbra::math::kTwoPi * 172.0f * t) +
            0.25f * std::sin(umbra::math::kTwoPi * 295.0f * t);

        dry[i] = std::tanh((sub * 1.1f + lp * 0.85f * rumble_env + anvil * std::exp(-t * 15.0f)) * 1.25f);
    }

    // Multi-tap cathedral stone reverb tail (zero heap extra besides output buffer)
    WavClip clip{rate, 1u, std::vector<float>(count, 0.0f)};
    constexpr std::array<float, 4> kTapDelaySec = {0.031f, 0.059f, 0.097f, 0.143f};
    constexpr std::array<float, 4> kTapGain = {0.34f, 0.24f, 0.16f, 0.10f};

    std::array<std::size_t, 4> tap_offsets{};
    for (std::size_t k = 0; k < tap_offsets.size(); ++k) {
        tap_offsets[k] = static_cast<std::size_t>(std::lround(static_cast<float>(rate) * kTapDelaySec[k]));
    }

    float rev_lp = 0.0f;
    for (std::size_t i = 0; i < count; ++i) {
        float wet = 0.0f;
        for (std::size_t k = 0; k < tap_offsets.size(); ++k) {
            if (i >= tap_offsets[k]) {
                wet += dry[i - tap_offsets[k]] * kTapGain[k];
            }
        }
        rev_lp += 0.25f * (wet - rev_lp);
        clip.samples[i] = dry[i] * 0.85f + rev_lp * 0.55f;
    }

    normalize_and_fade_tail(clip.samples, 0.96f, rate / 80u);
    return clip;
}

WavClip ProceduralSfxFactory::create_hurt_thud(uint32_t sr) {
    const uint32_t rate = sanitize_sr(sr);
    const float duration = 0.22f;
    const auto count = static_cast<std::size_t>(std::lround(static_cast<float>(rate) * duration));
    const float inv_sr = 1.0f / static_cast<float>(rate);

    WavClip clip{rate, 1u, std::vector<float>(count, 0.0f)};
    uint32_t rng = 0x91E377B9u;
    float body_phase = 0.0f;
    float lp = 0.0f;

    for (std::size_t i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) * inv_sr;
        const float freq = 62.0f + 148.0f * std::exp(-t * 24.0f);
        body_phase += freq * inv_sr;
        const float thud_env = umbra::math::saturate(t / 0.002f) * std::exp(-t * 15.0f);
        const float body = std::sin(umbra::math::kTwoPi * body_phase) * thud_env;

        const float noise = next_noise(rng);
        lp += 0.26f * (noise - lp);
        const float plate_env = std::exp(-t * 28.0f);
        const float grit =
            0.35f * std::sin(umbra::math::kTwoPi * (290.0f - 95.0f * (t / duration)) * t) +
            0.20f * std::sin(umbra::math::kTwoPi * 440.0f * t);
        clip.samples[i] = std::tanh((body * 0.92f + (lp * 0.60f + grit * 0.35f) * plate_env) * 1.3f);
    }

    normalize_and_fade_tail(clip.samples, 0.88f, rate / 150u);
    return clip;
}

WavClip ProceduralSfxFactory::create_potion_gulp(uint32_t sr) {
    const uint32_t rate = sanitize_sr(sr);
    const float duration = 0.42f;
    const auto count = static_cast<std::size_t>(std::lround(static_cast<float>(rate) * duration));
    const float inv_sr = 1.0f / static_cast<float>(rate);

    WavClip clip{rate, 1u, std::vector<float>(count, 0.0f)};
    constexpr std::array<float, 3> kRiseFreq = {392.00f, 523.25f, 659.25f};
    constexpr std::array<float, 3> kRiseDelay = {0.00f, 0.08f, 0.16f};

    for (std::size_t i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) * inv_sr;
        float out = 0.0f;
        // Soft bubbling harmonic drops
        for (std::size_t k = 0; k < kRiseFreq.size(); ++k) {
            const float lt = t - kRiseDelay[k];
            if (lt < 0.0f) continue;
            const float f = kRiseFreq[k] * (1.0f + 0.18f * std::min(1.0f, lt / 0.12f));
            const float env = umbra::math::saturate(lt / 0.010f) * std::exp(-lt * 10.5f);
            out += (0.72f * std::sin(umbra::math::kTwoPi * f * lt) +
                    0.28f * std::sin(umbra::math::kTwoPi * f * 2.0f * lt)) * env * 0.42f;
        }
        // Subtle luminous healing shimmer
        const float heal_env = umbra::math::saturate((t - 0.14f) / 0.04f) * std::exp(-std::max(0.0f, t - 0.14f) * 6.5f);
        out += 0.24f * std::sin(umbra::math::kTwoPi * 1046.50f * t) * heal_env;
        clip.samples[i] = out;
    }

    normalize_and_fade_tail(clip.samples, 0.84f, rate / 100u);
    return clip;
}

WavClip ProceduralSfxFactory::create_room_clear_fanfare(uint32_t sr) {
    const uint32_t rate = sanitize_sr(sr);
    const float duration = 0.72f;
    const auto count = static_cast<std::size_t>(std::lround(static_cast<float>(rate) * duration));
    const float inv_sr = 1.0f / static_cast<float>(rate);

    // Gothic resolution cadence: D4 -> F#4 -> A4 -> D5
    constexpr std::array<float, 4> kNotes = {293.66f, 369.99f, 440.00f, 587.33f};
    constexpr std::array<float, 4> kStarts = {0.00f, 0.09f, 0.18f, 0.27f};

    WavClip clip{rate, 1u, std::vector<float>(count, 0.0f)};
    for (std::size_t i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) * inv_sr;
        float s = 0.0f;
        for (std::size_t k = 0; k < kNotes.size(); ++k) {
            const float lt = t - kStarts[k];
            if (lt < 0.0f) continue;
            const float att = umbra::math::saturate(lt / 0.008f);
            const float dec = std::exp(-lt * (k == 3u ? 4.2f : 6.0f));
            const float env = att * dec;
            const float f = kNotes[k];
            s += (0.60f * std::sin(umbra::math::kTwoPi * f * lt) +
                  0.26f * std::sin(umbra::math::kTwoPi * f * 2.0f * lt) +
                  0.14f * std::sin(umbra::math::kTwoPi * f * 3.0f * lt) * std::exp(-lt * 10.0f)) * env * 0.34f;
        }
        clip.samples[i] = std::tanh(s * 1.15f);
    }

    normalize_and_fade_tail(clip.samples, 0.86f, rate / 60u);
    return clip;
}

WavClip ProceduralSfxFactory::create_level_up_chord(uint32_t sr) {
    const uint32_t rate = sanitize_sr(sr);
    const float duration = 0.90f;
    const auto count = static_cast<std::size_t>(std::lround(static_cast<float>(rate) * duration));
    const float inv_sr = 1.0f / static_cast<float>(rate);

    // Ascending cathedral organ + bell chord (D4, A4, D5, F#5, A5)
    constexpr std::array<float, 5> kChord = {293.66f, 440.00f, 587.33f, 739.99f, 880.00f};
    constexpr std::array<float, 5> kDelay = {0.00f, 0.06f, 0.12f, 0.18f, 0.24f};

    WavClip clip{rate, 1u, std::vector<float>(count, 0.0f)};
    for (std::size_t i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) * inv_sr;
        float s = 0.0f;
        for (std::size_t k = 0; k < kChord.size(); ++k) {
            const float lt = t - kDelay[k];
            if (lt < 0.0f) continue;
            const float att = umbra::math::saturate(lt / 0.015f);
            const float env = att * std::exp(-lt * 3.2f) * (0.90f + 0.10f * std::sin(umbra::math::kTwoPi * 5.2f * lt));
            const float f = kChord[k];
            const float fm = 0.12f * std::exp(-lt * 10.0f) * std::sin(umbra::math::kTwoPi * f * 2.0f * lt);
            s += (0.58f * std::sin(umbra::math::kTwoPi * f * lt + fm) +
                  0.26f * std::sin(umbra::math::kTwoPi * f * 2.0f * lt) +
                  0.16f * std::sin(umbra::math::kTwoPi * f * 3.0f * lt) * std::exp(-lt * 8.0f)) * env * 0.26f;
        }
        clip.samples[i] = std::tanh(s * 1.1f);
    }

    normalize_and_fade_tail(clip.samples, 0.88f, rate / 45u);
    return clip;
}

WavClip ProceduralSfxFactory::create_footstep_stone(uint32_t sr) {
    const uint32_t rate = sanitize_sr(sr);
    const float duration = 0.075f;
    const auto count = static_cast<std::size_t>(std::lround(static_cast<float>(rate) * duration));
    const float inv_sr = 1.0f / static_cast<float>(rate);

    WavClip clip{rate, 1u, std::vector<float>(count, 0.0f)};
    uint32_t rng = 0x5704E511u;
    float lp = 0.0f;
    float hp_prev_in = 0.0f;
    float hp_prev_out = 0.0f;

    for (std::size_t i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) * inv_sr;
        const float noise = next_noise(rng);
        lp += 0.34f * (noise - lp);
        const float hp = 0.82f * (hp_prev_out + lp - hp_prev_in);
        hp_prev_in = lp;
        hp_prev_out = hp;

        const float tap_env = umbra::math::saturate(t / 0.002f) * std::exp(-t * 62.0f);
        const float heel = std::sin(umbra::math::kTwoPi * (165.0f - 55.0f * (t / duration)) * t) * std::exp(-t * 48.0f);
        clip.samples[i] = (hp * 0.65f + heel * 0.55f) * tap_env;
    }

    normalize_and_fade_tail(clip.samples, 0.72f, rate / 320u);
    return clip;
}

} // namespace umbra::audio
