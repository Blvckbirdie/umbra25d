#include "umbra/game/GameSystems.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <locale>
#include <sstream>
#include <system_error>

namespace umbra::game {

namespace {

[[nodiscard]] constexpr std::array<uint32_t, 256> make_crc32_table() noexcept {
    std::array<uint32_t, 256> table{};
    for (uint32_t i = 0u; i < 256u; ++i) {
        uint32_t c = i;
        for (int bit = 0; bit < 8; ++bit) {
            if ((c & 1u) != 0u) {
                c = 0xEDB88320u ^ (c >> 1u);
            } else {
                c >>= 1u;
            }
        }
        table[i] = c;
    }
    return table;
}

inline constexpr std::array<uint32_t, 256> kCrc32Table = make_crc32_table();

[[nodiscard]] constexpr bool point_in_aabb(
    umbra::math::Vec2 p,
    const umbra::math::Aabb2D& box) noexcept {
    return p.x >= box.min_x && p.x <= box.max_x &&
           p.y >= box.min_y && p.y <= box.max_y;
}

[[nodiscard]] std::string_view trim_ws(std::string_view sv) noexcept {
    while (!sv.empty() &&
           (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
        sv.remove_prefix(1u);
    }
    while (!sv.empty() &&
           (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
        sv.remove_suffix(1u);
    }
    return sv;
}

[[nodiscard]] bool parse_u32(std::string_view sv, uint32_t& out, int base = 10) noexcept {
    sv = trim_ws(sv);
    if (sv.empty()) {
        return false;
    }
    uint32_t val = 0u;
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val, base);
    if (ec != std::errc{} || ptr != (sv.data() + sv.size())) {
        return false;
    }
    out = val;
    return true;
}

[[nodiscard]] bool parse_f32(std::string_view sv, float& out) {
    sv = trim_ws(sv);
    if (sv.empty()) {
        return false;
    }
    for (char ch : sv) {
        const bool ok = (ch >= '0' && ch <= '9') ||
                        ch == '-' || ch == '+' || ch == '.' ||
                        ch == 'e' || ch == 'E';
        if (!ok) {
            return false;
        }
    }
    std::istringstream iss{std::string(sv)};
    iss.imbue(std::locale::classic());
    float val = 0.0f;
    iss >> val;
    if (iss.fail() || !iss.eof() || !std::isfinite(val)) {
        return false;
    }
    out = val;
    return true;
}

void append_f32_line(std::string& out, std::string_view key, float value) {
    char buf[64];
    const float safe_val = std::isfinite(value) ? value : 0.0f;
    const int written = std::snprintf(buf, sizeof(buf), "%.4f", static_cast<double>(safe_val));
    out.append(key);
    out.append(" = ");
    if (written > 0) {
        const auto len = static_cast<std::size_t>(std::min<int>(written, static_cast<int>(sizeof(buf) - 1u)));
        for (std::size_t i = 0; i < len; ++i) {
            out.push_back(buf[i] == ',' ? '.' : buf[i]);
        }
    } else {
        out.append("0.0000");
    }
    out.push_back('\n');
}

void append_u32_line(std::string& out, std::string_view key, uint32_t value) {
    char buf[32];
    const auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), value);
    out.append(key);
    out.append(" = ");
    if (ec == std::errc{}) {
        out.append(buf, static_cast<std::size_t>(ptr - buf));
    } else {
        out.push_back('0');
    }
    out.push_back('\n');
}

void append_hex32_line(std::string& out, std::string_view key, uint32_t value) {
    char buf[16];
    const int written = std::snprintf(buf, sizeof(buf), "%08x", value);
    out.append(key);
    out.append(" = ");
    if (written > 0) {
        out.append(buf, static_cast<std::size_t>(written));
    } else {
        out.append("00000000");
    }
    out.push_back('\n');
}

void append_str_line(std::string& out, std::string_view key, std::string_view value) {
    out.append(key);
    out.append(" = ");
    for (char ch : value) {
        if (ch != '\r' && ch != '\n') {
            out.push_back(ch);
        }
    }
    out.push_back('\n');
}

enum class BossStage : uint8_t {
    Approach = 0,
    Telegraph = 1,
    Attack = 2,
    Recover = 3
};

} // namespace

