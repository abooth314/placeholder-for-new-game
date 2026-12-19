#include "modes/coppermere/audit_io.hpp"
#include "modes/coppermere/battlefield.hpp"
#include "modes/coppermere/hydrology.hpp"
#include "view/landscape.hpp"
#include <algorithm>
#include <iostream>
#include <limits>
#include <optional>

namespace {
using namespace curved;
using namespace curved::coppermere;
// Process-local CLI experiment parameters in this standalone observer tool.
// No game/simulation state or installed recipe is changed between profiles.
double audit_steep_span = .20, audit_bank_span = 1.2;
double audit_seam_span = .12, audit_seam_fraction = .04;
double audit_detail(double east, double north) {
    return water_detail_with_profile(east, north, audit_steep_span, audit_bank_span,
                                     audit_seam_span, audit_seam_fraction);
}

long double determinant(h3::Vec a, h3::Vec b, h3::Vec c) {
    return static_cast<long double>(a.t) * (static_cast<long double>(b.x) * c.z - static_cast<long double>(b.z) * c.x) -
           static_cast<long double>(a.x) * (static_cast<long double>(b.t) * c.z - static_cast<long double>(b.z) * c.t) +
           static_cast<long double>(a.z) * (static_cast<long double>(b.t) * c.x - static_cast<long double>(b.x) * c.t);
}

// Same native normal-ray / homogeneous face intersection as the existing
// landscape contract tests. Klein coordinates are only a conservative index:
// face containment and normal height are solved from the actual H3 vertices.
class RenderedGround {
    struct Vertex { h3::Vec base; double ratio; };
    struct Face { std::array<std::uint32_t, 3> indices; long double inverse; };
    static constexpr int side = 256;

  public:
    struct Hit {
        double height = -std::numeric_limits<double>::infinity();
        double low = std::numeric_limits<double>::infinity();
        std::size_t face = 0, hits = 0;
    };

    RenderedGround(const h3::Space &space, const Landscape &mesh) : space_(space), cells_(side * side) {
        if (!space.hyperbolic())
            throw std::runtime_error("Coppermere visual audit requires its native H3 metric");
        vertices_.reserve(mesh.water_start);
        for (std::size_t i = 0; i < mesh.water_start; ++i) {
            const auto p = mesh.points[i];
            vertices_.push_back({space.ground(p), p.y / space.cosine(space.height(p) / space.radius())});
        }
        faces_.reserve(mesh.surface_index_count / 3);
        for (std::size_t i = 0; i < mesh.surface_index_count; i += 3) {
            const std::array indices{mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2]};
            const auto a = vertices_.at(indices[0]).base, b = vertices_.at(indices[1]).base,
                       c = vertices_.at(indices[2]).base;
            const auto det = determinant(a, b, c);
            if (std::abs(det) < 1e-18L)
                continue;
            const auto index = static_cast<std::uint32_t>(faces_.size());
            faces_.push_back({indices, 1.L / det});
            const int left = cell(std::min({a.x / a.t, b.x / b.t, c.x / c.t}) - 1e-10);
            const int right = cell(std::max({a.x / a.t, b.x / b.t, c.x / c.t}) + 1e-10);
            const int bottom = cell(std::min({a.z / a.t, b.z / b.t, c.z / c.t}) - 1e-10);
            const int top = cell(std::max({a.z / a.t, b.z / b.t, c.z / c.t}) + 1e-10);
            for (int y = bottom; y <= top; ++y)
                for (int x = left; x <= right; ++x)
                    cells_[y * side + x].push_back(index);
        }
    }

    std::optional<Hit> height(h3::Vec base) const {
        Hit result;
        const auto &candidates = cells_[cell(base.z / base.t) * side + cell(base.x / base.t)];
        for (const auto index : candidates) {
            const auto &face = faces_[index];
            const auto &a = vertices_[face.indices[0]], &b = vertices_[face.indices[1]],
                       &c = vertices_[face.indices[2]];
            const long double u = determinant(base, b.base, c.base) * face.inverse;
            const long double v = determinant(a.base, base, c.base) * face.inverse;
            const long double w = determinant(a.base, b.base, base) * face.inverse;
            if (std::min({u, v, w}) < -1e-7L)
                continue;
            const auto ratio = static_cast<double>(u * a.ratio + v * b.ratio + w * c.ratio);
            if (std::abs(ratio) >= 1.)
                continue;
            const double height = space_.radius() * std::atanh(ratio);
            result.low = std::min(result.low, height);
            if (height > result.height) {
                result.height = height;
                result.face = index;
            }
            ++result.hits;
        }
        return result.hits ? std::optional{result} : std::nullopt;
    }

