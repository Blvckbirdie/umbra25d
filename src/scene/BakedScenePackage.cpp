#include "umbra/scene/BakedScenePackage.hpp"

#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>

namespace umbra::scene {

namespace {

void append_bytes(std::vector<uint8_t>& out, const void* data, std::size_t n) {
    const auto* p = static_cast<const uint8_t*>(data);
    out.insert(out.end(), p, p + n);
}

template <typename T>
void append_pod(std::vector<uint8_t>& out, const T& val) {
    append_bytes(out, &val, sizeof(T));
}

void append_str(std::vector<uint8_t>& out, const std::string& s) {
    const uint32_t len = static_cast<uint32_t>(s.size());
    append_pod(out, len);
    if (len > 0u) append_bytes(out, s.data(), len);
}

struct Reader {
    std::span<const uint8_t> data{};
    std::size_t pos = 0u;

    template <typename T>
    [[nodiscard]] bool read_pod(T& out) noexcept {
        if (pos + sizeof(T) > data.size()) return false;
        std::memcpy(&out, data.data() + pos, sizeof(T));
        pos += sizeof(T);
        return true;
    }

    [[nodiscard]] bool read_str(std::string& out, uint32_t max_len = 4096u) {
        uint32_t len = 0u;
        if (!read_pod(len) || len > max_len || pos + len > data.size()) return false;
        out.assign(reinterpret_cast<const char*>(data.data() + pos), len);
        pos += len;
        return true;
    }
};

[[nodiscard]] bool finite2(const math::Vec2& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y);
}

[[nodiscard]] bool finite3(const math::Vec3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

} // namespace

uint32_t SceneBaker::crc32(std::span<const uint8_t> bytes) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (uint8_t b : bytes) {
        crc ^= static_cast<uint32_t>(b);
        for (int i = 0; i < 8; ++i) {
            const uint32_t mask = 0u - (crc & 1u);
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

std::expected<void, std::string> SceneBaker::validate_for_bake(const SceneDescriptor& scene) {
    if (!finite2(scene.player_spawn)) {
        return std::unexpected("SceneBaker: non-finite player_spawn");
    }
    if (!std::isfinite(scene.tuning.gravity_up) || !std::isfinite(scene.tuning.gravity_down) ||
        !std::isfinite(scene.tuning.jump_impulse) || !std::isfinite(scene.tuning.max_run_speed)) {
        return std::unexpected("SceneBaker: non-finite physics tuning");
    }
    for (std::size_t i = 0u; i < scene.platforms.size(); ++i) {
        const auto& p = scene.platforms[i];
        if (!std::isfinite(p.min_x) || !std::isfinite(p.min_y) ||
            !std::isfinite(p.max_x) || !std::isfinite(p.max_y)) {
            return std::unexpected("SceneBaker: non-finite platform #" + std::to_string(i));
        }
        if (p.max_x <= p.min_x || p.max_y <= p.min_y) {
            return std::unexpected("SceneBaker: degenerate platform bounds #" + std::to_string(i));
        }
    }
    for (std::size_t i = 0u; i < scene.lights.size(); ++i) {
        const auto& l = scene.lights[i];
        if (!finite3(l.pos) || !finite3(l.color) || !std::isfinite(l.intensity) || !std::isfinite(l.radius)) {
            return std::unexpected("SceneBaker: non-finite light #" + std::to_string(i));
        }
        if (l.radius <= 0.0f) {
            return std::unexpected("SceneBaker: non-positive light radius #" + std::to_string(i));
        }
    }
    for (std::size_t i = 0u; i < scene.slopes.size(); ++i) {
        if (!finite2(scene.slopes[i].a) || !finite2(scene.slopes[i].b)) {
            return std::unexpected("SceneBaker: non-finite slope #" + std::to_string(i));
        }
    }
    for (std::size_t i = 0u; i < scene.pillars.size(); ++i) {
        if (!std::isfinite(scene.pillars[i].x) || !std::isfinite(scene.pillars[i].z_layer)) {
            return std::unexpected("SceneBaker: non-finite pillar #" + std::to_string(i));
        }
    }
    for (std::size_t i = 0u; i < scene.enemies.size(); ++i) {
        if (!finite2(scene.enemies[i].pos) || !std::isfinite(scene.enemies[i].patrol_radius)) {
            return std::unexpected("SceneBaker: non-finite enemy #" + std::to_string(i));
        }
    }
    return {};
}

std::expected<std::vector<uint8_t>, std::string> SceneBaker::bake_to_bytes(const SceneDescriptor& scene) {
    if (auto ok = validate_for_bake(scene); !ok.has_value()) {
        return std::unexpected(ok.error());
    }

    std::vector<uint8_t> payload;
    payload.reserve(256u + scene.platforms.size() * 20u + scene.lights.size() * 32u + scene.enemies.size() * 32u);

    append_str(payload, scene.name);
    append_pod(payload, scene.player_spawn.x);
    append_pod(payload, scene.player_spawn.y);
    append_pod(payload, scene.tuning);

    for (const auto& p : scene.platforms) {
        append_pod(payload, p.min_x);
        append_pod(payload, p.min_y);
        append_pod(payload, p.max_x);
        append_pod(payload, p.max_y);
        const uint8_t ow = p.one_way ? 1u : 0u;
        append_pod(payload, ow);
    }
    for (const auto& l : scene.lights) {
        append_pod(payload, l.pos.x);
        append_pod(payload, l.pos.y);
        append_pod(payload, l.pos.z);
        append_pod(payload, l.color.x);
        append_pod(payload, l.color.y);
        append_pod(payload, l.color.z);
        append_pod(payload, l.intensity);
        append_pod(payload, l.radius);
    }
    for (const auto& s : scene.slopes) {
        append_pod(payload, s.a.x);
        append_pod(payload, s.a.y);
        append_pod(payload, s.b.x);
        append_pod(payload, s.b.y);
    }
    for (const auto& p : scene.pillars) {
        append_pod(payload, p.x);
        append_pod(payload, p.z_layer);
    }
    for (const auto& e : scene.enemies) {
        append_str(payload, e.archetype);
        append_pod(payload, e.pos.x);
        append_pod(payload, e.pos.y);
        append_pod(payload, e.patrol_radius);
    }

    Header hdr{};
    hdr.magic = kMagic;
    hdr.version = kFormatVersion;
    hdr.payload_bytes = static_cast<uint32_t>(payload.size());
    hdr.crc32 = crc32(payload);
    hdr.platform_count = static_cast<uint32_t>(scene.platforms.size());
    hdr.light_count = static_cast<uint32_t>(scene.lights.size());
    hdr.slope_count = static_cast<uint32_t>(scene.slopes.size());
    hdr.pillar_count = static_cast<uint32_t>(scene.pillars.size());
    hdr.enemy_count = static_cast<uint32_t>(scene.enemies.size());

    std::vector<uint8_t> out;
    out.reserve(sizeof(Header) + payload.size());
    append_pod(out, hdr);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

std::expected<SceneDescriptor, std::string> SceneBaker::load_from_bytes(std::span<const uint8_t> bytes) {
    if (bytes.size() < sizeof(Header)) {
        return std::unexpected("SceneBaker: buffer smaller than header");
    }
    Header hdr{};
    std::memcpy(&hdr, bytes.data(), sizeof(Header));
    if (hdr.magic != kMagic) {
        return std::unexpected("SceneBaker: invalid UMBS magic");
    }
    if (hdr.version != kFormatVersion) {
        return std::unexpected("SceneBaker: unsupported UMBS version " + std::to_string(hdr.version));
    }
    if (bytes.size() != sizeof(Header) + static_cast<std::size_t>(hdr.payload_bytes)) {
        return std::unexpected("SceneBaker: payload length mismatch");
    }
    const std::span<const uint8_t> payload = bytes.subspan(sizeof(Header), hdr.payload_bytes);
    if (crc32(payload) != hdr.crc32) {
        return std::unexpected("SceneBaker: CRC32 mismatch (corrupt scene package)");
    }

    constexpr uint32_t kMaxCount = 65536u;
    if (hdr.platform_count > kMaxCount || hdr.light_count > kMaxCount ||
        hdr.slope_count > kMaxCount || hdr.pillar_count > kMaxCount || hdr.enemy_count > kMaxCount) {
        return std::unexpected("SceneBaker: entity count exceeds safety cap");
    }

    Reader rd{payload, 0u};
    SceneDescriptor sc{};
    if (!rd.read_str(sc.name) || !rd.read_pod(sc.player_spawn.x) ||
        !rd.read_pod(sc.player_spawn.y) || !rd.read_pod(sc.tuning)) {
        return std::unexpected("SceneBaker: truncated scene header fields");
    }

    sc.platforms.reserve(hdr.platform_count);
    for (uint32_t i = 0u; i < hdr.platform_count; ++i) {
        ScenePlatformDesc p{};
        uint8_t ow = 0u;
        if (!rd.read_pod(p.min_x) || !rd.read_pod(p.min_y) ||
            !rd.read_pod(p.max_x) || !rd.read_pod(p.max_y) || !rd.read_pod(ow)) {
            return std::unexpected("SceneBaker: truncated platform entry");
        }
        p.one_way = (ow != 0u);
        sc.platforms.push_back(p);
    }

    sc.lights.reserve(hdr.light_count);
    for (uint32_t i = 0u; i < hdr.light_count; ++i) {
        SceneLightDesc l{};
        if (!rd.read_pod(l.pos.x) || !rd.read_pod(l.pos.y) || !rd.read_pod(l.pos.z) ||
            !rd.read_pod(l.color.x) || !rd.read_pod(l.color.y) || !rd.read_pod(l.color.z) ||
            !rd.read_pod(l.intensity) || !rd.read_pod(l.radius)) {
            return std::unexpected("SceneBaker: truncated light entry");
        }
        sc.lights.push_back(l);
    }

    sc.slopes.reserve(hdr.slope_count);
    for (uint32_t i = 0u; i < hdr.slope_count; ++i) {
        SceneSlopeDesc s{};
        if (!rd.read_pod(s.a.x) || !rd.read_pod(s.a.y) || !rd.read_pod(s.b.x) || !rd.read_pod(s.b.y)) {
            return std::unexpected("SceneBaker: truncated slope entry");
        }
        sc.slopes.push_back(s);
    }

    sc.pillars.reserve(hdr.pillar_count);
    for (uint32_t i = 0u; i < hdr.pillar_count; ++i) {
        ScenePillarDesc p{};
        if (!rd.read_pod(p.x) || !rd.read_pod(p.z_layer)) {
            return std::unexpected("SceneBaker: truncated pillar entry");
        }
        sc.pillars.push_back(p);
    }

    sc.enemies.reserve(hdr.enemy_count);
    for (uint32_t i = 0u; i < hdr.enemy_count; ++i) {
        SceneEnemyDesc e{};
        if (!rd.read_str(e.archetype) || !rd.read_pod(e.pos.x) ||
            !rd.read_pod(e.pos.y) || !rd.read_pod(e.patrol_radius)) {
            return std::unexpected("SceneBaker: truncated enemy entry");
        }
        sc.enemies.push_back(std::move(e));
    }

    if (rd.pos != payload.size()) {
        return std::unexpected("SceneBaker: trailing unexpected bytes in payload");
    }
    if (auto ok = validate_for_bake(sc); !ok.has_value()) {
        return std::unexpected(ok.error());
    }
    return sc;
}

std::expected<void, std::string> SceneBaker::bake_to_file(
    const std::string& out_path,
    const SceneDescriptor& scene) {
    auto blob = bake_to_bytes(scene);
    if (!blob.has_value()) return std::unexpected(blob.error());
    std::ofstream out(out_path, std::ios::binary | std::ios::trunc);
    if (!out) return std::unexpected("SceneBaker: failed to open output " + out_path);
    out.write(reinterpret_cast<const char*>(blob->data()), static_cast<std::streamsize>(blob->size()));
    if (!out.good()) return std::unexpected("SceneBaker: write failed for " + out_path);
    return {};
}

std::expected<SceneDescriptor, std::string> SceneBaker::load_from_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::unexpected("SceneBaker: failed to open input " + path);
    std::vector<uint8_t> bytes(
        (std::istreambuf_iterator<char>(in)),
        std::istreambuf_iterator<char>());
    return load_from_bytes(bytes);
}

} // namespace umbra::scene
