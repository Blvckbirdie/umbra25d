#include "umbra/art/Animation2D.hpp"
#include "umbra/art/Baker3Dto25D.hpp"
#include "umbra/art/ProceduralAssets.hpp"
#include "umbra/assets/AssetPipeline.hpp"
#include "umbra/audio/AudioDevice.hpp"
#include "umbra/audio/AudioMixerGraph.hpp"
#include "umbra/audio/BgmStreamer.hpp"
#include "umbra/core/EventChannel.hpp"
#include "umbra/input/SemanticInput.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/navigation/GridPathfinder2D.hpp"
#include "umbra/navigation/RecastBridge.hpp"
#include "umbra/physics/JoltBridge.hpp"
#include "umbra/physics/LevelMechanics.hpp"
#include "umbra/platform/MobileTouchBridge.hpp"
#include "umbra/platform/PlatformContractHarness.hpp"
#include "umbra/platform/PlatformTarget.hpp"
#include "umbra/profiler/DebugTools.hpp"
#include "umbra/rhi/Rhi.hpp"
#include "umbra/rhi/VulkanSwapchain.hpp"
#include "umbra/scene/BakedScenePackage.hpp"
#include "umbra/scripting/ScriptVm.hpp"
#include "umbra/scripting/umbra_script_c_api.h"
#include "umbra/vfx/AmbientGpuParticles.hpp"
#include "umbra/vfx/EffekseerBridge.hpp"
#include "umbra/vfx/GpuParticleSimulator.hpp"
#include "umbra/vfx/VfxSystem.hpp"

#if UMBRA_HAS_EDITOR
#include "umbra/editor/EditorApp.hpp"
#include "umbra/editor/EditorDocument.hpp"
#include "umbra/editor/EditorOverlay.hpp"
#endif

#if defined(UMBRA_HAS_IMGUI) && UMBRA_HAS_IMGUI
#include <imgui.h>
#endif

#if defined(UMBRA_HAS_OZZ) && UMBRA_HAS_OZZ
#include <ozz/animation/runtime/animation.h>
#include <ozz/animation/runtime/sampling_job.h>
#include <ozz/animation/runtime/skeleton.h>
#endif

#if defined(UMBRA_HAS_MESHOPT) && UMBRA_HAS_MESHOPT
#include <meshoptimizer.h>
#endif

#if defined(UMBRA_HAS_FASTNOISE) && UMBRA_HAS_FASTNOISE
#include <FastNoiseLite.h>
#endif

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <thread>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool cond, const char* msg) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        std::fprintf(stderr, "[FAIL] %s\n", msg);
    }
}

#if UMBRA_HAS_EDITOR
void test_gap1_visual_editor() {
    using namespace umbra::editor;
    EditorApp app{EditorDocument::make_gothic_cathedral_sample(),
                  "/tmp/umbra_gap1_test_scene.uscene"};

    // Projection round-trip
    const umbra::math::Vec2 w0{1.25f, -0.75f};
    const auto s0 = app.world_to_screen(w0, 1280u, 720u);
    const auto w1 = app.screen_to_world(s0.x, s0.y, 1280u, 720u);
    check(std::fabs(w1.x - w0.x) < 1e-3f && std::fabs(w1.y - w0.y) < 1e-3f,
          "gap1: screen_to_world/world_to_screen round-trip");

    // Toolbar & hierarchy layouts
    const auto toolbar = app.layout_toolbar(1280u);
    const auto hierarchy = app.layout_hierarchy(720u);
    check(toolbar.size() >= 10u, "gap1: toolbar has >= 10 clickable actions");
    check(hierarchy.size() >= 8u, "gap1: hierarchy lists scene entities");

    // Click hierarchy row selects player spawn
    const bool hit_row = app.on_pointer_down(40.0f, static_cast<float>(hierarchy[0].y0 + 3), 0, 1280u, 720u);
    check(hit_row && app.document().selection().kind == SelectionKind::PlayerSpawn,
          "gap1: clicking hierarchy selects PlayerSpawn");

    // Add / Duplicate / Delete + Undo / Redo transaction
    const std::size_t orig_plats = app.document().scene().platforms.size();
    check(app.execute_action(EditorActionId::AddPlatform), "gap1: AddPlatform");
    check(app.document().scene().platforms.size() == orig_plats + 1u, "gap1: platform count +1");
    check(app.execute_action(EditorActionId::Duplicate), "gap1: Duplicate platform");
    check(app.document().scene().platforms.size() == orig_plats + 2u, "gap1: platform count +2");
    check(app.execute_action(EditorActionId::Delete), "gap1: Delete duplicated platform");
    check(app.document().scene().platforms.size() == orig_plats + 1u, "gap1: platform count back to +1");
    check(app.execute_action(EditorActionId::Undo), "gap1: Undo delete");
    check(app.document().scene().platforms.size() == orig_plats + 2u, "gap1: Undo restores platform");

    // Single-entry transaction drag & cancel
    const auto before_depth = app.document().undo_depth();
    const auto orig_spawn = app.document().scene().player_spawn;
    const auto sp_px = app.world_to_screen(orig_spawn, 1280u, 720u);
    check(app.on_pointer_down(sp_px.x, sp_px.y, 0, 1280u, 720u), "gap1: pick spawn for drag");
    check(app.is_dragging_gizmo(), "gap1: dragging gizmo active");
    check(app.on_pointer_move(sp_px.x + 25.0f, sp_px.y - 10.0f, 1280u, 720u), "gap1: drag move step 1");
    check(app.on_pointer_move(sp_px.x + 50.0f, sp_px.y - 20.0f, 1280u, 720u), "gap1: drag move step 2");
    check(app.on_pointer_up(0), "gap1: drag release commits transaction");
    check(app.document().undo_depth() == before_depth + 1u, "gap1: multi-step drag is 1 undo entry");
    check(app.document().undo(), "gap1: undo drag restores spawn");
    check(std::fabs(app.document().scene().player_spawn.x - orig_spawn.x) < 1e-3f,
          "gap1: spawn x restored after undo");

    // Cancel drag transaction leaves no redo
    check(app.on_pointer_down(sp_px.x, sp_px.y, 0, 1280u, 720u), "gap1: pick spawn for cancel");
    (void)app.on_pointer_move(sp_px.x + 40.0f, sp_px.y, 1280u, 720u);
    app.cancel_active_drag();
    check(std::fabs(app.document().scene().player_spawn.x - orig_spawn.x) < 1e-3f,
          "gap1: cancel drag reverts spawn");

    // Save / Load round-trip
    check(app.execute_action(EditorActionId::SaveScene), "gap1: save scene");
    check(!app.document().dirty(), "gap1: dirty cleared after save");
    check(std::filesystem::exists("/tmp/umbra_gap1_test_scene.uscene"), "gap1: .uscene file written");
    app.document().set_scene_name("Modified");
    check(app.execute_action(EditorActionId::LoadScene), "gap1: load scene");
    check(app.document().scene().name == "Gothic_Cathedral_Nave", "gap1: loaded scene name matches");
    std::error_code ec;
    std::filesystem::remove("/tmp/umbra_gap1_test_scene.uscene", ec);

    // Play-in-Editor 120 Hz isolation
    const auto authored_spawn = app.document().scene().player_spawn;
    app.set_playing(true);
    umbra::physics::CharacterInput inp{};
    inp.move_x = 1.0f;
    for (int i = 0; i < 30; ++i) {
        app.step_simulation(1.0f / 60.0f, inp);
    }
    check(app.play_hero_state().pos.x > authored_spawn.x + 0.1f, "gap1: play mode simulates hero");
    check(std::fabs(app.document().scene().player_spawn.x - authored_spawn.x) < 1e-4f,
          "gap1: play mode never mutates authored spawn");
    app.set_playing(false);

    // Headless render with toolbar + hierarchy + inspector + statusbar
    auto backend = umbra::rhi::create_software_ref_backend(960u, 540u);
    std::vector<uint8_t> fb(960u * 540u * 3u, 0u);
    app.render_to_rgb8(*backend, fb, 960u, 540u, 0.25f);
    uint64_t sum = 0u;
    for (uint8_t b : fb) sum += b;
    check(sum > 100000u, "gap1: visual editor renders non-empty framebuffer");
}
#endif

