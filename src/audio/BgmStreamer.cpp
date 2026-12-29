#include "umbra/audio/BgmStreamer.hpp"
#include "umbra/audio/WavLoader.hpp"
#include "umbra/math/Math.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <thread>

#if defined(UMBRA_HAS_OGG) && UMBRA_HAS_OGG
#include <vorbis/vorbisfile.h>
#endif

namespace umbra::audio {

namespace {

inline constexpr std::size_t kMaxBgmFrames = 30u * 60u * 48000u; // 30 minutes @ 48 kHz
inline constexpr uint64_t kPendingValidBit = uint64_t{1} << 63u;

[[nodiscard]] constexpr uint64_t pack_pending_cmd(uint8_t slot_idx, float fade_sec) noexcept {
    const float safe_fade = (fade_sec > 0.0f && fade_sec < 1e6f) ? fade_sec : 0.0f;
    const uint32_t fade_bits = std::bit_cast<uint32_t>(safe_fade);
    return kPendingValidBit | (static_cast<uint64_t>(slot_idx) << 32u) | static_cast<uint64_t>(fade_bits);
}

[[nodiscard]] constexpr uint8_t unpack_pending_slot(uint64_t cmd) noexcept {
    if ((cmd & kPendingValidBit) == 0u) {
        return 0xFFu;
    }
    return static_cast<uint8_t>((cmd >> 32u) & 0xFFu);
}

[[nodiscard]] constexpr float unpack_pending_fade(uint64_t cmd) noexcept {
    const uint32_t fade_bits = static_cast<uint32_t>(cmd & 0xFFFFFFFFu);
    return std::bit_cast<float>(fade_bits);
}

[[nodiscard]] constexpr uint32_t sanitize_bgm_sr(uint32_t sr) noexcept {
    return (sr >= 8000u && sr <= 192000u) ? sr : 48000u;
}

[[nodiscard]] std::vector<float> resample_stereo_linear(
    std::span<const float> src_lr,
    uint32_t src_sr,
    uint32_t dst_sr) {
    const std::size_t src_frames = src_lr.size() / 2u;
    if (src_frames == 0u || src_sr == 0u || dst_sr == 0u || src_sr == dst_sr) {
        return std::vector<float>(src_lr.begin(), src_lr.begin() + static_cast<std::ptrdiff_t>(src_frames * 2u));
    }

    const double ratio = static_cast<double>(src_sr) / static_cast<double>(dst_sr);
    const double scaled =
        static_cast<double>(src_frames) * static_cast<double>(dst_sr) / static_cast<double>(src_sr);
    const std::size_t dst_frames = std::max<std::size_t>(
        1u,
        static_cast<std::size_t>(std::llround(scaled)));

    std::vector<float> out(dst_frames * 2u, 0.0f);
    for (std::size_t i = 0; i < dst_frames; ++i) {
        const double pos = static_cast<double>(i) * ratio;
        const double base = std::floor(pos);
        const std::size_t idx0 = std::min(static_cast<std::size_t>(base), src_frames - 1u);
        const std::size_t idx1 = std::min(idx0 + 1u, src_frames - 1u);
        const float frac = static_cast<float>(pos - base);

        out[i * 2u] = umbra::math::lerp(src_lr[idx0 * 2u], src_lr[idx1 * 2u], frac);
        out[i * 2u + 1u] = umbra::math::lerp(src_lr[idx0 * 2u + 1u], src_lr[idx1 * 2u + 1u], frac);
    }
    return out;
}

[[nodiscard]] std::vector<float> convert_interleaved_to_stereo(
    std::span<const float> src,
    uint16_t channels) {
    if (channels == 0u || src.empty()) {
        return {};
    }
    const std::size_t frames = src.size() / static_cast<std::size_t>(channels);
    std::vector<float> stereo(frames * 2u, 0.0f);
    if (channels == 1u) {
        for (std::size_t i = 0; i < frames; ++i) {
            stereo[i * 2u] = src[i];
            stereo[i * 2u + 1u] = src[i];
        }
    } else if (channels == 2u) {
        std::copy_n(src.data(), frames * 2u, stereo.data());
    } else {
        // Fold multichannel audio cleanly into stereo L/R
        for (std::size_t i = 0; i < frames; ++i) {
            float l = 0.0f;
            float r = 0.0f;
            uint32_t lc = 0u;
            uint32_t rc = 0u;
            for (uint16_t c = 0; c < channels; ++c) {
                const float s = src[i * static_cast<std::size_t>(channels) + c];
                if ((c & 1u) == 0u) {
                    l += s;
                    ++lc;
                } else {
                    r += s;
                    ++rc;
                }
            }
            stereo[i * 2u] = lc > 0u ? (l / static_cast<float>(lc)) : 0.0f;
            stereo[i * 2u + 1u] = rc > 0u ? (r / static_cast<float>(rc)) : stereo[i * 2u];
        }
    }
    return stereo;
}

[[nodiscard]] bool has_extension_ci(std::string_view path, std::string_view ext) noexcept {
    if (path.size() < ext.size()) {
        return false;
    }
    const std::string_view tail = path.substr(path.size() - ext.size());
    for (std::size_t i = 0; i < ext.size(); ++i) {
        const auto a = static_cast<unsigned char>(tail[i]);
        const auto b = static_cast<unsigned char>(ext[i]);
        if (std::tolower(a) != std::tolower(b)) {
            return false;
        }
    }
    return true;
}

void sample_looping_stereo(
    const std::vector<float>& stereo_lr,
    double frame_pos,
    float& out_l,
    float& out_r) noexcept {
    const std::size_t frames = stereo_lr.size() / 2u;
    if (frames == 0u || !std::isfinite(frame_pos) || frame_pos < 0.0) {
        out_l = 0.0f;
        out_r = 0.0f;
        return;
    }

    const double wrapped = std::fmod(frame_pos, static_cast<double>(frames));
    const double safe_pos = wrapped >= 0.0 ? wrapped : 0.0;
    const double base = std::floor(safe_pos);
    const std::size_t idx0 = static_cast<std::size_t>(base) % frames;
    const std::size_t idx1 = (idx0 + 1u) % frames;
    const float frac = static_cast<float>(safe_pos - base);

    out_l = umbra::math::lerp(stereo_lr[idx0 * 2u], stereo_lr[idx1 * 2u], frac);
    out_r = umbra::math::lerp(stereo_lr[idx0 * 2u + 1u], stereo_lr[idx1 * 2u + 1u], frac);
}

[[nodiscard]] std::vector<float> synthesize_gothic_cathedral_loop(uint32_t sample_rate) {
    const uint32_t sr = sanitize_bgm_sr(sample_rate);
    // 4 baroque bars at 120 BPM (2.0 s per bar = 8.0 s exact seamless loop)
    constexpr float kLoopSec = 8.0f;
    const std::size_t total_frames = static_cast<std::size_t>(std::lround(static_cast<float>(sr) * kLoopSec));
    const float inv_sr = 1.0f / static_cast<float>(sr);

    // Progression in D minor: Dm -> Bb -> Gm -> A7 (SoTN gothic castle cadence)
    struct BarChord {
        float pedal_hz;
        std::array<float, 4> organ_hz;
        std::array<float, 8> arp_hz;
    };

    constexpr std::array<BarChord, 4> kProgression = {{
        // Bar 0: D minor
        {
            73.42f,
            {146.83f, 174.61f, 220.00f, 293.66f},
            {293.66f, 349.23f, 440.00f, 587.33f, 523.25f, 440.00f, 349.23f, 440.00f}
        },
        // Bar 1: Bb major
        {
            58.27f,
            {116.54f, 146.83f, 174.61f, 233.08f},
            {233.08f, 293.66f, 349.23f, 466.16f, 587.33f, 466.16f, 349.23f, 293.66f}
        },
        // Bar 2: G minor
        {
            49.00f,
            {98.00f, 116.54f, 146.83f, 196.00f},
            {196.00f, 233.08f, 293.66f, 392.00f, 466.16f, 392.00f, 293.66f, 233.08f}
        },
        // Bar 3: A7 dominant resolving to Dm
        {
            55.00f,
            {110.00f, 138.59f, 164.81f, 196.00f},
            {220.00f, 277.18f, 329.63f, 440.00f, 554.37f, 440.00f, 392.00f, 329.63f}
        }
    }};

    std::vector<float> dry_l(total_frames, 0.0f);
    std::vector<float> dry_r(total_frames, 0.0f);

    constexpr float kBarSec = 2.0f;
    constexpr float kStepSec = 0.125f; // 16th note at 120 BPM (16 steps per bar)

    for (std::size_t i = 0; i < total_frames; ++i) {
        const float t = static_cast<float>(i) * inv_sr;
        const std::size_t bar_idx = std::min<std::size_t>(static_cast<std::size_t>(t / kBarSec), 3u);
        const float bar_t = t - static_cast<float>(bar_idx) * kBarSec;
        const BarChord& chord = kProgression[bar_idx];

        // Smooth bar-level cathedral breath envelope to eliminate chord-change clicks
        const float bar_fade_in = umbra::math::saturate(bar_t / 0.035f);
        const float bar_fade_out = umbra::math::saturate((kBarSec - bar_t) / 0.035f);
        const float organ_env = bar_fade_in * bar_fade_out * (0.85f + 0.15f * std::sin(umbra::math::kTwoPi * 0.5f * bar_t));

        // 1. Deep Pipe Organ Pedal (mono centered)
        const float pedal =
            0.70f * std::sin(umbra::math::kTwoPi * chord.pedal_hz * t) +
            0.25f * std::sin(umbra::math::kTwoPi * (chord.pedal_hz * 2.0f) * t) +
            0.10f * std::sin(umbra::math::kTwoPi * (chord.pedal_hz * 3.0f) * t);

        // 2. Gothic Pipe Organ Chord (subtle stereo detune for wide nave acoustics)
        float organ_l = 0.0f;
        float organ_r = 0.0f;
        for (std::size_t v = 0; v < chord.organ_hz.size(); ++v) {
            const float f = chord.organ_hz[v];
            const float detune = (v & 1u) == 0u ? 0.35f : -0.35f;
            const float fl = f + detune;
            const float fr = f - detune;

            const float pipe_l =
                0.58f * std::sin(umbra::math::kTwoPi * fl * t) +
                0.28f * std::sin(umbra::math::kTwoPi * (fl * 2.0f) * t) +
                0.14f * std::sin(umbra::math::kTwoPi * (fl * 3.0f) * t);
            const float pipe_r =
                0.58f * std::sin(umbra::math::kTwoPi * fr * t) +
                0.28f * std::sin(umbra::math::kTwoPi * (fr * 2.0f) * t) +
                0.14f * std::sin(umbra::math::kTwoPi * (fr * 3.0f) * t);

            organ_l += pipe_l * 0.25f;
            organ_r += pipe_r * 0.25f;
        }

        // 3. Baroque Harpsichord 16th-note Arpeggio (alternating stereo placement)
        const std::size_t step_in_bar = std::min<std::size_t>(static_cast<std::size_t>(bar_t / kStepSec), 15u);
        const float note_t = bar_t - static_cast<float>(step_in_bar) * kStepSec;
        const float arp_freq = chord.arp_hz[step_in_bar % chord.arp_hz.size()];

        const float pluck_attack = umbra::math::saturate(note_t / 0.0025f);
        const float pluck_decay = std::exp(-note_t * 11.5f);
        const float pluck_tail = umbra::math::saturate((kStepSec - note_t) / 0.006f);
        const float arp_env = pluck_attack * pluck_decay * pluck_tail;

        // Harpsichord metallic harmonic spectrum (saw-like rich odd/even upper partials)
        const float bright_decay = std::exp(-note_t * 22.0f);
        const float harp_sample =
            (0.45f * std::sin(umbra::math::kTwoPi * arp_freq * note_t) +
             0.30f * std::sin(umbra::math::kTwoPi * (arp_freq * 2.0f) * note_t) +
             0.18f * std::sin(umbra::math::kTwoPi * (arp_freq * 3.0f) * note_t) * bright_decay +
             0.12f * std::sin(umbra::math::kTwoPi * (arp_freq * 4.0f) * note_t) * bright_decay) *
            arp_env;

        const float arp_pan = ((step_in_bar & 1u) == 0u) ? -0.38f : 0.38f;
        const float arp_angle = (arp_pan + 1.0f) * (umbra::math::kPi * 0.25f);
        const float arp_l = harp_sample * std::cos(arp_angle);
        const float arp_r = harp_sample * std::sin(arp_angle);

        dry_l[i] = pedal * organ_env * 0.28f + organ_l * organ_env * 0.38f + arp_l * 0.44f;
        dry_r[i] = pedal * organ_env * 0.28f + organ_r * organ_env * 0.38f + arp_r * 0.44f;
    }

    // Circular multi-tap stereo cathedral reverb so Bar 3 tail seamlessly wraps into Bar 0
    std::vector<float> stereo(total_frames * 2u, 0.0f);
    constexpr std::array<float, 4> kTapsL = {0.037f, 0.059f, 0.097f, 0.143f};
    constexpr std::array<float, 4> kTapsR = {0.043f, 0.071f, 0.109f, 0.157f};
    constexpr std::array<float, 4> kGains = {0.26f, 0.19f, 0.13f, 0.09f};

    std::array<std::size_t, 4> off_l{};
    std::array<std::size_t, 4> off_r{};
    for (std::size_t k = 0; k < 4u; ++k) {
        off_l[k] = static_cast<std::size_t>(std::lround(static_cast<float>(sr) * kTapsL[k])) % total_frames;
        off_r[k] = static_cast<std::size_t>(std::lround(static_cast<float>(sr) * kTapsR[k])) % total_frames;
    }

    float max_abs = 0.0f;
    for (std::size_t i = 0; i < total_frames; ++i) {
        float wet_l = 0.0f;
        float wet_r = 0.0f;
        for (std::size_t k = 0; k < 4u; ++k) {
            const std::size_t idx_l = (i + total_frames - off_l[k]) % total_frames;
            const std::size_t idx_r = (i + total_frames - off_r[k]) % total_frames;
            wet_l += dry_l[idx_l] * kGains[k];
            wet_r += dry_r[idx_r] * kGains[k];
        }
        const float out_l = dry_l[i] * 0.78f + wet_l * 0.42f;
        const float out_r = dry_r[i] * 0.78f + wet_r * 0.42f;
        stereo[i * 2u] = out_l;
        stereo[i * 2u + 1u] = out_r;
        max_abs = std::max(max_abs, std::max(std::abs(out_l), std::abs(out_r)));
    }

    if (max_abs > 1e-6f) {
        const float norm = 0.84f / max_abs;
        for (float& s : stereo) {
            s = umbra::math::clamp(s * norm, -1.0f, 1.0f);
        }
    }

    return stereo;
}

[[nodiscard]] std::vector<float> synthesize_misty_forest_loop(uint32_t sample_rate) {
    const uint32_t sr = sanitize_bgm_sr(sample_rate);
    // 4 atmospheric bars at 96 BPM (2.5 s/bar -> 10.0 s seamless loop in E minor)
    constexpr float kLoopSec = 10.0f;
    const std::size_t total_frames = static_cast<std::size_t>(std::lround(static_cast<float>(sr) * kLoopSec));
    const float inv_sr = 1.0f / static_cast<float>(sr);

    struct Bar {
        float drone_hz;
        std::array<float, 3> pad_hz;
        std::array<float, 4> bell_hz;
    };
    constexpr std::array<Bar, 4> kBars = {{
        {82.41f, {164.81f, 196.00f, 246.94f}, {329.63f, 392.00f, 493.88f, 392.00f}}, // Em
        {65.41f, {130.81f, 164.81f, 196.00f}, {261.63f, 329.63f, 392.00f, 493.88f}}, // Cmaj7
        {73.42f, {146.83f, 174.61f, 220.00f}, {293.66f, 349.23f, 440.00f, 329.63f}}, // Dm (modal shadow)
        {61.74f, {123.47f, 146.83f, 185.00f}, {246.94f, 329.63f, 369.99f, 293.66f}}  // Bm -> Em
    }};

    std::vector<float> dry_l(total_frames, 0.0f);
    std::vector<float> dry_r(total_frames, 0.0f);
    constexpr float kBarSec = 2.5f;
    constexpr float kBellStep = 0.625f;
    uint32_t rng = 0xF02E5701u;
    float wind_lp = 0.0f;

    for (std::size_t i = 0; i < total_frames; ++i) {
        const float t = static_cast<float>(i) * inv_sr;
        const std::size_t bar_idx = std::min<std::size_t>(static_cast<std::size_t>(t / kBarSec), 3u);
        const float bar_t = t - static_cast<float>(bar_idx) * kBarSec;
        const Bar& bar = kBars[bar_idx];

        const float env_bar = umbra::math::saturate(bar_t / 0.14f) * umbra::math::saturate((kBarSec - bar_t) / 0.14f);
        const float swell = 0.72f + 0.28f * std::sin(umbra::math::kTwoPi * 0.2f * t);

        const float drone =
            (0.65f * std::sin(umbra::math::kTwoPi * bar.drone_hz * t) +
             0.25f * std::sin(umbra::math::kTwoPi * (bar.drone_hz * 1.5f) * t)) * env_bar;

        float pad_l = 0.0f;
        float pad_r = 0.0f;
        for (std::size_t v = 0u; v < bar.pad_hz.size(); ++v) {
            const float f = bar.pad_hz[v];
            const float det = (v & 1u) ? -0.45f : 0.45f;
            pad_l += std::sin(umbra::math::kTwoPi * (f + det) * t) * 0.28f;
            pad_r += std::sin(umbra::math::kTwoPi * (f - det) * t) * 0.28f;
        }
        pad_l *= env_bar * swell;
        pad_r *= env_bar * swell;

        const std::size_t bstep = std::min<std::size_t>(static_cast<std::size_t>(bar_t / kBellStep), 3u);
        const float bt = bar_t - static_cast<float>(bstep) * kBellStep;
        const float bf = bar.bell_hz[bstep];
        const float bell_env = umbra::math::saturate(bt / 0.006f) * std::exp(-bt * 4.5f);
        const float bell = (0.70f * std::sin(umbra::math::kTwoPi * bf * bt) +
                            0.30f * std::sin(umbra::math::kTwoPi * (bf * 2.0f) * bt) * std::exp(-bt * 8.0f)) * bell_env;
        const float bpan = (bstep & 1u) ? 0.35f : -0.35f;
        const float bang = (bpan + 1.0f) * (umbra::math::kPi * 0.25f);

        rng = rng * 1664525u + 1013904223u;
        const float wn = (static_cast<float>(rng >> 8) / 8388608.0f) - 1.0f;
        wind_lp += 0.015f * (wn - wind_lp);
        const float wind = wind_lp * (0.35f + 0.25f * std::sin(umbra::math::kTwoPi * 0.1f * t));

        dry_l[i] = drone * 0.26f + pad_l * 0.36f + bell * std::cos(bang) * 0.34f + wind * 0.18f;
        dry_r[i] = drone * 0.26f + pad_r * 0.36f + bell * std::sin(bang) * 0.34f - wind * 0.14f;
    }

    std::vector<float> stereo(total_frames * 2u, 0.0f);
    constexpr std::array<float, 3> kTapL = {0.061f, 0.113f, 0.197f};
    constexpr std::array<float, 3> kTapR = {0.073f, 0.131f, 0.211f};
    constexpr std::array<float, 3> kGain = {0.28f, 0.20f, 0.14f};
    float max_abs = 0.0f;
    for (std::size_t i = 0; i < total_frames; ++i) {
        float wl = 0.0f, wr = 0.0f;
        for (std::size_t k = 0; k < 3u; ++k) {
            const std::size_t ol = static_cast<std::size_t>(std::lround(static_cast<float>(sr) * kTapL[k])) % total_frames;
            const std::size_t or_ = static_cast<std::size_t>(std::lround(static_cast<float>(sr) * kTapR[k])) % total_frames;
            wl += dry_l[(i + total_frames - ol) % total_frames] * kGain[k];
            wr += dry_r[(i + total_frames - or_) % total_frames] * kGain[k];
        }
        stereo[i * 2u] = dry_l[i] * 0.74f + wl * 0.45f;
        stereo[i * 2u + 1u] = dry_r[i] * 0.74f + wr * 0.45f;
        max_abs = std::max(max_abs, std::max(std::abs(stereo[i * 2u]), std::abs(stereo[i * 2u + 1u])));
    }
    if (max_abs > 1e-6f) {
        const float norm = 0.80f / max_abs;
        for (float& s : stereo) s = umbra::math::clamp(s * norm, -1.0f, 1.0f);
    }
    return stereo;
}

[[nodiscard]] std::vector<float> synthesize_boss_battle_loop(uint32_t sample_rate) {
    const uint32_t sr = sanitize_bgm_sr(sample_rate);
    // 4 urgent Phrygian/Dm bars at 150 BPM (1.6 s/bar -> 6.4 s seamless loop)
    constexpr float kLoopSec = 6.4f;
    const std::size_t total_frames = static_cast<std::size_t>(std::lround(static_cast<float>(sr) * kLoopSec));
    const float inv_sr = 1.0f / static_cast<float>(sr);

    struct BossBar {
        float root_hz;
        std::array<float, 4> brass_hz;
        std::array<float, 8> riff_hz;
    };
    constexpr std::array<BossBar, 4> kBars = {{
        {73.42f, {146.83f, 220.00f, 293.66f, 349.23f}, {146.83f, 155.56f, 220.00f, 146.83f, 293.66f, 220.00f, 155.56f, 146.83f}}, // Dm/Phrygian
        {77.78f, {155.56f, 233.08f, 311.13f, 349.23f}, {155.56f, 174.61f, 233.08f, 155.56f, 311.13f, 233.08f, 174.61f, 155.56f}}, // Eb tension
        {69.30f, {138.59f, 207.65f, 277.18f, 329.63f}, {138.59f, 146.83f, 207.65f, 293.66f, 277.18f, 207.65f, 146.83f, 138.59f}}, // C# tritone push
        {55.00f, {110.00f, 164.81f, 220.00f, 277.18f}, {110.00f, 164.81f, 220.00f, 277.18f, 329.63f, 277.18f, 233.08f, 220.00f}}  // A7 -> Dm
    }};

    std::vector<float> dry_l(total_frames, 0.0f);
    std::vector<float> dry_r(total_frames, 0.0f);
    constexpr float kBarSec = 1.6f;
    constexpr float kStepSec = 0.1f; // 16th note at 150 BPM
    constexpr float kBeatSec = 0.4f;
    float kick_phase = 0.0f;

    for (std::size_t i = 0; i < total_frames; ++i) {
        const float t = static_cast<float>(i) * inv_sr;
        const std::size_t bar_idx = std::min<std::size_t>(static_cast<std::size_t>(t / kBarSec), 3u);
        const float bar_t = t - static_cast<float>(bar_idx) * kBarSec;
        const BossBar& bar = kBars[bar_idx];

        // 1. Driving timpani/kick pulse on every quarter beat (+ double-kick turnaround)
        const float beat_t = std::fmod(bar_t, kBeatSec);
        const float kick_f = 42.0f + 98.0f * std::exp(-beat_t * 28.0f);
        kick_phase += kick_f * inv_sr;
        const float kick = std::sin(umbra::math::kTwoPi * kick_phase) *
                           umbra::math::saturate(beat_t / 0.003f) * std::exp(-beat_t * 14.0f);

        // 2. Low brass pedal ostinato (detuned saw-harmonic stack)
        const float b_env = umbra::math::saturate(bar_t / 0.025f) * umbra::math::saturate((kBarSec - bar_t) / 0.025f);
        float brass_l = 0.0f;
        float brass_r = 0.0f;
        for (std::size_t v = 0; v < bar.brass_hz.size(); ++v) {
            const float f = bar.brass_hz[v];
            const float det = (v & 1u) ? 0.8f : -0.8f;
            brass_l += (0.50f * std::sin(umbra::math::kTwoPi * (f + det) * t) +
                        0.32f * std::sin(umbra::math::kTwoPi * (f + det) * 2.0f * t) +
                        0.18f * std::sin(umbra::math::kTwoPi * (f + det) * 3.0f * t)) * 0.25f;
            brass_r += (0.50f * std::sin(umbra::math::kTwoPi * (f - det) * t) +
                        0.32f * std::sin(umbra::math::kTwoPi * (f - det) * 2.0f * t) +
                        0.18f * std::sin(umbra::math::kTwoPi * (f - det) * 3.0f * t)) * 0.25f;
        }
        brass_l *= b_env;
        brass_r *= b_env;

        // 3. Relentless 16th-note staccato string/harpsichord riff
        const std::size_t step = std::min<std::size_t>(static_cast<std::size_t>(bar_t / kStepSec), 15u);
        const float nt = bar_t - static_cast<float>(step) * kStepSec;
        const float rf = bar.riff_hz[step % bar.riff_hz.size()] * ((step >= 8u) ? 2.0f : 1.0f);
        const float renv = umbra::math::saturate(nt / 0.002f) * std::exp(-nt * 16.0f);
        const float riff = (0.55f * std::sin(umbra::math::kTwoPi * rf * nt) +
                            0.30f * std::sin(umbra::math::kTwoPi * rf * 2.0f * nt) +
                            0.15f * std::sin(umbra::math::kTwoPi * rf * 3.0f * nt)) * renv;
        const float rpan = (step & 1u) ? 0.42f : -0.42f;
        const float rang = (rpan + 1.0f) * (umbra::math::kPi * 0.25f);

        dry_l[i] = std::tanh((kick * 0.50f + brass_l * 0.40f + riff * std::cos(rang) * 0.46f) * 1.15f);
        dry_r[i] = std::tanh((kick * 0.50f + brass_r * 0.40f + riff * std::sin(rang) * 0.46f) * 1.15f);
    }

    std::vector<float> stereo(total_frames * 2u, 0.0f);
    constexpr std::array<float, 3> kTapL = {0.031f, 0.053f, 0.089f};
    constexpr std::array<float, 3> kTapR = {0.037f, 0.061f, 0.101f};
    constexpr std::array<float, 3> kGain = {0.22f, 0.15f, 0.10f};
    float max_abs = 0.0f;
    for (std::size_t i = 0; i < total_frames; ++i) {
        float wl = 0.0f, wr = 0.0f;
        for (std::size_t k = 0; k < 3u; ++k) {
            const std::size_t ol = static_cast<std::size_t>(std::lround(static_cast<float>(sr) * kTapL[k])) % total_frames;
            const std::size_t or_ = static_cast<std::size_t>(std::lround(static_cast<float>(sr) * kTapR[k])) % total_frames;
            wl += dry_l[(i + total_frames - ol) % total_frames] * kGain[k];
            wr += dry_r[(i + total_frames - or_) % total_frames] * kGain[k];
        }
        stereo[i * 2u] = dry_l[i] * 0.82f + wl * 0.34f;
        stereo[i * 2u + 1u] = dry_r[i] * 0.82f + wr * 0.34f;
        max_abs = std::max(max_abs, std::max(std::abs(stereo[i * 2u]), std::abs(stereo[i * 2u + 1u])));
    }
    if (max_abs > 1e-6f) {
        const float norm = 0.86f / max_abs;
        for (float& s : stereo) s = umbra::math::clamp(s * norm, -1.0f, 1.0f);
    }
    return stereo;
}

#if defined(UMBRA_HAS_OGG) && UMBRA_HAS_OGG

struct VorbisFileGuard {
    OggVorbis_File vf{};
    bool opened = false;

