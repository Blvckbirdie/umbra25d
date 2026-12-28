#include "umbra/assets/AssetPipeline.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <vector>

namespace umbra::assets {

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
    entries_.push_back(std::move(e));
}

void HotReloadManager::unwatch(const std::string& path) {
    std::erase_if(entries_, [&](const Entry& e) { return e.path == path; });
}

void HotReloadManager::clear() {
    entries_.clear();
}

uint32_t HotReloadManager::poll() {
    uint32_t reloaded = 0u;
    for (auto& e : entries_) {
        std::error_code ec;
        if (!std::filesystem::exists(e.path, ec)) continue;
        const auto mtime = std::filesystem::last_write_time(e.path, ec);
        if (ec) continue;
        if (e.initialized && mtime == e.last_mtime) continue;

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