void test_gap2_animation_2d() {
    using namespace umbra::art;
    const Skeleton2D skel = make_humanoid_rig_2d();
    check(skel.bones.size() == 13u, "gap2: humanoid rig has 13 bones");
    const int32_t arm_r = skel.find_bone("arm_r");
    check(arm_r >= 0, "gap2: find_bone(arm_r)");

    AnimationClip2D slash;
    slash.name = "slash";
    slash.duration_sec = 0.4f;
    slash.loop = false;
    BoneTrack2D tr;
    tr.bone_index = arm_r;
    tr.rotation_rad = {{0.0f, 0.0f, InterpMode::CubicEase}, {0.4f, 1.5f, InterpMode::Linear}};
    slash.tracks.push_back(tr);
    slash.events.push_back({0.2f, "hitbox_on", "n1"});

    Pose2D p0, p1, pb;
    evaluate_skeleton_clip_2d(skel, slash, 0.0f, p0);
    evaluate_skeleton_clip_2d(skel, slash, 0.4f, p1);
    check(std::fabs(p1.local[static_cast<std::size_t>(arm_r)].rotation_rad - 1.5f) < 1e-4f,
          "gap2: clip evaluates rotation keyframe");
    blend_poses_2d(skel, p0, p1, 0.5f, pb);
    check(pb.local[static_cast<std::size_t>(arm_r)].rotation_rad > 0.7f &&
          pb.local[static_cast<std::size_t>(arm_r)].rotation_rad < 0.8f,
          "gap2: pose blend halfway");

    std::vector<AnimationEvent2D> evs;
    collect_clip_events_2d(slash, 0.1f, 0.25f, evs);
    check(evs.size() == 1u && evs[0].name == "hitbox_on", "gap2: event fires in window");

    // Shortest-arc angle interpolation across +/-pi, NaN guard, and t=0 event firing
    AnimationClip2D wrap_clip;
    wrap_clip.name = "wrap";
    wrap_clip.duration_sec = 1.0f;
    wrap_clip.loop = false;
    BoneTrack2D wtr;
    wtr.bone_index = arm_r;
    wtr.rotation_rad = {{0.0f, 3.0f, InterpMode::Linear}, {1.0f, -3.0f, InterpMode::Linear}};
    wrap_clip.tracks.push_back(wtr);
    wrap_clip.events.push_back({0.0f, "start_sfx", "whoosh"});
    Pose2D pw, pnan;
    evaluate_skeleton_clip_2d(skel, wrap_clip, 0.5f, pw);
    check(std::fabs(std::fabs(pw.local[static_cast<std::size_t>(arm_r)].rotation_rad) - 3.14159265f) < 0.05f,
          "gap2: angle track uses shortest arc across +/-pi");
    evaluate_skeleton_clip_2d(skel, wrap_clip, std::numeric_limits<float>::quiet_NaN(), pnan);
    check(std::isfinite(pnan.local[static_cast<std::size_t>(arm_r)].rotation_rad),
          "gap2: non-finite time_sec guarded safely");
    std::vector<AnimationEvent2D> ev0;
    collect_clip_events_2d(wrap_clip, 0.0f, 0.016f, ev0);
    check(ev0.size() == 1u && ev0[0].name == "start_sfx", "gap2: t=0 event fires on initial step");

    // 2-bone IK reaches reachable target accurately
    const auto ik = solve_two_bone_ik_2d({0.0f, 0.0f}, 1.0f, 1.0f, {1.2f, 0.4f}, true);
    check(ik.reached, "gap2: 2-bone IK reachable");
    const float ex = std::cos(ik.angle_root_rad) + std::cos(ik.angle_root_rad + ik.angle_mid_rad);
    const float ey = std::sin(ik.angle_root_rad) + std::sin(ik.angle_root_rad + ik.angle_mid_rad);
    check(std::fabs(ex - 1.2f) < 1e-3f && std::fabs(ey - 0.4f) < 1e-3f, "gap2: 2-bone IK endpoint matches target");

    // State machine JSON round-trip & transition
    AnimStateMachine2D sm;
    sm.add_state({"idle", "idle_clip", 1.0f, true});
    sm.add_state({"slash", "slash", 1.0f, false});
    sm.add_transition({"idle", "slash", "atk", AnimCondOp::Trigger, 0.0f, 0.08f, 1});
    sm.add_transition({"slash", "idle", "", AnimCondOp::ClipFinished, 0.0f, 0.10f, 0});
    const std::string json = sm.to_json();
    auto sm2 = AnimStateMachine2D::from_json(json);
    check(sm2.has_value() && sm2->states().size() == 2u, "gap2: state machine JSON round-trip");
    sm2->fire_trigger("atk");
    const std::vector<AnimationClip2D> clips{{"idle_clip", 1.0f, true, {}, {}, {}, {}}, slash};
    sm2->step(0.016f, clips);
    check(sm2->current_state() == "slash", "gap2: trigger transition idle -> slash");
    // Unrelated queued trigger survives a step that does not consume it
    sm2->fire_trigger("atk");
    sm2->step(0.5f, clips);
    check(sm2->current_state() == "idle", "gap2: clip_finished transition slash -> idle");
    sm2->step(0.016f, clips);
    check(sm2->current_state() == "slash", "gap2: unconsumed trigger preserved across step");

    // Aseprite JSON importer
    const char* ase_json = R"({
      "frames": [
        {"frame":{"x":0,"y":0,"w":64,"h":64},"duration":80},
        {"frame":{"x":64,"y":0,"w":64,"h":64},"duration":120}
      ],
      "meta":{"size":{"w":128,"h":64},"frameTags":[{"name":"run","from":0,"to":1}]}
    })";
    auto ase = import_aseprite_json(ase_json);
    check(ase.has_value() && ase->size() == 1u && (*ase)[0].name == "run" &&
          (*ase)[0].sprite_frames.size() == 2u, "gap2: Aseprite JSON importer");

    // Spine JSON importer
    const char* spine_json = R"({
      "bones":[{"name":"root"},{"name":"blade","parent":"root","length":1.0,"x":0.2,"y":0.5}],
      "animations":{"swing":{"bones":{"blade":{"rotate":[{"time":0,"angle":0},{"time":0.3,"angle":90}]}}}}
    })";
    auto spine = import_spine_json(spine_json);
    check(spine.has_value() && spine->skeleton.bones.size() == 2u && spine->clips.size() == 1u &&
          spine->clips[0].name == "swing", "gap2: Spine JSON importer");
}

void test_gap3_vfx_particles() {
    using namespace umbra::vfx;
    VfxSystem sys(1024u);
    auto preset = VfxSystem::preset_blood_slash_arc();
    const std::string json = preset.to_json();
    auto parsed = EmitterConfig::from_json(json);
    check(parsed.has_value() && parsed->name == "blood_slash_arc" && parsed->burst_count == 32u,
          "gap3: EmitterConfig JSON round-trip");

    sys.spawn_emitter(*parsed, {0.0f, 1.0f}, 0.0f);
    check(sys.active_particle_count() == 32u, "gap3: blood slash spawns 32 particles");
    check(sys.distortions().size() == 1u, "gap3: blood slash emits distortion pulse");
    sys.push_trail_point({0.0f, 1.0f}, {3.0f, 0.2f, 0.2f, 1.0f}, 0.25f, 0.2f);
    sys.update(1.0f / 60.0f, -2.45f);

    umbra::rhi::RenderScene25D scene{};
    sys.append_to_scene(scene);
    check(scene.sparks.size() == 32u && scene.slash_points.size() == 1u,
          "gap3: VfxSystem outputs SparkDrawCmd + SlashRibbonPoint");

    // Floor bounce check on GPU-parity simulation
    GpuParticleLayout p{};
    p.pos = {0.0f, 0.02f};
    p.vel = {1.0f, -5.0f};
    p.life = 1.0f;
    GpuSimPushConstants pc{};
    pc.dt = 0.02f;
    pc.gravity = -10.0f;
    pc.floor_y = 0.0f;
    pc.restitution = 0.5f;
    pc.count = 1u;
    VfxSystem::simulate_gpu_parity_step({&p, 1u}, pc);
    check(p.pos.y >= 0.0f && p.vel.y > 0.0f, "gap3: GPU-parity step bounces off floor");
}

void test_gap4_hot_reload_and_baker() {
    using namespace umbra::assets;
    const std::string watch_file = "/tmp/umbra_gap4_watch.json";
    {
        std::ofstream f(watch_file);
        f << "{\"hp\":100}\n";
    }
    int fired = 0;
    uint64_t last_hash = 0u;
    HotReloadManager hrm;
    hrm.watch(watch_file, AssetKind::JsonData, [&](const WatchedAssetEvent& ev) {
        ++fired;
        last_hash = ev.content_hash;
    });
    check(hrm.poll() == 0u, "gap4: no spurious reload on unchanged file");
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    {
        std::ofstream f(watch_file);
        f << "{\"hp\":250}\n";
    }
    // Bump mtime explicitly in case filesystem timestamp granularity is coarse
    auto now = std::filesystem::last_write_time(watch_file);
    std::filesystem::last_write_time(watch_file, now + std::chrono::seconds(2));
    check(hrm.poll() == 1u && fired == 1 && last_hash != 0u, "gap4: hot-reload fires on content change");

    // Incremental atlas baker + cache hit
    std::vector<SpriteInputImage> imgs(2);
    imgs[0] = {"s0", 16u, 16u, std::vector<uint8_t>(16u * 16u * 4u, 200u)};
    imgs[1] = {"s1", 24u, 20u, std::vector<uint8_t>(24u * 20u * 4u, 140u)};
    const std::string manifest = "/tmp/umbra_gap4_manifest.json";
    std::error_code ec;
    std::filesystem::remove(manifest, ec);
    auto b1 = IncrementalAtlasBaker::bake_with_cache(imgs, manifest, 2u, 2.4f);
    check(b1.has_value() && !b1->cache_hit && b1->normal_rgba8.size() == b1->albedo_rgba8.size(),
          "gap4: atlas baker produces albedo + Sobel normal map");
    auto b2 = IncrementalAtlasBaker::bake_with_cache(imgs, manifest, 2u, 2.4f);
    check(b2.has_value() && b2->cache_hit && b2->input_fingerprint == b1->input_fingerprint,
          "gap4: incremental baker cache hit skips rebake");
    std::filesystem::remove(watch_file, ec);
    std::filesystem::remove(manifest, ec);
}

