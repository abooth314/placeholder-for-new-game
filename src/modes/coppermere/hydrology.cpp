#include "modes/coppermere/hydrology.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace curved::coppermere {
namespace {
constexpr double radius = 256., yard = .9144, source_step = 25. / 6., source_origin = 512. * source_step * 8.;
constexpr double fit_s = .96136474609375, fit_b = -.048154296875, fit_a = 1.00374755859375,
                 fit_c = .09676513671875, fit_d = .10731201171875;
struct SurveyCell {
    std::uint16_t col, row;
    std::uint8_t body, near_body, corner_mask;
    std::array<std::int32_t, 5> bed_mm;
};
#include "water_survey.inc"
static_assert(water_columns * water_rows < 80000);
struct BankCell {
    std::uint16_t col, row;
    std::uint8_t near_body;
    std::array<std::int32_t, 5> bed_mm;
    std::array<std::uint8_t, 5> weights;
};
#include "bank_survey.inc"
static_assert(bank_columns * bank_rows < 80000);

const auto &cell_index() {
    const auto &index = landscape_cached("coppermere/hydrology.cpp/index/1000", [] {
        std::array<std::uint16_t, water_columns * water_rows> result{};
        for (std::size_t i = 0; i < std::size(survey_cells); ++i) {
            const auto &cell = survey_cells[i];
            if(cell.col<water_first_col||cell.col>=water_first_col+water_columns||
               cell.row<water_first_row||cell.row>=water_first_row+water_rows||cell.corner_mask>15)
                throw std::runtime_error("Water survey index outside prepared lattice");
            result[(cell.row - water_first_row) * water_columns + cell.col - water_first_col] = i + 1;
        }
        return result;
    });
    return index;
}

const auto &bank_index() {
    const auto &index = landscape_cached("coppermere/hydrology.cpp/index/1416", [] {
        std::array<std::uint16_t, bank_columns * bank_rows> result{};
        for (std::size_t i = 0; i < std::size(bank_cells); ++i) {
            const auto &cell = bank_cells[i];
            if(cell.col<bank_first_col||cell.col>=bank_first_col+bank_columns||
               cell.row<bank_first_row||cell.row>=bank_first_row+bank_rows)
                throw std::runtime_error("Bank survey index outside prepared lattice");
            result[(cell.row - bank_first_row) * bank_columns + cell.col - bank_first_col] = i + 1;
        }
        return result;
    });
    return index;
}

std::array<double, 2> warp(double e, double n) {
    const double q = radius * radius, k = fit_s + fit_b * (e * e + n * n) / q;
    return {e * k * fit_a + e * n * n * fit_c / q, n * k / fit_a + n * e * e * fit_d / q};
}

std::array<double, 2> inverse_grid(double east, double north) {
    const double x = std::sinh(east / radius), z = std::cosh(east / radius) * std::sinh(north / radius);
    const double r = std::hypot(x, z), factor = r > 1e-12 ? radius * std::asinh(r) / r : radius;
    const double wanted_e = x * factor, wanted_n = z * factor;
    double e = wanted_e, n = wanted_n;
    for (int iteration = 0; iteration < 7; ++iteration) {
        const auto p = warp(e, n);
        const double de = p[0] - wanted_e, dn = p[1] - wanted_n;
        if (std::abs(de) + std::abs(dn) < 1e-9)
            break;
        const double q = radius * radius, k = fit_s + fit_b * (e * e + n * n) / q;
        const double a = fit_a * (k + 2 * fit_b * e * e / q) + fit_c * n * n / q;
        const double b = 2 * e * n * (fit_a * fit_b + fit_c) / q;
        const double c = 2 * e * n * (fit_b / fit_a + fit_d) / q;
        const double d = (k + 2 * fit_b * n * n / q) / fit_a + fit_d * e * e / q;
        const double determinant = a * d - b * c;
        e -= (d * de - b * dn) / determinant;
        n -= (a * dn - c * de) / determinant;
    }
    return {(source_origin - 1000. + e / yard) / source_step,
            (source_origin - 1000. - n / yard) / source_step};
}

std::array<double, 2> source_grid(double east, double north) {
    // The water body, dry bank, lake bed and deck queries for one height
    // sample use the same inverse survey transform. Only this pure transform
    // depends exclusively on constants. Live samples still read their tables.
    struct Cell {
        std::uint64_t e{}, n{};
        std::array<double, 2> point{};
        bool valid{};
    };
    thread_local Cell last;
    const auto e=std::bit_cast<std::uint64_t>(east), n=std::bit_cast<std::uint64_t>(north);
    if (!last.valid || last.e!=e || last.n!=n)
        last = {e, n, inverse_grid(east,north), true};
    return last.point;
}

template<class T> double fan(const std::array<T, 5> &h, double u, double v) {
    if (v <= u && v <= 1. - u)
        return (1. - u - v) * h[0] + (u - v) * h[1] + 2 * v * h[4];
    if (u >= v && u >= 1. - v)
        return (u - v) * h[1] + (u + v - 1.) * h[2] + 2 * (1. - u) * h[4];
    if (v >= u && v >= 1. - u)
        return (u + v - 1.) * h[2] + (v - u) * h[3] + 2 * (1. - v) * h[4];
    return (v - u) * h[3] + (1. - u - v) * h[0] + 2 * u * h[4];
}

double source_seam_fraction(const std::array<double, 2> &grid) {
    const double u = grid[0] - std::floor(grid[0]), v = grid[1] - std::floor(grid[1]);
    constexpr double diagonal = .7071067811865475244;
    return std::min({u, v, 1. - u, 1. - v, std::abs(u - v) * diagonal,
                     std::abs(u + v - 1.) * diagonal});
}

std::optional<WaterSample> survey_bank(double east, double north) {
    if (!std::isfinite(east) || !std::isfinite(north) || east < bank_bounds[0] || east > bank_bounds[1] ||
        north < bank_bounds[2] || north > bank_bounds[3])
        return {};
    const auto grid = source_grid(east, north);
    const int col = static_cast<int>(std::floor(grid[0])), row = static_cast<int>(std::floor(grid[1]));
    if (col < bank_first_col || row < bank_first_row ||
        col >= bank_first_col + bank_columns || row >= bank_first_row + bank_rows)
        return {};
    const auto index = bank_index()[(row - bank_first_row) * bank_columns + col - bank_first_col];
    if (!index)
        return {};
    const auto &cell = bank_cells[index - 1];
    const double u = grid[0] - col, v = grid[1] - row;
    return WaterSample{0, survey_bodies[cell.near_body - 1].level, .001 * fan(cell.bed_mm, u, v),
                       fan(cell.weights, u, v) / 255.};
}

} // namespace

