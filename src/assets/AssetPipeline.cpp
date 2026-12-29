#include "umbra/assets/AssetPipeline.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>

#if defined(__linux__) && !defined(__EMSCRIPTEN__)
#include <sys/inotify.h>
#include <unistd.h>
#define UMBRA_USE_INOTIFY 1
#else
#define UMBRA_USE_INOTIFY 0
#endif

namespace umbra::assets {

namespace {

[[nodiscard]] std::string normalized_parent_dir(const std::string& path) {
    const std::filesystem::path p(path);
    const std::filesystem::path parent = p.parent_path();
    return parent.empty() ? std::string(".") : parent.lexically_normal().string();
}

#if UMBRA_USE_INOTIFY
inline void rm_watch_safe(int fd, int wd) noexcept {
#if defined(__ANDROID__)
    (void)::inotify_rm_watch(fd, static_cast<uint32_t>(wd));
#else
    (void)::inotify_rm_watch(fd, wd);
#endif
}
#endif

} // namespace

HotReloadManager::HotReloadManager() noexcept {
#if UMBRA_USE_INOTIFY
    inotify_fd_ = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
#endif
}

HotReloadManager::~HotReloadManager() {
    close_inotify();
}

HotReloadManager::HotReloadManager(HotReloadManager&& other) noexcept
    : entries_(std::move(other.entries_)),
      dir_watches_(std::move(other.dir_watches_)),
      inotify_fd_(other.inotify_fd_),
      total_reloads_(other.total_reloads_) {
    other.inotify_fd_ = -1;
    other.total_reloads_ = 0u;
}

HotReloadManager& HotReloadManager::operator=(HotReloadManager&& other) noexcept {
    if (this != &other) {
        close_inotify();
        entries_ = std::move(other.entries_);
        dir_watches_ = std::move(other.dir_watches_);
        inotify_fd_ = other.inotify_fd_;
        total_reloads_ = other.total_reloads_;
        other.inotify_fd_ = -1;
        other.total_reloads_ = 0u;
    }
    return *this;
}

void HotReloadManager::close_inotify() noexcept {
#if UMBRA_USE_INOTIFY
    if (inotify_fd_ >= 0) {
        for (auto& dw : dir_watches_) {
            if (dw.wd >= 0) {
                rm_watch_safe(inotify_fd_, dw.wd);
            }
        }
        (void)::close(inotify_fd_);
        inotify_fd_ = -1;
    }
#endif
    dir_watches_.clear();
}

void HotReloadManager::ensure_dir_watch(const std::string& dir_path) {
#if UMBRA_USE_INOTIFY
    if (inotify_fd_ < 0) return;
    for (auto& dw : dir_watches_) {
        if (dw.dir_path == dir_path) {
            ++dw.ref_count;
            return;
        }
    }
    constexpr uint32_t kMask = IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE | IN_MODIFY | IN_ATTRIB;
    const int wd = ::inotify_add_watch(inotify_fd_, dir_path.c_str(), kMask);
    if (wd >= 0) {
        dir_watches_.push_back(DirWatch{dir_path, wd, 1u});
    }
#else
    (void)dir_path;
#endif
}

void HotReloadManager::release_dir_watch(const std::string& dir_path) {
#if UMBRA_USE_INOTIFY
    if (inotify_fd_ < 0) return;
    for (auto it = dir_watches_.begin(); it != dir_watches_.end(); ++it) {
        if (it->dir_path == dir_path) {
            if (it->ref_count > 1u) {
                --it->ref_count;
            } else {
                if (it->wd >= 0) {
                    rm_watch_safe(inotify_fd_, it->wd);
                }
                dir_watches_.erase(it);
            }
            return;
        }
    }
#else
    (void)dir_path;
#endif
}

void HotReloadManager::drain_inotify_events() {
#if UMBRA_USE_INOTIFY
    if (inotify_fd_ < 0) return;
    alignas(struct inotify_event) char buf[4096];
    for (;;) {
        const ssize_t n = ::read(inotify_fd_, buf, sizeof(buf));
        if (n <= 0) {
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
                break;
            }
            break;
        }
        std::size_t off = 0u;
        const std::size_t total = static_cast<std::size_t>(n);
        while (off + sizeof(struct inotify_event) <= total) {
            struct inotify_event ev{};
            std::memcpy(&ev, buf + off, sizeof(ev));
            const std::size_t step = sizeof(struct inotify_event) + static_cast<std::size_t>(ev.len);
            if (off + step > total) break;
            if ((ev.mask & IN_Q_OVERFLOW) != 0u) {
                for (auto& e : entries_) e.dirty = true;
            } else if (ev.len > 0u) {
                const char* name_ptr = buf + off + sizeof(struct inotify_event);
                const std::string_view ev_name{name_ptr};
                for (const auto& dw : dir_watches_) {
                    if (dw.wd == ev.wd) {
                        for (auto& e : entries_) {
                            if (e.dir_key == dw.dir_path && e.filename == ev_name) {
                                e.dirty = true;
                            }
                        }
                        break;
                    }
                }
            }
            off += step;
        }
    }
#endif
}

