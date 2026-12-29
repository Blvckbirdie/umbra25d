#include "umbra/audio/AudioMixerGraph.hpp"

#include <algorithm>
#include <cmath>

namespace umbra::audio {
namespace {

constexpr float kTwoPi = 6.28318530717958647692f;

[[nodiscard]] std::size_t bus_idx(AudioBusId b) noexcept {
    return static_cast<std::size_t>(b);
}

} // namespace

ReverbParams ReverbParams::from_preset(ReverbPreset preset) noexcept {
    switch (preset) {
        case ReverbPreset::Dry:       return {0.0f, 0.5f, 0.0f, 1.0f};
        case ReverbPreset::Forest:    return {0.42f, 0.65f, 0.14f, 0.96f};
        case ReverbPreset::Cathedral: return {0.88f, 0.28f, 0.36f, 0.86f};
        case ReverbPreset::Cave:      return {0.78f, 0.42f, 0.40f, 0.82f};
        case ReverbPreset::Crypt:     return {0.68f, 0.50f, 0.30f, 0.88f};
    }
    return {};
}

StereoReverb::StereoReverb() noexcept {
    constexpr std::array<std::size_t, kCombCount> kCombLensL{1116u, 1188u, 1277u, 1356u};
    constexpr std::array<std::size_t, kCombCount> kCombLensR{1139u, 1211u, 1300u, 1379u};
    constexpr std::array<std::size_t, kAllpassCount> kApLensL{556u, 441u};
    constexpr std::array<std::size_t, kAllpassCount> kApLensR{579u, 464u};
    for (std::size_t i = 0u; i < kCombCount; ++i) {
        comb_l_[i].len = kCombLensL[i];
        comb_r_[i].len = kCombLensR[i];
    }
    for (std::size_t i = 0u; i < kAllpassCount; ++i) {
        ap_l_[i].len = kApLensL[i];
        ap_r_[i].len = kApLensR[i];
    }
}

void StereoReverb::set_params(const ReverbParams& params) noexcept {
    params_.room_size = std::clamp(params.room_size, 0.0f, 0.98f);
    params_.damping = std::clamp(params.damping, 0.0f, 0.95f);
    params_.wet = std::clamp(params.wet, 0.0f, 1.0f);
    params_.dry = std::clamp(params.dry, 0.0f, 1.0f);
}

void StereoReverb::reset() noexcept {
    for (auto& c : comb_l_) { c.buf.fill(0.0f); c.idx = 0u; c.filter_store = 0.0f; }
    for (auto& c : comb_r_) { c.buf.fill(0.0f); c.idx = 0u; c.filter_store = 0.0f; }
    for (auto& a : ap_l_) { a.buf.fill(0.0f); a.idx = 0u; }
    for (auto& a : ap_r_) { a.buf.fill(0.0f); a.idx = 0u; }
}

void StereoReverb::process_inplace(std::span<float> interleaved_lr) noexcept {
    if (params_.wet <= 1e-4f) return;
    const float feedback = params_.room_size * 0.92f;
    const float damp1 = params_.damping;
    const float damp2 = 1.0f - damp1;

    for (std::size_t i = 0u; i + 1u < interleaved_lr.size(); i += 2u) {
        const float in_l = interleaved_lr[i + 0u];
        const float in_r = interleaved_lr[i + 1u];
        const float mono = (in_l + in_r) * 0.25f;

        float out_l = 0.0f;
        float out_r = 0.0f;
        for (std::size_t c = 0u; c < kCombCount; ++c) {
            auto& cl = comb_l_[c];
            const float yl = cl.buf[cl.idx];
            cl.filter_store = yl * damp2 + cl.filter_store * damp1;
            cl.buf[cl.idx] = mono + cl.filter_store * feedback;
            if (++cl.idx >= cl.len) cl.idx = 0u;
            out_l += yl;

            auto& cr = comb_r_[c];
            const float yr = cr.buf[cr.idx];
            cr.filter_store = yr * damp2 + cr.filter_store * damp1;
            cr.buf[cr.idx] = mono + cr.filter_store * feedback;
            if (++cr.idx >= cr.len) cr.idx = 0u;
            out_r += yr;
        }
        for (std::size_t a = 0u; a < kAllpassCount; ++a) {
            auto& al = ap_l_[a];
            const float buf_out_l = al.buf[al.idx];
            al.buf[al.idx] = out_l + buf_out_l * 0.5f;
            out_l = buf_out_l - out_l;
            if (++al.idx >= al.len) al.idx = 0u;

            auto& ar = ap_r_[a];
            const float buf_out_r = ar.buf[ar.idx];
            ar.buf[ar.idx] = out_r + buf_out_r * 0.5f;
            out_r = buf_out_r - out_r;
            if (++ar.idx >= ar.len) ar.idx = 0u;
        }

        interleaved_lr[i + 0u] = in_l * params_.dry + out_l * params_.wet;
        interleaved_lr[i + 1u] = in_r * params_.dry + out_r * params_.wet;
    }
}

AudioMixerGraph::AudioMixerGraph() noexcept {
    buses_[bus_idx(AudioBusId::Sfx)].reverb_send = 0.22f;
    buses_[bus_idx(AudioBusId::Voice)].reverb_send = 0.18f;
    buses_[bus_idx(AudioBusId::Ambience)].reverb_send = 0.35f;
    reverb_.set_preset(ReverbPreset::Cathedral);
    reverb_bus_lr_.resize(4096u, 0.0f);
}

void AudioMixerGraph::set_bus_gain(AudioBusId bus, float gain) noexcept {
    buses_[bus_idx(bus)].gain = std::clamp(gain, 0.0f, 2.0f);
}
void AudioMixerGraph::set_bus_mute(AudioBusId bus, bool mute) noexcept {
    buses_[bus_idx(bus)].mute = mute;
}
void AudioMixerGraph::set_bus_solo(AudioBusId bus, bool solo) noexcept {
    buses_[bus_idx(bus)].solo = solo;
}
void AudioMixerGraph::set_bus_reverb_send(AudioBusId bus, float send) noexcept {
    buses_[bus_idx(bus)].reverb_send = std::clamp(send, 0.0f, 1.0f);
}
void AudioMixerGraph::set_bus_occlusion_lowpass(AudioBusId bus, float cutoff_hz) noexcept {
    buses_[bus_idx(bus)].lowpass_cutoff_hz = std::clamp(cutoff_hz, 80.0f, 20000.0f);
}
const BusState& AudioMixerGraph::bus_state(AudioBusId bus) const noexcept {
    return buses_[bus_idx(bus)];
}

void AudioMixerGraph::trigger_music_duck(float target_gain_mult, float hold_sec) noexcept {
    duck_target_ = std::clamp(target_gain_mult, 0.0f, 1.0f);
    duck_hold_sec_ = std::max(0.0f, hold_sec);
}

void AudioMixerGraph::process_master(
    std::array<std::span<const float>, static_cast<std::size_t>(AudioBusId::Count)> bus_inputs_lr,
    std::span<float> out_master_lr,
    uint32_t sample_rate) noexcept {
    const std::size_t n = out_master_lr.size();
    std::fill(out_master_lr.begin(), out_master_lr.end(), 0.0f);
    if (n == 0u) return;

    const std::size_t rev_n = std::min(n, reverb_bus_lr_.size());
    std::fill_n(reverb_bus_lr_.data(), rev_n, 0.0f);

    bool any_solo = false;
    for (std::size_t b = 1u; b < buses_.size(); ++b) {
        if (buses_[b].solo) { any_solo = true; break; }
    }

    const float sr = static_cast<float>(std::max(8000u, sample_rate));
    const float block_sec = static_cast<float>(n / 2u) / sr;
    if (duck_hold_sec_ > 0.0f) {
        duck_hold_sec_ = std::max(0.0f, duck_hold_sec_ - block_sec);
        duck_current_ += (duck_target_ - duck_current_) * 0.35f;
    } else {
        duck_current_ += (1.0f - duck_current_) * 0.15f;
    }

    for (std::size_t b = 1u; b < buses_.size(); ++b) {
        auto& st = buses_[b];
        st.last_peak_l = 0.0f;
        st.last_peak_r = 0.0f;
        st.last_rms = 0.0f;
        const auto in = bus_inputs_lr[b];
        if (in.empty()) continue;
        if (st.mute || (any_solo && !st.solo)) continue;

        const float duck = (b == bus_idx(AudioBusId::Music)) ? duck_current_ : 1.0f;
        const float eff_gain = st.gain * duck;
        const float alpha_lp = (st.lowpass_cutoff_hz >= 19000.0f)
            ? 1.0f
            : std::clamp(1.0f - std::exp(-kTwoPi * st.lowpass_cutoff_hz / sr), 0.01f, 1.0f);

        double sq_sum = 0.0;
        const std::size_t lim = std::min(n, in.size());
        for (std::size_t i = 0u; i + 1u < lim; i += 2u) {
            lp_l_[b] += alpha_lp * (in[i + 0u] * eff_gain - lp_l_[b]);
            lp_r_[b] += alpha_lp * (in[i + 1u] * eff_gain - lp_r_[b]);
            const float sl = lp_l_[b];
            const float sr_s = lp_r_[b];
            out_master_lr[i + 0u] += sl;
            out_master_lr[i + 1u] += sr_s;
            if (st.reverb_send > 1e-4f && i + 1u < rev_n) {
                reverb_bus_lr_[i + 0u] += sl * st.reverb_send;
                reverb_bus_lr_[i + 1u] += sr_s * st.reverb_send;
            }
            st.last_peak_l = std::max(st.last_peak_l, std::fabs(sl));
            st.last_peak_r = std::max(st.last_peak_r, std::fabs(sr_s));
            sq_sum += static_cast<double>(sl * sl + sr_s * sr_s);
        }
        st.last_rms = static_cast<float>(std::sqrt(sq_sum / static_cast<double>(std::max<std::size_t>(1u, lim))));
    }

    // Apply shared reverb send
    reverb_.process_inplace({reverb_bus_lr_.data(), rev_n});
    const float master_gain = buses_[0].mute ? 0.0f : buses_[0].gain;
    float peak_l = 0.0f, peak_r = 0.0f;
    double m_sq = 0.0;
    for (std::size_t i = 0u; i + 1u < n; i += 2u) {
        const float rev_l = (i < rev_n) ? reverb_bus_lr_[i + 0u] : 0.0f;
        const float rev_r = (i + 1u < rev_n) ? reverb_bus_lr_[i + 1u] : 0.0f;
        const float ol = std::clamp((out_master_lr[i + 0u] + rev_l) * master_gain, -1.0f, 1.0f);
        const float or_s = std::clamp((out_master_lr[i + 1u] + rev_r) * master_gain, -1.0f, 1.0f);
        out_master_lr[i + 0u] = ol;
        out_master_lr[i + 1u] = or_s;
        peak_l = std::max(peak_l, std::fabs(ol));
        peak_r = std::max(peak_r, std::fabs(or_s));
        m_sq += static_cast<double>(ol * ol + or_s * or_s);
    }
    buses_[0].last_peak_l = peak_l;
    buses_[0].last_peak_r = peak_r;
    buses_[0].last_rms = static_cast<float>(std::sqrt(m_sq / static_cast<double>(std::max<std::size_t>(1u, n))));
}

StreamingRingBuffer::StreamingRingBuffer(std::size_t capacity_floats)
    : buffer_(std::max<std::size_t>(256u, capacity_floats), 0.0f) {}

std::size_t StreamingRingBuffer::write(std::span<const float> samples) noexcept {
    const std::size_t to_write = std::min(samples.size(), writable());
    for (std::size_t i = 0u; i < to_write; ++i) {
        buffer_[write_pos_] = samples[i];
        write_pos_ = (write_pos_ + 1u) % buffer_.size();
    }
    count_ += to_write;
    return to_write;
}

std::size_t StreamingRingBuffer::read(std::span<float> out) noexcept {
    const std::size_t to_read = std::min(out.size(), readable());
    for (std::size_t i = 0u; i < to_read; ++i) {
        out[i] = buffer_[read_pos_];
        read_pos_ = (read_pos_ + 1u) % buffer_.size();
    }
    count_ -= to_read;
    return to_read;
}

void StreamingRingBuffer::clear() noexcept {
    read_pos_ = 0u;
    write_pos_ = 0u;
    count_ = 0u;
}

} // namespace umbra::audio
