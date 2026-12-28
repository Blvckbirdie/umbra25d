#include "umbra/vfx/VfxSystem.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <string_view>

namespace umbra::vfx {
namespace {

constexpr float kDegToRad = 0.01745329251994329577f;
constexpr float kTwoPi = 6.28318530717958647692f;

[[nodiscard]] float pcg_hash_f(uint32_t v) noexcept {
    const uint32_t state = v * 747796405u + 2891336453u;
    const uint32_t word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return static_cast<float>((word >> 22u) ^ word) / 4294967295.0f;
}

[[nodiscard]] float rand_01(core::Pcg32& rng) noexcept {
    return static_cast<float>(rng.next_u32() >> 8u) / 16777216.0f;
}

[[nodiscard]] float rand_range(core::Pcg32& rng, float lo, float hi) noexcept {
    return lo + (hi - lo) * rand_01(rng);
}

[[nodiscard]] float extract_json_float(std::string_view json, std::string_view key, float fallback) noexcept {
    const std::string pat = "\"" + std::string{key} + "\"";
    const auto p = json.find(pat);
    if (p == std::string_view::npos) return fallback;
    const auto colon = json.find(':', p + pat.size());
    if (colon == std::string_view::npos) return fallback;
    std::size_t i = colon + 1u;
    while (i < json.size() && (json[i] == ' ' || json[i] == '\t' || json[i] == '\n' || json[i] == '\r')) ++i;
    const std::string tmp{json.substr(i, std::min<std::size_t>(32u, json.size() - i))};
    char* end = nullptr;
    const float v = std::strtof(tmp.c_str(), &end);
    return (end != tmp.c_str() && std::isfinite(v)) ? v : fallback;
}

[[nodiscard]] bool extract_json_bool(std::string_view json, std::string_view key, bool fallback) noexcept {
    const std::string pat = "\"" + std::string{key} + "\"";
    const auto p = json.find(pat);
    if (p == std::string_view::npos) return fallback;
    const auto colon = json.find(':', p + pat.size());
    if (colon == std::string_view::npos) return fallback;
    const auto rest = json.substr(colon + 1u, std::min<std::size_t>(16u, json.size() - (colon + 1u)));
    if (rest.find("true") != std::string_view::npos) return true;
    if (rest.find("false") != std::string_view::npos) return false;
    return fallback;
}

[[nodiscard]] std::string extract_json_string(std::string_view json, std::string_view key, std::string_view fallback) {
    const std::string pat = "\"" + std::string{key} + "\"";
    const auto p = json.find(pat);
    if (p == std::string_view::npos) return std::string{fallback};
    const auto colon = json.find(':', p + pat.size());
    if (colon == std::string_view::npos) return std::string{fallback};
    const auto q0 = json.find('"', colon + 1u);
    if (q0 == std::string_view::npos) return std::string{fallback};
    const auto q1 = json.find('"', q0 + 1u);
    if (q1 == std::string_view::npos) return std::string{fallback};
    return std::string{json.substr(q0 + 1u, q1 - q0 - 1u)};
}

} // namespace

std::string EmitterConfig::to_json() const {
    std::ostringstream os;
    os << "{\n"
       << "  \"name\": \"" << name << "\",\n"
       << "  \"shape\": " << static_cast<int>(shape) << ",\n"
       << "  \"blend\": " << static_cast<int>(blend) << ",\n"
       << "  \"looping\": " << (looping ? "true" : "false") << ",\n"
       << "  \"bounce\": " << (bounce_on_floor ? "true" : "false") << ",\n"
       << "  \"distortion\": " << (emit_distortion ? "true" : "false") << ",\n"
       << "  \"duration\": " << duration_sec << ",\n"
       << "  \"spawn_rate\": " << spawn_rate_per_sec << ",\n"
       << "  \"burst\": " << burst_count << ",\n"
       << "  \"cone_angle\": " << cone_angle_deg << ",\n"
       << "  \"cone_spread\": " << cone_spread_deg << ",\n"
       << "  \"life_min\": " << life_min << ",\n"
       << "  \"life_max\": " << life_max << ",\n"
       << "  \"speed_min\": " << speed_min << ",\n"
       << "  \"speed_max\": " << speed_max << ",\n"
       << "  \"size_start\": " << size_start << ",\n"
       << "  \"size_end\": " << size_end << ",\n"
       << "  \"gravity\": " << gravity << ",\n"
       << "  \"drag\": " << drag << ",\n"
       << "  \"restitution\": " << restitution << ",\n"
       << "  \"trail_width\": " << trail_width << "\n"
       << "}\n";
    return os.str();
}

std::expected<EmitterConfig, std::string> EmitterConfig::from_json(std::string_view json_text) {
    if (json_text.find('{') == std::string_view::npos || json_text.find('}') == std::string_view::npos) {
        return std::unexpected(std::string{"invalid EmitterConfig JSON"});
    }
    EmitterConfig c;
    c.name = extract_json_string(json_text, "name", c.name);
    c.shape = static_cast<EmitterShape>(std::clamp(static_cast<int>(extract_json_float(json_text, "shape", 1.0f)), 0, 4));
    c.blend = static_cast<VfxBlendMode>(std::clamp(static_cast<int>(extract_json_float(json_text, "blend", 0.0f)), 0, 1));
    c.looping = extract_json_bool(json_text, "looping", c.looping);
    c.bounce_on_floor = extract_json_bool(json_text, "bounce", c.bounce_on_floor);
    c.emit_distortion = extract_json_bool(json_text, "distortion", c.emit_distortion);
    c.duration_sec = std::max(0.01f, extract_json_float(json_text, "duration", c.duration_sec));
    c.spawn_rate_per_sec = std::max(0.0f, extract_json_float(json_text, "spawn_rate", c.spawn_rate_per_sec));
    c.burst_count = static_cast<uint32_t>(std::max(0.0f, extract_json_float(json_text, "burst", static_cast<float>(c.burst_count))));
    c.cone_angle_deg = extract_json_float(json_text, "cone_angle", c.cone_angle_deg);
    c.cone_spread_deg = extract_json_float(json_text, "cone_spread", c.cone_spread_deg);
    c.life_min = std::max(0.02f, extract_json_float(json_text, "life_min", c.life_min));
    c.life_max = std::max(c.life_min, extract_json_float(json_text, "life_max", c.life_max));
    c.speed_min = std::max(0.0f, extract_json_float(json_text, "speed_min", c.speed_min));
    c.speed_max = std::max(c.speed_min, extract_json_float(json_text, "speed_max", c.speed_max));
    c.size_start = std::max(0.002f, extract_json_float(json_text, "size_start", c.size_start));
    c.size_end = std::max(0.001f, extract_json_float(json_text, "size_end", c.size_end));
    c.gravity = extract_json_float(json_text, "gravity", c.gravity);
    c.drag = std::max(0.0f, extract_json_float(json_text, "drag", c.drag));
    c.restitution = std::clamp(extract_json_float(json_text, "restitution", c.restitution), 0.0f, 1.0f);
    c.trail_width = std::max(0.0f, extract_json_float(json_text, "trail_width", c.trail_width));
    return c;
}

VfxSystem::VfxSystem(uint32_t max_particles)
    : capacity_(std::max(1u, max_particles)) {
    particles_.resize(capacity_);
}

void VfxSystem::spawn_one(const EmitterConfig& cfg, math::Vec2 origin, core::Pcg32& rng) noexcept {
    if (active_count_ >= capacity_) return;

    math::Vec2 offset{};
    float angle = cfg.cone_angle_deg * kDegToRad;
    switch (cfg.shape) {
        case EmitterShape::Point:
            angle = rand_range(rng, 0.0f, kTwoPi);
            break;
        case EmitterShape::Cone:
            angle = (cfg.cone_angle_deg + rand_range(rng, -cfg.cone_spread_deg * 0.5f, cfg.cone_spread_deg * 0.5f)) * kDegToRad;
            break;
        case EmitterShape::Circle: {
            const float a = rand_range(rng, 0.0f, kTwoPi);
            const float r = std::sqrt(rand_01(rng)) * cfg.shape_extents.x;
            offset = {std::cos(a) * r, std::sin(a) * r};
            angle = a;
            break;
        }
        case EmitterShape::Box:
            offset = {
                rand_range(rng, -cfg.shape_extents.x, cfg.shape_extents.x),
                rand_range(rng, -cfg.shape_extents.y, cfg.shape_extents.y)
            };
            angle = (cfg.cone_angle_deg + rand_range(rng, -cfg.cone_spread_deg * 0.5f, cfg.cone_spread_deg * 0.5f)) * kDegToRad;
            break;
        case EmitterShape::Line:
            offset = {rand_range(rng, -cfg.shape_extents.x, cfg.shape_extents.x), 0.0f};
            angle = (cfg.cone_angle_deg + rand_range(rng, -cfg.cone_spread_deg * 0.5f, cfg.cone_spread_deg * 0.5f)) * kDegToRad;
            break;
    }

    const float spd = rand_range(rng, cfg.speed_min, cfg.speed_max);
    const float life = rand_range(rng, cfg.life_min, cfg.life_max);

    GpuParticleLayout p{};
    p.pos = origin + offset;
    p.prev_pos = p.pos;
    p.vel = {std::cos(angle) * spd, std::sin(angle) * spd};
    p.life = life;
    p.max_life = life;
    p.color_start = cfg.color_start;
    p.color_end = cfg.color_end;
    p.size_start = cfg.size_start;
    p.size_end = cfg.size_end;
    p.rotation = rand_range(rng, 0.0f, kTwoPi);
    p.angular_vel = rand_range(rng, -cfg.angular_vel_range, cfg.angular_vel_range);
    particles_[active_count_++] = p;
}

uint32_t VfxSystem::spawn_emitter(const EmitterConfig& cfg, math::Vec2 world_pos, float dir_deg) {
    ActiveEmitter em{};
    em.id = next_id_++;
    em.cfg = cfg;
    em.cfg.cone_angle_deg += dir_deg;
    em.pos = world_pos;
    if (em.cfg.burst_count > 0u) {
        for (uint32_t i = 0u; i < em.cfg.burst_count; ++i) {
            spawn_one(em.cfg, em.pos, rng_);
        }
    }
    if (em.cfg.emit_distortion) {
        emit_distortion(world_pos, 1.35f, 0.42f, 0.24f);
    }
    emitters_.push_back(std::move(em));
    return emitters_.back().id;
}

void VfxSystem::stop_emitter(uint32_t emitter_id) {
    for (auto& em : emitters_) {
        if (em.id == emitter_id) {
            em.active = false;
            return;
        }
    }
}

void VfxSystem::emit_burst(const EmitterConfig& cfg, math::Vec2 world_pos, core::Pcg32& rng) {
    for (uint32_t i = 0u; i < cfg.burst_count; ++i) {
        spawn_one(cfg, world_pos, rng);
    }
    if (cfg.emit_distortion) {
        emit_distortion(world_pos, 1.2f, 0.35f, 0.20f);
    }
}

void VfxSystem::push_trail_point(math::Vec2 pos, math::Vec4 color, float width, float life) {
    if (trails_.size() >= 256u) {
        trails_.erase(trails_.begin());
    }
    trails_.push_back({pos, color, width, life, std::max(0.01f, life)});
}

void VfxSystem::emit_distortion(math::Vec2 pos, float radius, float strength, float life) {
    if (distortions_.size() >= 32u) {
        distortions_.erase(distortions_.begin());
    }
    distortions_.push_back({pos, radius, strength, life, std::max(0.01f, life)});
}

void VfxSystem::simulate_gpu_parity_step(
    std::span<GpuParticleLayout> buf,
    const GpuSimPushConstants& pc) noexcept {
    const uint32_t n = std::min<uint32_t>(pc.count, static_cast<uint32_t>(buf.size()));
    for (uint32_t idx = 0u; idx < n; ++idx) {
        GpuParticleLayout& p = buf[idx];
        if (p.life <= 0.0f) continue;
        p.prev_pos = p.pos;
        p.vel.y += pc.gravity * pc.dt;
        const float damp = std::max(0.0f, 1.0f - pc.drag * pc.dt);
        p.vel.x *= damp;
        p.vel.y *= damp;
        p.pos.x += p.vel.x * pc.dt;
        p.pos.y += p.vel.y * pc.dt;
        p.rotation += p.angular_vel * pc.dt;
        if (p.pos.y < pc.floor_y && p.vel.y < 0.0f) {
            p.pos.y = pc.floor_y;
            p.vel.y = -p.vel.y * pc.restitution;
            p.vel.x *= 0.82f;
            if ((pc.flags & 1u) != 0u) {
                const float jitter = (pcg_hash_f(idx ^ pc.frame_seed) - 0.5f) * 0.6f;
                p.vel.x += jitter;
            }
        }
        p.life = std::max(0.0f, p.life - pc.dt);
    }
}

void VfxSystem::update(float dt, float floor_y) {
    if (!std::isfinite(dt) || dt <= 0.0f) return;

    // 1. Update emitters
    for (std::size_t i = 0u; i < emitters_.size(); ) {
        auto& em = emitters_[i];
        em.elapsed += dt;
        if (em.active && em.cfg.spawn_rate_per_sec > 0.0f) {
            em.spawn_accum += em.cfg.spawn_rate_per_sec * dt;
            while (em.spawn_accum >= 1.0f) {
                spawn_one(em.cfg, em.pos, rng_);
                em.spawn_accum -= 1.0f;
            }
        }
        const bool done = (!em.active) || (!em.cfg.looping && em.elapsed >= em.cfg.duration_sec);
        if (done) {
            emitters_[i] = std::move(emitters_.back());
            emitters_.pop_back();
        } else {
            ++i;
        }
    }

    // 2. Step particle buffer with exact GPU compute parity
    GpuSimPushConstants pc{};
    pc.dt = dt;
    pc.gravity = -18.0f;
    pc.drag = 0.65f;
    pc.floor_y = floor_y;
    pc.restitution = 0.40f;
    pc.count = active_count_;
    pc.frame_seed = frame_seed_++;
    pc.flags = 1u;
    simulate_gpu_parity_step({particles_.data(), active_count_}, pc);

    // Compact dead particles
    uint32_t i = 0u;
    while (i < active_count_) {
        if (particles_[i].life <= 0.0f) {
            particles_[i] = particles_[--active_count_];
        } else {
            ++i;
        }
    }

    // 3. Trails & Distortion decay
    for (std::size_t t = 0u; t < trails_.size(); ) {
        trails_[t].life -= dt;
        if (trails_[t].life <= 0.0f) {
            trails_.erase(trails_.begin() + static_cast<std::ptrdiff_t>(t));
        } else {
            ++t;
        }
    }
    for (std::size_t d = 0u; d < distortions_.size(); ) {
        distortions_[d].life -= dt;
        if (distortions_[d].life <= 0.0f) {
            distortions_.erase(distortions_.begin() + static_cast<std::ptrdiff_t>(d));
        } else {
            ++d;
        }
    }
}

void VfxSystem::clear() {
    active_count_ = 0u;
    emitters_.clear();
    distortions_.clear();
    trails_.clear();
}

void VfxSystem::append_to_scene(rhi::RenderScene25D& scene) const {
    for (uint32_t i = 0u; i < active_count_; ++i) {
        const auto& p = particles_[i];
        const float u = 1.0f - std::clamp(p.life / std::max(1e-4f, p.max_life), 0.0f, 1.0f);
        rhi::SparkDrawCmd cmd{};
        cmd.world_pos = p.pos;
        cmd.prev_world_pos = p.prev_pos;
        cmd.hdr_color = {
            p.color_start.x + (p.color_end.x - p.color_start.x) * u,
            p.color_start.y + (p.color_end.y - p.color_start.y) * u,
            p.color_start.z + (p.color_end.z - p.color_start.z) * u
        };
        cmd.radius = p.size_start + (p.size_end - p.size_start) * u;
        cmd.alpha = p.color_start.w + (p.color_end.w - p.color_start.w) * u;
        scene.sparks.push_back(cmd);
    }
    for (const auto& tp : trails_) {
        const float half_w = tp.width * 0.5f * std::clamp(tp.life / std::max(1e-4f, tp.max_life), 0.0f, 1.0f);
        art::SlashRibbonPoint rp{};
        rp.base = {tp.pos.x, tp.pos.y - half_w};
        rp.tip = {tp.pos.x, tp.pos.y + half_w};
        rp.age = tp.max_life - tp.life;
        rp.lifetime = tp.max_life;
        scene.slash_points.push_back(rp);
    }
}

EmitterConfig VfxSystem::preset_blood_slash_arc() {
    EmitterConfig c;
    c.name = "blood_slash_arc";
    c.shape = EmitterShape::Cone;
    c.cone_spread_deg = 48.0f;
    c.burst_count = 32u;
    c.speed_min = 4.0f; c.speed_max = 11.5f;
    c.life_min = 0.16f; c.life_max = 0.42f;
    c.color_start = {3.2f, 0.25f, 0.30f, 1.0f};
    c.color_end = {1.1f, 0.04f, 0.08f, 0.0f};
    c.size_start = 0.08f; c.size_end = 0.015f;
    c.trail_width = 0.26f;
    c.emit_distortion = true;
    return c;
}

EmitterConfig VfxSystem::preset_demon_slayer_ember() {
    EmitterConfig c;
    c.name = "demon_slayer_ember";
    c.shape = EmitterShape::Line;
    c.shape_extents = {1.4f, 0.1f};
    c.looping = true;
    c.burst_count = 6u;
    c.spawn_rate_per_sec = 22.0f;
    c.cone_angle_deg = 90.0f; c.cone_spread_deg = 36.0f;
    c.speed_min = 1.2f; c.speed_max = 3.8f;
    c.life_min = 0.6f; c.life_max = 1.4f;
    c.color_start = {3.0f, 1.15f, 0.25f, 1.0f};
    c.color_end = {1.8f, 0.18f, 0.04f, 0.0f};
    c.size_start = 0.055f; c.size_end = 0.01f;
    return c;
}

EmitterConfig VfxSystem::preset_soul_aura() {
    EmitterConfig c;
    c.name = "soul_aura";
    c.shape = EmitterShape::Circle;
    c.shape_extents = {0.7f, 0.7f};
    c.looping = true;
    c.burst_count = 10u;
    c.spawn_rate_per_sec = 18.0f;
    c.speed_min = 0.8f; c.speed_max = 2.4f;
    c.life_min = 0.45f; c.life_max = 0.95f;
    c.color_start = {0.45f, 1.45f, 3.1f, 0.95f};
    c.color_end = {0.15f, 0.35f, 1.6f, 0.0f};
    return c;
}

EmitterConfig VfxSystem::preset_hit_spark_burst() {
    EmitterConfig c;
    c.name = "hit_spark_burst";
    c.shape = EmitterShape::Cone;
    c.cone_spread_deg = 120.0f;
    c.burst_count = 28u;
    c.speed_min = 5.0f; c.speed_max = 13.0f;
    c.life_min = 0.12f; c.life_max = 0.34f;
    c.color_start = {3.4f, 2.2f, 0.85f, 1.0f};
    c.color_end = {1.8f, 0.35f, 0.08f, 0.0f};
    c.emit_distortion = true;
    return c;
}

EmitterConfig VfxSystem::preset_dodge_afterimage_ring() {
    EmitterConfig c;
    c.name = "dodge_afterimage_ring";
    c.shape = EmitterShape::Circle;
    c.shape_extents = {0.55f, 0.55f};
    c.burst_count = 24u;
    c.speed_min = 1.6f; c.speed_max = 3.2f;
    c.life_min = 0.18f; c.life_max = 0.36f;
    c.color_start = {0.55f, 1.25f, 2.8f, 0.9f};
    c.color_end = {0.12f, 0.28f, 0.95f, 0.0f};
    return c;
}

} // namespace umbra::vfx