uint64_t HotReloadManager::fnv1a_64(std::span<const uint8_t> bytes) noexcept {
    uint64_t h = 14695981039346656037ULL;
    for (uint8_t b : bytes) {
        h ^= static_cast<uint64_t>(b);
        h *= 1099511628211ULL;
    }
    return h;
}

std::expected<uint64_t, std::string> HotReloadManager::hash_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::unexpected("cannot open file: " + path);
    }
    std::vector<uint8_t> data(
        (std::istreambuf_iterator<char>(in)),
        std::istreambuf_iterator<char>());
    return fnv1a_64(data);
}

void HotReloadManager::watch(const std::string& path, AssetKind kind, ReloadCallback cb) {
    for (auto& e : entries_) {
        if (e.path == path) {
            e.kind = kind;
            e.cb = std::move(cb);
            return;
        }
    }
    Entry e{};
    e.path = path;
    e.dir_key = normalized_parent_dir(path);
    e.filename = std::filesystem::path(path).filename().string();
    e.kind = kind;
    e.cb = std::move(cb);
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) {
        e.last_mtime = std::filesystem::last_write_time(path, ec);
        if (auto h = hash_file(path); h.has_value()) {
            e.last_hash = *h;
            e.initialized = true;
        }
    }
    ensure_dir_watch(e.dir_key);
    entries_.push_back(std::move(e));
}

void HotReloadManager::unwatch(const std::string& path) {
    for (auto it = entries_.begin(); it != entries_.end(); ++it) {
        if (it->path == path) {
            const std::string dir_key = it->dir_key;
            entries_.erase(it);
            release_dir_watch(dir_key);
            return;
        }
    }
}

void HotReloadManager::clear() {
#if UMBRA_USE_INOTIFY
    if (inotify_fd_ >= 0) {
        for (auto& dw : dir_watches_) {
            if (dw.wd >= 0) {
                rm_watch_safe(inotify_fd_, dw.wd);
            }
        }
    }
#endif
    dir_watches_.clear();
    entries_.clear();
}

uint32_t HotReloadManager::poll() {
    drain_inotify_events();
    uint32_t reloaded = 0u;
    for (auto& e : entries_) {
        const bool was_dirty = e.dirty;
        e.dirty = false;
        // When inotify is active and watching this entry's directory, skip untouched initialized files.
        bool has_dir_wd = false;
        if (inotify_fd_ >= 0) {
            for (const auto& dw : dir_watches_) {
                if (dw.dir_path == e.dir_key) {
                    has_dir_wd = true;
                    break;
                }
            }
        }
        if (has_dir_wd && e.initialized && !was_dirty) {
            continue;
        }

        std::error_code ec;
        if (!std::filesystem::exists(e.path, ec)) continue;
        const auto mtime = std::filesystem::last_write_time(e.path, ec);
        if (ec) continue;
        if (!was_dirty && e.initialized && mtime == e.last_mtime) continue;

        auto h = hash_file(e.path);
        if (!h.has_value()) continue;
        e.last_mtime = mtime;
        if (!e.initialized) {
            e.last_hash = *h;
            e.initialized = true;
            continue;
        }
        if (*h != e.last_hash) {
            e.last_hash = *h;
            ++reloaded;
            ++total_reloads_;
            if (e.cb) {
                e.cb({e.path, e.kind, *h});
            }
        }
    }
    return reloaded;
}

std::expected<void, std::string> HotReloadManager::recompile_glsl_to_spv(
    const std::string& glsl_path,
    const std::string& out_spv_path) {
    std::error_code ec;
    if (!std::filesystem::exists(glsl_path, ec)) {
        return std::unexpected("shader source not found: " + glsl_path);
    }
    const std::string tmp_spv = out_spv_path + ".tmp";
    std::string cmd = "glslangValidator -V --target-env vulkan1.3 -o \"" + tmp_spv + "\" \"" + glsl_path + "\" >/dev/null 2>&1";
    int rc = std::system(cmd.c_str());
    if (rc != 0) {
        std::filesystem::remove(tmp_spv, ec);
        return std::unexpected("glslangValidator failed for " + glsl_path);
    }
    if (!std::filesystem::exists(tmp_spv, ec)) {
        return std::unexpected("temporary SPIR-V was not produced");
    }
    std::filesystem::rename(tmp_spv, out_spv_path, ec);
    if (ec) {
        std::filesystem::remove(tmp_spv, ec);
        return std::unexpected("failed to atomically replace SPIR-V: " + ec.message());
    }
    return {};
}

