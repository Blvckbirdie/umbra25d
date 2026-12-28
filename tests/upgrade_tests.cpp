#include "umbra/art/Animation2D.hpp"
#include "umbra/assets/AssetPipeline.hpp"
#include "umbra/audio/AudioMixerGraph.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/physics/LevelMechanics.hpp"
#include "umbra/platform/PlatformTarget.hpp"
#include "umbra/profiler/DebugTools.hpp"
#include "umbra/scripting/ScriptVm.hpp"
#include "umbra/scripting/umbra_script_c_api.h"
#include "umbra/vfx/VfxSystem.hpp"

#if UMBRA_HAS_EDITOR
#include "umbra/editor/EditorApp.hpp"
#include "umbra/editor/EditorDocument.hpp"
#endif

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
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
    sm2->step(0.5f, clips);
    check(sm2->current_state() == "idle", "gap2: clip_finished transition slash -> idle");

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
    std::printf("umbra_upgrade_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