WorldMap WorldMap::create_default_castle_campaign() {
    WorldMap map;
    map.rooms_.reserve(3u);

    // Room 0: Cathedral Nave (0, 0) — entry hub with Checkpoint Altar
    RoomNode nave{};
    nave.id = 0u;
    nave.name = "Cathedral Nave";
    nave.scene_path = "assets/scenes/gothic_cathedral.uscene";
    nave.grid_x = 0;
    nave.grid_y = 0;
    nave.visited = true;
    nave.cleared = false;
    nave.is_boss_room = false;
    nave.checkpoint = CheckpointAltar{{-5.0f, -1.7f}, 1.35f, false};
    nave.portals.push_back(RoomPortal{
        umbra::math::Aabb2D{8.2f, -3.0f, 9.6f, 2.5f},
        1u,
        umbra::math::Vec2{-7.4f, -1.7f},
        false,
        false
    });

    // Room 1: Bell Tower (1, 0) — vertical gauntlet leading to Boss Arena
    RoomNode tower{};
    tower.id = 1u;
    tower.name = "Bell Tower";
    tower.scene_path = "assets/scenes/bell_tower.uscene";
    tower.grid_x = 1;
    tower.grid_y = 0;
    tower.visited = false;
    tower.cleared = false;
    tower.is_boss_room = false;
    tower.portals.push_back(RoomPortal{
        umbra::math::Aabb2D{-9.6f, -3.0f, -8.2f, 2.5f},
        0u,
        umbra::math::Vec2{7.4f, -1.7f},
        false,
        false
    });
    tower.portals.push_back(RoomPortal{
        umbra::math::Aabb2D{8.2f, -3.0f, 9.6f, 2.5f},
        2u,
        umbra::math::Vec2{-7.4f, -1.7f},
        true,
        true
    });

    // Room 2: Throne of Ash (2, 0) — Ashen Sovereign Boss Arena with return portal
    RoomNode throne{};
    throne.id = 2u;
    throne.name = "Throne of Ash";
    throne.scene_path = "assets/scenes/throne_of_ash.uscene";
    throne.grid_x = 2;
    throne.grid_y = 0;
    throne.visited = false;
    throne.cleared = false;
    throne.is_boss_room = true;
    throne.portals.push_back(RoomPortal{
        umbra::math::Aabb2D{-9.6f, -3.0f, -8.2f, 2.5f},
        1u,
        umbra::math::Vec2{7.4f, -1.7f},
        true,
        true
    });

    map.rooms_.push_back(std::move(nave));
    map.rooms_.push_back(std::move(tower));
    map.rooms_.push_back(std::move(throne));
    map.current_room_id_ = 0u;
    return map;
}

const RoomNode& WorldMap::current_room() const noexcept {
    if (const RoomNode* found = find_room(current_room_id_)) {
        return *found;
    }
    if (!rooms_.empty()) {
        return rooms_.front();
    }
    static const RoomNode kFallback{};
    return kFallback;
}

RoomNode* WorldMap::find_room(uint32_t room_id) noexcept {
    for (RoomNode& room : rooms_) {
        if (room.id == room_id) {
            return &room;
        }
    }
    return nullptr;
}

const RoomNode* WorldMap::find_room(uint32_t room_id) const noexcept {
    for (const RoomNode& room : rooms_) {
        if (room.id == room_id) {
            return &room;
        }
    }
    return nullptr;
}

bool WorldMap::enter_room(uint32_t room_id) noexcept {
    RoomNode* room = find_room(room_id);
    if (room == nullptr) {
        return false;
    }
    current_room_id_ = room_id;
    room->visited = true;
    return true;
}