// ============================================================================
// IncrementalAtlasBaker
// ============================================================================

std::vector<uint8_t> IncrementalAtlasBaker::generate_normal_map_sobel(
    std::span<const uint8_t> rgba8,
    uint32_t w,
    uint32_t h,
    float strength) {
    std::vector<uint8_t> out(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u, 0u);
    if (w == 0u || h == 0u || rgba8.size() < static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u) {
        return out;
    }

    auto height_at = [&](int32_t x, int32_t y) noexcept -> float {
        const uint32_t cx = static_cast<uint32_t>(std::clamp(x, 0, static_cast<int32_t>(w) - 1));
        const uint32_t cy = static_cast<uint32_t>(std::clamp(y, 0, static_cast<int32_t>(h) - 1));
        const std::size_t idx = (static_cast<std::size_t>(cy) * static_cast<std::size_t>(w) + static_cast<std::size_t>(cx)) * 4u;
        const float a = static_cast<float>(rgba8[idx + 3u]) / 255.0f;
        const float luma = (0.299f * static_cast<float>(rgba8[idx + 0u]) +
                            0.587f * static_cast<float>(rgba8[idx + 1u]) +
                            0.114f * static_cast<float>(rgba8[idx + 2u])) / 255.0f;
        return a * (0.35f + 0.65f * luma);
    };

    for (uint32_t y = 0u; y < h; ++y) {
        for (uint32_t x = 0u; x < w; ++x) {
            const int32_t ix = static_cast<int32_t>(x);
            const int32_t iy = static_cast<int32_t>(y);
            const float tl = height_at(ix - 1, iy - 1);
            const float t  = height_at(ix,     iy - 1);
            const float tr = height_at(ix + 1, iy - 1);
            const float l  = height_at(ix - 1, iy);
            const float r  = height_at(ix + 1, iy);
            const float bl = height_at(ix - 1, iy + 1);
            const float b  = height_at(ix,     iy + 1);
            const float br = height_at(ix + 1, iy + 1);

            const float dx = ((tr + 2.0f * r + br) - (tl + 2.0f * l + bl)) * strength;
            const float dy = ((bl + 2.0f * b + br) - (tl + 2.0f * t + tr)) * strength;
            float nx = -dx;
            float ny = dy;
            float nz = 1.0f;
            const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
            nx /= len; ny /= len; nz /= len;

            const std::size_t idx = (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4u;
            out[idx + 0u] = static_cast<uint8_t>(std::clamp((nx * 0.5f + 0.5f) * 255.0f + 0.5f, 0.0f, 255.0f));
            out[idx + 1u] = static_cast<uint8_t>(std::clamp((ny * 0.5f + 0.5f) * 255.0f + 0.5f, 0.0f, 255.0f));
            out[idx + 2u] = static_cast<uint8_t>(std::clamp((nz * 0.5f + 0.5f) * 255.0f + 0.5f, 0.0f, 255.0f));
            out[idx + 3u] = rgba8[idx + 3u];
        }
    }
    return out;
}

uint64_t IncrementalAtlasBaker::compute_fingerprint(
    std::span<const SpriteInputImage> images,
    uint32_t padding_px,
    float normal_strength) noexcept {
    uint64_t h = 14695981039346656037ULL;
    auto mix_u64 = [&](uint64_t v) noexcept {
        for (int i = 0; i < 8; ++i) {
            h ^= (v >> (i * 8)) & 0xFFu;
            h *= 1099511628211ULL;
        }
    };
    mix_u64(kToolVersion);
    mix_u64(padding_px);
    mix_u64(static_cast<uint64_t>(std::lround(normal_strength * 1000.0f)));
    for (const auto& img : images) {
        mix_u64(img.width);
        mix_u64(img.height);
        for (char c : img.id) {
            h ^= static_cast<uint8_t>(c);
            h *= 1099511628211ULL;
        }
        mix_u64(HotReloadManager::fnv1a_64(img.rgba8));
    }
    return h;
}

std::expected<BakedAtlasResult, std::string> IncrementalAtlasBaker::bake_with_cache(
    std::span<const SpriteInputImage> images,
    const std::string& cache_manifest_path,
    uint32_t padding_px,
    float normal_strength) {
    if (images.empty()) {
        return std::unexpected(std::string{"no input sprites to bake"});
    }

    const uint64_t fp = compute_fingerprint(images, padding_px, normal_strength);
    const std::string fp_hex = [&] {
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(fp));
        return std::string{buf};
    }();

    // Check manifest cache
    if (!cache_manifest_path.empty()) {
        std::ifstream in(cache_manifest_path);
        if (in) {
            const std::string existing((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (existing.find("\"fingerprint\": \"" + fp_hex + "\"") != std::string::npos) {
                BakedAtlasResult hit{};
                hit.input_fingerprint = fp;
                hit.cache_hit = true;
                return hit;
            }
        }
    }

    // Shelf packing sorted by descending height
    std::vector<std::size_t> order(images.size());
    for (std::size_t i = 0u; i < images.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return images[a].height > images[b].height;
    });

    uint32_t atlas_w = 0u;
    uint32_t total_area = 0u;
    for (const auto& img : images) {
        if (img.width == 0u || img.height == 0u ||
            img.rgba8.size() < static_cast<std::size_t>(img.width) * static_cast<std::size_t>(img.height) * 4u) {
            return std::unexpected("invalid sprite image: " + img.id);
        }
        atlas_w = std::max(atlas_w, img.width + padding_px * 2u);
        total_area += (img.width + padding_px * 2u) * (img.height + padding_px * 2u);
    }
    uint32_t target_w = std::max(atlas_w, static_cast<uint32_t>(std::ceil(std::sqrt(static_cast<double>(total_area)))));
    uint32_t pow2_w = 64u;
    while (pow2_w < target_w && pow2_w < kMaxAtlasDim) pow2_w *= 2u;
    atlas_w = std::min(pow2_w, kMaxAtlasDim);

    uint32_t pen_x = padding_px;
    uint32_t pen_y = padding_px;
    uint32_t shelf_h = 0u;
    std::vector<PackedSpriteEntry> entries;
    entries.reserve(images.size());
    for (std::size_t idx : order) {
        const auto& img = images[idx];
        if (pen_x + img.width + padding_px > atlas_w) {
            pen_x = padding_px;
            pen_y += shelf_h + padding_px;
            shelf_h = 0u;
        }
        if (pen_y + img.height + padding_px > kMaxAtlasDim) {
            return std::unexpected(std::string{"atlas exceeds 2048x2048 limit"});
        }
        entries.push_back({img.id, pen_x, pen_y, img.width, img.height});
        pen_x += img.width + padding_px;
        shelf_h = std::max(shelf_h, img.height);
    }

    uint32_t atlas_h = 64u;
    const uint32_t min_h = pen_y + shelf_h + padding_px;
    while (atlas_h < min_h && atlas_h < kMaxAtlasDim) atlas_h *= 2u;
    atlas_h = std::min(atlas_h, kMaxAtlasDim);

    BakedAtlasResult out{};
    out.width = atlas_w;
    out.height = atlas_h;
    out.input_fingerprint = fp;
    out.cache_hit = false;
    out.albedo_rgba8.assign(static_cast<std::size_t>(atlas_w) * static_cast<std::size_t>(atlas_h) * 4u, 0u);
    out.entries = entries;

    for (std::size_t i = 0u; i < order.size(); ++i) {
        const auto& img = images[order[i]];
        const auto& e = entries[i];
        for (uint32_t y = 0u; y < img.height; ++y) {
            const std::size_t src_off = static_cast<std::size_t>(y) * static_cast<std::size_t>(img.width) * 4u;
            const std::size_t dst_off =
                (static_cast<std::size_t>(e.y + y) * static_cast<std::size_t>(atlas_w) + static_cast<std::size_t>(e.x)) * 4u;
            std::copy_n(img.rgba8.data() + src_off, static_cast<std::size_t>(img.width) * 4u, out.albedo_rgba8.data() + dst_off);
        }
    }

    out.normal_rgba8 = generate_normal_map_sobel(out.albedo_rgba8, atlas_w, atlas_h, normal_strength);

    if (!cache_manifest_path.empty()) {
        std::filesystem::path mp{cache_manifest_path};
        if (mp.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(mp.parent_path(), ec);
        }
        std::ofstream mf(cache_manifest_path);
        if (mf) {
            mf << "{\n  \"tool_version\": " << kToolVersion
               << ",\n  \"fingerprint\": \"" << fp_hex
               << "\",\n  \"width\": " << atlas_w
               << ",\n  \"height\": " << atlas_h
               << ",\n  \"sprites\": [\n";
            for (std::size_t i = 0u; i < entries.size(); ++i) {
                const auto& e = entries[i];
                mf << "    {\"id\":\"" << e.id << "\",\"x\":" << e.x << ",\"y\":" << e.y
                   << ",\"w\":" << e.w << ",\"h\":" << e.h << "}"
                   << (i + 1u < entries.size() ? "," : "") << "\n";
            }
            mf << "  ]\n}\n";
        }
    }
    return out;
}

} // namespace umbra::assets