void test_gap5_profiler_and_replay() {
    using namespace umbra::profiler;
    // Frame graph topological order + cycle detection
    const std::vector<FramePassDesc> ok_passes{
        {"lighting", {"gbuffer"}, {"lit"}, 0.4, 0.7, 1u, 0u},
        {"gbuffer", {}, {"gbuffer"}, 0.8, 1.2, 12u, 0u},
        {"post", {"lit"}, {"final"}, 0.2, 0.3, 1u, 0u},
    };
    const auto plan = FrameGraphProfiler::compile_order(ok_passes);
    check(plan.valid && plan.execution_order.size() == 3u &&
          plan.execution_order[0] == "gbuffer" && plan.execution_order[2] == "post",
          "gap5: FrameGraph topological sort");

    const std::vector<FramePassDesc> cyclic{
        {"a", {"r2"}, {"r1"}, 0, 0, 0, 0},
        {"b", {"r1"}, {"r2"}, 0, 0, 0, 0},
    };
    check(!FrameGraphProfiler::compile_order(cyclic).valid, "gap5: FrameGraph detects cycle");

    FrameGraphProfiler prof;
    prof.begin_frame(42u);
    prof.record_pass(ok_passes[1]);
    prof.end_frame(1.4, 2.2);
    check(prof.export_json().find("\"frame\": 42") != std::string::npos, "gap5: FrameGraph JSON export");

    // DebugOverlay2D RGB8 render
    DebugOverlaySnapshot snap{};
    umbra::physics::StaticCollider2D col{};
    col.bounds = {-4.0f, -2.5f, 4.0f, -2.0f};
    col.one_way = false;
    col.layer = 1u;
    snap.colliders.push_back(col);
    DebugBox2D hb{};
    hb.bounds = {0.0f, 0.0f, 1.0f, 0.8f};
    hb.r = 255u; hb.g = 40u; hb.b = 40u; hb.filled = true;
    snap.hitboxes.push_back(hb);
    snap.frame_ms_histogram = {4.0f, 6.2f, 18.0f, 5.1f};
    std::vector<uint8_t> fb(320u * 180u * 3u, 0u);
    DebugOverlay2D::composite_rgb8(fb, 320u, 180u, snap);
    uint64_t sum = 0u;
    for (uint8_t b : fb) sum += b;
    check(sum > 5000u, "gap5: DebugOverlay2D draws colliders, hitboxes & histogram");

    // Deterministic input replay + CRC32 tamper detection
    InputReplayLog log;
    log.set_seed(1337u);
    umbra::physics::CharacterInput ci{};
    ci.move_x = 1.0f; ci.jump_pressed = true; ci.attack_pressed = true;
    log.record(RecordedInputFrame::from_character_input(0u, ci, 0xCAFEBABEu));
    auto bytes = log.serialize();
    auto loaded = InputReplayLog::deserialize(bytes);
    check(loaded.has_value() && loaded->seed() == 1337u && loaded->size() == 1u &&
          loaded->frame_at(0u)->to_character_input().attack_pressed &&
          loaded->verify_state_hash(0u, 0xCAFEBABEu),
          "gap5: InputReplayLog round-trip + hash verify");
    bytes.back() ^= 0xFFu;
    check(!InputReplayLog::deserialize(bytes).has_value(), "gap5: InputReplayLog CRC32 rejects corruption");
}

void test_gap6_platforms() {
    using namespace umbra::platform;
    const auto caps = PlatformRuntime::query_capabilities();
    check(caps.os == TargetOS::Linux, "gap6: detects Linux target OS");
    check(PlatformRuntime::os_name(TargetOS::Android) == "Android", "gap6: Android os name");
    check(PlatformRuntime::gfx_name(GraphicsApiHint::Metal) == "Metal", "gap6: Metal gfx name");

    SafeAreaInsets insets{44.0f, 34.0f, 16.0f, 16.0f, 3.0f};
    check(std::fabs(insets.usable_width(1280.0f) - 1248.0f) < 1e-3f &&
          std::fabs(insets.usable_height(720.0f) - 642.0f) < 1e-3f,
          "gap6: mobile safe-area inset calculation");

    PlatformRuntime rt;
    int events = 0;
    rt.add_lifecycle_listener([&](AppLifecycleEvent) { ++events; });
    rt.dispatch_lifecycle(AppLifecycleEvent::Paused);
    check(rt.is_suspended() && events == 1, "gap6: pause suspends runtime");
    rt.dispatch_lifecycle(AppLifecycleEvent::Resumed);
    check(!rt.is_suspended() && events == 2, "gap6: resume restores runtime");

    const std::filesystem::path root =
#ifdef UMBRA_REPO_ROOT
        UMBRA_REPO_ROOT;
#else
        ".";
#endif
    check(std::filesystem::exists(root / "cmake/toolchains/android-arm64.cmake") &&
          std::filesystem::exists(root / "cmake/toolchains/ios-arm64.cmake") &&
          std::filesystem::exists(root / "cmake/toolchains/emscripten-wasm.cmake") &&
          std::filesystem::exists(root / "platform/android/AndroidManifest.xml") &&
          std::filesystem::exists(root / "platform/web/index.html"),
          "gap6: platform toolchains and manifests exist");
}

void test_gap7_level_mechanics() {
    using namespace umbra::physics;
    TriggerWorld2D tw;
    TriggerZone2D z{};
    z.tag = "boss_gate";
    z.kind = TriggerKind::BossGate;
    z.bounds = {2.0f, -2.0f, 4.0f, 2.0f};
    z.one_shot = true;
    (void)tw.add_zone(z);

    std::vector<TriggerEvent2D> evs;
    tw.step({0.0f, -1.0f, 1.0f, 1.0f}, 1u, 1.0f / 60.0f, evs);
    check(evs.empty(), "gap7: trigger does not fire outside");
    tw.step({2.5f, -1.0f, 3.5f, 1.0f}, 1u, 1.0f / 60.0f, evs);
    check(evs.size() == 1u && evs[0].phase == TriggerPhase::Enter && evs[0].tag == "boss_gate",
          "gap7: trigger fires Enter event");
    evs.clear();
    tw.step({2.5f, -1.0f, 3.5f, 1.0f}, 1u, 1.0f / 60.0f, evs);
    check(evs.empty(), "gap7: one-shot trigger does not re-fire");

    MovingPlatform2D mp{};
    mp.waypoints = {{0.0f, 0.0f}, {4.0f, 0.0f}};
    mp.speed = 2.0f;
    mp.reset_to_start();
    CharacterState2D hero{};
    hero.pos = {0.0f, 0.175f + hero.half_extents.y};
    hero.grounded = true;
    mp.step(0.5f);
    check(std::fabs(mp.center.x - 1.0f) < 1e-3f, "gap7: moving platform advances along waypoints");
    check(mp.carry_actor_if_riding(hero) && std::fabs(hero.pos.x - 1.0f) < 1e-3f,
          "gap7: moving platform carries riding actor");

    RoomGraph g;
    const uint32_t r1 = g.add_room({0u, "Entrada", "floresta", 0, 0, 24, 12, true, false, ""});
    const uint32_t r2 = g.add_room({0u, "Clareira", "floresta", 24, 0, 24, 12, false, false, ""});
    const uint32_t r3 = g.add_room({0u, "Arena Guardiao", "floresta", 48, 0, 24, 12, false, true, ""});
    g.connect_bidirectional(r1, r2, "right");
    check(!g.validate().valid && g.validate().unreachable_rooms.size() == 1u,
          "gap7: RoomGraph detects unreachable boss room");
    g.connect_bidirectional(r2, r3, "right");
    check(g.validate().valid && g.to_json().find("Arena Guardiao") != std::string::npos,
          "gap7: RoomGraph BFS valid & JSON export");
}

void test_gap8_audio_mixer() {
    using namespace umbra::audio;
    AudioMixerGraph mixer;
    mixer.set_reverb_preset(ReverbPreset::Cathedral);
    mixer.set_bus_gain(AudioBusId::Music, 0.5f);
    mixer.set_bus_gain(AudioBusId::Sfx, 1.0f);
    mixer.set_bus_reverb_send(AudioBusId::Sfx, 0.4f);

    std::vector<float> music(512u, 0.4f);
    std::vector<float> sfx(512u, 0.0f);
    for (std::size_t i = 0u; i < 64u; ++i) sfx[i] = (i % 2u == 0u) ? 0.5f : -0.5f;
    std::vector<float> master(512u, 0.0f);

    std::array<std::span<const float>, static_cast<std::size_t>(AudioBusId::Count)> inputs{};
    inputs[static_cast<std::size_t>(AudioBusId::Music)] = music;
    inputs[static_cast<std::size_t>(AudioBusId::Sfx)] = sfx;
    mixer.process_master(inputs, master, 48000u);
    check(mixer.bus_state(AudioBusId::Master).last_peak_l > 0.05f, "gap8: master bus meters non-zero peak");

    const float rms_before_duck = mixer.bus_state(AudioBusId::Music).last_rms;
    mixer.trigger_music_duck(0.25f, 0.5f);
    mixer.process_master(inputs, master, 48000u);
    check(mixer.bus_state(AudioBusId::Music).last_rms < rms_before_duck, "gap8: sidechain ducking lowers music bus");

    mixer.set_bus_solo(AudioBusId::Sfx, true);
    mixer.process_master(inputs, master, 48000u);
    check(mixer.bus_state(AudioBusId::Music).last_rms == 0.0f, "gap8: solo mutes non-soloed buses");

    StreamingRingBuffer ring(1024u);
    const std::array<float, 4> chunk{0.1f, 0.2f, 0.3f, 0.4f};
    std::array<float, 4> out{};
    check(ring.write(chunk) == 4u && ring.read(out) == 4u && std::fabs(out[3] - 0.4f) < 1e-5f,
          "gap8: StreamingRingBuffer FIFO integrity");
}