std::array<double, 2> source_to_survey(double north, double west) {
    const auto p = warp((1000. - west) * yard, (north - 1000.) * yard);
    const double r = std::hypot(p[0], p[1]);
    if (r < 1e-12)
        return {0, 0};
    return {radius * std::asinh(p[0] * std::sinh(r / radius) / r),
            radius * std::atanh(p[1] * std::tanh(r / radius) / r)};
}

std::optional<WaterSample> survey_water(double east, double north) {
    if (!std::isfinite(east) || !std::isfinite(north) || east < -462. || east > 428. || north < -176. || north > 184.)
        return {};
    const auto grid = source_grid(east, north);
    const int col = static_cast<int>(std::floor(grid[0])), row = static_cast<int>(std::floor(grid[1]));
    if (col < water_first_col || row < water_first_row ||
        col >= water_first_col + water_columns || row >= water_first_row + water_rows)
        return {};
    const auto index = cell_index()[(row - water_first_row) * water_columns + col - water_first_col];
    if (!index)
        return {};
    const auto &cell = survey_cells[index - 1];
    const double u = grid[0] - col, v = grid[1] - row;
    std::array<double, 5> weights{};
    for (unsigned i = 0; i < 4; ++i)
        weights[i] = (cell.corner_mask >> i) & 1;
    weights[4] = std::popcount(unsigned(cell.corner_mask)) * .25;
    const double level = survey_bodies[cell.near_body - 1].level;
    return WaterSample{cell.body, level, .001 * fan(cell.bed_mm, u, v), fan(weights, u, v)};
}

double water_bed(double east, double north, double existing_height) {
    const auto sample = survey_water(east, north);
    if (!sample)
        return existing_height;
    // A shared shore vertex has one blend weight even where two neighbouring
    // pools have different levels. Full source fans retain their measured bed;
    // only the outer dry ring blends back into the surrounding native grade.
    return std::lerp(existing_height, sample->bed, sample->blend);
}

double dry_bank_grade(double east, double north, double existing_height) {
    const auto sample = survey_bank(east, north);
    return sample ? std::lerp(existing_height, sample->bed, sample->blend) : existing_height;
}

double water_source_fan_seam_fraction(double native_east, double north) {
    if (!std::isfinite(native_east) || !std::isfinite(north) || native_east < -428. || native_east > 462. ||
        north < -176. || north > 184.)
        return 1.;
    return source_seam_fraction(source_grid(-native_east, north));
}

