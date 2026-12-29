#include "blood_song/DesktopSession.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <utility>

namespace blood_song {

namespace {
[[nodiscard]] float clamp_cfg_gain(float v) noexcept {
    if (!std::isfinite(v)) return 1.0f;
    return std::clamp(v, 0.0f, 1.0f);
}
} // namespace

FrameInput map_window_input_to_frame_input(
    const umbra::platform::WindowInputState& win_in) noexcept {
    FrameInput out{};
    out.move_x = win_in.character.move_x;
    out.jump_pressed = win_in.character.jump_pressed;
    out.jump_held = win_in.character.jump_held;
    out.jump_released = win_in.character.jump_released;
    out.dodge_pressed = win_in.character.backdash_pressed;
    out.attack_pressed = win_in.character.attack_pressed;
    out.dir_up = win_in.move_up_held;
    out.dir_down = win_in.character.down_held || win_in.move_down_held;
    out.slot1_pressed = win_in.slot1_pressed;
    out.slot2_pressed = win_in.slot2_pressed;
    out.slot3_pressed = win_in.slot3_pressed;
    out.slot4_pressed = win_in.slot4_pressed;
    out.potion_pressed = win_in.potion_pressed;
    out.pause_pressed = win_in.toggle_pause_pressed;
    return out;
}

umbra::input::SemanticInputState map_window_input_to_semantic(
    const umbra::platform::WindowInputState& win_in) noexcept {
    using umbra::input::SemanticAction;
    umbra::input::SemanticInputState sem{};
    sem.move_x = win_in.character.move_x;
    sem.move_y = (win_in.move_down_held ? 1.0f : 0.0f) - (win_in.move_up_held ? 1.0f : 0.0f);

    sem.set_held(SemanticAction::MoveLeft, win_in.character.move_x < -0.2f);
    sem.set_held(SemanticAction::MoveRight, win_in.character.move_x > 0.2f);
    sem.set_held(SemanticAction::MoveUp, win_in.move_up_held);
    sem.set_held(SemanticAction::MoveDown, win_in.move_down_held || win_in.character.down_held);
    sem.set_held(SemanticAction::Jump, win_in.character.jump_held);

    auto set_pressed = [&](SemanticAction action, bool pressed) {
        if (pressed) {
            sem.pressed_mask |= (1u << static_cast<std::uint32_t>(action));
        }
    };
    set_pressed(SemanticAction::MoveUp, win_in.move_up_pressed);
    set_pressed(SemanticAction::MoveDown, win_in.move_down_pressed);
    set_pressed(SemanticAction::Jump, win_in.character.jump_pressed);
    set_pressed(SemanticAction::Attack, win_in.character.attack_pressed);
    set_pressed(SemanticAction::Dodge, win_in.character.backdash_pressed);
    set_pressed(SemanticAction::Slot1, win_in.slot1_pressed);
    set_pressed(SemanticAction::Slot2, win_in.slot2_pressed);
    set_pressed(SemanticAction::Slot3, win_in.slot3_pressed);
    set_pressed(SemanticAction::Slot4, win_in.slot4_pressed);
    set_pressed(SemanticAction::Potion, win_in.potion_pressed);
    set_pressed(SemanticAction::Pause, win_in.toggle_pause_pressed);
    set_pressed(SemanticAction::Confirm, win_in.confirm_pressed);
    set_pressed(SemanticAction::Cancel, win_in.cancel_pressed);

    return sem;
}

DesktopSession::DesktopSession(GameWorld& world, std::string save_path)
    : world_(world), save_path_(std::move(save_path)) {}

void DesktopSession::set_master_volume(float vol) noexcept {
    master_volume_ = clamp_cfg_gain(vol);
}

void DesktopSession::set_music_volume(float vol) noexcept {
    music_volume_ = clamp_cfg_gain(vol);
}

void DesktopSession::set_sfx_volume(float vol) noexcept {
    sfx_volume_ = clamp_cfg_gain(vol);
}

void DesktopSession::apply_audio_settings(BloodSongAudio* audio) const noexcept {
    if (audio == nullptr) return;
    audio->set_master_volume(master_volume_);
    audio->set_music_volume(music_volume_);
    audio->set_sfx_volume(sfx_volume_);
    audio->set_reverb_preset(reverb_preset_);
}

bool DesktopSession::load_settings() {
    const std::string path = settings_path();
    if (path.empty()) return false;
    std::ifstream in(path);
    if (!in.is_open()) return false;

    std::string line;
    bool loaded_any = false;
    while (std::getline(in, line)) {
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0u, eq);
        const std::string val = line.substr(eq + 1u);
        if (key == "master_volume") {
            master_volume_ = clamp_cfg_gain(std::strtof(val.c_str(), nullptr));
            loaded_any = true;
        } else if (key == "music_volume") {
            music_volume_ = clamp_cfg_gain(std::strtof(val.c_str(), nullptr));
            loaded_any = true;
        } else if (key == "sfx_volume") {
            sfx_volume_ = clamp_cfg_gain(std::strtof(val.c_str(), nullptr));
            loaded_any = true;
        } else if (key == "reverb_preset") {
            const unsigned long rp = std::strtoul(val.c_str(), nullptr, 10);
            if (rp <= static_cast<unsigned long>(umbra::audio::ReverbPreset::Crypt)) {
                reverb_preset_ = static_cast<umbra::audio::ReverbPreset>(rp);
                loaded_any = true;
            }
        } else if (key == "bindings") {
            if (bindings_.deserialize_kv(val)) {
                loaded_any = true;
            }
        }
    }
    return loaded_any;
}