void WorldMap::mark_room_cleared(uint32_t room_id) noexcept {
    RoomNode* room = find_room(room_id);
    if (room == nullptr) {
        return;
    }
    room->cleared = true;
    for (RoomPortal& portal : room->portals) {
        if (portal.locked_until_clear) {
            portal.initially_locked = true;
        }
        portal.locked_until_clear = false;
    }
}

std::optional<WorldMap::PortalTransition> WorldMap::check_portal_transition(
    umbra::math::Vec2 player_pos) const noexcept {
    const RoomNode* room = find_room(current_room_id_);
    if (room == nullptr) {
        return std::nullopt;
    }

    for (const RoomPortal& portal : room->portals) {
        if (portal.locked_until_clear && !room->cleared) {
            continue;
        }
        if (point_in_aabb(player_pos, portal.trigger)) {
            return PortalTransition{portal.target_room_id, portal.target_spawn};
        }
    }
    return std::nullopt;
}

bool WorldMap::try_activate_checkpoint(umbra::math::Vec2 player_pos) noexcept {
    RoomNode* room = find_room(current_room_id_);
    if (room == nullptr || !room->checkpoint.has_value()) {
        return false;
    }

    CheckpointAltar& altar = *room->checkpoint;
    if (altar.activated) {
        return false;
    }
    const float dist = umbra::math::length(player_pos - altar.pos);
    if (dist <= altar.interact_radius) {
        altar.activated = true;
        return true;
    }
    return false;
}

uint32_t compute_crc32(std::span<const uint8_t> data) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (uint8_t byte : data) {
        const uint32_t idx = (crc ^ static_cast<uint32_t>(byte)) & 0xFFu;
        crc = kCrc32Table[idx] ^ (crc >> 8u);
    }
    return crc ^ 0xFFFFFFFFu;
}

std::string serialize_save_text(const SaveData& data) {
    std::string payload;
    payload.reserve(448u);

    const std::string_view locale_sv = data.locale.empty() ? std::string_view("pt-BR") : std::string_view(data.locale);
    const float safe_touch_scale = std::isfinite(data.touch_scale)
        ? umbra::math::clamp(data.touch_scale, 0.8f, 1.4f)
        : 1.0f;
    const float safe_touch_opacity = std::isfinite(data.touch_opacity)
        ? umbra::math::clamp(data.touch_opacity, 0.2f, 1.0f)
        : 0.78f;
    const uint32_t safe_blood_mode = std::min<uint32_t>(static_cast<uint32_t>(data.blood_accessibility), 2u);

    payload.append("# Umbra25D Save v2\n");
    append_u32_line(payload, "version", 2u);
    append_u32_line(payload, "current_room_id", data.current_room_id);
    append_f32_line(payload, "checkpoint_x", data.checkpoint_pos.x);
    append_f32_line(payload, "checkpoint_y", data.checkpoint_pos.y);
    append_f32_line(payload, "player_hp", data.player_hp);
    append_f32_line(payload, "player_max_hp", data.player_max_hp);
    append_u32_line(payload, "rooms_visited_mask", data.rooms_visited_mask);
    append_u32_line(payload, "rooms_cleared_mask", data.rooms_cleared_mask);
    append_u32_line(payload, "enemies_defeated", data.enemies_defeated);
    append_u32_line(payload, "perfect_dodges", data.perfect_dodges);
    append_u32_line(payload, "boss_defeated", data.boss_defeated ? 1u : 0u);
    append_str_line(payload, "locale", locale_sv);
    append_f32_line(payload, "touch_scale", safe_touch_scale);
    append_f32_line(payload, "touch_opacity", safe_touch_opacity);
    append_u32_line(payload, "touch_mirrored", data.touch_mirrored ? 1u : 0u);
    append_u32_line(payload, "blood_accessibility", safe_blood_mode);
    append_u32_line(payload, "profile_portrait_id", static_cast<uint32_t>(std::min<uint8_t>(data.profile_portrait_id, 4u)));
    append_u32_line(payload, "selected_hero_id", static_cast<uint32_t>(std::min<uint8_t>(data.selected_hero_id, 4u)));
    append_u32_line(payload, "rune_focus", static_cast<uint32_t>(std::min<uint8_t>(data.rune_focus, 2u)));
    if (!data.selected_rune_node_id.empty()) {
        append_str_line(payload, "selected_rune_node_id", data.selected_rune_node_id);
    }
    if (!data.equipped_loadout.empty()) {
        append_str_line(payload, "equipped_loadout", data.equipped_loadout);
    }

    const std::span<const uint8_t> bytes{
        reinterpret_cast<const uint8_t*>(payload.data()),
        payload.size()
    };
    const uint32_t crc = compute_crc32(bytes);
    append_hex32_line(payload, "crc32", crc);
    return payload;
}

