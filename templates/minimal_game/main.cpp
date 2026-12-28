#include "umbra/physics/Physics2D.hpp"
#include "umbra/rhi/Rhi.hpp"
#include "umbra/scripting/ScriptVm.hpp"
#include "umbra/vfx/VfxSystem.hpp"

#include <cstdio>

int main() {
    umbra::physics::PhysicsWorld2D world{};
    world.add_box({-10.0f, -3.0f, 10.0f, -2.0f}, false, 1u);

    umbra::physics::CharacterState2D hero{};
    hero.pos = {0.0f, -1.0f};
    umbra::physics::CharacterInput input{};
    input.move_x = 1.0f;
    for (int i = 0; i < 60; ++i) {
        world.step_character(hero, input, umbra::physics::SoTNTuning{}, 1.0f / 120.0f);
    }

    umbra::vfx::VfxSystem vfx(256u);
    vfx.spawn_emitter(umbra::vfx::VfxSystem::preset_hit_spark_burst(), hero.pos);

    umbra::scripting::UmbraScriptVm vm;
    umbra::scripting::UmbraScriptHostServices host{};
    host.show_banner = [](void*, const char* text) { std::printf("[BANNER] %s\n", text); };
    if (auto res = vm.load_file("room.uscript"); res.has_value()) {
        vm.dispatch_event({umbra::scripting::UmbraScriptEventKind::OnEnterRoom, 1u, 0u, 0.0f, 0.0f, 0.0f}, host);
    }

    auto rhi = umbra::rhi::create_backend(umbra::rhi::BackendKind::Auto, 640u, 360u);
    umbra::rhi::RenderScene25D scene{};
    vfx.append_to_scene(scene);
    rhi->render_frame(scene);
    std::printf("Umbra minimal game OK: hero.x=%.2f particles=%u backend=%.*s\n",
                static_cast<double>(hero.pos.x),
                vfx.active_particle_count(),
                static_cast<int>(rhi->backend_name().size()),
                rhi->backend_name().data());
    return 0;
}
