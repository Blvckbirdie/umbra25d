#pragma once

#include "umbra/art/Art25D.hpp"
#include "umbra/assets/GltfModel.hpp"
#include "umbra/math/Math.hpp"
#include "umbra/physics/Physics2D.hpp"
#include "umbra/rhi/Rhi.hpp"
#include "umbra/scene/SceneSerializer.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::editor {

enum class SelectionKind : uint8_t {
    None = 0,
    PlayerSpawn,
    Platform,
    Slope,
    Pillar,
    Light,
    Enemy
};

struct Selection {
    SelectionKind kind = SelectionKind::None;
    std::size_t index = 0U;

    [[nodiscard]] constexpr bool valid() const noexcept {
        return kind != SelectionKind::None;
    }

    [[nodiscard]] constexpr bool operator==(const Selection&) const noexcept = default;
};

struct LookDevRig {
    bool enabled = false;
    float azimuth_deg = 35.0f;
    float elevation_z = 1.35f;
    float orbit_radius = 2.4f;
    float orbit_speed_deg = 60.0f;
    umbra::math::Vec3 light_color{0.55f, 0.85f, 2.2f};
    float intensity = 1.45f;
    float radius = 5.5f;

    [[nodiscard]] umbra::math::Vec3 compute_light_pos(
        umbra::math::Vec2 focus,
        float time_sec) const noexcept;
};

struct SceneValidationReport {
    bool ok = true;
    std::vector<std::string> warnings{};
    std::vector<std::string> errors{};
};

/// Documento editável isolado do Editor 2.5D do Umbra25D.
/// Gerencia estado de cena, seleção, grid snap, pilha determinística de Undo/Redo,
/// validação geométrica/física, rig orbital LookDev e geração de preview 2.5D.
class EditorDocument {
public:
    static constexpr std::size_t kDefaultMaxHistory = 128U;

    EditorDocument() = default;
    explicit EditorDocument(
        scene::SceneDescriptor initial_scene,
        std::size_t max_history = kDefaultMaxHistory);

    /// Cria a cena de exemplo "Gothic Cathedral": piso sólido, 3 balcões one-way,
    /// 1 rampa gótica, 4 pilares, 3 luzes dinâmicas e 2 inimigos (shadow_stalker + armored_warden).
    [[nodiscard]] static EditorDocument make_gothic_cathedral_sample();

    // --- Acesso ao estado ---
    [[nodiscard]] const scene::SceneDescriptor& scene() const noexcept { return scene_; }
    [[nodiscard]] Selection selection() const noexcept { return selection_; }
    void select(Selection sel) noexcept;
    void set_selection(Selection sel) noexcept { select(sel); }
    void clear_selection() noexcept { selection_ = {}; }

    [[nodiscard]] float grid_snap() const noexcept { return grid_snap_; }
    void set_grid_snap(float step) noexcept;

    [[nodiscard]] bool snap_enabled() const noexcept { return snap_enabled_; }
    void set_snap_enabled(bool enabled) noexcept { snap_enabled_ = enabled; }

    [[nodiscard]] bool dirty() const noexcept { return dirty_; }
    void mark_saved() noexcept { dirty_ = false; }

    [[nodiscard]] const LookDevRig& lookdev() const noexcept { return lookdev_; }
    [[nodiscard]] LookDevRig& lookdev() noexcept { return lookdev_; }

    [[nodiscard]] std::size_t max_history() const noexcept { return max_history_; }
    void set_max_history(std::size_t max_entries);

    /// Substitui a cena inteira (ex.: ao carregar arquivo .uscene) limpando histórico.
    void reset_scene(scene::SceneDescriptor new_scene);

    // --- Edições rastreadas por Undo/Redo ---
    std::size_t add_platform(const scene::ScenePlatformDesc& plat);
    bool update_platform(std::size_t idx, const scene::ScenePlatformDesc& plat);
    bool delete_platform(std::size_t idx);

    std::size_t add_slope(const scene::SceneSlopeDesc& slope);
    bool update_slope(std::size_t idx, const scene::SceneSlopeDesc& slope);
    bool delete_slope(std::size_t idx);

    std::size_t add_pillar(const scene::ScenePillarDesc& pillar);
    bool update_pillar(std::size_t idx, const scene::ScenePillarDesc& pillar);
    bool delete_pillar(std::size_t idx);