std::expected<SaveData, std::string> deserialize_save_text(std::string_view text) {
    if (text.empty()) {
        return std::unexpected("Save file is empty");
    }

    // Locate the final crc32 line and separate the signed payload slice
    const std::size_t crc_key_pos = text.rfind("crc32");
    if (crc_key_pos == std::string_view::npos) {
        return std::unexpected("Save file missing crc32 checksum line");
    }
    // crc32 line must start at line boundary
    if (crc_key_pos > 0u && text[crc_key_pos - 1u] != '\n') {
        return std::unexpected("Malformed crc32 line placement in save file");
    }

    const std::string_view payload = text.substr(0u, crc_key_pos);
    std::string_view crc_line = text.substr(crc_key_pos);
    const std::size_t newline_after_crc = crc_line.find('\n');
    if (newline_after_crc != std::string_view::npos) {
        const std::string_view trailing = trim_ws(crc_line.substr(newline_after_crc + 1u));
        if (!trailing.empty()) {
            return std::unexpected("Unexpected trailing data after crc32 checksum");
        }
        crc_line = crc_line.substr(0u, newline_after_crc);
    }

    const std::size_t eq_crc = crc_line.find('=');
    if (eq_crc == std::string_view::npos) {
        return std::unexpected("Malformed crc32 checksum syntax");
    }
    const std::string_view crc_key = trim_ws(crc_line.substr(0u, eq_crc));
    const std::string_view crc_val_str = trim_ws(crc_line.substr(eq_crc + 1u));
    if (crc_key != "crc32" || crc_val_str.size() != 8u) {
        return std::unexpected("Invalid crc32 field format (expected 8 hex digits)");
    }

    uint32_t expected_crc = 0u;
    if (!parse_u32(crc_val_str, expected_crc, 16)) {
        return std::unexpected("Invalid hexadecimal crc32 value");
    }

    const std::span<const uint8_t> payload_bytes{
        reinterpret_cast<const uint8_t*>(payload.data()),
        payload.size()
    };
    const uint32_t actual_crc = compute_crc32(payload_bytes);
    if (actual_crc != expected_crc) {
        return std::unexpected("Save file CRC32 mismatch (corrupted or tampered)");
    }

    SaveData data{};
    bool saw_version = false;

    std::size_t pos = 0u;
    while (pos < payload.size()) {
        const std::size_t nl = payload.find('\n', pos);
        const std::string_view raw_line =
            (nl == std::string_view::npos) ? payload.substr(pos) : payload.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? payload.size() : (nl + 1u);

        const std::string_view line = trim_ws(raw_line);
        if (line.empty() || line.front() == '#') {
            continue;
        }

        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) {
            return std::unexpected("Malformed key=value entry in save file");
        }

        const std::string_view key = trim_ws(line.substr(0u, eq));
        const std::string_view val = trim_ws(line.substr(eq + 1u));

        if (key == "version") {
            if (!parse_u32(val, data.version)) {
                return std::unexpected("Invalid version in save file");
            }
            saw_version = true;
        } else if (key == "current_room_id") {
            if (!parse_u32(val, data.current_room_id)) {
                return std::unexpected("Invalid current_room_id in save file");
            }
        } else if (key == "checkpoint_x") {
            if (!parse_f32(val, data.checkpoint_pos.x)) {
                return std::unexpected("Invalid checkpoint_x in save file");
            }
        } else if (key == "checkpoint_y") {
            if (!parse_f32(val, data.checkpoint_pos.y)) {
                return std::unexpected("Invalid checkpoint_y in save file");
            }
        } else if (key == "player_hp") {
            if (!parse_f32(val, data.player_hp)) {
                return std::unexpected("Invalid player_hp in save file");
            }
        } else if (key == "player_max_hp") {
            if (!parse_f32(val, data.player_max_hp)) {
                return std::unexpected("Invalid player_max_hp in save file");
            }
        } else if (key == "rooms_visited_mask") {
            if (!parse_u32(val, data.rooms_visited_mask)) {
                return std::unexpected("Invalid rooms_visited_mask in save file");
            }
        } else if (key == "rooms_cleared_mask") {
            if (!parse_u32(val, data.rooms_cleared_mask)) {
                return std::unexpected("Invalid rooms_cleared_mask in save file");
            }
        } else if (key == "enemies_defeated") {
            if (!parse_u32(val, data.enemies_defeated)) {
                return std::unexpected("Invalid enemies_defeated in save file");
            }
        } else if (key == "perfect_dodges") {
            if (!parse_u32(val, data.perfect_dodges)) {
                return std::unexpected("Invalid perfect_dodges in save file");
            }
        } else if (key == "boss_defeated") {
            uint32_t flag = 0u;
            if (!parse_u32(val, flag) || flag > 1u) {
                return std::unexpected("Invalid boss_defeated flag in save file");
            }
            data.boss_defeated = (flag != 0u);
        } else if (key == "locale") {
            if (val.empty()) {
                return std::unexpected("Invalid empty locale in save file");
            }
            data.locale = std::string(val);
        } else if (key == "touch_scale") {
            if (!parse_f32(val, data.touch_scale)) {
                return std::unexpected("Invalid touch_scale in save file");
            }
        } else if (key == "touch_opacity") {
            if (!parse_f32(val, data.touch_opacity)) {
                return std::unexpected("Invalid touch_opacity in save file");
            }
        } else if (key == "touch_mirrored") {
            uint32_t flag = 0u;
            if (!parse_u32(val, flag) || flag > 1u) {
                return std::unexpected("Invalid touch_mirrored flag in save file");
            }
            data.touch_mirrored = (flag != 0u);
        } else if (key == "blood_accessibility") {
            uint32_t mode = 0u;
            if (!parse_u32(val, mode) || mode > 2u) {
                return std::unexpected("Invalid blood_accessibility value in save file (expected 0..2)");
            }
            data.blood_accessibility = static_cast<uint8_t>(mode);
        } else if (key == "profile_portrait_id") {
            uint32_t pid = 0u;
            if (!parse_u32(val, pid) || pid > 4u) {
                return std::unexpected("Invalid profile_portrait_id in save file (expected 0..4)");
            }
            data.profile_portrait_id = static_cast<uint8_t>(pid);
        } else if (key == "selected_hero_id") {
            uint32_t hid = 0u;
            if (!parse_u32(val, hid) || hid > 4u) {
                return std::unexpected("Invalid selected_hero_id in save file (expected 0..4)");
            }
            data.selected_hero_id = static_cast<uint8_t>(hid);
        } else if (key == "rune_focus") {
            uint32_t rf = 0u;
            if (!parse_u32(val, rf) || rf > 2u) {
                return std::unexpected("Invalid rune_focus in save file (expected 0..2)");
            }
            data.rune_focus = static_cast<uint8_t>(rf);
        } else if (key == "selected_rune_node_id") {
            data.selected_rune_node_id = std::string(val);
        } else if (key == "equipped_loadout") {
            data.equipped_loadout = std::string(val);
        } else {
            return std::unexpected("Unknown key in save file: " + std::string(key));
        }
    }

    if (!saw_version || data.version == 0u || data.version > 2u) {
        return std::unexpected("Unsupported or missing save file version");
    }
    if (data.version == 1u) {
        // Automatic v1 -> v2 migration with canonical defaults for persisted user settings.
        data.locale = "pt-BR";
        data.touch_scale = 1.0f;
        data.touch_opacity = 0.78f;
        data.touch_mirrored = false;
        data.blood_accessibility = 0u;
        data.version = 2u;
    }
    if (data.player_max_hp <= 0.0f) {
        return std::unexpected("Invalid player_max_hp <= 0 in save file");
    }
    data.player_hp = umbra::math::clamp(data.player_hp, 0.0f, data.player_max_hp);
    data.touch_scale = umbra::math::clamp(data.touch_scale, 0.8f, 1.4f);
    data.touch_opacity = umbra::math::clamp(data.touch_opacity, 0.2f, 1.0f);
    if (data.locale.empty()) {
        data.locale = "pt-BR";
    }
    return data;
}