    ~VorbisFileGuard() {
        if (opened) {
            ov_clear(&vf);
        }
    }
};

struct MemoryOggCursor {
    const uint8_t* data = nullptr;
    std::size_t size = 0u;
    std::size_t offset = 0u;
};

std::size_t ogg_mem_read(void* ptr, std::size_t size, std::size_t nmemb, void* datasource) noexcept {
    auto* cursor = static_cast<MemoryOggCursor*>(datasource);
    if (cursor == nullptr || size == 0u || nmemb == 0u || cursor->offset >= cursor->size) {
        return 0u;
    }
    const std::size_t remaining = cursor->size - cursor->offset;
    const std::size_t max_items = remaining / size;
    const std::size_t items = std::min(nmemb, max_items);
    const std::size_t bytes_to_copy = items * size;
    if (bytes_to_copy > 0u) {
        std::memcpy(ptr, cursor->data + cursor->offset, bytes_to_copy);
        cursor->offset += bytes_to_copy;
    }
    return items;
}

int ogg_mem_seek(void* datasource, ogg_int64_t offset, int whence) noexcept {
    auto* cursor = static_cast<MemoryOggCursor*>(datasource);
    if (cursor == nullptr) {
        return -1;
    }
    const uint64_t size_u64 = static_cast<uint64_t>(cursor->size);
    uint64_t base_u64 = 0u;
    if (whence == SEEK_SET) {
        base_u64 = 0u;
    } else if (whence == SEEK_CUR) {
        base_u64 = static_cast<uint64_t>(cursor->offset);
    } else if (whence == SEEK_END) {
        base_u64 = size_u64;
    } else {
        return -1;
    }

    const int64_t off_i64 = static_cast<int64_t>(offset);
    uint64_t target_u64 = 0u;
    if (off_i64 >= 0) {
        const uint64_t add = static_cast<uint64_t>(off_i64);
        if (add > size_u64 || base_u64 > size_u64 - add) {
            return -1;
        }
        target_u64 = base_u64 + add;
    } else {
        const uint64_t sub = static_cast<uint64_t>(-(off_i64 + 1)) + 1u;
        if (sub > base_u64) {
            return -1;
        }
        target_u64 = base_u64 - sub;
    }

    cursor->offset = static_cast<std::size_t>(target_u64);
    return 0;
}

long ogg_mem_tell(void* datasource) noexcept {
    auto* cursor = static_cast<MemoryOggCursor*>(datasource);
    if (cursor == nullptr) {
        return -1L;
    }
    constexpr uint64_t kMaxLong = static_cast<uint64_t>(std::numeric_limits<long>::max());
    if (static_cast<uint64_t>(cursor->offset) > kMaxLong) {
        return -1L;
    }
    return static_cast<long>(cursor->offset);
}

[[nodiscard]] std::expected<std::vector<float>, std::string> decode_vorbis_to_stereo(
    OggVorbis_File& vf,
    uint32_t target_sr) {
    vorbis_info* info = ov_info(&vf, -1);
    if (info == nullptr || info->channels <= 0 || info->channels > 8 || info->rate <= 0) {
        return std::unexpected("Invalid OGG Vorbis stream metadata");
    }

    const auto src_channels = static_cast<uint16_t>(info->channels);
    const auto src_rate = static_cast<uint32_t>(info->rate);
    const uint64_t max_src_frames = std::max<uint64_t>(
        1u,
        (static_cast<uint64_t>(kMaxBgmFrames) * static_cast<uint64_t>(src_rate)) /
            static_cast<uint64_t>(std::max<uint32_t>(target_sr, 8000u)));
    const uint64_t max_src_samples = max_src_frames * static_cast<uint64_t>(src_channels);

    std::vector<float> interleaved;
    const ogg_int64_t total_pcm = ov_pcm_total(&vf, -1);
    if (total_pcm > 0) {
        const uint64_t pcm_u64 = static_cast<uint64_t>(total_pcm);
        if (pcm_u64 > max_src_frames) {
            return std::unexpected("OGG Vorbis stream exceeds maximum allowed BGM duration");
        }
        const uint64_t reserve_samples = std::min<uint64_t>(
            pcm_u64 * static_cast<uint64_t>(src_channels),
            4u * 1024u * 1024u);
        interleaved.reserve(static_cast<std::size_t>(reserve_samples));
    }

    std::array<char, 4096> chunk{};
    int current_section = 0;
    int last_section = -1;
    for (;;) {
        const long bytes_read = ov_read(
            &vf,
            chunk.data(),
            static_cast<int>(chunk.size()),
            0, // little-endian
            2, // 16-bit signed
            1, // signed
            &current_section);
        if (bytes_read == 0L) {
            break;
        }
        if (bytes_read == OV_HOLE) {
            continue;
        }
        if (bytes_read < 0L) {
            return std::unexpected("Corrupted OGG Vorbis bitstream during decode");
        }

        if (last_section != current_section) {
            vorbis_info* sec_info = ov_info(&vf, current_section);
            if (sec_info == nullptr ||
                static_cast<uint16_t>(sec_info->channels) != src_channels ||
                static_cast<uint32_t>(sec_info->rate) != src_rate) {
                return std::unexpected("Chained OGG Vorbis stream changed channels or sample rate");
            }
            last_section = current_section;
        }

        const std::size_t sample_count = static_cast<std::size_t>(bytes_read) / 2u;
        if (static_cast<uint64_t>(interleaved.size()) + static_cast<uint64_t>(sample_count) > max_src_samples) {
            return std::unexpected("OGG Vorbis stream exceeds maximum allowed decoded sample limit");
        }
        for (std::size_t i = 0; i < sample_count; ++i) {
            const uint8_t lo = static_cast<uint8_t>(chunk[i * 2u]);
            const uint8_t hi = static_cast<uint8_t>(chunk[i * 2u + 1u]);
            const auto u16 = static_cast<uint16_t>(
                static_cast<uint16_t>(lo) | static_cast<uint16_t>(static_cast<uint16_t>(hi) << 8u));
            const auto s16 = static_cast<int16_t>(u16);
            interleaved.push_back(umbra::math::clamp(static_cast<float>(s16) * (1.0f / 32768.0f), -1.0f, 1.0f));
        }
    }

    if (interleaved.empty()) {
        return std::unexpected("OGG Vorbis stream contained zero audio samples");
    }

    std::vector<float> stereo = convert_interleaved_to_stereo(interleaved, src_channels);
    if (src_rate != target_sr) {
        stereo = resample_stereo_linear(stereo, src_rate, target_sr);
    }
    if ((stereo.size() / 2u) > kMaxBgmFrames) {
        return std::unexpected("Decoded OGG Vorbis stereo buffer exceeds maximum allowed BGM frames");
    }
    return stereo;
}

#endif

} // namespace

BgmStreamer::BgmStreamer(uint32_t target_sample_rate)
    : target_sample_rate_(sanitize_bgm_sr(target_sample_rate)) {}

uint8_t BgmStreamer::acquire_free_slot() const noexcept {
    // Snapshot in reverse order of RT handoff transitions (pending -> claimed -> active -> fadeout)
    // so a slot transitioning between states can never slip past all four observations.
    for (int attempt = 0; attempt < 256; ++attempt) {
        const uint8_t pending = unpack_pending_slot(pending_cmd_.load(std::memory_order_acquire));
        const uint8_t claimed = rt_claimed_slot_.load(std::memory_order_seq_cst);
        const uint8_t active = rt_active_slot_.load(std::memory_order_acquire);
        const uint8_t fadeout = rt_fadeout_slot_.load(std::memory_order_acquire);

        for (uint8_t i = 0u; i < kSlotCount; ++i) {
            if (i != pending && i != claimed && i != active && i != fadeout) {
                return i;
            }
        }
        // Only reachable during the brief nanosecond window while RT holds rt_claimed_slot_
        std::this_thread::yield();
    }
    return kInvalidSlot;
}

void BgmStreamer::publish_slot(
    uint8_t slot_idx,
    std::vector<float>&& stereo_lr,
    uint32_t sample_rate,
    std::string_view name,
    float crossfade_sec) {
    if (slot_idx >= kSlotCount) {
        return;
    }

    slots_[slot_idx].stereo_lr = std::move(stereo_lr);
    slots_[slot_idx].sample_rate = sanitize_bgm_sr(sample_rate);
    current_track_name_ = std::string(name);

    const float safe_fade = (std::isfinite(crossfade_sec) && crossfade_sec > 0.0f) ? crossfade_sec : 0.0f;
    const uint64_t cmd = pack_pending_cmd(slot_idx, safe_fade);

    stop_requested_.store(false, std::memory_order_release);
    has_loaded_track_.store(!slots_[slot_idx].stereo_lr.empty(), std::memory_order_release);
    pending_cmd_.store(cmd, std::memory_order_release);
}

std::expected<void, std::string> BgmStreamer::load_ogg_file(
    const std::string& path,
    float crossfade_sec) {
#if defined(UMBRA_HAS_OGG) && UMBRA_HAS_OGG
    VorbisFileGuard guard{};
    if (ov_fopen(path.c_str(), &guard.vf) != 0) {
        return std::unexpected("Failed to open OGG Vorbis file: " + path);
    }
    guard.opened = true;

    auto decoded = decode_vorbis_to_stereo(guard.vf, target_sample_rate_);
    if (!decoded.has_value()) {
        return std::unexpected(decoded.error());
    }

    const uint8_t slot = acquire_free_slot();
    if (slot == kInvalidSlot) {
        return std::unexpected("No free BGM slot available during active RT handoff");
    }
    publish_slot(slot, std::move(*decoded), target_sample_rate_, path, crossfade_sec);
    return {};
#else
    (void)path;
    (void)crossfade_sec;
    return std::unexpected("OGG Vorbis support is disabled (built with UMBRA_HAS_OGG=0)");
#endif
}

std::expected<void, std::string> BgmStreamer::load_ogg_from_memory(
    std::span<const uint8_t> bytes,
    std::string_view name,
    float crossfade_sec) {
#if defined(UMBRA_HAS_OGG) && UMBRA_HAS_OGG
    if (bytes.empty()) {
        return std::unexpected("OGG Vorbis memory buffer is empty");
    }

    MemoryOggCursor cursor{bytes.data(), bytes.size(), 0u};
    ov_callbacks callbacks{};
    callbacks.read_func = &ogg_mem_read;
    callbacks.seek_func = &ogg_mem_seek;
    callbacks.close_func = nullptr;
    callbacks.tell_func = &ogg_mem_tell;

    VorbisFileGuard guard{};
    if (ov_open_callbacks(&cursor, &guard.vf, nullptr, 0L, callbacks) != 0) {
        return std::unexpected("Failed to open OGG Vorbis stream from memory");
    }
    guard.opened = true;

    auto decoded = decode_vorbis_to_stereo(guard.vf, target_sample_rate_);
    if (!decoded.has_value()) {
        return std::unexpected(decoded.error());
    }

    const uint8_t slot = acquire_free_slot();
    if (slot == kInvalidSlot) {
        return std::unexpected("No free BGM slot available during active RT handoff");
    }
    publish_slot(slot, std::move(*decoded), target_sample_rate_, name, crossfade_sec);
    return {};
#else
    (void)bytes;
    (void)name;
    (void)crossfade_sec;
    return std::unexpected("OGG Vorbis support is disabled (built with UMBRA_HAS_OGG=0)");
#endif
}

std::expected<void, std::string> BgmStreamer::load_wav_file(
    const std::string& path,
    float crossfade_sec) {
    auto clip = umbra::audio::load_wav_file(path, target_sample_rate_, false);
    if (!clip.has_value()) {
        return std::unexpected(clip.error());
    }
    if (clip->samples.empty()) {
        return std::unexpected("WAV BGM file contains zero samples: " + path);
    }

    std::vector<float> stereo = convert_interleaved_to_stereo(clip->samples, clip->channels);
    if ((stereo.size() / 2u) > kMaxBgmFrames) {
        return std::unexpected("WAV BGM file exceeds maximum allowed duration: " + path);
    }
    const uint8_t slot = acquire_free_slot();
    if (slot == kInvalidSlot) {
        return std::unexpected("No free BGM slot available during active RT handoff");
    }
    publish_slot(slot, std::move(stereo), clip->sample_rate, path, crossfade_sec);
    return {};
}

std::expected<void, std::string> BgmStreamer::load_file(
    const std::string& path,
    float crossfade_sec) {
    if (has_extension_ci(path, ".ogg")) {
        return load_ogg_file(path, crossfade_sec);
    }
    if (has_extension_ci(path, ".wav")) {
        return load_wav_file(path, crossfade_sec);
    }
    return std::unexpected("Unsupported BGM format (expected .ogg or .wav): " + path);
}

void BgmStreamer::load_procedural_cathedral_bgm(
    uint32_t sample_rate,
    float crossfade_sec) {
    const uint32_t sr = sanitize_bgm_sr(sample_rate);
    std::vector<float> stereo = synthesize_gothic_cathedral_loop(sr);
    if (sr != target_sample_rate_) {
        stereo = resample_stereo_linear(stereo, sr, target_sample_rate_);
    }

    const uint8_t slot = acquire_free_slot();
    if (slot == kInvalidSlot) {
        return;
    }
    publish_slot(
        slot,
        std::move(stereo),
        target_sample_rate_,
        "Procedural: Gothic Cathedral (Dm)",
        crossfade_sec);
}

std::expected<void, std::string> BgmStreamer::crossfade_to_track(
    const std::string& path,
    float crossfade_sec) {
    return load_file(path, crossfade_sec);
}

void BgmStreamer::crossfade_to_track(
    std::span<const float> stereo_lr,
    uint32_t sample_rate,
    std::string_view name,
    float crossfade_sec) {
    const uint32_t sr = sanitize_bgm_sr(sample_rate);
    std::vector<float> stereo = resample_stereo_linear(stereo_lr, sr, target_sample_rate_);
    if ((stereo.size() / 2u) > kMaxBgmFrames) {
        return;
    }
    const uint8_t slot = acquire_free_slot();
    if (slot == kInvalidSlot) {
        return;
    }
    publish_slot(slot, std::move(stereo), target_sample_rate_, name, crossfade_sec);
}

void BgmStreamer::crossfade_to_procedural_cathedral(
    float crossfade_sec,
    uint32_t sample_rate) {
    load_procedural_cathedral_bgm(sample_rate, crossfade_sec);
}

void BgmStreamer::load_procedural_forest_bgm(
    uint32_t sample_rate,
    float crossfade_sec) {
    const uint32_t sr = sanitize_bgm_sr(sample_rate);
    std::vector<float> stereo = synthesize_misty_forest_loop(sr);
    if (sr != target_sample_rate_) {
        stereo = resample_stereo_linear(stereo, sr, target_sample_rate_);
    }

    const uint8_t slot = acquire_free_slot();
    if (slot == kInvalidSlot) {
        return;
    }
    publish_slot(
        slot,
        std::move(stereo),
        target_sample_rate_,
        "Procedural: Misty Forest (Em)",
        crossfade_sec);
}

void BgmStreamer::load_procedural_boss_bgm(
    uint32_t sample_rate,
    float crossfade_sec) {
    const uint32_t sr = sanitize_bgm_sr(sample_rate);
    std::vector<float> stereo = synthesize_boss_battle_loop(sr);
    if (sr != target_sample_rate_) {
        stereo = resample_stereo_linear(stereo, sr, target_sample_rate_);
    }

    const uint8_t slot = acquire_free_slot();
    if (slot == kInvalidSlot) {
        return;
    }
    publish_slot(
        slot,
        std::move(stereo),
        target_sample_rate_,
        "Procedural: Boss Vanguard (Dm Phrygian)",
        crossfade_sec);
}

void BgmStreamer::crossfade_to_procedural_forest(
    float crossfade_sec,
    uint32_t sample_rate) {
    load_procedural_forest_bgm(sample_rate, crossfade_sec);
}

void BgmStreamer::crossfade_to_procedural_boss(
    float crossfade_sec,
    uint32_t sample_rate) {
    load_procedural_boss_bgm(sample_rate, crossfade_sec);
}

void BgmStreamer::set_volume(float volume) noexcept {
    const float safe_vol = std::isfinite(volume) ? umbra::math::clamp(volume, 0.0f, 1.5f) : 0.55f;
    target_volume_.store(safe_vol, std::memory_order_relaxed);
}

void BgmStreamer::stop() noexcept {
    stop_requested_.store(true, std::memory_order_release);
    pending_cmd_.store(kNoPendingCmd, std::memory_order_release);
    has_loaded_track_.store(false, std::memory_order_release);
}

bool BgmStreamer::is_playing() const noexcept {
    if (paused_.load(std::memory_order_acquire) || stop_requested_.load(std::memory_order_acquire)) {
        return false;
    }
    return has_loaded_track_.load(std::memory_order_acquire) ||
           rt_active_slot_.load(std::memory_order_acquire) != kInvalidSlot;
}

void BgmStreamer::mix_additive_stereo(
    std::span<float> interleaved_lr,
    uint32_t sample_rate) noexcept {
    const std::size_t frame_count = interleaved_lr.size() / 2u;
    if (frame_count == 0u || sample_rate == 0u) {
        return;
    }

    if (stop_requested_.load(std::memory_order_acquire)) {
        rt_claimed_slot_.store(kInvalidSlot, std::memory_order_release);
        rt_active_slot_.store(kInvalidSlot, std::memory_order_release);
        rt_fadeout_slot_.store(kInvalidSlot, std::memory_order_release);
        rt_active_frame_ = 0.0;
        rt_fadeout_frame_ = 0.0;
        rt_fade_progress_ = 1.0f;
        rt_fade_duration_ = 0.0f;
        return;
    }

    // Consume pending track swap / crossfade published by main thread (lock-free, UAF-safe):
    // 1) Advertise candidate slot in rt_claimed_slot_ (seq_cst) before clearing pending_cmd_.
    // 2) Atomically claim via CAS; only clear rt_claimed_slot_ AFTER promoting active/fadeout slots.
    uint64_t cmd = pending_cmd_.load(std::memory_order_acquire);
    if (cmd != kNoPendingCmd) {
        const uint8_t next_slot = unpack_pending_slot(cmd);
        const float fade_sec = unpack_pending_fade(cmd);
        rt_claimed_slot_.store(next_slot, std::memory_order_seq_cst);

        if (pending_cmd_.compare_exchange_strong(
                cmd,
                kNoPendingCmd,
                std::memory_order_acq_rel,
                std::memory_order_acquire)) {
            if (!stop_requested_.load(std::memory_order_acquire)) {
                const uint8_t prev_active = rt_active_slot_.load(std::memory_order_relaxed);
                if (next_slot < kSlotCount && !slots_[next_slot].stereo_lr.empty()) {
                    if (fade_sec > 1e-3f && prev_active < kSlotCount && prev_active != next_slot &&
                        !slots_[prev_active].stereo_lr.empty()) {
                        rt_fadeout_slot_.store(prev_active, std::memory_order_release);
                        rt_fadeout_frame_ = rt_active_frame_;
                        rt_fade_duration_ = fade_sec;
                        rt_fade_progress_ = 0.0f;
                    } else {
                        rt_fadeout_slot_.store(kInvalidSlot, std::memory_order_release);
                        rt_fade_duration_ = 0.0f;
                        rt_fade_progress_ = 1.0f;
                    }
                    rt_active_slot_.store(next_slot, std::memory_order_release);
                    rt_active_frame_ = 0.0;
                }
            }
        }
        rt_claimed_slot_.store(kInvalidSlot, std::memory_order_release);
    }

    if (paused_.load(std::memory_order_acquire)) {
        return;
    }

    const uint8_t active_idx = rt_active_slot_.load(std::memory_order_relaxed);
    if (active_idx >= kSlotCount || slots_[active_idx].stereo_lr.empty()) {
        return;
    }

    const uint8_t fadeout_idx = rt_fadeout_slot_.load(std::memory_order_relaxed);
    const bool has_fadeout = (fadeout_idx < kSlotCount && !slots_[fadeout_idx].stereo_lr.empty());

    const TrackSlot& active_slot = slots_[active_idx];
    const double active_frames = static_cast<double>(active_slot.stereo_lr.size() / 2u);
    const double active_step = static_cast<double>(active_slot.sample_rate) / static_cast<double>(sample_rate);

    double fadeout_frames = 0.0;
    double fadeout_step = 1.0;
    if (has_fadeout) {
        fadeout_frames = static_cast<double>(slots_[fadeout_idx].stereo_lr.size() / 2u);
        fadeout_step = static_cast<double>(slots_[fadeout_idx].sample_rate) / static_cast<double>(sample_rate);
    }

    const float inv_sr = 1.0f / static_cast<float>(sample_rate);
    const float vol_target = target_volume_.load(std::memory_order_relaxed);
    const float vol_ramp = umbra::math::saturate(inv_sr / 0.008f);
    const float fade_inc = (rt_fade_duration_ > 1e-4f) ? (inv_sr / rt_fade_duration_) : 1.0f;

    float cur_vol = rt_smoothed_vol_;
    float fade_t = rt_fade_progress_;

    for (std::size_t f = 0; f < frame_count; ++f) {
        cur_vol += (vol_target - cur_vol) * vol_ramp;

        float in_l = 0.0f;
        float in_r = 0.0f;
        sample_looping_stereo(active_slot.stereo_lr, rt_active_frame_, in_l, in_r);

        rt_active_frame_ += active_step;
        if (rt_active_frame_ >= active_frames && active_frames > 0.0) {
            rt_active_frame_ = std::fmod(rt_active_frame_, active_frames);
        }

        float mix_l = in_l;
        float mix_r = in_r;

        if (has_fadeout && fade_t < 1.0f) {
            float out_l = 0.0f;
            float out_r = 0.0f;
            sample_looping_stereo(slots_[fadeout_idx].stereo_lr, rt_fadeout_frame_, out_l, out_r);

            rt_fadeout_frame_ += fadeout_step;
            if (rt_fadeout_frame_ >= fadeout_frames && fadeout_frames > 0.0) {
                rt_fadeout_frame_ = std::fmod(rt_fadeout_frame_, fadeout_frames);
            }

            // Equal-power crossfade curve
            const float angle = fade_t * (umbra::math::kPi * 0.5f);
            const float gain_in = std::sin(angle);
            const float gain_out = std::cos(angle);
            mix_l = in_l * gain_in + out_l * gain_out;
            mix_r = in_r * gain_in + out_r * gain_out;

            fade_t = std::min(1.0f, fade_t + fade_inc);
        }

        interleaved_lr[f * 2u] += mix_l * cur_vol;
        interleaved_lr[f * 2u + 1u] += mix_r * cur_vol;
    }

    rt_smoothed_vol_ = cur_vol;
    rt_fade_progress_ = fade_t;
    if (has_fadeout && fade_t >= 1.0f) {
        rt_fadeout_slot_.store(kInvalidSlot, std::memory_order_release);
        rt_fadeout_frame_ = 0.0;
        rt_fade_duration_ = 0.0f;
    }
}

} // namespace umbra::audio
