#include "modes/valley/source_triangles.hpp"
#include "world/landscape_data.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace curved::valley {
namespace {
constexpr unsigned columns = 230, rows = 698;
constexpr std::size_t corners_count = std::size_t(columns) * rows;
constexpr std::size_t cells_count = std::size_t(columns - 1) * (rows - 1);
// Source X=-324.235, Y=-250, Z=0 corresponds to Fermi (0,0,0).
constexpr double east0 = -400., north0 = -1425.765, step = 25. / 6.;
const LandscapeTable<float, corners_count> corners{"valley/source-triangles/corners"};
const LandscapeTable<std::uint8_t, corners_count> corner_state{"valley/source-triangles/corner-state"};
const LandscapeTable<float, cells_count> centers{"valley/source-triangles/centers"};
const LandscapeTable<std::uint8_t, cells_count> cell_state{"valley/source-triangles/cell-state"};

std::size_t corner(unsigned x, unsigned y) { return std::size_t(y) * columns + x; }
std::size_t cell(unsigned x, unsigned y) { return std::size_t(y) * (columns - 1) + x; }

double interpolate(double tl, double tr, double bl, double br, double mid, double u, double v) {
    // u grows east; v grows south. These are the four source cell triangles.
    if (v <= u && v <= 1 - u) return tl * (1-u-v) + tr * (u-v) + mid * 2*v;
    if (u <= v && u <= 1-v) return tl * (1-v-u) + bl * (v-u) + mid * 2*u;
    if (u >= v && u >= 1-v) return tr * (u-v) + br * (u+v-1) + mid * 2*(1-u);
    return bl * (v-u) + br * (u+v-1) + mid * 2*(1-v);
}
} // namespace

SourceTriangles::SourceTriangles(std::shared_ptr<const LandscapeContent> content) : content_(std::move(content)) {
    if (!content_) throw std::invalid_argument("Source triangles require prepared landscape content");
    LandscapeEvaluation scope(content_);
    const auto &ch = corners.values();
    const auto &cs = corner_state.values();
    const auto &mh = centers.values();
    const auto &ms = cell_state.values();
    for (std::size_t i = 0; i < corners_count; ++i)
        if (!std::isfinite(ch[i]) || cs[i] > 2)
            throw std::runtime_error("Invalid source triangle corner");
    for (std::size_t i = 0; i < cells_count; ++i)
        if (!std::isfinite(mh[i]) || ms[i] > 2)
            throw std::runtime_error("Invalid source triangle cell");
    // The immutable content owns these decoded tables for this object's entire
    // lifetime. Terrain sampling must not resolve four tables on every query.
    corners_ = &ch;
    corner_state_ = &cs;
    centers_ = &mh;
    cell_state_ = &ms;
}

SourceTriangleSample SourceTriangles::sample(double east, double north) const {
    constexpr double tolerance = 1e-7;
    const double east_end = east0 + step * (columns - 1), north_end = north0 + step * (rows - 1);
    if (!std::isfinite(east) || !std::isfinite(north) || east < east0 - tolerance || north < north0 - tolerance ||
        east > east_end + tolerance || north > north_end + tolerance) return {};
    east = std::clamp(east, east0, east_end);
    north = std::clamp(north, north0, north_end);
    const double ex = (east-east0)/step, ny = (north-north0)/step;
    const unsigned x = std::min(static_cast<unsigned>(ex), columns-2);
    unsigned y = std::min(static_cast<unsigned>(ny), rows-2);
    // Source chunk rows increase southward. At an exact interior north
    // boundary, the retained lookup chooses the cell immediately south.
    const double boundary = std::round(ny);
    if (boundary > 0. && boundary < rows - 1 && std::abs(ny - boundary) < 1e-10)
        y = static_cast<unsigned>(boundary) - 1;
    const double u = ex-x, v = 1-(ny-y);
    const auto i = cell(x,y);
    const auto state = static_cast<SourceTriangleState>((*cell_state_)[i]);
    if (state == SourceTriangleState::Missing) return {};
    const auto tl = corner(x,y+1), tr = corner(x+1,y+1), bl = corner(x,y), br = corner(x+1,y);
    const auto &cs = *corner_state_;
    if (!cs[tl] || !cs[tr] || !cs[bl] || !cs[br]) return {state, std::nullopt};
    const auto &h = *corners_;
    return {state, interpolate(h[tl],h[tr],h[bl],h[br],(*centers_)[i],u,v)};
}
} // namespace curved::valley