std::expected<void, std::string> save_game_file(
    const std::string& path,
    const SaveData& data) {
    if (path.empty()) {
        return std::unexpected("Save file path cannot be empty");
    }

    const std::filesystem::path save_path(path);
    if (save_path.has_parent_path()) {
        std::error_code dir_ec;
        std::filesystem::create_directories(save_path.parent_path(), dir_ec);
    }

    const std::string serialized = serialize_save_text(data);
    const std::string tmp_path = path + ".tmp";

    {
        std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return std::unexpected("Failed to open temporary save file: " + tmp_path);
        }
        out.write(serialized.data(), static_cast<std::streamsize>(serialized.size()));
        out.flush();
        if (!out.good()) {
            out.close();
            std::error_code rm_ec;
            std::filesystem::remove(tmp_path, rm_ec);
            return std::unexpected("Failed while writing temporary save file: " + tmp_path);
        }
    }

    std::error_code ec;
    std::filesystem::rename(tmp_path, path, ec);
    if (ec) {
        std::error_code rm_ec;
        std::filesystem::remove(tmp_path, rm_ec);
        return std::unexpected("Failed to atomically rename save file: " + ec.message());
    }

    return {};
}

std::expected<SaveData, std::string> load_game_file(const std::string& path) {
    constexpr uint64_t kMaxSaveFileBytes = 4u * 1024u * 1024u; // 4 MiB hard cap

    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        return std::unexpected("Failed to open save file: " + path);
    }

    const std::streampos end_pos = in.tellg();
    if (end_pos < 0) {
        return std::unexpected("Failed to determine save file size: " + path);
    }

    const auto size_u64 = static_cast<uint64_t>(end_pos);
    if (size_u64 > kMaxSaveFileBytes) {
        return std::unexpected("Save file exceeds maximum allowed size (4 MiB): " + path);
    }

    const auto size = static_cast<std::size_t>(size_u64);
    in.seekg(0, std::ios::beg);

    std::string content(size, '\0');
    if (size > 0u) {
        in.read(content.data(), static_cast<std::streamsize>(size));
        if (!in) {
            return std::unexpected("Failed while reading save file: " + path);
        }
    }

    return deserialize_save_text(content);
}