void test_gap9_scripting() {
    using namespace umbra::scripting;
    static_assert(UMBRA_C_ABI_VERSION == kScriptAbiVersion, "C99 ABI matches C++ ScriptHost ABI");
    static_assert(sizeof(UmbraCEvent) == sizeof(UmbraScriptEvent), "C99 event struct layout matches C++");

    struct HostCapture {
        uint32_t unlocked = 0u;
        uint32_t sparks = 0u;
        std::string last_banner{};
    } cap;

    UmbraScriptHostServices host{};
    host.user_data = &cap;
    host.show_banner = [](void* u, const char* t) { static_cast<HostCapture*>(u)->last_banner = t; };
    host.unlock_room_portal = [](void* u, uint32_t r) { static_cast<HostCapture*>(u)->unlocked = r; };
    host.emit_sparks = [](void* u, float, float, uint32_t c) { static_cast<HostCapture*>(u)->sparks += c; };

    const std::string script_path = "/tmp/umbra_gap9_test.uscript";
    {
        std::ofstream f(script_path);
        f << "on on_enter_room\n"
          << "  set kills = 0\n"
          << "  banner \"Nave Gotica\"\n"
          << "end\n"
          << "on on_enemy_defeated\n"
          << "  add kills 1\n"
          << "  sparks 1.0 0.5 12\n"
          << "  if kills >= 2\n"
          << "    unlock 7\n"
          << "    banner \"Portal Aberto\"\n"
          << "  end\n"
          << "end\n";
    }

    UmbraScriptVm vm;
    auto loaded = vm.load_file(script_path);
    check(loaded.has_value() && vm.handler_count() == 2u, "gap9: .uscript loaded cleanly");
    vm.dispatch_event({UmbraScriptEventKind::OnEnterRoom, 1u, 0u, 0.0f, 0.0f, 0.0f}, host);
    check(cap.last_banner == "Nave Gotica" && vm.get_var("kills") == 0.0, "gap9: on_enter_room ran");
    vm.dispatch_event({UmbraScriptEventKind::OnEnemyDefeated, 1u, 0u, 0.0f, 0.0f, 0.0f}, host);
    check(cap.unlocked == 0u && cap.sparks == 12u, "gap9: portal stays locked after 1 kill");
    vm.dispatch_event({UmbraScriptEventKind::OnEnemyDefeated, 1u, 0u, 0.0f, 0.0f, 0.0f}, host);
    check(cap.unlocked == 7u && cap.last_banner == "Portal Aberto", "gap9: portal unlocks after 2 kills");

    // Hot-reload with atomic rollback on syntax error
    auto mt = std::filesystem::last_write_time(script_path);
    {
        std::ofstream f(script_path);
        f << "on on_enter_room\n  broken_unclosed\n";
    }
    std::filesystem::last_write_time(script_path, mt + std::chrono::seconds(2));
    check(!vm.poll_hot_reload() && vm.handler_count() == 2u, "gap9: bad reload rolls back atomically");
    std::error_code ec;
    std::filesystem::remove(script_path, ec);
}