    std::size_t add_light(const scene::SceneLightDesc& light);
    bool update_light(std::size_t idx, const scene::SceneLightDesc& light);
    bool delete_light(std::size_t idx);

    std::size_t add_enemy(const scene::SceneEnemyDesc& enemy);
    bool update_enemy(std::size_t idx, const scene::SceneEnemyDesc& enemy);
    bool delete_enemy(std::size_t idx);

    void set_player_spawn(math::Vec2 pos);
    void set_tuning(const physics::SoTNTuning& tuning);
    void set_scene_name(std::string name);

    /// Move o elemento atualmente selecionado para new_world_pos (com grid snap quando ativo).
    bool move_selected(math::Vec2 new_world_pos);

    /// Remove o elemento selecionado (PlayerSpawn não pode ser removido).
    bool delete_selected();

    /// Duplica o elemento selecionado (deslocado por offset) e seleciona a cópia.
    /// PlayerSpawn não pode ser duplicado. Retorna false se nada foi duplicado.
    bool duplicate_selected(math::Vec2 offset = {0.5f, 0.0f});

    // --- Transações: agrupam várias edições em UMA entrada de Undo (ex.: arrastar gizmo) ---
    /// Inicia transação; edições feitas até end_transaction() geram uma única entrada de undo.
    /// Retorna false se já existe transação ativa (não aninha).
    bool begin_transaction(std::string_view label);
    /// Encerra a transação (mantém as alterações).
    void end_transaction() noexcept;
    /// Cancela a transação revertendo qualquer alteração feita nela (sem sobrar redo).
    bool cancel_transaction();
    [[nodiscard]] bool in_transaction() const noexcept { return txn_active_; }

    // --- Persistência ---
    /// Salva a cena em .uscene (cria diretórios pai); limpa dirty em caso de sucesso.
    [[nodiscard]] std::expected<void, std::string> save_to_file(const std::string& path);
    /// Carrega cena .uscene substituindo a atual (limpa histórico) — só altera o documento em caso de sucesso.
    [[nodiscard]] std::expected<void, std::string> load_from_file(const std::string& path);

    // --- Undo / Redo ---
    bool undo();
    bool redo();
    [[nodiscard]] bool can_undo() const noexcept { return !undo_stack_.empty(); }
    [[nodiscard]] bool can_redo() const noexcept { return !redo_stack_.empty(); }
    [[nodiscard]] std::size_t undo_depth() const noexcept { return undo_stack_.size(); }
    [[nodiscard]] std::size_t redo_depth() const noexcept { return redo_stack_.size(); }
    [[nodiscard]] std::string_view last_action_label() const noexcept { return last_action_label_; }

    // --- Picking, Snap & Validação ---
    [[nodiscard]] math::Vec2 snap_point(math::Vec2 p) const noexcept;
    [[nodiscard]] Selection pick_at(math::Vec2 world_pos, float pick_radius = 0.45f) const noexcept;
    [[nodiscard]] SceneValidationReport validate() const;

    // --- Integração com Física e Renderer 2.5D ---
    void populate_physics_world(physics::PhysicsWorld2D& out_world) const;

    [[nodiscard]] rhi::RenderScene25D build_preview_scene(
        const assets::GltfModel* hero_model,
        std::span<const math::Mat4> hero_bones,
        const art::MultiLayerSprite25D& pillar_sprite,
        const art::MultiLayerSprite25D& stalker_sprite,
        const art::MultiLayerSprite25D& warden_sprite,
        float time_sec = 0.0f) const;

private:
    struct HistoryEntry {
        scene::SceneDescriptor snapshot{};
        Selection selection{};
        std::string label{};
    };

    void push_undo_snapshot(std::string_view label);
    [[nodiscard]] bool is_selection_in_bounds(Selection sel) const noexcept;

    scene::SceneDescriptor scene_{};
    std::vector<HistoryEntry> undo_stack_{};
    std::vector<HistoryEntry> redo_stack_{};
    std::size_t max_history_ = kDefaultMaxHistory;
    std::string last_action_label_{};
    Selection selection_{};
    float grid_snap_ = 0.25f;
    bool snap_enabled_ = true;
    bool dirty_ = false;
    LookDevRig lookdev_{};
    bool txn_active_ = false;
    bool txn_snapshot_taken_ = false;
    std::string txn_label_{};
};

} // namespace umbra::editor