SaveData capture_save(
    const WorldMap& map,
    umbra::math::Vec2 spawn,
    float hp,
    float max_hp,
    uint32_t enemies_defeated,
    uint32_t perfect_dodges,
    bool boss_defeated) noexcept {
    SaveData save{};
    save.version = 2u;
    save.current_room_id = map.current_room_id();
    save.checkpoint_pos = {
        std::isfinite(spawn.x) ? spawn.x : 0.0f,
        std::isfinite(spawn.y) ? spawn.y : 0.0f
    };
    save.player_max_hp = (std::isfinite(max_hp) && max_hp > 0.0f) ? max_hp : 100.0f;
    save.player_hp = std::isfinite(hp)
        ? umbra::math::clamp(hp, 0.0f, save.player_max_hp)
        : save.player_max_hp;
    save.rooms_visited_mask = 0u;
    save.rooms_cleared_mask = 0u;
    save.enemies_defeated = enemies_defeated;
    save.perfect_dodges = perfect_dodges;
    save.boss_defeated = boss_defeated;

    for (const RoomNode& room : map.rooms()) {
        if (room.id < 32u) {
            const uint32_t bit = uint32_t{1} << room.id;
            if (room.visited) {
                save.rooms_visited_mask |= bit;
            }
            if (room.cleared) {
                save.rooms_cleared_mask |= bit;
            }
        }
    }
    return save;
}

