#include "modes/coppermere/audit_io.hpp"
#include "modes/coppermere/battlefield.hpp"
#include "modes/coppermere/hydrology.hpp"
#include <algorithm>
#include <iostream>

namespace curved::coppermere::audit {
namespace {
h3::Vec mean(const h3::Space &space, h3::Vec sum) {
    return space.ground(sum * (1. / std::sqrt(-space.dot(sum, sum))));
}
} // namespace

void terrain(const std::filesystem::path &input, const std::filesystem::path &destination) {
    const auto points = read_points(input);
    const Battlefield field;
    const auto &space = field.terrain.space();
    auto stream = output(destination, input);
    stream << input_header << ",native_height,residual_m,native_region,native_level,native_wet,within_boundary,walkable,road\n";
    for (const auto &point : points) {
        const auto base = Location{point.east, point.north, 0.}.native(space);
        const auto sample = field.terrain.sample(base);
        const double height = sample.height;
        stream << point.original << ',' << height << ',' << height - point.source_height << ','
               << water_region(-point.east, point.north) << ',' << field.terrain.water_level_at(base) << ','
               << field.terrain.flooded(base, height) << ',' << field.terrain.within_boundary(base) << ','
               << sample.walkable << ',' << sample.road << '\n';
    }
    if (!stream)
        throw std::runtime_error("Could not finish terrain audit CSV");
    std::cout << "Wrote " << points.size() << " native terrain observations\n";
}

void liquid_faces(const std::filesystem::path &destination) {
    const Battlefield field;
    const auto &space = field.terrain.space();
    const auto &triangles = field.terrain.recipe().layout->liquid_triangles;
    if (triangles.size() > 65536)
        throw std::runtime_error("Liquid audit exceeds the existing 65536-face terrain bound");
    auto stream = output(destination);
    stream << "face,sample,centroid_body,author_east,author_north,face_level,native_bed,depth,native_region,native_wet,within_boundary,walkable,ground_tangent_area_m2\n";
    for (std::size_t index = 0; index < triangles.size(); ++index) {
        const auto &triangle = triangles[index];
        const auto &b = triangle.bases;
        const auto center = mean(space, b[0] + b[1] + b[2]);
        const auto chart = space.fermi(center);
        const auto body = water_region(chart[0], chart[1]);
        const auto u = space.log(b[0], b[1]), v = space.log(b[0], b[2]);
        const double uv = space.dot(u, v);
        const double area = .5 * std::sqrt(std::max(0., space.dot(u, u) * space.dot(v, v) - uv * uv));
        const std::array samples{center, mean(space, b[0] + b[1]), mean(space, b[1] + b[2]),
                                 mean(space, b[2] + b[0])};
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const auto point = samples[i];
            const auto at = space.fermi(point);
            const auto sample = field.terrain.sample(point);
            stream << index << ',' << i << ',' << body << ',' << -at[0] << ',' << at[1] << ','
                   << triangle.level << ',' << sample.height << ',' << triangle.level - sample.height << ','
                   << water_region(at[0], at[1]) << ',' << field.terrain.flooded(point, sample.height) << ','
                   << field.terrain.within_boundary(point) << ',' << sample.walkable << ',' << area << '\n';
        }
    }
    if (!stream)
        throw std::runtime_error("Could not finish liquid-face audit CSV");
    std::cout << "Wrote " << triangles.size() * 4 << " native liquid-face observations\n";
}

void grades(const std::filesystem::path &input, const std::filesystem::path &destination) {
    const auto points = read_points(input);
    const Battlefield field;
    auto stream = output(destination, input);
    stream << input_header << ",native_height,trace_final,trace_minus_sample,bank_height,road_field_delta,crossing_delta,workpad_delta,objective_pad_delta,camp_layout_delta,foundation_delta,recess_delta,wet_blend_delta,stable_refit_delta\n";
    for (const auto &point : points) {
        const auto base = Location{point.east, point.north, 0.}.native(field.terrain.space());
        const double height = field.terrain.sample(base).height;
        const auto s = inspect_height(-point.east, point.north);
        stream << point.original << ',' << height << ',' << s.final << ',' << s.final - height << ',' << s.bank << ','
               << s.road_field - s.bank << ',' << s.crossing - s.road_field << ',' << s.workpads - s.crossing << ','
               << s.objectives - s.workpads << ',' << s.camps - s.objectives << ',' << s.foundations - s.camps << ','
               << s.details - s.foundations << ',' << s.water - s.details << ',' << s.final - s.water << '\n';
    }
    if (!stream)
        throw std::runtime_error("Could not finish native grade-stage audit");
    std::cout << "Wrote " << points.size() << " read-only native grade traces\n";
}
} // namespace curved::coppermere::audit