void test_limitations_fixed() {
    // 1. Real Dear ImGui 1.90.1 rendering of EditorOverlay::draw_imgui_panels
#if UMBRA_HAS_EDITOR && defined(UMBRA_HAS_IMGUI) && UMBRA_HAS_IMGUI
    {
        IMGUI_CHECKVERSION();
        ImGuiContext* ctx = ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(1280.0f, 720.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.IniFilename = nullptr;
        unsigned char* tex_pixels = nullptr;
        int tex_w = 0, tex_h = 0;
        io.Fonts->GetTexDataAsRGBA32(&tex_pixels, &tex_w, &tex_h);
#if defined(IMGUI_VERSION_NUM) && IMGUI_VERSION_NUM >= 19190
        io.Fonts->SetTexID(static_cast<ImTextureID>(1u));
#else
        io.Fonts->SetTexID(reinterpret_cast<ImTextureID>(static_cast<uintptr_t>(1u)));
#endif

        auto doc = umbra::editor::EditorDocument::make_gothic_cathedral_sample();
        umbra::editor::EditorOverlayConfig cfg{};
        // Run 2 frames so ImGui auto-sizes windows on frame 1 and lays out full geometry on frame 2.
        const ImDrawData* dd = nullptr;
        for (int frame = 0; frame < 2; ++frame) {
            ImGui::NewFrame();
            umbra::editor::EditorOverlay::draw_imgui_panels(doc, cfg);
            ImGui::Render();
            dd = ImGui::GetDrawData();
        }
        if (dd == nullptr || dd->TotalVtxCount <= 100 || dd->CmdListsCount < 3) {
            std::fprintf(stderr, "ImGui draw stats: valid=%d vtx=%d cmdlists=%d\n",
                         dd ? static_cast<int>(dd->Valid) : 0,
                         dd ? dd->TotalVtxCount : 0,
                         dd ? dd->CmdListsCount : 0);
        }
        check(dd != nullptr && dd->TotalVtxCount > 100 && dd->CmdListsCount >= 3,
              "fix: real Dear ImGui draw_imgui_panels emits Toolbar+Hierarchy+Inspector geometry");
        ImGui::DestroyContext(ctx);
    }
#endif

    // 2. Real Lua 5.4 runtime + sandbox + instruction budget + atomic hot-reload rollback
#if defined(UMBRA_HAS_LUA) && UMBRA_HAS_LUA
    {
        using namespace umbra::scripting;
        struct LuaCap {
            std::string banner{};
            uint32_t sparks = 0u;
            uint32_t unlocked = 0u;
        } cap;
        UmbraScriptHostServices host{};
        host.user_data = &cap;
        host.show_banner = [](void* u, const char* t) { static_cast<LuaCap*>(u)->banner = t; };
        host.emit_sparks = [](void* u, float, float, uint32_t c) { static_cast<LuaCap*>(u)->sparks += c; };
        host.unlock_room_portal = [](void* u, uint32_t r) { static_cast<LuaCap*>(u)->unlocked = r; };

        const std::string lua_path = "/tmp/umbra_real_lua_test.lua";
        {
            std::ofstream f(lua_path);
            f << "kills = 0\n"
              << "function on_enter_room(ev)\n"
              << "  kills = 0\n"
              << "  has_os = (os == nil) and 1 or 0\n"
              << "  has_io = (io == nil) and 1 or 0\n"
              << "  umbra_banner('Lua Sala ' .. tostring(ev.room_id))\n"
              << "end\n"
              << "function on_enemy_defeated(ev)\n"
              << "  kills = kills + 1\n"
              << "  umbra_sparks(ev.pos_x, ev.pos_y, 16)\n"
              << "  if kills >= 2 then\n"
              << "    umbra_unlock(9)\n"
              << "    umbra_banner('Lua Portal Aberto')\n"
              << "  end\n"
              << "end\n";
        }
        UmbraScriptVm vm;
        check(UmbraScriptVm::has_lua_backend(), "fix: has_lua_backend() is true");
        auto ok = vm.load_file(lua_path);
        check(ok.has_value() && vm.is_lua_mode() && vm.handler_count() == 2u,
              "fix: Lua 5.4 script loaded cleanly");
        vm.dispatch_event({UmbraScriptEventKind::OnEnterRoom, 3u, 0u, 0.0f, 0.0f, 0.0f}, host);
        check(cap.banner == "Lua Sala 3" && vm.get_var("has_os") == 1.0 && vm.get_var("has_io") == 1.0,
              "fix: Lua 5.4 sandbox strips os/io and dispatches host banner");
        vm.dispatch_event({UmbraScriptEventKind::OnEnemyDefeated, 3u, 0u, 1.0f, 0.5f, 0.0f}, host);
        vm.dispatch_event({UmbraScriptEventKind::OnEnemyDefeated, 3u, 0u, 2.0f, 0.5f, 0.0f}, host);
        check(cap.sparks == 32u && cap.unlocked == 9u && cap.banner == "Lua Portal Aberto",
              "fix: Lua 5.4 event handlers drive sparks & portal unlock");

        // Atomic rollback on syntax error
        auto mt = std::filesystem::last_write_time(lua_path);
        {
            std::ofstream f(lua_path);
            f << "function broken(\n";
        }
        std::filesystem::last_write_time(lua_path, mt + std::chrono::seconds(2));
        check(!vm.poll_hot_reload() && vm.handler_count() == 2u,
              "fix: Lua 5.4 hot-reload rolls back atomically on syntax error");

        // Infinite loop instruction budget guard
        UmbraScriptVm loop_vm;
        loop_vm.set_step_budget(64u);
        auto lres = loop_vm.load_lua_source("function on_tick(ev) while true do end end");
        check(lres.has_value(), "fix: load infinite-loop Lua test");
        loop_vm.dispatch_event({UmbraScriptEventKind::OnTick, 1u, 0u, 0.0f, 0.0f, 0.0f}, host);
        check(loop_vm.last_budget_exceeded(), "fix: Lua 5.4 instruction budget aborts infinite loop");

        std::error_code ec;
        std::filesystem::remove(lua_path, ec);
    }
#endif

    // 3. Real Vulkan 1.3 Compute Shader dispatch (`vk_particles.comp.spv`) parity vs CPU
#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
    {
        using namespace umbra::vfx;
        GpuParticleSimulator sim(256u);
        auto init_res = sim.initialize();
        check(init_res.has_value() && sim.is_ready(), "fix: Vulkan 1.3 GpuParticleSimulator initialized");
        if (init_res.has_value()) {
            std::vector<GpuParticleLayout> gpu_buf(128u);
            for (std::size_t i = 0u; i < gpu_buf.size(); ++i) {
                gpu_buf[i].pos = {static_cast<float>(i) * 0.05f, (i % 2u == 0u) ? 0.02f : 2.0f};
                gpu_buf[i].prev_pos = gpu_buf[i].pos;
                gpu_buf[i].vel = {1.5f, -6.0f};
                gpu_buf[i].life = 1.0f;
                gpu_buf[i].max_life = 1.0f;
                gpu_buf[i].angular_vel = 2.0f;
            }
            std::vector<GpuParticleLayout> cpu_buf = gpu_buf;

            GpuSimPushConstants pc{};
            pc.dt = 1.0f / 60.0f;
            pc.gravity = -18.0f;
            pc.drag = 0.6f;
            pc.floor_y = 0.0f;
            pc.restitution = 0.45f;
            pc.count = 128u;
            pc.frame_seed = 77u;
            pc.flags = 1u;

            auto d_res = sim.dispatch_step(gpu_buf, pc);
            check(d_res.has_value() && sim.dispatch_count() == 1u,
                  "fix: Vulkan 1.3 compute shader dispatched on device");
            VfxSystem::simulate_gpu_parity_step(cpu_buf, pc);

            float max_err = 0.0f;
            for (std::size_t i = 0u; i < gpu_buf.size(); ++i) {
                max_err = std::max(max_err, std::fabs(gpu_buf[i].pos.x - cpu_buf[i].pos.x));
                max_err = std::max(max_err, std::fabs(gpu_buf[i].pos.y - cpu_buf[i].pos.y));
                max_err = std::max(max_err, std::fabs(gpu_buf[i].vel.x - cpu_buf[i].vel.x));
                max_err = std::max(max_err, std::fabs(gpu_buf[i].vel.y - cpu_buf[i].vel.y));
            }
            check(max_err < 1e-4f, "fix: Vulkan compute output matches CPU parity (<1e-4)");
            check(gpu_buf[0].pos.y >= 0.0f && gpu_buf[0].vel.y > 0.0f,
                  "fix: GPU particle bounced off floor in shader");
        }
    }
#endif

    // 4. Real AudioDevice + AudioMixerGraph integration (BGM + SFX + ducking + reverb)
    {
        using namespace umbra::audio;
        PositionalMixer2D sfx_mixer{};
        BgmStreamer bgm{48000u};
        bgm.set_volume(0.6f);
        bgm.load_procedural_cathedral_bgm(48000u, 0.0f);

        AudioMixerGraph graph{};
        graph.set_reverb_preset(ReverbPreset::Cathedral);
        graph.set_bus_reverb_send(AudioBusId::Sfx, 0.35f);

        AudioDeviceConfig cfg{};
        cfg.sample_rate = 48000u;
        cfg.frames_per_buffer = 256u;
        cfg.prefer_null_device = true;

        AudioDevice dev(sfx_mixer, cfg);
        dev.attach_bgm(&bgm);
        dev.attach_mixer_graph(&graph);
        check(dev.attached_mixer_graph() == &graph, "fix: AudioMixerGraph attached to AudioDevice");

        std::vector<float> capture;
        (void)sfx_mixer.submit(AudioCmd::play_sfx(0.0f, 0.0f, 0.8f, 440.0f, 0.3f, SynthWaveform::Sine));
        dev.pump_frames_deterministic(1024u, &capture);
        check(!capture.empty() && graph.bus_state(AudioBusId::Master).last_peak_l > 0.01f &&
              graph.bus_state(AudioBusId::Music).last_rms > 0.001f &&
              graph.bus_state(AudioBusId::Sfx).last_rms > 0.001f,
              "fix: AudioDevice routes live SFX + BGM through AudioMixerGraph buses");

        const float music_before = graph.bus_state(AudioBusId::Music).last_rms;
        graph.trigger_music_duck(0.25f, 1.0f);
        dev.pump_frames_deterministic(1024u, &capture);
        check(graph.bus_state(AudioBusId::Music).last_rms < music_before,
              "fix: AudioDevice live ducking attenuates Music bus");

        dev.attach_mixer_graph(nullptr);
        dev.attach_bgm(nullptr);
    }

    // 5. SDL3 GPU backend (renders or falls back cleanly in headless VM)
    {
        auto sdl_backend = umbra::rhi::create_sdl_gpu_backend(320u, 180u);
        check(sdl_backend != nullptr && sdl_backend->width() == 320u && sdl_backend->height() == 180u,
              "fix: create_sdl_gpu_backend returns valid backend");
        if (sdl_backend) {
            umbra::rhi::RenderScene25D empty_scene{};
            sdl_backend->render_frame(empty_scene);
            check(sdl_backend->framebuffer_rgb8().size() == 320u * 180u * 3u,
                  "fix: SdlGpuBackend render_frame produces RGB8 framebuffer");
        }
    }

    // 6. Zero-allocation multitouch pointer bridge
    {
        umbra::platform::MobileTouchBridge touch{};
        for (int32_t i = 0; i < 12; ++i) {
            touch.on_touch(i, static_cast<float>(i) * 10.0f, 50.0f, umbra::platform::TouchEventPhase::Began);
        }
        check(touch.active_count() == umbra::platform::MobileTouchBridge::kMaxPointers,
              "fix: MobileTouchBridge caps active pointers at kMaxPointers (10)");
        touch.on_touch(0, 120.0f, 80.0f, umbra::platform::TouchEventPhase::Moved);
        check(touch.slots()[0].x == 120.0f && touch.slots()[0].y == 80.0f,
              "fix: MobileTouchBridge updates existing pointer position");
        touch.on_touch(0, 120.0f, 80.0f, umbra::platform::TouchEventPhase::Ended);
        check(touch.active_count() == 9u, "fix: MobileTouchBridge releases ended pointer");
        touch.reset();
        check(touch.active_count() == 0u, "fix: MobileTouchBridge reset clears all slots");
    }

    // 7. GpuParticleSimulator::initialize_shared rejects null handles cleanly
    {
        umbra::vfx::GpuParticleSimulator shared_sim(64u);
        const auto res = shared_sim.initialize_shared(nullptr, nullptr, nullptr, 0u);
        check(!res.has_value() && !shared_sim.is_ready(),
              "fix: GpuParticleSimulator::initialize_shared rejects null handles");
    }

#if defined(UMBRA_HAS_IMGUI) && UMBRA_HAS_IMGUI && defined(IMGUI_HAS_DOCK)
    // 8. Verify Dear ImGui Docking branch compiled cleanly
    {
        IMGUI_CHECKVERSION();
        ImGuiContext* ctx = ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        check((io.ConfigFlags & ImGuiConfigFlags_DockingEnable) != 0,
              "fix: Dear ImGui Docking flag enabled (IMGUI_HAS_DOCK)");
        ImGui::DestroyContext(ctx);
    }
#endif
}

void test_18_rendering_features() {
    using namespace umbra::art;
    using namespace umbra::rhi;

    // #7 Procedural Noise determinism & bounds
    const float p1 = perlin2d(1.7f, 2.3f, 42u);
    const float p2 = perlin2d(1.7f, 2.3f, 42u);
    const float f1 = fbm2d(0.4f, 0.9f, 4, 2.0f, 0.5f, 7u);
    const float w1 = worley2d(1.2f, 3.4f, 11u);
    const auto warp = domain_warp2d(0.5f, 0.5f, 0.4f, 5u);
    const auto curl = curl_noise2d(1.1f, 0.8f, 9u);
    check(p1 == p2 && p1 >= 0.0f && p1 <= 1.0f && f1 >= 0.0f && f1 <= 1.0f && w1 >= 0.0f && w1 <= 1.0f,
          "fx18: procedural noise deterministic and bounded [0,1]");
    check(std::isfinite(warp.x) && std::isfinite(warp.y) && std::isfinite(curl.x) && std::isfinite(curl.y),
          "fx18: domain_warp2d and curl_noise2d finite");

    // #1 Procedural Geometry
    const auto arch = generate_gothic_arch(3.2f, 4.4f, 0.45f, 0.6f, 16u);
    const auto pillar = generate_twisted_pillar(0.42f, 5.0f, 1.6f, 12u, 16u);
    const auto rock = generate_rock_boulder(1.0f, 42u, 10u, 16u);
    const auto terrain = generate_terrain_strip(16.0f, 3.0f, 32u, 7u);
    check(arch.valid() && arch.triangle_count() > 64u, "fx18: procedural gothic arch valid");
    check(pillar.valid() && pillar.triangle_count() > 100u, "fx18: procedural twisted pillar valid");
    check(rock.valid() && rock.triangle_count() > 100u, "fx18: procedural rock boulder valid");
    check(terrain.valid() && terrain.triangle_count() > 100u, "fx18: procedural terrain strip valid");

    // #2 PBR Textures (#8 Normal, #9 Roughness, #10 AO)
    const auto ashlar = bake_gothic_ashlar_pbr(64u, 101u);
    const auto moss = bake_wet_moss_stone_pbr(64u, 202u);
    const auto iron = bake_forged_iron_pbr(64u, 303u);
    check(ashlar.valid() && moss.valid() && iron.valid(), "fx18: PBR texture sets valid (albedo/normal/rough/metal/ao/drmo)");
    uint8_t rmin = 255u, rmax = 0u, amin = 255u, amax = 0u;
    for (std::size_t i = 0u; i < ashlar.roughness_r8.size(); ++i) {
        rmin = std::min(rmin, ashlar.roughness_r8[i]);
        rmax = std::max(rmax, ashlar.roughness_r8[i]);
        amin = std::min(amin, ashlar.ao_r8[i]);
        amax = std::max(amax, ashlar.ao_r8[i]);
    }
    check(rmax > rmin + 40u && amax > amin + 40u, "fx18: roughness and AO maps have real variation");
    const auto atlas_from_pbr = moss.to_flipbook_atlas();
    check(atlas_from_pbr.valid() && atlas_from_pbr.normal_rgba8.size() == atlas_from_pbr.albedo_rgba8.size(),
          "fx18: PBR set converts cleanly to FlipbookAtlas with normal map");

    // #11 HDRI Sky & IBL
    const auto sky = generate_hdri_sky_equirect(64u, 32u, {-0.42f, -0.74f, -0.52f}, HdriMood::GothicNight);
    check(sky.valid(), "fx18: equirectangular HDRI sky map generated");
    float max_hdr = 0.0f;
    for (float v : sky.rgb32f) max_hdr = std::max(max_hdr, v);
    const auto irr = sky.sample_irradiance({0.0f, 1.0f, 0.0f});
    const auto spec = sky.sample_specular({0.4f, 0.8f, 0.4f}, 0.25f);
    check(max_hdr > 1.0f && irr.z > 0.0f && std::isfinite(spec.x),
          "fx18: HDRI sky HDR range > 1.0 with valid IBL irradiance/specular");

#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
    // #3-#6, #12-#18 Live Vulkan 1.3 comparison (baseline vs full effects pipeline)
    if (is_vulkan_backend_available()) {
        auto vk = create_vulkan_backend(640u, 360u);
        check(vk != nullptr, "fx18: Vulkan 1.3 backend created for 18-feature render check");
        if (vk) {
            RenderScene25D base{};
            base.biome = BiomeKind::GothicCastle;
            base.time_sec = 1.25f;
            base.platforms.push_back({{-9.0f, -3.5f, 9.0f, -2.5f}, false});
            base.lights.push_back({{0.0f, -0.8f, 2.2f}, {1.0f, 0.55f, 0.25f}, 2.4f, 6.0f});
            base.effects.atmosphere_density = 0.0f;
            base.effects.volumetric_fog_density = 0.0f;
            base.effects.volumetric_light_intensity = 0.0f;
            base.effects.light_scattering_strength = 0.0f;
            base.effects.planar_reflection_strength = 0.0f;
            base.effects.motion_blur_strength = 0.0f;
            base.effects.gpu_particles_enabled = false;
            base.effects.ambient_particles_enabled = false;
            base.effects.screen_scatter = 0.0f;

            vk->render_frame(base);
            const std::vector<uint8_t> fb_off(vk->framebuffer_rgb8().begin(), vk->framebuffer_rgb8().end());

            RenderScene25D full = base;
            full.effects.atmosphere_density = 1.25f;
            full.effects.volumetric_fog_density = 1.10f;
            full.effects.volumetric_light_intensity = 1.35f;
            full.effects.light_scattering_strength = 1.10f;
            full.effects.hdri_intensity = 1.20f;
            full.effects.planar_reflection_strength = 0.45f;
            full.effects.reflection_line_v = 0.72f;
            full.effects.motion_velocity = {0.025f, 0.0f};
            full.effects.motion_blur_strength = 0.65f;
            full.effects.gpu_particles_enabled = true;
            full.effects.ambient_particles_enabled = true;
            full.effects.contrast = 1.12f;
            full.effects.saturation = 1.18f;
            full.effects.temperature = -0.10f;
            full.effects.screen_scatter = 0.55f;
            full.effects.chromatic_aberration = 0.25f;

            vk->render_frame(full);
            const auto fb_on = vk->framebuffer_rgb8();
            uint64_t diff_sum = 0u;
            for (std::size_t i = 0u; i < std::min(fb_off.size(), fb_on.size()); i += 3u) {
                diff_sum += static_cast<uint64_t>(std::abs(static_cast<int>(fb_on[i]) - static_cast<int>(fb_off[i])));
            }
            const double mean_diff = static_cast<double>(diff_sum) / std::max<double>(static_cast<double>(fb_on.size() / 3u), 1.0);
            check(mean_diff > 2.0, "fx18: live Vulkan frame shows strong measurable diff with all 18 effects enabled");
            (void)vk->save_ppm("/tmp/umbra_fx18_full.ppm");

            // Also test curl-noise GPU particle mode (flags=3) differs from deterministic mode (flags=1)
            umbra::vfx::GpuParticleSimulator sim(64u);
            if (sim.initialize().has_value()) {
                std::vector<umbra::vfx::GpuParticleLayout> buf_det(64u);
                std::vector<umbra::vfx::GpuParticleLayout> buf_curl(64u);
                for (std::size_t i = 0u; i < 64u; ++i) {
                    buf_det[i].pos = {static_cast<float>(i) * 0.2f, 1.5f};
                    buf_det[i].prev_pos = buf_det[i].pos;
                    buf_det[i].vel = {0.5f, 0.2f};
                    buf_det[i].life = 2.0f;
                    buf_det[i].max_life = 2.0f;
                }
                buf_curl = buf_det;
                umbra::vfx::GpuSimPushConstants pc{};
                pc.dt = 0.05f; pc.gravity = -1.0f; pc.drag = 0.1f; pc.floor_y = 0.0f;
                pc.restitution = 0.5f; pc.count = 64u; pc.frame_seed = 17u;
                pc.flags = 1u;
                (void)sim.dispatch_step(buf_det, pc);
                pc.flags = 3u;
                (void)sim.dispatch_step(buf_curl, pc);
                float max_d = 0.0f;
                for (std::size_t i = 0u; i < 64u; ++i) {
                    max_d = std::max(max_d, std::fabs(buf_curl[i].vel.x - buf_det[i].vel.x));
                }
                check(max_d > 1e-3f, "fx18: vk_particles.comp curl-noise mode (flags=3) diverges cleanly from flags=1");
            }
        }
    }
#endif

    // Limitation fix #1: Native SDL3 GPU shader pipeline + GPU-to-CPU readback
    {
        auto sdl = create_sdl_gpu_backend(640u, 360u);
        check(sdl != nullptr, "limfix: create_sdl_gpu_backend returns non-null");
        if (sdl) {
            RenderScene25D sc_castle{};
            sc_castle.biome = BiomeKind::GothicCastle;
            sc_castle.time_sec = 0.75f;
            sc_castle.effects.planar_reflection_strength = 0.45f;
            sc_castle.effects.volumetric_light_intensity = 1.15f;
            sdl->render_frame(sc_castle);
            const std::vector<uint8_t> castle_rgb(sdl->framebuffer_rgb8().begin(), sdl->framebuffer_rgb8().end());
            (void)sdl->save_ppm("/tmp/umbra_sdl_native.ppm");

            RenderScene25D sc_forest = sc_castle;
            sc_forest.biome = BiomeKind::ForestSwamp;
            sc_forest.fog_tint = {0.06f, 0.16f, 0.09f};
            sdl->render_frame(sc_forest);
            const auto forest_rgb = sdl->framebuffer_rgb8();

            const bool is_native = sdl->backend_name().find("Native Pipeline") != std::string_view::npos;
            uint64_t diff = 0u;
            uint64_t non_black = 0u;
            for (std::size_t i = 0u; i < std::min(castle_rgb.size(), forest_rgb.size()); i += 3u) {
                const uint32_t sum = static_cast<uint32_t>(castle_rgb[i]) +
                                     static_cast<uint32_t>(castle_rgb[i + 1u]) +
                                     static_cast<uint32_t>(castle_rgb[i + 2u]);
                if (sum > 10u) ++non_black;
                diff += static_cast<uint64_t>(std::abs(static_cast<int>(castle_rgb[i + 1u]) - static_cast<int>(forest_rgb[i + 1u])));
            }
            const double mean_g_diff = static_cast<double>(diff) / std::max<double>(static_cast<double>(forest_rgb.size() / 3u), 1.0);
            auto region_luma = [&](const std::vector<uint8_t>& rgb, uint32_t w, uint32_t h,
                                   double x0, double y0, double x1, double y1) {
                double sum = 0.0;
                uint64_t count = 0u;
                for (uint32_t y = static_cast<uint32_t>(y0 * h); y < static_cast<uint32_t>(y1 * h); ++y) {
                    for (uint32_t x = static_cast<uint32_t>(x0 * w); x < static_cast<uint32_t>(x1 * w); ++x) {
                        const std::size_t idx = (static_cast<std::size_t>(y) * w + x) * 3u;
                        sum += 0.2126 * rgb[idx] + 0.7152 * rgb[idx + 1u] + 0.0722 * rgb[idx + 2u];
                        ++count;
                    }
                }
                return count > 0u ? (sum / static_cast<double>(count)) : 0.0;
            };
            const double moon_top_luma = region_luma(castle_rgb, 640u, 360u, 0.76, 0.16, 0.81, 0.24);
            const double mirror_bot_luma = region_luma(castle_rgb, 640u, 360u, 0.76, 0.76, 0.81, 0.84);
            check(is_native && non_black > 100000u && mean_g_diff > 1.0,
                  "limfix: native SDL3 GPU shaders render non-blank Castle vs ForestSwamp diff");
            check(moon_top_luma > mirror_bot_luma + 80.0,
                  "limfix: native SDL3 GPU output is vertically upright (moon at top, water at bottom)");
            std::printf("  [SDL3] backend=\"%.*s\" non_black=%llu mean_g_diff=%.2f moon_top=%.1f mirror_bot=%.1f\n",
                        static_cast<int>(sdl->backend_name().size()), sdl->backend_name().data(),
                        static_cast<unsigned long long>(non_black), mean_g_diff, moon_top_luma, mirror_bot_luma);
        }
    }

    // Limitation fix #2: Baker3Dto25D::bake_procedural_mesh integrates ProceduralAssets
    {
        const auto baked_arch = Baker3Dto25D::bake_procedural_mesh(arch, ashlar, sky, 160u, 160u);
        uint32_t covered = 0u;
        for (const auto& px : baked_arch.albedo_rgba) {
            if (px.w > 0.5f) ++covered;
        }
        check(baked_arch.width == 160u && baked_arch.height == 160u && covered > 2500u,
              "limfix: Baker3Dto25D::bake_procedural_mesh rasterizes arch with PBR + HDRI IBL");
    }

    // Limitation fix #3: Shared AmbientGpuParticles helper (reused by VulkanBackend & VulkanSwapchain)
    {
        umbra::vfx::AmbientGpuParticles amb(96u);
        RenderScene25D sc{};
        sc.effects.ambient_particles_enabled = true;
        sc.effects.gpu_particles_enabled = false;
        std::vector<SparkDrawCmd> out;
        amb.step_and_build(sc, 1280u, 720u, 1u, nullptr, nullptr, nullptr, 0u, out);
        check(out.size() == 96u, "limfix: AmbientGpuParticles emits 96 decorrelated HDR particles");
        amb.shutdown();
    }
}

void test_platform_contract_harness() {
    using namespace umbra::platform;

    // Negative gate test: without verified cross-target shaders, iOS/console must fail the shader gate.
    {
        ContractRunOptions unverified{};
        unverified.simulation_frames = 8u;
        unverified.shader_translation_verified = false;
        const auto ios_unv = PlatformContractHarness::run_profile(
            PlatformContractHarness::make_profile(ContractProfileKind::IosMetalArm64), unverified);
        const auto con_unv = PlatformContractHarness::run_profile(
            PlatformContractHarness::make_profile(ContractProfileKind::ConsoleBaseline), unverified);
        check(!ios_unv.ok() && ios_unv.checks_failed == 1u,
              "contract: iOS profile rejects unverified MSL shader gate");
        check(!con_unv.ok() && con_unv.checks_failed == 1u,
              "contract: console baseline profile rejects unverified HLSL shader gate");
    }

    // Full run across all 5 vendor-neutral constraint profiles (shader syntax verified by validate_cross_shaders.sh).
    {
        ContractRunOptions opts{};
        opts.simulation_frames = 120u;
        opts.shader_translation_verified = true;
        const auto reports = PlatformContractHarness::run_all(opts);
        check(reports.size() == 5u, "contract: runs all 5 platform constraint profiles");
        for (const auto& r : reports) {
            const std::string msg = "contract: profile " + r.profile_name + " passes all checks";
            check(r.ok() && r.checks_passed == 6u && r.frames_simulated == 120u, msg.c_str());
            const auto json = r.to_json();
            check(json.find("\"failed\": 0") != std::string::npos &&
                      json.find(r.profile_name) != std::string::npos,
                  "contract: JSON report serializes cleanly");
            std::printf("  [CONTRACT] %-32s pass=%u fail=%u max_ms=%.4f (%s)\n",
                        r.profile_name.c_str(), r.checks_passed, r.checks_failed,
                        r.max_sim_frame_ms, r.shader_target_label.c_str());
        }
    }
}

void test_removable_limits_resolved() {
    // 1. Native Linux inotify watcher in HotReloadManager
    {
        umbra::assets::HotReloadManager mgr{};
#if defined(__linux__) && !defined(__EMSCRIPTEN__)
        check(mgr.uses_native_watcher(), "limits: HotReloadManager uses native Linux inotify watcher");
#endif
        const auto tmp = std::filesystem::temp_directory_path() / "umbra_inotify_test.json";
        const auto tmp_new = std::filesystem::temp_directory_path() / "umbra_inotify_test.json.new";
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out << "{\"v\":1}";
        }
        uint32_t fired = 0u;
        mgr.watch(tmp.string(), umbra::assets::AssetKind::JsonData,
                  [&](const umbra::assets::WatchedAssetEvent&) { ++fired; });
        check(mgr.poll() == 0u && fired == 0u, "limits: inotify initial poll does not false-trigger");
        {
            std::ofstream out(tmp_new, std::ios::binary | std::ios::trunc);
            out << "{\"v\":2}";
        }
        std::filesystem::rename(tmp_new, tmp);
        check(mgr.poll() == 1u && fired == 1u, "limits: inotify detects atomic rename reload");
        mgr.unwatch(tmp.string());
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
    }

    // 2. VulkanWindowRenderer::gpu_timings() API contract
    {
        umbra::rhi::VulkanWindowRenderer wr{};
        const auto& ts = wr.gpu_timings();
        check(!ts.valid && ts.total_gpu_ms == 0.0, "limits: VulkanWindowRenderer::gpu_timings() defaults cleanly");
    }

    // 3. EditorToolPanelsState sync/apply + ImGui Timeline & Audio Mixer panels
#if UMBRA_HAS_EDITOR
    {
        umbra::audio::AudioMixerGraph mixer{};
        umbra::editor::EditorToolPanelsState panels{};
        panels.bus_gain[static_cast<std::size_t>(umbra::audio::AudioBusId::Music)] = 0.42f;
        panels.reverb_preset_idx = static_cast<int32_t>(umbra::audio::ReverbPreset::Cave);
        panels.reverb_params = umbra::audio::ReverbParams::from_preset(umbra::audio::ReverbPreset::Cave);
        panels.apply_to_mixer(mixer);
        check(std::fabs(mixer.bus_state(umbra::audio::AudioBusId::Music).gain - 0.42f) < 1e-4f,
              "limits: EditorToolPanelsState applies bus gain to AudioMixerGraph");
        check(std::fabs(mixer.reverb_params().room_size - panels.reverb_params.room_size) < 1e-4f,
              "limits: EditorToolPanelsState applies reverb params to AudioMixerGraph");
#if defined(UMBRA_HAS_IMGUI) && UMBRA_HAS_IMGUI
        ImGuiContext* ctx = ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(1280.0f, 720.0f);
        io.DeltaTime = 1.0f / 60.0f;
#ifdef IMGUI_HAS_DOCK
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
#endif
        unsigned char* px = nullptr;
        int tw = 0, th = 0;
        io.Fonts->GetTexDataAsRGBA32(&px, &tw, &th);
#if defined(IMGUI_VERSION_NUM) && IMGUI_VERSION_NUM >= 19190
        io.Fonts->SetTexID(static_cast<ImTextureID>(1u));
#else
        io.Fonts->SetTexID(reinterpret_cast<ImTextureID>(uintptr_t{1}));
#endif
        auto doc = umbra::editor::EditorDocument::make_gothic_cathedral_sample();
        umbra::editor::EditorOverlayConfig cfg{};
        for (int f = 0; f < 2; ++f) {
            ImGui::NewFrame();
            umbra::editor::EditorOverlay::draw_imgui_panels(doc, cfg, &panels);
            ImGui::Render();
        }
        const int vtx = ImGui::GetDrawData()->TotalVtxCount;
        check(vtx > 200, "limits: ImGui draw_imgui_panels emits Timeline + Audio Mixer/Reverb geometry");
        ImGui::DestroyContext(ctx);
#endif
    }
#endif
}