void apply_save(WorldMap& map, const SaveData& save) noexcept {
    for (const RoomNode& room_view : map.rooms()) {
        RoomNode* room = map.find_room(room_view.id);
        if (room == nullptr) {
            continue;
        }
        if (room->id < 32u) {
            const uint32_t bit = uint32_t{1} << room->id;
            room->visited = (save.rooms_visited_mask & bit) != 0u;
            room->cleared = (save.rooms_cleared_mask & bit) != 0u;
            if (room->cleared) {
                for (RoomPortal& portal : room->portals) {
                    if (portal.locked_until_clear) {
                        portal.initially_locked = true;
                    }
                    portal.locked_until_clear = false;
                }
            } else {
                for (RoomPortal& portal : room->portals) {
                    if (portal.initially_locked) {
                        portal.locked_until_clear = true;
                    }
                }
            }
        }
        if (room->checkpoint.has_value()) {
            room->checkpoint->activated = (room->id == save.current_room_id);
        }
    }

    if (!map.enter_room(save.current_room_id)) {
        (void)map.enter_room(0u);
    }
}

BossStepOutput update_boss_ai(
    BossState& boss,
    const physics::CharacterState2D& body,
    const combat::Hurtbox2D& hurtbox,
    umbra::math::Vec2 player_pos) noexcept {
    BossStepOutput out{};
    boss.phase_just_changed = false;

    const float dx = player_pos.x - body.pos.x;
    const float dy = player_pos.y - body.pos.y;
    const float dist = std::abs(dx);
    const float facing = dx >= 0.0f ? 1.0f : -1.0f;
    out.desired_facing = facing;

    if (!hurtbox.alive()) {
        boss.telegraph_ratio = 0.0f;
        out.telegraph_ratio = 0.0f;
        return out;
    }

    // Automatic Phase 2 transition at <= 50% HP with shockwave burst
    if (boss.phase == 1u && hurtbox.max_hp > 0.0f && hurtbox.hp <= (0.5f * hurtbox.max_hp)) {
        boss.phase = 2u;
        boss.phase_just_changed = true;
        boss.ai_stage = static_cast<uint8_t>(BossStage::Approach);
        boss.state_ticks = 0u;
        boss.cooldown_ticks = 12u;
        boss.telegraph_ratio = 0.0f;
        boss.locked_facing = facing;
        boss.pending_move = combat::AttackMoveId::BossLunge;

        out.entered_phase_2 = true;
        out.trigger_shockwave_vfx = true;
        out.desired_move = boss.pending_move;
        out.telegraph_ratio = 0.0f;
        return out;
    }

    // Freeze AI progression during hitstop frames
    if (body.hitstop_timer > 0u) {
        out.desired_move = boss.pending_move;
        out.telegraph_ratio = boss.telegraph_ratio;
        out.desired_facing = boss.locked_facing;
        return out;
    }

    const bool p2 = boss.enraged();
    const uint16_t telegraph_ticks = p2 ? uint16_t{28} : uint16_t{44};
    const uint16_t base_recover_ticks = p2 ? uint16_t{22} : uint16_t{36};
    const uint16_t post_cooldown = p2 ? uint16_t{20} : uint16_t{42};
    const float approach_speed = p2 ? 0.85f : 0.55f;
    const float attack_range = p2 ? 3.25f : 2.65f;
    const float vertical_attack_range = 2.6f;

    const auto stage = static_cast<BossStage>(boss.ai_stage);
    switch (stage) {
        case BossStage::Approach: {
            boss.telegraph_ratio = 0.0f;
            boss.locked_facing = facing;
            if (boss.cooldown_ticks > 0u) {
                boss.cooldown_ticks = static_cast<uint16_t>(boss.cooldown_ticks - 1u);
            }

            if (dist > attack_range * 0.78f) {
                out.move_x = facing * approach_speed;
            }

            if (dist <= attack_range &&
                std::abs(dy) <= vertical_attack_range &&
                boss.cooldown_ticks == 0u &&
                hurtbox.hitstun_ticks == 0u) {
                if (p2) {
                    boss.pending_move = ((boss.attack_counter & 1u) == 0u)
                        ? combat::AttackMoveId::WardenSlam
                        : combat::AttackMoveId::BossLunge;
                } else {
                    boss.pending_move = combat::AttackMoveId::WardenSlam;
                }
                boss.locked_facing = facing;
                boss.ai_stage = static_cast<uint8_t>(BossStage::Telegraph);
                boss.state_ticks = 0u;
                out.desired_move = boss.pending_move;
                out.desired_facing = boss.locked_facing;
            }
            break;
        }

        case BossStage::Telegraph: {
            boss.state_ticks = static_cast<uint16_t>(boss.state_ticks + 1u);
            boss.telegraph_ratio = umbra::math::saturate(
                static_cast<float>(boss.state_ticks) / static_cast<float>(telegraph_ticks));
            out.telegraph_ratio = boss.telegraph_ratio;
            out.desired_move = boss.pending_move;
            out.desired_facing = boss.locked_facing;

            if (boss.state_ticks >= telegraph_ticks) {
                out.trigger_attack = true;
                out.desired_move = boss.pending_move;
                if (boss.pending_move == combat::AttackMoveId::WardenSlam) {
                    out.trigger_shockwave_vfx = true;
                } else if (boss.pending_move == combat::AttackMoveId::BossLunge ||
                           boss.pending_move == combat::AttackMoveId::StalkerLunge) {
                    out.move_x = boss.locked_facing;
                }
                boss.attack_counter = static_cast<uint8_t>(boss.attack_counter + 1u);
                boss.ai_stage = static_cast<uint8_t>(BossStage::Attack);
                boss.state_ticks = 0u;
                boss.telegraph_ratio = 0.0f;
            }
            break;
        }

        case BossStage::Attack: {
            boss.state_ticks = static_cast<uint16_t>(boss.state_ticks + 1u);
            boss.telegraph_ratio = 0.0f;
            out.desired_move = boss.pending_move;
            out.desired_facing = boss.locked_facing;

            if (boss.pending_move == combat::AttackMoveId::BossLunge ||
                boss.pending_move == combat::AttackMoveId::StalkerLunge) {
                out.move_x = boss.locked_facing * (p2 ? 1.0f : 0.75f);
            }

            const combat::AttackFrameData& move_data = combat::get_move_data(boss.pending_move);
            const uint16_t active_window = static_cast<uint16_t>(
                move_data.startup_ticks + move_data.active_ticks);
            const uint16_t attack_ticks = std::max<uint16_t>(12u, active_window);
            if (boss.state_ticks >= attack_ticks) {
                boss.ai_stage = static_cast<uint8_t>(BossStage::Recover);
                boss.state_ticks = 0u;
            }
            break;
        }

        case BossStage::Recover: {
            boss.state_ticks = static_cast<uint16_t>(boss.state_ticks + 1u);
            boss.telegraph_ratio = 0.0f;
            out.desired_move = boss.pending_move;

            const uint16_t move_recover = combat::get_move_data(boss.pending_move).recovery_ticks;
            const uint16_t recover_ticks = std::max(base_recover_ticks, move_recover);
            if (boss.state_ticks >= recover_ticks) {
                boss.ai_stage = static_cast<uint8_t>(BossStage::Approach);
                boss.state_ticks = 0u;
                boss.cooldown_ticks = post_cooldown;
            }
            break;
        }
    }

    return out;
}

} // namespace umbra::game
