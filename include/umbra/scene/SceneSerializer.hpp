#pragma once

#include "umbra/math/Math.hpp"
#include "umbra/physics/Physics2D.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::scene {

struct SceneLightDesc {
    umbra::math::Vec3 pos{};
    umbra::math::Vec3 color{1.0f, 1.0f, 1.0f};
    float intensity = 1.0f;
    float radius = 5.0f;
};

struct ScenePlatformDesc {
    float min_x = 0.0f;
    float min_y = 0.0f;
    float max_x = 0.0f;
    float max_y = 0.0f;
    bool one_way = false;
};

struct SceneSlopeDesc {
    umbra::math::Vec2 a{};
    umbra::math::Vec2 b{};
};

struct ScenePillarDesc {
    float x = 0.0f;
    float z_layer = -0.35f;
};

struct SceneEnemyDesc {
    std::string archetype = "shadow_stalker";
    umbra::math::Vec2 pos{};
    float patrol_radius = 2.0f;
};

struct SceneDescriptor {
    std::string name{"untitled"};
    umbra::math::Vec2 player_spawn{};
    umbra::physics::SoTNTuning tuning{};
    std::vector<ScenePlatformDesc> platforms{};
    std::vector<SceneLightDesc> lights{};
    std::vector<SceneSlopeDesc> slopes{};
    std::vector<ScenePillarDesc> pillars{};
    std::vector<SceneEnemyDesc> enemies{};
};

/// Serializa a cena em formato textual determinístico (.uscene), amigável para diffs no Git.
[[nodiscard]] std::string serialize_scene_text(const SceneDescriptor& scene);

/// Exporta a cena em formato JSON RFC 8259 limpo e determinístico para ferramentas web e debug.
[[nodiscard]] std::string serialize_scene_json(const SceneDescriptor& scene);

/// Desserializa o conteúdo textual (.uscene) validando seções, chaves e valores numéricos.
[[nodiscard]] std::expected<SceneDescriptor, std::string> deserialize_scene_text(std::string_view text);

/// Salva a cena no disco em formato textual determinístico (.uscene).
[[nodiscard]] std::expected<void, std::string> save_scene_file(const std::string& path,
                                                               const SceneDescriptor& scene);

/// Carrega e desserializa um arquivo de cena (.uscene) do disco.
[[nodiscard]] std::expected<SceneDescriptor, std::string> load_scene_file(const std::string& path);

/// Monitora alterações de timestamp (last_write_time) em um arquivo .uscene e recarrega
/// apenas os parâmetros de física SoTNTuning ao vivo, preservando o estado atual da fase.
class TuningHotReloader {
public:
    TuningHotReloader() = default;
    explicit TuningHotReloader(std::filesystem::path scene_path);

    /// Define ou altera o arquivo .uscene monitorado e sincroniza o timestamp baseline.
    void watch(std::filesystem::path scene_path);

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }
    [[nodiscard]] std::uint64_t reload_count() const noexcept { return reload_count_; }
    [[nodiscard]] const std::string& last_error() const noexcept { return last_error_; }

    /// Verifica se o arquivo mudou desde a última leitura.
    /// Retorna true se out_tuning foi atualizado, false se inalterado, ou erro mantendo out_tuning intacto.
    [[nodiscard]] std::expected<bool, std::string> poll(umbra::physics::SoTNTuning& out_tuning);

    /// Força recarga imediata do SoTNTuning a partir do arquivo monitorado.
    [[nodiscard]] std::expected<void, std::string> force_reload(umbra::physics::SoTNTuning& out_tuning);

private:
    std::filesystem::path path_{};
    std::optional<std::filesystem::file_time_type> last_write_time_{};
    std::uint64_t reload_count_ = 0;
    std::string last_error_{};
};

} // namespace umbra::scene