void test_course_driven_upgrades() {
    // 1. Typed EventChannel with RAII ScopedSubscription & re-entrancy-safe unsubscribe
    {
        umbra::core::EventChannel<int> ch;
        int sum = 0;
        umbra::core::EventChannel<int>::Token self_tok = 0u;
        self_tok = ch.subscribe([&](int v) {
            sum += v;
            ch.unsubscribe(self_tok);
        });
        {
            auto scoped = ch.subscribe_scoped([&](int v) { sum += v * 10; });
            ch.emit(2); // self_tok (+2, unsubscribes), scoped (+20)
            check(sum == 22, "course: EventChannel dispatches both handlers and handles self-unsubscribe");
        }
        ch.emit(5); // scoped destroyed cleanly, self_tok already removed
        check(sum == 22 && ch.subscriber_count() == 0u,
              "course: EventChannel RAII ScopedSubscription prevents dangling callbacks");

        umbra::platform::PlatformRuntime rt{};
        int life_hits = 0;
        {
            auto ls = rt.subscribe_lifecycle_scoped([&](umbra::platform::AppLifecycleEvent) { ++life_hits; });
            rt.dispatch_lifecycle(umbra::platform::AppLifecycleEvent::Paused);
        }
        rt.dispatch_lifecycle(umbra::platform::AppLifecycleEvent::Resumed);
        check(life_hits == 1 && rt.lifecycle_listener_count() == 0u,
              "course: PlatformRuntime lifecycle subscription auto-unsubscribes cleanly");
    }

    // 2. InputBindings conflict detection, swap rebinding & single-line KV persistence
    {
        auto b = umbra::input::InputBindings::defaults();
        umbra::input::SemanticAction conflict = umbra::input::SemanticAction::Count;
        check(b.find_keyboard_conflict(umbra::input::SemanticAction::Jump, umbra::input::kKeyJ, conflict) &&
                  conflict == umbra::input::SemanticAction::Attack,
              "course: InputBindings detects keyboard binding conflict");
        const bool swapped = b.rebind_keyboard_swap(umbra::input::SemanticAction::Jump, umbra::input::kKeyJ);
        check(swapped &&
                  b.get(umbra::input::SemanticAction::Jump).keyboard_code == umbra::input::kKeyJ &&
                  b.get(umbra::input::SemanticAction::Attack).keyboard_code == umbra::input::kKeySpace,
              "course: InputBindings rebind_keyboard_swap resolves conflict by swapping");
        const std::string kv = b.serialize_kv();
        umbra::input::InputBindings loaded{};
        check(loaded.deserialize_kv(kv) &&
                  loaded.get(umbra::input::SemanticAction::Jump).keyboard_code == umbra::input::kKeyJ &&
                  loaded.get(umbra::input::SemanticAction::Attack).keyboard_code == umbra::input::kKeySpace,
              "course: InputBindings KV round-trip preserves rebound keys");
        loaded.reset_to_defaults();
        check(loaded.get(umbra::input::SemanticAction::Jump).keyboard_code == umbra::input::kKeySpace,
              "course: InputBindings reset_to_defaults restores default bindings");
    }

    // 3. GridPathfinder2D A* (obstacle detour, corner-cutting block, weighted terrain)
    {
        umbra::navigation::GridPathfinder2D nav(8, 6, 1u);
        // Vertical wall at x=3 from y=0..4 leaving gap at y=5
        for (int y = 0; y <= 4; ++y) nav.set_blocked(3, y, true);
        const auto res = nav.find_path({1, 1}, {6, 1});
        check(res.found && !res.path.empty() && res.path.front() == umbra::navigation::GridCoord{1, 1} &&
                  res.path.back() == umbra::navigation::GridCoord{6, 1},
              "course: GridPathfinder2D routes around blocking wall");
        bool hits_wall = false;
        for (const auto& c : res.path) {
            if (c.x == 3 && c.y <= 4) hits_wall = true;
        }
        check(!hits_wall, "course: GridPathfinder2D never traverses blocked cells");

        // Diagonal corner-cutting prevention
        umbra::navigation::GridPathfinder2D cc(3, 3, 1u);
        cc.set_blocked(1, 0, true);
        cc.set_blocked(0, 1, true);
        const auto blocked = cc.find_path({0, 0}, {1, 1}, {true, true, 128u});
        check(!blocked.found, "course: GridPathfinder2D forbids diagonal corner cutting");

        // Weighted swamp tile detour
        umbra::navigation::GridPathfinder2D wgrid(5, 3, 1u);
        wgrid.set_cost(2, 1, 50u);
        const auto wres = wgrid.find_path({0, 1}, {4, 1}, {false, true, 128u});
        check(wres.found && wres.total_cost < 10.0f,
              "course: GridPathfinder2D routes around high-cost cells");
    }

    // 4. SceneBaker (Authoring SceneDescriptor -> Runtime UMBS v1 binary + CRC32)
    {
        umbra::scene::SceneDescriptor sc{};
        sc.name = "crypt_gate";
        sc.player_spawn = {-2.5f, 1.0f};
        sc.platforms.push_back({-8.0f, -2.0f, 8.0f, -1.0f, false});
        sc.platforms.push_back({1.0f, 1.5f, 5.0f, 1.8f, true});
        sc.lights.push_back({{0.0f, 2.0f, 1.5f}, {1.0f, 0.7f, 0.3f}, 3.0f, 7.0f});
        sc.slopes.push_back({{2.0f, -1.0f}, {5.0f, 0.5f}});
        sc.pillars.push_back({-3.0f, -0.4f});
        sc.enemies.push_back({"shadow_stalker", {4.0f, -1.0f}, 2.5f});

        auto blob = umbra::scene::SceneBaker::bake_to_bytes(sc);
        check(blob.has_value() && blob->size() > sizeof(umbra::scene::SceneBaker::Header),
              "course: SceneBaker encodes valid UMBS v1 binary package");
        if (blob.has_value()) {
            auto loaded = umbra::scene::SceneBaker::load_from_bytes(*blob);
            check(loaded.has_value() && loaded->name == "crypt_gate" &&
                      loaded->platforms.size() == 2u && loaded->platforms[1].one_way &&
                      loaded->enemies.size() == 1u && loaded->enemies[0].archetype == "shadow_stalker",
                  "course: SceneBaker round-trips SceneDescriptor losslessly");

            // Flip 1 payload byte -> CRC32 must reject corruption
            auto corrupt = *blob;
            corrupt.back() ^= 0xFFu;
            const auto bad = umbra::scene::SceneBaker::load_from_bytes(corrupt);
            check(!bad.has_value(), "course: SceneBaker rejects corrupted payload via CRC32");
        }

        // Degenerate platform must fail validation
        sc.platforms.push_back({5.0f, 0.0f, 5.0f, 1.0f, false});
        check(!umbra::scene::SceneBaker::bake_to_bytes(sc).has_value(),
              "course: SceneBaker rejects degenerate platform bounds");
    }
}