bool DesktopSession::save_settings() const {
    const std::string path = settings_path();
    if (path.empty()) return false;
    std::ofstream out(path, std::ios::trunc);
    if (!out.is_open()) return false;
    out << "master_volume=" << master_volume_ << "\n"
        << "music_volume=" << music_volume_ << "\n"
        << "sfx_volume=" << sfx_volume_ << "\n"
        << "reverb_preset=" << static_cast<unsigned>(reverb_preset_) << "\n"
        << "bindings=" << bindings_.serialize_kv() << "\n";
    return out.good();
}

void DesktopSession::reset_defaults() noexcept {
    locale_ = "pt-BR";
    cleared_stages_mask_ = 0u;
    last_room_index_ = 1u;
    checkpoint_x_ = 2.6f;
    checkpoint_y_ = 0.0f;
    master_volume_ = 1.0f;
    music_volume_ = 0.72f;
    sfx_volume_ = 1.0f;
    reverb_preset_ = umbra::audio::ReverbPreset::Forest;
    bindings_ = umbra::input::InputBindings::defaults();
    auto_paused_by_focus_ = false;
    quit_requested_ = false;
    victory_saved_for_stage_ = false;
    world_.set_unlocked_stages_mask(1u);
    world_.set_stage_select_cursor(1u);
    world_.set_selected_hero_id(0u);
    world_.set_blood_accessibility(0u);
    world_.set_perfect_dodges(0u);
    world_.set_boss_defeated(false);
    world_.rpg() = RpgLoadout{};
}

bool DesktopSession::load_save() {
    if (save_path_.empty()) {
        reset_defaults();
        return false;
    }

    const auto loaded = umbra::game::load_game_file(save_path_);
    if (!loaded.has_value()) {
        reset_defaults();
        (void)load_settings();
        return false;
    }

    const umbra::game::SaveData& sd = *loaded;
    const std::uint32_t max_stage = std::max<std::uint32_t>(
        1u, static_cast<std::uint32_t>(world_.catalog().slice_stages.size()));
    const std::uint32_t stage = std::clamp(
        sd.current_room_id == 0u ? 1u : sd.current_room_id, 1u, max_stage);

    world_.set_unlocked_stages_mask(sd.rooms_visited_mask | 1u);
    cleared_stages_mask_ = sd.rooms_cleared_mask;
    world_.set_stage_select_cursor(stage);
    world_.set_selected_hero_id(sd.selected_hero_id);
    world_.set_blood_accessibility(sd.blood_accessibility);
    world_.set_perfect_dodges(sd.perfect_dodges);
    world_.set_boss_defeated(sd.boss_defeated);
    world_.rpg() = RpgLoadout{};
    if (!sd.equipped_loadout.empty()) {
        world_.rpg().deserialize_kv(sd.equipped_loadout);
    }
    (void)world_.rpg().set_rune_focus(sd.rune_focus, world_.rpg().rune_rank());

    locale_ = sd.locale.empty() ? std::string("pt-BR") : sd.locale;
    checkpoint_x_ = sd.checkpoint_pos.x;
    checkpoint_y_ = std::max(0.0f, sd.checkpoint_pos.y);
    (void)load_settings();
    return true;
}

bool DesktopSession::save_now() const {
    if (save_path_.empty()) {
        return false;
    }

    umbra::game::SaveData sd{};
    sd.version = 2u;
    sd.current_room_id = world_.current_stage_number();
    sd.checkpoint_pos = {checkpoint_x_, checkpoint_y_};
    sd.player_hp = world_.player().hp;
    sd.player_max_hp = std::max(1.0f, world_.player().max_hp);
    sd.rooms_visited_mask = world_.unlocked_stages_mask() | 1u;
    sd.rooms_cleared_mask = cleared_stages_mask_;
    sd.enemies_defeated = world_.kills_total();
    sd.perfect_dodges = world_.perfect_dodges();
    sd.boss_defeated = world_.boss_defeated();
    sd.locale = locale_.empty() ? std::string("pt-BR") : locale_;
    sd.blood_accessibility = world_.blood_accessibility();
    sd.selected_hero_id = world_.selected_hero_id();
    sd.profile_portrait_id = world_.selected_hero_id();
    sd.rune_focus = static_cast<std::uint8_t>(world_.rpg().active_rune_focus());
    sd.equipped_loadout = world_.rpg().serialize_kv();

    return umbra::game::save_game_file(save_path_, sd).has_value();
}

