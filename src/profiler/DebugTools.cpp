#include "umbra/profiler/DebugTools.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <queue>
#include <sstream>
#include <unordered_map>

namespace umbra::profiler {
namespace {

void blend_px(std::span<uint8_t> rgb8, int32_t w, int32_t h, int32_t x, int32_t y, uint8_t r, uint8_t g, uint8_t b, float a) noexcept {
    if (x < 0 || x >= w || y < 0 || y >= h) return;
    const float sa = std::clamp(a, 0.0f, 1.0f);
    const float inv = 1.0f - sa;
    const std::size_t idx = (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 3u;
    if (idx + 3u > rgb8.size()) return;
    rgb8[idx + 0u] = static_cast<uint8_t>(std::clamp(rgb8[idx + 0u] * inv + r * sa, 0.0f, 255.0f));
    rgb8[idx + 1u] = static_cast<uint8_t>(std::clamp(rgb8[idx + 1u] * inv + g * sa, 0.0f, 255.0f));
    rgb8[idx + 2u] = static_cast<uint8_t>(std::clamp(rgb8[idx + 2u] * inv + b * sa, 0.0f, 255.0f));
}

void draw_line(std::span<uint8_t> rgb8, int32_t w, int32_t h, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint8_t r, uint8_t g, uint8_t b, float a) noexcept {
    const int32_t dx = std::abs(x1 - x0);
    const int32_t sx = x0 < x1 ? 1 : -1;
    const int32_t dy = -std::abs(y1 - y0);
    const int32_t sy = y0 < y1 ? 1 : -1;
    int32_t err = dx + dy;
    int32_t guard = 0;
    while (guard++ < 16384) {
        blend_px(rgb8, w, h, x0, y0, r, g, b, a);
        if (x0 == x1 && y0 == y1) break;
        const int32_t e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void draw_box(std::span<uint8_t> rgb8, int32_t w, int32_t h, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint8_t r, uint8_t g, uint8_t b, bool fill) noexcept {
    const int32_t lx0 = std::min(x0, x1);
    const int32_t ly0 = std::min(y0, y1);
    const int32_t lx1 = std::max(x0, x1);
    const int32_t ly1 = std::max(y0, y1);
    if (fill) {
        const int32_t fy0 = std::max(0, ly0);
        const int32_t fy1 = std::min(h - 1, ly1);
        const int32_t fx0 = std::max(0, lx0);
        const int32_t fx1 = std::min(w - 1, lx1);
        for (int32_t y = fy0; y <= fy1; ++y) {
            for (int32_t x = fx0; x <= fx1; ++x) {
                blend_px(rgb8, w, h, x, y, r, g, b, 0.22f);
            }
        }
    }
    draw_line(rgb8, w, h, lx0, ly0, lx1, ly0, r, g, b, 0.92f);
    draw_line(rgb8, w, h, lx0, ly1, lx1, ly1, r, g, b, 0.92f);
    draw_line(rgb8, w, h, lx0, ly0, lx0, ly1, r, g, b, 0.92f);
    draw_line(rgb8, w, h, lx1, ly0, lx1, ly1, r, g, b, 0.92f);
}

template <typename T>
void append_pod(std::vector<uint8_t>& out, const T& v) {
    const auto* ptr = reinterpret_cast<const uint8_t*>(&v);
    out.insert(out.end(), ptr, ptr + sizeof(T));
}

template <typename T>
bool read_pod(std::span<const uint8_t> in, std::size_t& off, T& v) noexcept {
    if (off + sizeof(T) > in.size()) return false;
    std::memcpy(&v, in.data() + off, sizeof(T));
    off += sizeof(T);
    return true;
}

} // namespace

// ============================================================================
// FrameGraphProfiler
// ============================================================================

void FrameGraphProfiler::begin_frame(uint64_t frame_index) {
    frame_index_ = frame_index;
    current_passes_.clear();
}

void FrameGraphProfiler::record_pass(FramePassDesc pass) {
    current_passes_.push_back(std::move(pass));
}

void FrameGraphProfiler::end_frame(double total_cpu_ms, double total_gpu_ms) {
    last_passes_ = std::move(current_passes_);
    current_passes_.clear();
    last_total_cpu_ms_ = total_cpu_ms;
    last_total_gpu_ms_ = total_gpu_ms;
    if (history_cpu_ms_.size() >= kHistorySize) {
        history_cpu_ms_.erase(history_cpu_ms_.begin());
    }
    if (history_gpu_ms_.size() >= kHistorySize) {
        history_gpu_ms_.erase(history_gpu_ms_.begin());
    }
    history_cpu_ms_.push_back(static_cast<float>(total_cpu_ms));
    history_gpu_ms_.push_back(static_cast<float>(total_gpu_ms));
}

FrameGraphPlan FrameGraphProfiler::compile_order(std::span<const FramePassDesc> passes) {
    FrameGraphPlan plan{};
    const std::size_t n = passes.size();
    std::unordered_map<std::string, std::size_t> producer;
    for (std::size_t i = 0u; i < n; ++i) {
        for (const auto& w : passes[i].writes) {
            producer[w] = i;
        }
    }

    std::vector<std::vector<std::size_t>> adj(n);
    std::vector<std::size_t> indeg(n, 0u);
    for (std::size_t i = 0u; i < n; ++i) {
        for (const auto& r : passes[i].reads) {
            const auto it = producer.find(r);
            if (it != producer.end() && it->second != i) {
                adj[it->second].push_back(i);
                ++indeg[i];
            }
        }
    }

    std::queue<std::size_t> q;
    for (std::size_t i = 0u; i < n; ++i) {
        if (indeg[i] == 0u) q.push(i);
    }
    while (!q.empty()) {
        const std::size_t u = q.front();
        q.pop();
        plan.execution_order.push_back(passes[u].name);
        for (std::size_t v : adj[u]) {
            if (--indeg[v] == 0u) q.push(v);
        }
    }

    if (plan.execution_order.size() != n) {
        plan.valid = false;
        plan.error = "cycle detected in frame graph resource dependencies";
    }
    return plan;
}

std::string FrameGraphProfiler::export_json() const {
    std::ostringstream os;
    os << "{\n  \"frame\": " << frame_index_
       << ",\n  \"total_cpu_ms\": " << last_total_cpu_ms_
       << ",\n  \"total_gpu_ms\": " << last_total_gpu_ms_
       << ",\n  \"passes\": [\n";
    for (std::size_t i = 0u; i < last_passes_.size(); ++i) {
        const auto& p = last_passes_[i];
        os << "    {\"name\":\"" << p.name << "\",\"cpu_ms\":" << p.cpu_ms
           << ",\"gpu_ms\":" << p.gpu_ms << ",\"draws\":" << p.draw_calls
           << ",\"alloc_bytes\":" << p.bytes_allocated << "}"
           << (i + 1u < last_passes_.size() ? "," : "") << "\n";
    }
    os << "  ]\n}\n";
    return os.str();
}

// ============================================================================
// DebugOverlay2D
// ============================================================================

void DebugOverlay2D::composite_rgb8(
    std::span<uint8_t> rgb8,
    uint32_t width,
    uint32_t height,
    const DebugOverlaySnapshot& snap) {
    const int32_t w = static_cast<int32_t>(width);
    const int32_t h = static_cast<int32_t>(height);
    if (w <= 0 || h <= 0 || rgb8.size() < static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3u) {
        return;
    }
    const float fw = static_cast<float>(w);
    const float fh = static_cast<float>(h);
    const float ppm = fh / std::max(0.5f, snap.viewport_world_height);
    auto to_px = [&](math::Vec2 wp) noexcept -> std::pair<int32_t, int32_t> {
        return {
            static_cast<int32_t>(std::lround(fw * 0.5f + (wp.x - snap.camera_pos.x) * ppm)),
            static_cast<int32_t>(std::lround(fh * 0.5f - (wp.y - snap.camera_pos.y) * ppm))
        };
    };

    for (const auto& c : snap.colliders) {
        const auto [x0, y0] = to_px({c.bounds.min_x, c.bounds.max_y});
        const auto [x1, y1] = to_px({c.bounds.max_x, c.bounds.min_y});
        draw_box(rgb8, w, h, x0, y0, x1, y1,
                 c.one_way ? 255u : 60u,
                 c.one_way ? 210u : 230u,
                 c.one_way ? 80u : 180u, false);
    }
    for (const auto& s : snap.slopes) {
        const auto [ax, ay] = to_px(s.a);
        const auto [bx, by] = to_px(s.b);
        draw_line(rgb8, w, h, ax, ay, bx, by, 80u, 255u, 190u, 0.95f);
    }
    for (const auto& hb : snap.hurtboxes) {
        const auto [x0, y0] = to_px({hb.bounds.min_x, hb.bounds.max_y});
        const auto [x1, y1] = to_px({hb.bounds.max_x, hb.bounds.min_y});
        draw_box(rgb8, w, h, x0, y0, x1, y1, 60u, 220u, 255u, hb.filled);
    }
    for (const auto& ab : snap.hitboxes) {
        const auto [x0, y0] = to_px({ab.bounds.min_x, ab.bounds.max_y});
        const auto [x1, y1] = to_px({ab.bounds.max_x, ab.bounds.min_y});
        draw_box(rgb8, w, h, x0, y0, x1, y1, ab.r, ab.g, ab.b, true);
    }
    for (const auto& [orig, vel] : snap.velocity_vectors) {
        const auto [x0, y0] = to_px(orig);
        const auto [x1, y1] = to_px({orig.x + vel.x * 0.12f, orig.y + vel.y * 0.12f});
        draw_line(rgb8, w, h, x0, y0, x1, y1, 255u, 240u, 60u, 0.95f);
    }

    // Mini frame-time histogram (top-left corner)
    if (!snap.frame_ms_histogram.empty() && w >= 180 && h >= 80) {
        const int32_t hx = 8;
        const int32_t hy = 8;
        const int32_t hw = std::min<int32_t>(static_cast<int32_t>(snap.frame_ms_histogram.size()) * 2, 160);
        const int32_t hh = 40;
        draw_box(rgb8, w, h, hx, hy, hx + hw, hy + hh, 90u, 110u, 150u, true);
        const std::size_t max_bars = static_cast<std::size_t>(hw / 2);
        const std::size_t start = snap.frame_ms_histogram.size() > max_bars
            ? snap.frame_ms_histogram.size() - max_bars : 0u;
        for (std::size_t i = start; i < snap.frame_ms_histogram.size(); ++i) {
            const float ms = snap.frame_ms_histogram[i];
            const int32_t bar_h = std::clamp(static_cast<int32_t>(ms * 1.5f), 1, hh - 2);
            const int32_t bx = hx + static_cast<int32_t>((i - start) * 2u) + 1;
            const bool slow = ms > 16.6f;
            draw_line(rgb8, w, h, bx, hy + hh - 1, bx, hy + hh - 1 - bar_h,
                      slow ? 255u : 80u, slow ? 85u : 230u, slow ? 75u : 135u, 0.92f);
        }
    }
}

// ============================================================================
// InputReplayLog
// ============================================================================

RecordedInputFrame RecordedInputFrame::from_character_input(
    uint32_t tick_idx,
    const physics::CharacterInput& inp,
    uint64_t hash) noexcept {
    RecordedInputFrame f{};
    f.tick = tick_idx;
    f.move_x = inp.move_x;
    uint16_t m = 0u;
    if (inp.jump_held) m |= (1u << 0);
    if (inp.jump_pressed) m |= (1u << 1);
    if (inp.jump_released) m |= (1u << 2);
    if (inp.down_held) m |= (1u << 3);
    if (inp.backdash_pressed) m |= (1u << 4);
    if (inp.attack_pressed) m |= (1u << 5);
    f.button_mask = m;
    f.state_hash = hash;
    return f;
}

physics::CharacterInput RecordedInputFrame::to_character_input() const noexcept {
    physics::CharacterInput inp{};
    inp.move_x = move_x;
    inp.jump_held = (button_mask & (1u << 0)) != 0u;
    inp.jump_pressed = (button_mask & (1u << 1)) != 0u;
    inp.jump_released = (button_mask & (1u << 2)) != 0u;
    inp.down_held = (button_mask & (1u << 3)) != 0u;
    inp.backdash_pressed = (button_mask & (1u << 4)) != 0u;
    inp.attack_pressed = (button_mask & (1u << 5)) != 0u;
    return inp;
}

void InputReplayLog::clear() {
    frames_.clear();
}

void InputReplayLog::record(const RecordedInputFrame& frame) {
    frames_.push_back(frame);
}

const RecordedInputFrame* InputReplayLog::frame_at(std::size_t idx) const noexcept {
    return idx < frames_.size() ? &frames_[idx] : nullptr;
}

bool InputReplayLog::verify_state_hash(std::size_t idx, uint64_t live_hash) const noexcept {
    const auto* f = frame_at(idx);
    if (!f) return false;
    return f->state_hash == 0u || f->state_hash == live_hash;
}

uint32_t InputReplayLog::crc32(std::span<const uint8_t> data) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (uint8_t b : data) {
        crc ^= b;
        for (int i = 0; i < 8; ++i) {
            const uint32_t mask = -(crc & 1u);
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

std::vector<uint8_t> InputReplayLog::serialize() const {
    std::vector<uint8_t> payload;
    payload.reserve(16u + frames_.size() * sizeof(RecordedInputFrame));
    append_pod(payload, seed_);
    const uint32_t count = static_cast<uint32_t>(frames_.size());
    append_pod(payload, count);
    for (const auto& f : frames_) {
        append_pod(payload, f.tick);
        append_pod(payload, f.move_x);
        append_pod(payload, f.button_mask);
        append_pod(payload, f.reserved);
        append_pod(payload, f.state_hash);
    }
    std::vector<uint8_t> out;
    out.reserve(12u + payload.size());
    append_pod(out, kMagic);
    append_pod(out, kVersion);
    const uint32_t sum = crc32(payload);
    append_pod(out, sum);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

std::expected<InputReplayLog, std::string> InputReplayLog::deserialize(std::span<const uint8_t> bytes) {
    if (bytes.size() < 24u) {
        return std::unexpected(std::string{"replay buffer too small"});
    }
    std::size_t off = 0u;
    uint32_t magic = 0u, ver = 0u, expected_crc = 0u;
    (void)read_pod(bytes, off, magic);
    (void)read_pod(bytes, off, ver);
    (void)read_pod(bytes, off, expected_crc);
    if (magic != kMagic || ver != kVersion) {
        return std::unexpected(std::string{"invalid replay magic or version"});
    }
    const std::span<const uint8_t> payload = bytes.subspan(off);
    if (crc32(payload) != expected_crc) {
        return std::unexpected(std::string{"replay CRC32 mismatch (corrupted file)"});
    }
    InputReplayLog log;
    uint32_t count = 0u;
    if (!read_pod(bytes, off, log.seed_) || !read_pod(bytes, off, count)) {
        return std::unexpected(std::string{"truncated replay header"});
    }
    log.frames_.reserve(count);
    for (uint32_t i = 0u; i < count; ++i) {
        RecordedInputFrame f{};
        if (!read_pod(bytes, off, f.tick) ||
            !read_pod(bytes, off, f.move_x) ||
            !read_pod(bytes, off, f.button_mask) ||
            !read_pod(bytes, off, f.reserved) ||
            !read_pod(bytes, off, f.state_hash)) {
            return std::unexpected(std::string{"truncated replay frame"});
        }
        log.frames_.push_back(f);
    }
    return log;
}

std::expected<void, std::string> InputReplayLog::save_file(const std::string& path) const {
    const auto data = serialize();
    std::ofstream out(path, std::ios::binary);
    if (!out) return std::unexpected("cannot write replay: " + path);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return out.good() ? std::expected<void, std::string>{} : std::unexpected("write error: " + path);
}

std::expected<InputReplayLog, std::string> InputReplayLog::load_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::unexpected("cannot read replay: " + path);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return deserialize(bytes);
}

} // namespace umbra::profiler
