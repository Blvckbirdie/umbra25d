#include "umbra/navigation/RecastBridge.hpp"
#include "umbra/navigation/GridPathfinder2D.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

#if defined(UMBRA_HAS_RECAST) && UMBRA_HAS_RECAST
#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>
#include <DetourNavMeshQuery.h>
#include <Recast.h>
#endif

namespace umbra::navigation {

struct RecastArenaNav::Impl {
#if defined(UMBRA_HAS_RECAST) && UMBRA_HAS_RECAST
    dtNavMesh* nav_mesh = nullptr;
    dtNavMeshQuery* nav_query = nullptr;

    void clear() {
        if (nav_query) {
            dtFreeNavMeshQuery(nav_query);
            nav_query = nullptr;
        }
        if (nav_mesh) {
            dtFreeNavMesh(nav_mesh);
            nav_mesh = nullptr;
        }
    }
    ~Impl() { clear(); }
#else
    GridPathfinder2D grid{};
    float cell_size = 0.5f;
#endif
};

RecastArenaNav::RecastArenaNav() : impl_(new Impl()) {}

RecastArenaNav::~RecastArenaNav() {
    delete impl_;
    impl_ = nullptr;
}

RecastArenaNav::RecastArenaNav(RecastArenaNav&& other) noexcept
    : impl_(std::exchange(other.impl_, nullptr)),
      baked_(other.baked_),
      min_x_(other.min_x_),
      max_x_(other.max_x_),
      half_depth_z_(other.half_depth_z_) {
    other.baked_ = false;
}

RecastArenaNav& RecastArenaNav::operator=(RecastArenaNav&& other) noexcept {
    if (this != &other) {
        delete impl_;
        impl_ = std::exchange(other.impl_, nullptr);
        baked_ = other.baked_;
        min_x_ = other.min_x_;
        max_x_ = other.max_x_;
        half_depth_z_ = other.half_depth_z_;
        other.baked_ = false;
    }
    return *this;
}

bool RecastArenaNav::bake_arena(
    float min_x,
    float max_x,
    float half_depth_z,
    const std::vector<NavObstacle2D>& obstacles,
    float agent_radius) {
    min_x_ = min_x;
    max_x_ = std::max(min_x + 2.0f, max_x);
    half_depth_z_ = std::max(1.0f, half_depth_z);
    baked_ = false;
    if (!impl_) impl_ = new Impl();

#if defined(UMBRA_HAS_RECAST) && UMBRA_HAS_RECAST
    impl_->clear();

    // Build flat walkable floor mesh + solid obstacle boxes (CCW upward winding)
    std::vector<float> verts;
    std::vector<int> tris;
    auto push_box = [&](float x0, float y0, float z0, float x1, float y1, float z1) {
        const int base = static_cast<int>(verts.size() / 3);
        const float v[8][3] = {
            {x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1},
            {x0, y1, z0}, {x1, y1, z0}, {x1, y1, z1}, {x0, y1, z1},
        };
        for (int i = 0; i < 8; ++i) {
            verts.push_back(v[i][0]);
            verts.push_back(v[i][1]);
            verts.push_back(v[i][2]);
        }
        const int idx[] = {
            4, 7, 6, 4, 6, 5, // +Y top
            0, 1, 2, 0, 2, 3, // -Y bottom
            0, 4, 5, 0, 5, 1, // -Z
            2, 6, 7, 2, 7, 3, // +Z
            0, 3, 7, 0, 7, 4, // -X
            1, 5, 6, 1, 6, 2  // +X
        };
        for (int i : idx) tris.push_back(base + i);
    };

    // Walkable arena floor slab at y = 0
    const int f0 = static_cast<int>(verts.size() / 3);
    const float floor_v[] = {
        min_x_, 0.0f, -half_depth_z_,
        max_x_, 0.0f, -half_depth_z_,
        max_x_, 0.0f,  half_depth_z_,
        min_x_, 0.0f,  half_depth_z_,
    };
    verts.insert(verts.end(), floor_v, floor_v + 12);
    tris.push_back(f0 + 0);
    tris.push_back(f0 + 2);
    tris.push_back(f0 + 1);
    tris.push_back(f0 + 0);
    tris.push_back(f0 + 3);
    tris.push_back(f0 + 2);

    for (const auto& ob : obstacles) {
        if (ob.max_x > ob.min_x && ob.max_z > ob.min_z && ob.height > 0.1f) {
            push_box(ob.min_x, 0.0f, ob.min_z, ob.max_x, ob.height, ob.max_z);
        }
    }

    rcContext ctx;
    rcConfig cfg{};
    cfg.cs = 0.25f;
    cfg.ch = 0.20f;
    cfg.walkableSlopeAngle = 45.0f;
    cfg.walkableHeight = static_cast<int>(std::ceil(1.8f / cfg.ch));
    cfg.walkableClimb = static_cast<int>(std::floor(0.4f / cfg.ch));
    cfg.walkableRadius = static_cast<int>(std::ceil(std::max(0.15f, agent_radius) / cfg.cs));
    cfg.maxEdgeLen = static_cast<int>(12.0f / cfg.cs);
    cfg.maxSimplificationError = 1.3f;
    cfg.minRegionArea = 8;
    cfg.mergeRegionArea = 20;
    cfg.maxVertsPerPoly = 6;
    cfg.detailSampleDist = cfg.cs * 6.0f;
    cfg.detailSampleMaxError = cfg.ch;

    const float bmin[3] = {min_x_ - 0.5f, -0.5f, -half_depth_z_ - 0.5f};
    const float bmax[3] = {max_x_ + 0.5f, 4.0f, half_depth_z_ + 0.5f};
    rcVcopy(cfg.bmin, bmin);
    rcVcopy(cfg.bmax, bmax);
    rcCalcGridSize(cfg.bmin, cfg.bmax, cfg.cs, &cfg.width, &cfg.height);

    rcHeightfield* solid = rcAllocHeightfield();
    if (!solid || !rcCreateHeightfield(&ctx, *solid, cfg.width, cfg.height, cfg.bmin, cfg.bmax, cfg.cs, cfg.ch)) {
        rcFreeHeightField(solid);
        return false;
    }

    const int nverts = static_cast<int>(verts.size() / 3);
    const int ntris = static_cast<int>(tris.size() / 3);
    std::vector<unsigned char> areas(static_cast<std::size_t>(ntris), 0u);
    rcMarkWalkableTriangles(&ctx, cfg.walkableSlopeAngle, verts.data(), nverts, tris.data(), ntris, areas.data());
    if (!rcRasterizeTriangles(&ctx, verts.data(), nverts, tris.data(), areas.data(), ntris, *solid, cfg.walkableClimb)) {
        rcFreeHeightField(solid);
        return false;
    }

    rcFilterLowHangingWalkableObstacles(&ctx, cfg.walkableClimb, *solid);
    rcFilterLedgeSpans(&ctx, cfg.walkableHeight, cfg.walkableClimb, *solid);
    rcFilterWalkableLowHeightSpans(&ctx, cfg.walkableHeight, *solid);

    rcCompactHeightfield* chf = rcAllocCompactHeightfield();
    if (!chf || !rcBuildCompactHeightfield(&ctx, cfg.walkableHeight, cfg.walkableClimb, *solid, *chf)) {
        rcFreeCompactHeightfield(chf);
        rcFreeHeightField(solid);
        return false;
    }
    rcFreeHeightField(solid);

    if (!rcErodeWalkableArea(&ctx, cfg.walkableRadius, *chf) ||
        !rcBuildDistanceField(&ctx, *chf) ||
        !rcBuildRegions(&ctx, *chf, 0, cfg.minRegionArea, cfg.mergeRegionArea)) {
        rcFreeCompactHeightfield(chf);
        return false;
    }

    rcContourSet* cset = rcAllocContourSet();
    rcPolyMesh* pmesh = rcAllocPolyMesh();
    rcPolyMeshDetail* dmesh = rcAllocPolyMeshDetail();
    const bool ok_poly = cset && pmesh && dmesh &&
        rcBuildContours(&ctx, *chf, cfg.maxSimplificationError, cfg.maxEdgeLen, *cset) &&
        rcBuildPolyMesh(&ctx, *cset, cfg.maxVertsPerPoly, *pmesh) &&
        rcBuildPolyMeshDetail(&ctx, *pmesh, *chf, cfg.detailSampleDist, cfg.detailSampleMaxError, *dmesh);
    rcFreeCompactHeightfield(chf);
    rcFreeContourSet(cset);
    if (!ok_poly || pmesh->npolys == 0) {
        rcFreePolyMesh(pmesh);
        rcFreePolyMeshDetail(dmesh);
        return false;
    }

    for (int i = 0; i < pmesh->npolys; ++i) {
        pmesh->flags[i] = 1;
    }

    dtNavMeshCreateParams params{};
    params.verts = pmesh->verts;
    params.vertCount = pmesh->nverts;
    params.polys = pmesh->polys;
    params.polyAreas = pmesh->areas;
    params.polyFlags = pmesh->flags;
    params.polyCount = pmesh->npolys;
    params.nvp = pmesh->nvp;
    params.detailMeshes = dmesh->meshes;
    params.detailVerts = dmesh->verts;
    params.detailVertsCount = dmesh->nverts;
    params.detailTris = dmesh->tris;
    params.detailTriCount = dmesh->ntris;
    params.walkableHeight = 1.8f;
    params.walkableRadius = agent_radius;
    params.walkableClimb = 0.4f;
    rcVcopy(params.bmin, pmesh->bmin);
    rcVcopy(params.bmax, pmesh->bmax);
    params.cs = cfg.cs;
    params.ch = cfg.ch;
    params.buildBvTree = true;

    unsigned char* nav_data = nullptr;
    int nav_data_size = 0;
    const bool built = dtCreateNavMeshData(&params, &nav_data, &nav_data_size);
    rcFreePolyMesh(pmesh);
    rcFreePolyMeshDetail(dmesh);
    if (!built || !nav_data) return false;

    impl_->nav_mesh = dtAllocNavMesh();
    impl_->nav_query = dtAllocNavMeshQuery();
    if (!impl_->nav_mesh || !impl_->nav_query ||
        dtStatusFailed(impl_->nav_mesh->init(nav_data, nav_data_size, DT_TILE_FREE_DATA)) ||
        dtStatusFailed(impl_->nav_query->init(impl_->nav_mesh, 1024))) {
        impl_->clear();
        return false;
    }
    baked_ = true;
    return true;
#else
    (void)agent_radius;
    const int32_t gw = std::max(4, static_cast<int32_t>(std::ceil((max_x_ - min_x_) / impl_->cell_size)));
    const int32_t gh = std::max(4, static_cast<int32_t>(std::ceil((half_depth_z_ * 2.0f) / impl_->cell_size)));
    impl_->grid.reset(gw, gh, 1u);
    for (const auto& ob : obstacles) {
        const int32_t gx0 = std::clamp(static_cast<int32_t>(std::floor((ob.min_x - min_x_) / impl_->cell_size)), 0, gw - 1);
        const int32_t gx1 = std::clamp(static_cast<int32_t>(std::floor((ob.max_x - min_x_) / impl_->cell_size)), 0, gw - 1);
        const int32_t gz0 = std::clamp(static_cast<int32_t>(std::floor((ob.min_z + half_depth_z_) / impl_->cell_size)), 0, gh - 1);
        const int32_t gz1 = std::clamp(static_cast<int32_t>(std::floor((ob.max_z + half_depth_z_) / impl_->cell_size)), 0, gh - 1);
        for (int32_t gz = gz0; gz <= gz1; ++gz) {
            for (int32_t gx = gx0; gx <= gx1; ++gx) {
                impl_->grid.set_blocked(gx, gz, true);
            }
        }
    }
    baked_ = true;
    return true;
#endif
}

NavPathResult RecastArenaNav::find_path(math::Vec2 start_xz, math::Vec2 goal_xz) const {
    NavPathResult out{};
    if (!baked_ || !impl_) return out;

#if defined(UMBRA_HAS_RECAST) && UMBRA_HAS_RECAST
    if (!impl_->nav_query) return out;
    const float ext[3] = {1.5f, 2.0f, 1.5f};
    const float start_p[3] = {start_xz.x, 0.0f, start_xz.y};
    const float goal_p[3] = {goal_xz.x, 0.0f, goal_xz.y};
    dtQueryFilter filter;
    dtPolyRef start_ref = 0, goal_ref = 0;
    float s_near[3]{}, g_near[3]{};
    if (dtStatusFailed(impl_->nav_query->findNearestPoly(start_p, ext, &filter, &start_ref, s_near)) || !start_ref) return out;
    if (dtStatusFailed(impl_->nav_query->findNearestPoly(goal_p, ext, &filter, &goal_ref, g_near)) || !goal_ref) return out;

    static constexpr int kMaxPolys = 64;
    dtPolyRef polys[kMaxPolys]{};
    int npolys = 0;
    if (dtStatusFailed(impl_->nav_query->findPath(start_ref, goal_ref, s_near, g_near, &filter, polys, &npolys, kMaxPolys)) || npolys == 0) {
        return out;
    }

    float straight[kMaxPolys * 3]{};
    unsigned char flags[kMaxPolys]{};
    dtPolyRef s_polys[kMaxPolys]{};
    int nstraight = 0;
    if (dtStatusFailed(impl_->nav_query->findStraightPath(s_near, g_near, polys, npolys, straight, flags, s_polys, &nstraight, kMaxPolys)) || nstraight == 0) {
        return out;
    }
    out.found = true;
    out.waypoints_xz.reserve(static_cast<std::size_t>(nstraight));
    for (int i = 0; i < nstraight; ++i) {
        out.waypoints_xz.push_back({straight[i * 3], straight[i * 3 + 2]});
    }
    return out;
#else
    const int32_t sx = std::clamp(static_cast<int32_t>(std::floor((start_xz.x - min_x_) / impl_->cell_size)), 0, impl_->grid.width() - 1);
    const int32_t sz = std::clamp(static_cast<int32_t>(std::floor((start_xz.y + half_depth_z_) / impl_->cell_size)), 0, impl_->grid.height() - 1);
    const int32_t gx = std::clamp(static_cast<int32_t>(std::floor((goal_xz.x - min_x_) / impl_->cell_size)), 0, impl_->grid.width() - 1);
    const int32_t gz = std::clamp(static_cast<int32_t>(std::floor((goal_xz.y + half_depth_z_) / impl_->cell_size)), 0, impl_->grid.height() - 1);
    const auto res = impl_->grid.find_path({sx, sz}, {gx, gz});
    if (!res.found) return out;
    out.found = true;
    out.waypoints_xz.reserve(res.path.size());
    for (const auto& c : res.path) {
        out.waypoints_xz.push_back({
            min_x_ + (static_cast<float>(c.x) + 0.5f) * impl_->cell_size,
            -half_depth_z_ + (static_cast<float>(c.y) + 0.5f) * impl_->cell_size
        });
    }
    return out;
#endif
}

bool RecastArenaNav::using_recast() const noexcept {
#if defined(UMBRA_HAS_RECAST) && UMBRA_HAS_RECAST
    return baked_ && impl_ && impl_->nav_mesh != nullptr;
#else
    return false;
#endif
}

std::string_view RecastArenaNav::backend_name() const noexcept {
#if defined(UMBRA_HAS_RECAST) && UMBRA_HAS_RECAST
    return "Recast/Detour 1.6";
#else
    return "GridPathfinder2D (UMBRA_ENABLE_RECAST=OFF)";
#endif
}

} // namespace umbra::navigation