double water_detail_with_profile(double native_east, double north, double steep_span, double bank_span,
                                  double seam_span, double seam_fraction) {
    const auto sample = survey_water(-native_east, north);
    if (!sample || sample->blend <= 0.) {
        const auto bank = survey_bank(-native_east, north);
        return bank && bank->blend > 0. ? bank_span : 0.;
    }
    const double above = std::abs(sample->bed - sample->level);
    if (above < .75) {
        const auto grid = source_grid(-native_east, north);
        const int col = static_cast<int>(std::floor(grid[0])), row = static_cast<int>(std::floor(grid[1]));
        if (col >= water_first_col && row >= water_first_row &&
            col < water_first_col + water_columns && row < water_first_row + water_rows) {
            const auto index = cell_index()[(row - water_first_row) * water_columns + col - water_first_col];
            if (index) {
                const auto &bed = survey_cells[index - 1].bed_mm;
                const auto [low, high] = std::minmax_element(bed.begin(), bed.end());
                if (*high - *low > 3000)
                    return seam_fraction > 0. && source_seam_fraction(grid) < seam_fraction
                               ? seam_span : steep_span;
            }
        }
    }
    return above < 2. ? .35 : 1.2;
}

double water_detail(double native_east, double north) {
    return water_detail_with_profile(native_east, north, .20, 1.2, .12, .04);
}

double water_region(double native_east, double north) {
    const auto sample = survey_water(-native_east, north);
    return sample ? sample->body : 0.;
}

double water_elevation(double native_east, double north) {
    const auto sample = survey_water(-native_east, north);
    return sample ? sample->level : main_water_level;
}

std::span<const WaterBody> water_bodies() { return survey_bodies; }

std::vector<LiquidTriangle> water_surfaces(const h3::Space &space) {
    struct Point { double col, row, depth; };
    std::vector<LiquidTriangle> result;
    result.reserve(20000);
    for (const auto &cell : survey_cells) {
        if (!cell.body)
            continue;
        const auto level = survey_bodies[cell.body - 1].level;
        const double c = cell.col, r = cell.row;
        const std::array points{Point{c, r, level - cell.bed_mm[0] * .001},
                                Point{c + 1, r, level - cell.bed_mm[1] * .001},
                                Point{c + 1, r + 1, level - cell.bed_mm[2] * .001},
                                Point{c, r + 1, level - cell.bed_mm[3] * .001},
                                Point{c + .5, r + .5, level - cell.bed_mm[4] * .001}};
        for (unsigned side = 0; side < 4; ++side) {
            const std::array triangle{points[side], points[(side + 1) % 4], points[4]};
            std::vector<Point> clipped;
            for (unsigned i = 0; i < 3; ++i) {
                const auto a = triangle[i], b = triangle[(i + 1) % 3];
                if (a.depth > 0.)
                    clipped.push_back(a);
                if ((a.depth > 0.) != (b.depth > 0.)) {
                    const double t = a.depth / (a.depth - b.depth);
                    clipped.push_back({std::lerp(a.col, b.col, t), std::lerp(a.row, b.row, t), 0.});
                }
            }
            const auto native = [&](const Point &p) {
                const auto q = source_to_survey(source_origin - p.row * source_step, source_origin - p.col * source_step);
                return space.from_fermi(-q[0], q[1]);
            };
            for (std::size_t i = 1; i + 1 < clipped.size(); ++i) {
                const std::array face{clipped[0], clipped[i + 1], clipped[i]};
                int contour = -1;
                for (int edge = 0; edge < 3; ++edge)
                    if (face[edge].depth == 0. && face[(edge + 1) % 3].depth == 0.)
                        contour = edge;
                if (contour < 0) {
                    result.push_back({{native(face[0]), native(face[1]), native(face[2])}, level});
                    continue;
                }
                // Map a subdivided SOURCE contour instead of drawing one
                // long native chord across the nonlinear fit. The positive
                // anchor preserves winding and avoids degenerate source fans.
                const auto a = face[(contour + 2) % 3], b = face[contour], c = face[(contour + 1) % 3];
                const auto anchor = native(a);
                auto previous = native(b);
                const unsigned segments = std::clamp(static_cast<unsigned>(std::ceil(
                    space.dist(previous, native(c)) / .35)), 1u, 32u);
                for (unsigned segment = 1; segment <= segments; ++segment) {
                    const double t = static_cast<double>(segment) / segments;
                    const auto next = native({std::lerp(b.col, c.col, t), std::lerp(b.row, c.row, t), 0.});
                    result.push_back({{anchor, previous, next}, level});
                    previous = next;
                }
            }
        }
    }
    if (result.size() > 65536)
        throw std::runtime_error("Refined liquid contours exceed the existing terrain face budget");
    return result;
}
} // namespace curved::coppermere