  private:
    static int cell(double coordinate) {
        return std::clamp(static_cast<int>(std::floor((coordinate + 1.) * (.5 * side))), 0, side - 1);
    }
    const h3::Space &space_;
    std::vector<Vertex> vertices_;
    std::vector<Face> faces_;
    std::vector<std::vector<std::uint32_t>> cells_;
};
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc < 4 || argc > 9)
            throw std::runtime_error("Pass project directory, input/output CSV, optional passes/steep/bank/seam-span/seam-fraction");
        const auto points = audit::read_points(argv[2]);
        auto recipe = field_recipe();
        if (argc >= 5)
            recipe.layout->surface_detail_passes = audit::number<unsigned>(argv[4]);
        if (argc >= 6) {
            audit_steep_span = audit::number<double>(argv[5]);
            // An explicit coarse-steep experiment is uniform unless its
            // optional seam arguments are supplied, preserving prior runs.
            audit_seam_fraction = 0.;
            recipe.layout->surface_detail = audit_detail;
        }
        if (argc >= 7)
            audit_bank_span = audit::number<double>(argv[6]);
        if (argc >= 8) {
            audit_seam_span = audit::number<double>(argv[7]);
            audit_seam_fraction = .04;
        }
        if (argc >= 9)
            audit_seam_fraction = audit::number<double>(argv[8]);
        if (audit_steep_span < .08 || audit_steep_span > .35 || audit_bank_span < .35 || audit_bank_span > 3. ||
            audit_seam_span < .08 || audit_seam_span > .35 || audit_seam_fraction < 0. || audit_seam_fraction > .10)
            throw std::runtime_error("Observer experiment spans exceed their declared bounds");
        const Terrain terrain(std::move(recipe), 37541, curvature_radius);
        const auto &space = terrain.space();
        const auto mesh = make_landscape(terrain);
        const RenderedGround rendered(space, mesh);
        auto stream = audit::output(argv[3], argv[2]);
        stream << audit::input_header
               << ",native_height,residual_m,native_region,native_level,native_wet,within_boundary,walkable,road"
               << ",render_hit,render_height,render_minus_native,render_minus_source,render_face,render_hits,render_spread_m,ground_hole\n";
        std::size_t missing = 0;
        for (const auto &point : points) {
            const auto base = Location{point.east, point.north, 0.}.native(space);
            const auto sample = terrain.sample(base);
            const auto hit = rendered.height(base);
            stream << point.original << ',' << sample.height << ',' << sample.height - point.source_height << ','
                   << water_region(-point.east, point.north) << ',' << terrain.water_level_at(base) << ','
                   << terrain.flooded(base, sample.height) << ',' << terrain.within_boundary(base) << ','
                   << sample.walkable << ',' << sample.road << ',';
            if (hit)
                stream << "1," << hit->height << ',' << hit->height - sample.height << ','
                       << hit->height - point.source_height << ',' << hit->face << ',' << hit->hits << ','
                       << hit->height - hit->low;
            else {
                stream << "0,,,,,0,";
                ++missing;
            }
            stream << ',' << terrain.ground_hole(base, .0) << '\n';
        }
        if (!stream)
            throw std::runtime_error("Could not finish visual audit CSV");
        std::cout << "Native CPU landscape: " << mesh.surface_index_count / 3 << " ground faces, "
                  << mesh.points.size() << " total vertices; " << points.size() << " probes, " << missing
                  << " without a rendered ground face. No window or GPU context opened.\n";
        std::cout << "Observer profile: " << terrain.recipe().layout->surface_detail_passes << " passes, "
                  << audit_steep_span << " m steep contour, " << audit_bank_span << " m bank; "
                  << audit_seam_span << " m at source seams within " << audit_seam_fraction << " cell fraction.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
