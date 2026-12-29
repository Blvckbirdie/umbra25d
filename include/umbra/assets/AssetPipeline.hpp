#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::assets {

enum class AssetKind : uint8_t {
    ShaderGlsl = 0,
    ShaderSpv = 1,
    TexturePng = 2,
    SceneUscene = 3,
    JsonData = 4,
    Script = 5
};

struct WatchedAssetEvent {
    std::string path{};
    AssetKind kind = AssetKind::JsonData;
    uint64_t content_hash = 0u;
};

/// Gerenciador de hot-reload baseado em timestamp + hash de conteúdo (FNV-1a 64-bit)
/// com debounce para evitar leituras parciais e suporte a recompilação GLSL->SPIR-V.
class HotReloadManager {
public:
    using ReloadCallback = std::function<void(const WatchedAssetEvent&)>;

    HotReloadManager() noexcept;
    ~HotReloadManager();
    HotReloadManager(const HotReloadManager&) = delete;
    HotReloadManager& operator=(const HotReloadManager&) = delete;
    HotReloadManager(HotReloadManager&& other) noexcept;
    HotReloadManager& operator=(HotReloadManager&& other) noexcept;

    void watch(const std::string& path, AssetKind kind, ReloadCallback cb);
    void unwatch(const std::string& path);
    void clear();

    /// Verifica alterações (via inotify nativo no Linux quando ativo, ou polling fallback)
    /// e dispara callbacks somente quando o hash do conteúdo muda.
    uint32_t poll();

    [[nodiscard]] bool uses_native_watcher() const noexcept { return inotify_fd_ >= 0; }
    [[nodiscard]] std::size_t watch_count() const noexcept { return entries_.size(); }
    [[nodiscard]] uint64_t total_reloads() const noexcept { return total_reloads_; }

    /// Hash FNV-1a 64-bit determinístico.
    [[nodiscard]] static uint64_t fnv1a_64(std::span<const uint8_t> bytes) noexcept;
    [[nodiscard]] static std::expected<uint64_t, std::string> hash_file(const std::string& path);

    /// Recompila um shader GLSL para SPIR-V usando glslangValidator/glslc (troca atômica; rollback se falhar).
    [[nodiscard]] static std::expected<void, std::string> recompile_glsl_to_spv(
        const std::string& glsl_path,
        const std::string& out_spv_path);

private:
    struct Entry {
        std::string path{};
        std::string dir_key{};
        std::string filename{};
        AssetKind kind = AssetKind::JsonData;
        ReloadCallback cb{};
        uint64_t last_hash = 0u;
        std::filesystem::file_time_type last_mtime{};
        bool initialized = false;
        bool dirty = false;
    };

    struct DirWatch {
        std::string dir_path{};
        int wd = -1;
        uint32_t ref_count = 0u;
    };

    void ensure_dir_watch(const std::string& dir_path);
    void release_dir_watch(const std::string& dir_path);
    void drain_inotify_events();
    void close_inotify() noexcept;

    std::vector<Entry> entries_{};
    std::vector<DirWatch> dir_watches_{};
    int inotify_fd_ = -1;
    uint64_t total_reloads_ = 0u;
};

// ============================================================================
// Baker Incremental de Atlas RGBA8 + Normal Map + Cache Manifest
// ============================================================================

struct SpriteInputImage {
    std::string id{};
    uint32_t width = 0u;
    uint32_t height = 0u;
    std::vector<uint8_t> rgba8{};
};

struct PackedSpriteEntry {
    std::string id{};
    uint32_t x = 0u;
    uint32_t y = 0u;
    uint32_t w = 0u;
    uint32_t h = 0u;
};

struct BakedAtlasResult {
    uint32_t width = 0u;
    uint32_t height = 0u;
    uint64_t input_fingerprint = 0u;
    bool cache_hit = false;
    std::vector<uint8_t> albedo_rgba8{};
    std::vector<uint8_t> normal_rgba8{};
    std::vector<PackedSpriteEntry> entries{};
};

class IncrementalAtlasBaker {
public:
    static constexpr uint32_t kMaxAtlasDim = 2048u;
    static constexpr uint32_t kToolVersion = 1u;

    /// Gera um tangent-space normal map RGBA8 a partir da luminância e silhueta (Sobel 3x3).
    [[nodiscard]] static std::vector<uint8_t> generate_normal_map_sobel(
        std::span<const uint8_t> rgba8,
        uint32_t w,
        uint32_t h,
        float strength = 2.4f);

    /// Calcula fingerprint determinístico de todos os sprites + configuração.
    [[nodiscard]] static uint64_t compute_fingerprint(
        std::span<const SpriteInputImage> images,
        uint32_t padding_px,
        float normal_strength) noexcept;

    /// Empacota sprites (shelf packing) com padding e gera albedo + normal map.
    /// Usa cache_manifest_path para pular recompilação quando o fingerprint bate (`cache_hit=true`).
    [[nodiscard]] static std::expected<BakedAtlasResult, std::string> bake_with_cache(
        std::span<const SpriteInputImage> images,
        const std::string& cache_manifest_path,
        uint32_t padding_px = 2u,
        float normal_strength = 2.4f);
};

} // namespace umbra::assets
