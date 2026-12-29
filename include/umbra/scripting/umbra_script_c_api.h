#ifndef UMBRA_SCRIPT_C_API_H
#define UMBRA_SCRIPT_C_API_H

/* Pure C99 stable ABI for Umbra25D gameplay plugins (C, Rust, Zig, C#, LuaJIT FFI). */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if !defined(UMBRA_C_API_EXPORT)
#if defined(_WIN32)
#define UMBRA_C_API_EXPORT __declspec(dllexport)
#else
#define UMBRA_C_API_EXPORT __attribute__((visibility("default")))
#endif
#endif

#define UMBRA_C_ABI_VERSION 1u

enum UmbraCEventKind {
    UMBRA_CEV_ON_ENTER_ROOM     = 0u,
    UMBRA_CEV_ON_ENEMY_DEFEATED = 1u,
    UMBRA_CEV_ON_PERFECT_DODGE  = 2u,
    UMBRA_CEV_ON_BOSS_PHASE     = 3u,
    UMBRA_CEV_ON_CHECKPOINT     = 4u,
    UMBRA_CEV_ON_TICK           = 5u
};

typedef struct UmbraCEvent {
    uint32_t kind;
    uint32_t room_id;
    uint32_t param_u32;
    float pos_x;
    float pos_y;
    float value_f32;
} UmbraCEvent;

typedef struct UmbraCHostServices {
    void* user_data;
    void (*log_msg)(void* user_data, const char* msg);
    void (*emit_sparks)(void* user_data, float x, float y, uint32_t count);
    void (*play_sfx)(void* user_data, uint16_t clip_id, float x, float y);
    void (*show_banner)(void* user_data, const char* text);
    void (*unlock_room_portal)(void* user_data, uint32_t room_id);
} UmbraCHostServices;

typedef struct UmbraCModuleAPI {
    uint32_t abi_version;
    const char* module_name;
    uint32_t state_size;
    void (*on_init)(void* state, const UmbraCHostServices* host);
    void (*on_reload)(void* state, const UmbraCHostServices* host);
    void (*on_event)(void* state, const UmbraCEvent* ev, const UmbraCHostServices* host);
    void (*on_shutdown)(void* state);
} UmbraCModuleAPI;

typedef const UmbraCModuleAPI* (*UmbraCGetModuleApiFn)(void);

#ifdef __cplusplus
}
#endif

#endif /* UMBRA_SCRIPT_C_API_H */