void test_third_party_tool_bridges() {
    // 1. JoltPropsWorld (Jolt Physics 5.7 when UMBRA_HAS_JOLT=1, else kinematic fallback)
    {
        umbra::physics::JoltPropsWorld world{};
        check(world.init(0.0f, 0.0f, 18.0f), "3p-jolt: init succeeds");
#if defined(UMBRA_HAS_JOLT) && UMBRA_HAS_JOLT
        check(world.using_jolt(), "3p-jolt: live Jolt Physics 5.7 backend active");
#else
        check(!world.using_jolt(), "3p-jolt: clean fallback when disabled");
#endif
        world.spawn_debris({5.0f, 1.5f}, {3.0f, 4.0f}, 0.14f, 1.5f, 0u);
        world.apply_shockwave({4.5f, 0.2f}, 4.0f, 5.0f);
        check(world.debris().size() == 1u, "3p-jolt: debris spawned");
        for (int i = 0; i < 60; ++i) {
            world.step(1.0f / 60.0f);
        }
        check(world.debris().size() == 1u &&
                  std::isfinite(world.debris()[0].pos.x) &&
                  std::isfinite(world.debris()[0].pos.y) &&
                  world.debris()[0].pos.y >= 0.0f &&
                  world.debris()[0].pos.x > 5.0f &&
                  world.debris()[0].pos.x <= 18.0f,
              "3p-jolt: debris simulates deterministically within floor/wall bounds");
        for (int i = 0; i < 45; ++i) {
            world.step(1.0f / 60.0f);
        }
        check(world.debris().empty(), "3p-jolt: expired debris cleaned up");
        std::printf("  [3P-PHYSICS] backend=\"%.*s\"\n",
                    static_cast<int>(world.backend_name().size()), world.backend_name().data());
    }

    // 2. RecastArenaNav (Recast/Detour 1.6 when UMBRA_HAS_RECAST=1, else GridPathfinder2D)
    {
        umbra::navigation::RecastArenaNav nav{};
        const std::vector<umbra::navigation::NavObstacle2D> obstacles{{7.5f, 9.5f, -0.8f, 0.8f, 2.5f}};
        check(nav.bake_arena(0.0f, 18.0f, 3.0f, obstacles, 0.35f), "3p-recast: bake_arena succeeds");
#if defined(UMBRA_HAS_RECAST) && UMBRA_HAS_RECAST
        check(nav.using_recast(), "3p-recast: live Recast/Detour backend active");
#else
        check(!nav.using_recast(), "3p-recast: GridPathfinder2D fallback active");
#endif
        const auto path = nav.find_path({2.0f, 0.0f}, {14.0f, 0.0f});
        check(path.found && path.waypoints_xz.size() >= 2u, "3p-recast: path found around central obstacle");
        std::printf("  [3P-NAV]     backend=\"%.*s\" waypoints=%zu\n",
                    static_cast<int>(nav.backend_name().size()), nav.backend_name().data(), path.waypoints_xz.size());
    }

    // 3. EffekseerVfxBridge (Effekseer 1.80.8 core when UMBRA_HAS_EFFEKSEER=1)
    {
        umbra::vfx::EffekseerVfxBridge fx{};
        const bool ok = fx.init(1024);
#if defined(UMBRA_HAS_EFFEKSEER) && UMBRA_HAS_EFFEKSEER
        check(ok && fx.is_available(), "3p-effekseer: live Effekseer core Manager initialized");
        check(fx.notify_skill_trigger(1u, {3.0f, 1.0f}) && fx.total_triggers() == 1u,
              "3p-effekseer: skill trigger accepted");
        fx.step(1.0f / 60.0f);
        check(fx.instance_count() == 0, "3p-effekseer: manager steps cleanly");
#else
        check(!ok && !fx.is_available(), "3p-effekseer: clean unavailable state when disabled");
#endif
        std::printf("  [3P-VFX]     backend=\"%.*s\"\n",
                    static_cast<int>(fx.backend_name().size()), fx.backend_name().data());
    }

    // 4. ozz-animation 0.17.0 runtime
#if defined(UMBRA_HAS_OZZ) && UMBRA_HAS_OZZ
    {
        ozz::animation::Skeleton skel{};
        ozz::animation::Animation anim{};
        ozz::animation::SamplingJob::Context ctx{};
        check(skel.num_joints() == 0 && anim.num_tracks() == 0 && ctx.max_tracks() == 0,
              "3p-ozz: runtime Skeleton/Animation/SamplingJob::Context linked cleanly");
        std::printf("  [3P-OZZ]     backend=\"ozz-animation 0.17.0\"\n");
    }
#endif

    // 5. meshoptimizer (vertex remap + index cache optimization)
#if defined(UMBRA_HAS_MESHOPT) && UMBRA_HAS_MESHOPT
    {
        struct V { float x, y, z; };
        const V raw[6] = {
            {0,0,0}, {1,0,0}, {1,1,0},
            {0,0,0}, {1,1,0}, {0,1,0}
        };
        std::vector<unsigned int> remap(6u);
        const size_t unique_v = meshopt_generateVertexRemap(remap.data(), nullptr, 6u, raw, 6u, sizeof(V));
        std::vector<unsigned int> indices(6u);
        std::vector<V> verts(unique_v);
        meshopt_remapIndexBuffer(indices.data(), nullptr, 6u, remap.data());
        meshopt_remapVertexBuffer(verts.data(), raw, 6u, sizeof(V), remap.data());
        meshopt_optimizeVertexCache(indices.data(), indices.data(), 6u, unique_v);
        check(unique_v == 4u && indices.size() == 6u, "3p-meshopt: deduplicated quad 6->4 verts and optimized cache");
        std::printf("  [3P-MESHOPT] backend=\"meshoptimizer (6->%zu verts)\"\n", unique_v);
    }
#endif

    // 6. FastNoiseLite header-only procedural noise
#if defined(UMBRA_HAS_FASTNOISE) && UMBRA_HAS_FASTNOISE
    {
        FastNoiseLite noise{};
        noise.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2);
        noise.SetFractalType(FastNoiseLite::FractalType_FBm);
        noise.SetFractalOctaves(4);
        noise.SetSeed(1337);
        float min_v = 10.0f;
        float max_v = -10.0f;
        bool all_finite = true;
        for (int y = 0; y < 4; ++y) {
            for (int x = 0; x < 4; ++x) {
                const float v = noise.GetNoise(static_cast<float>(x) * 17.5f, static_cast<float>(y) * 17.5f);
                all_finite = all_finite && std::isfinite(v);
                min_v = std::min(min_v, v);
                max_v = std::max(max_v, v);
            }
        }
        check(all_finite && max_v > min_v, "3p-fastnoise: OpenSimplex2 FBm generated varied finite samples");
        std::printf("  [3P-NOISE]   backend=\"FastNoiseLite (range %.3f..%.3f)\"\n", min_v, max_v);
    }
#endif
}

} // namespace

int main() {
#if UMBRA_HAS_EDITOR
    test_gap1_visual_editor();
#endif
    test_gap2_animation_2d();
    test_gap3_vfx_particles();
    test_gap4_hot_reload_and_baker();
    test_gap5_profiler_and_replay();
    test_gap6_platforms();
    test_gap7_level_mechanics();
    test_gap8_audio_mixer();
    test_gap9_scripting();
    test_platform_contract_harness();
    test_removable_limits_resolved();
    test_course_driven_upgrades();
    test_limitations_fixed();
    test_18_rendering_features();
    test_third_party_tool_bridges();
    std::printf("umbra_upgrade_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
