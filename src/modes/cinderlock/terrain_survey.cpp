#include "modes/cinderlock/terrain_survey.hpp"
#include "modes/cinderlock/landform.hpp"
#include "modes/cinderlock/passage_surface_clip.hpp"
#include <algorithm>
#include <cmath>
namespace curved::cinderlock {
namespace {
struct GridDescriptor {
    TerrainSurfaceAxis axis;
    unsigned columns, rows;
    double a0, b0, da, db, depth_origin, quantum;
    std::size_t samples, cells;
    bool positive, ground;
};
struct FloorTile { int x0, y0; std::size_t offset; };
#include "modes/cinderlock/terrain_grids.inc"
} // namespace
std::vector<TerrainSurfaceGrid> terrain_surface_grids() {
    if (surface_descriptors.size() > 16384 || surface_depths.size() > 2000000 ||
        surface_paint.size() != surface_depths.size() || floor_lookup.size() != floor_nx * floor_ny)
        throw std::runtime_error("Cinderlock landscape table budget/shape mismatch");
    for (const auto &tile : floor_tiles)
        if (tile.offset > floor_depths.size() || 33 * 33 > floor_depths.size() - tile.offset)
            throw std::runtime_error("Cinderlock floor tile outside prepared sample buffer");
    for (const auto index : floor_lookup)
        if (index < -1 || (index >= 0 && std::size_t(index) >= floor_tiles.size()))
            throw std::runtime_error("Cinderlock floor lookup outside prepared tile buffer");
    std::vector<TerrainSurfaceGrid> result;
    result.reserve(surface_descriptors.size());
    for (const auto &g : surface_descriptors) {
        if (g.columns < 2 || g.columns > 129 || g.rows < 2 || g.rows > 129)
            throw std::runtime_error("Cinderlock surface grid dimensions outside budget");
        const std::size_t count = std::size_t(g.columns) * g.rows;
        const std::size_t cells = std::size_t(g.columns - 1) * (g.rows - 1);
        if (g.samples > surface_depths.size() || count > surface_depths.size() - g.samples ||
            g.cells > surface_cells.size() || cells > surface_cells.size() - g.cells)
            throw std::runtime_error("Cinderlock surface grid outside prepared sample buffers");
        result.push_back({g.axis,g.columns,g.rows,g.a0,g.b0,g.da,g.db,g.depth_origin,g.quantum,
                          std::span(surface_depths).subspan(g.samples,count),
                          std::span(surface_cells).subspan(g.cells,(g.columns-1)*(g.rows-1)),
                          std::span(surface_paint).subspan(g.samples,count),surface_palette,
                          g.positive,g.ground,4.6,7.8});
    }
    // Source-derived render sheets are independent of the native excavation.
    // Remove only their triangles crossing the four supported passage air
    // bands; retain all collision data and the upper shelf and roof surfaces.
    const auto &prepared = landscape_cached("cinderlock/passage-air-render-grids", [&] {
        return passage_surface::clip_passage_air(std::move(result));
    });
    return prepared.grids;
}
std::optional<double> measured_floor(double east, double north) {
    const double x=source_origin[0]-north/source_scale,y=source_origin[1]-east/source_scale;
    const int tx=int(std::floor(x/32.)),ty=int(std::floor(y/32.));
    if(tx<floor_tx0 || ty<floor_ty0 || tx>=floor_tx0+floor_nx || ty>=floor_ty0+floor_ny)
        return {};
    const int id=floor_lookup[(tx-floor_tx0)*floor_ny+ty-floor_ty0];
    if(id<0)return {};
    const auto &tile=floor_tiles[id];
    const double u=x-tile.x0,v=y-tile.y0;
    const int i=std::clamp(int(std::floor(u)),0,31),j=std::clamp(int(std::floor(v)),0,31);
    const auto at=[&](int a,int b){return floor_depths[tile.offset+a*33+b];};
    const auto a=at(i,j),b=at(i+1,j),c=at(i,j+1),d=at(i+1,j+1);
    if(std::max({a,b,c,d})==65535)return {};
    const double z=250.+.005*std::lerp(std::lerp(double(a),double(b),u-i),std::lerp(double(c),double(d),u-i),v-j);
    return source_height(z);
}
} // namespace curved::cinderlock