void DesktopSession::handle_window_input(
    const umbra::platform::WindowInputState& win_in,
    BloodSongAudio* audio) {
    const std::uint32_t max_stage = std::max<std::uint32_t>(
        1u, static_cast<std::uint32_t>(world_.catalog().slice_stages.size()));

    // Track victory stage clear & auto-save once per victory
    if (world_.mode() == GameMode::Victory) {
        const std::uint32_t cur_stage = world_.current_stage_number();
        cleared_stages_mask_ |= (1u << (cur_stage - 1u));
        if (!victory_saved_for_stage_) {
            victory_saved_for_stage_ = true;
            (void)save_now();
        }
    } else {
        victory_saved_for_stage_ = false;
    }

    // Track checkpoint across continuous rooms
    if ((world_.mode() == GameMode::Playing || world_.mode() == GameMode::BossIntro) &&
        world_.room().room_index != last_room_index_) {
        last_room_index_ = world_.room().room_index;
        checkpoint_x_ = world_.player().x;
        checkpoint_y_ = world_.player().y;
    }

    // Focus-loss auto-pause while actively playing
    if (!win_in.focused && world_.mode() == GameMode::Playing) {
        world_.set_mode(GameMode::Paused);
        auto_paused_by_focus_ = true;
        if (audio != nullptr) {
            audio->set_paused(true);
        }
    }

    switch (world_.mode()) {
        case GameMode::TitleMenu: {
            if (win_in.confirm_pressed) {
                world_.set_mode(GameMode::StageSelect);
            } else if (win_in.cancel_pressed || win_in.quit_requested) {
                quit_requested_ = true;
            }
            break;
        }
        case GameMode::StageSelect: {
            const std::uint32_t unlocked = world_.unlocked_stages_mask() | 1u;
            std::uint32_t cursor = world_.stage_select_cursor();
            if (win_in.move_up_pressed) {
                for (std::uint32_t step = 1u; step <= max_stage; ++step) {
                    const std::uint32_t cand = (cursor > step) ? (cursor - step) : (max_stage + cursor - step);
                    if ((unlocked & (1u << (cand - 1u))) != 0u) {
                        cursor = cand;
                        break;
                    }
                }
                world_.set_stage_select_cursor(cursor);
            } else if (win_in.move_down_pressed) {
                for (std::uint32_t step = 1u; step <= max_stage; ++step) {
                    const std::uint32_t cand = ((cursor - 1u + step) % max_stage) + 1u;
                    if ((unlocked & (1u << (cand - 1u))) != 0u) {
                        cursor = cand;
                        break;
                    }
                }
                world_.set_stage_select_cursor(cursor);
            }
            if (win_in.confirm_pressed) {
                world_.start_stage(world_.stage_select_cursor());
                last_room_index_ = world_.room().room_index;
                checkpoint_x_ = world_.player().x;
                checkpoint_y_ = world_.player().y;
            } else if (win_in.cancel_pressed) {
                world_.set_mode(GameMode::TitleMenu);
            }
            break;
        }
        case GameMode::Playing:
        case GameMode::BossIntro: {
            if (win_in.respawn_pressed) {
                world_.respawn_at_checkpoint(checkpoint_x_, checkpoint_y_);
            } else if (win_in.quit_requested) {
                world_.set_mode(GameMode::Paused);
            }
            break;
        }
        case GameMode::Paused: {
            if (win_in.toggle_pause_pressed || win_in.cancel_pressed || win_in.confirm_pressed) {
                world_.set_mode(GameMode::Playing);
                auto_paused_by_focus_ = false;
            } else if (win_in.respawn_pressed) {
                world_.respawn_at_checkpoint(checkpoint_x_, checkpoint_y_);
                auto_paused_by_focus_ = false;
            }
            break;
        }
        case GameMode::Victory: {
            if (win_in.confirm_pressed) {
                const std::uint32_t next = world_.current_stage_number() + 1u;
                if (next <= max_stage) {
                    world_.set_stage_select_cursor(next);
                    world_.start_stage(next);
                    last_room_index_ = world_.room().room_index;
                    checkpoint_x_ = world_.player().x;
                    checkpoint_y_ = world_.player().y;
                } else {
                    world_.set_mode(GameMode::StageSelect);
                }
            } else if (win_in.cancel_pressed) {
                world_.set_mode(GameMode::StageSelect);
            }
            break;
        }
        case GameMode::GameOver: {
            if (win_in.confirm_pressed || win_in.respawn_pressed) {
                world_.respawn_at_checkpoint(checkpoint_x_, checkpoint_y_);
            } else if (win_in.cancel_pressed) {
                world_.set_mode(GameMode::TitleMenu);
            }
            break;
        }
    }

    if (win_in.save_pressed) {
        (void)save_now();
        (void)save_settings();
    }

    if (audio != nullptr) {
        audio->set_paused(world_.mode() == GameMode::Paused);
        if (world_.mode() == GameMode::Playing || world_.mode() == GameMode::BossIntro) {
            audio->switch_track(
                (world_.current_stage_number() >= 10u) ? BloodSongTrack::Boss : BloodSongTrack::Forest,
                0.85f);
        } else if (world_.mode() == GameMode::TitleMenu || world_.mode() == GameMode::StageSelect) {
            audio->switch_track(BloodSongTrack::Cathedral, 0.85f);
        }
    }
}

} // namespace blood_song
