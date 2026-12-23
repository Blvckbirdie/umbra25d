#include "umbra/scripting/ScriptHost.hpp"

#include <cstdint>

namespace {

using umbra::scripting::UmbraGameModuleAPI;
using umbra::scripting::UmbraScriptEvent;
using umbra::scripting::UmbraScriptEventKind;
using umbra::scripting::UmbraScriptHostServices;

struct SampleModuleState {
    std::uint32_t rooms_entered = 0u;
    std::uint32_t enemies_defeated = 0u;
    std::uint32_t perfect_dodges = 0u;
    std::uint32_t reload_generations = 0u;
    std::uint8_t boss_enraged = 0u;
};

constexpr std::uint32_t kDefaultRoomDefeatQuota = 2u;
constexpr std::uint16_t kSfxPerfectDodgeClip = 2u;
constexpr std::uint16_t kSfxPortalUnlockClip = 3u;
constexpr std::uint16_t kSfxBossPhaseClip = 4u;

[[nodiscard]] const char* banner_for_room(std::uint32_t room_id) noexcept {
    switch (room_id) {
        case 0u:
            return "THE MOONLIT NAVE";
        case 1u:
            return "BELLTOWER GALLERY";
        case 2u:
            return "SANCTUM OF ASH";
        default:
            return "SHADOW HALL";
    }
}

void sample_on_init(void* raw_state, const UmbraScriptHostServices* host) {
    if (raw_state != nullptr) {
        auto* state = static_cast<SampleModuleState*>(raw_state);
        *state = SampleModuleState{};
    }
    if (host != nullptr && host->log_msg != nullptr) {
        host->log_msg(host->user_data, "umbra_sample_module: initialized");
    }
}

void sample_on_reload(void* raw_state, const UmbraScriptHostServices* host) {
    if (raw_state != nullptr) {
        auto* state = static_cast<SampleModuleState*>(raw_state);
        ++state->reload_generations;
    }
    if (host != nullptr && host->log_msg != nullptr) {
        host->log_msg(host->user_data, "umbra_sample_module: hot-reloaded (state preserved)");
    }
}

void sample_on_event(
    void* raw_state,
    const UmbraScriptEvent* ev,
    const UmbraScriptHostServices* host) {
    if (raw_state == nullptr || ev == nullptr) {
        return;
    }
    auto* state = static_cast<SampleModuleState*>(raw_state);

    switch (ev->kind) {
        case UmbraScriptEventKind::OnEnterRoom: {
            ++state->rooms_entered;
            if (host != nullptr && host->show_banner != nullptr) {
                host->show_banner(host->user_data, banner_for_room(ev->room_id));
            }
            break;
        }

        case UmbraScriptEventKind::OnEnemyDefeated: {
            ++state->enemies_defeated;
            if (host != nullptr && host->emit_sparks != nullptr) {
                host->emit_sparks(host->user_data, ev->pos_x, ev->pos_y, 24u);
            }
            const std::uint32_t room_quota = ev->param_u32 > 0u ? ev->param_u32 : kDefaultRoomDefeatQuota;
            if (state->enemies_defeated >= room_quota && host != nullptr) {
                if (host->unlock_room_portal != nullptr) {
                    host->unlock_room_portal(host->user_data, ev->room_id);
                }
                if (host->play_sfx != nullptr) {
                    host->play_sfx(host->user_data, kSfxPortalUnlockClip, ev->pos_x, ev->pos_y);
                }
            }
            break;
        }

        case UmbraScriptEventKind::OnPerfectDodge: {
            ++state->perfect_dodges;
            if (host != nullptr) {
                if (host->emit_sparks != nullptr) {
                    host->emit_sparks(host->user_data, ev->pos_x, ev->pos_y, 18u);
                }
                if (host->play_sfx != nullptr) {
                    host->play_sfx(host->user_data, kSfxPerfectDodgeClip, ev->pos_x, ev->pos_y);
                }
                if (host->show_banner != nullptr) {
                    host->show_banner(host->user_data, "PERFECT DODGE!");
                }
            }
            break;
        }

        case UmbraScriptEventKind::OnBossPhase: {
            state->boss_enraged = 1u;
            if (host != nullptr) {
                if (host->emit_sparks != nullptr) {
                    host->emit_sparks(host->user_data, ev->pos_x, ev->pos_y, 48u);
                }
                if (host->play_sfx != nullptr) {
                    host->play_sfx(host->user_data, kSfxBossPhaseClip, ev->pos_x, ev->pos_y);
                }
                if (host->show_banner != nullptr) {
                    host->show_banner(host->user_data, "ASHEN SOVEREIGN - PHASE II");
                }
            }
            break;
        }

        case UmbraScriptEventKind::OnCheckpoint: {
            if (host != nullptr) {
                if (host->emit_sparks != nullptr) {
                    host->emit_sparks(host->user_data, ev->pos_x, ev->pos_y, 32u);
                }
                if (host->show_banner != nullptr) {
                    host->show_banner(host->user_data, "CHECKPOINT LIT");
                }
            }
            break;
        }

        case UmbraScriptEventKind::OnTick:
            break;
    }
}

void sample_on_shutdown(void* raw_state) {
    (void)raw_state;
}

const UmbraGameModuleAPI kSampleModuleApi = {
    umbra::scripting::kScriptAbiVersion,
    "umbra_sample_module",
    static_cast<std::uint32_t>(sizeof(SampleModuleState)),
    &sample_on_init,
    &sample_on_reload,
    &sample_on_event,
    &sample_on_shutdown
};

} // namespace

extern "C" {

#if defined(__GNUC__) || defined(__clang__)
__attribute__((visibility("default")))
#endif
const UmbraGameModuleAPI* umbra_get_module_api() {
    return &kSampleModuleApi;
}

} // extern "C"
