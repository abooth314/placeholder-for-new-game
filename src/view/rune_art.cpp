#include "view/rune_art.hpp"
#include "content/visuals_content.hpp"
#include "content/combat_content.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace curved {
namespace {
struct Point {
    double x, z;
};
struct Projected {
    Point at;
    double y;
    bool local = true;
};

// Ground-normal rays are vertical in this local projective chart. Intersecting
// the actual rendered triangles makes the rune follow crests and valleys even
// where the continuous walking height differs from the triangulated artwork.
struct RuneChart {
    const h3::Space &space;
    h3::Vec base;
    h3::Frame frame;

    Projected project(h3::Vec p) const {
        if (space.flat()) {
            const auto delta = space.log(base, p);
            return {{space.dot(frame.east, delta), space.dot(frame.north, delta)}, delta.y};
        }
        const double depth = (space.spherical() ? 1 : -1) * space.dot(base, p);
        if (depth < .1)
            return {{}, 0, false};
        const double metres = space.radius() / depth;
        return {{space.dot(frame.east, p) * metres, space.dot(frame.north, p) * metres}, p.y * metres};
    }
    h3::Vec point(Point at, double y = 0) const {
        const auto tangent = frame.east * at.x + frame.north * at.z + h3::Vec{0, 0, y, 0};
        if (space.flat())
            return space.exp(base, tangent);
        const auto homogeneous = base + tangent * (1 / space.radius());
        return homogeneous * (1 / std::sqrt(std::abs(space.dot(homogeneous, homogeneous))));
    }
    h3::Vec above(h3::Vec p, double clearance) const {
        return space.lift(space.ground(p), space.height(p) + clearance);
    }
    double radial_coordinate(double metres) const {
        const double angle = metres / space.radius();
        return space.radius() * space.sine(angle) / space.cosine(angle);
    }
};

Point mix(Point a, Point b, double t) {
    return {std::lerp(a.x, b.x, t), std::lerp(a.z, b.z, t)};
}
double cross(Point a, Point b, Point c) {
    return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
}

struct Patch {
    Projected a, b, c;
    double area;

    std::array<double, 3> weights(Point p) const {
        const double u = cross(b.at, c.at, p) / area, v = cross(c.at, a.at, p) / area;
        return {u, v, 1 - u - v};
    }
    double height_ratio(const std::array<double, 3> &w) const {
        return a.y * w[0] + b.y * w[1] + c.y * w[2];
    }
};

std::vector<Patch> terrain_patches(const RuneChart &chart, double radius, const RuneGroundMesh &ground) {
    const auto [left, right, bottom, top] = chart.space.chart_window(chart.base, radius + .5);
    std::vector<Patch> patches;
    const double reach = chart.radial_coordinate(radius) + .08;
    for (std::size_t i = 0; i < ground.indices.size(); i += 3) {
        const auto a_id = ground.indices[i], b_id = ground.indices[i + 1], c_id = ground.indices[i + 2];
        const auto [ax, az] = ground.chart_points[a_id];
        const auto [bx, bz] = ground.chart_points[b_id];
        const auto [cx, cz] = ground.chart_points[c_id];
        if (std::min({ax, bx, cx}) > right || std::max({ax, bx, cx}) < left ||
            std::min({az, bz, cz}) > top || std::max({az, bz, cz}) < bottom)
            continue;
        const auto a = chart.project(ground.points[a_id]), b = chart.project(ground.points[b_id]),
                   c = chart.project(ground.points[c_id]);
        if (!a.local || !b.local || !c.local || std::min({a.at.x, b.at.x, c.at.x}) > reach ||
            std::max({a.at.x, b.at.x, c.at.x}) < -reach || std::min({a.at.z, b.at.z, c.at.z}) > reach ||
            std::max({a.at.z, b.at.z, c.at.z}) < -reach)
            continue;
        const double area = cross(a.at, b.at, c.at);
        if (std::abs(area) > 1e-8)
            patches.push_back({a, b, c, area});
    }
    return patches;
}

void drape(std::vector<RuneStroke> &out, const RuneChart &chart, const Patch &patch, Point a, Point b, bool rim,
           double clearance) {
    if (out.size() >= 8192) return;
    const auto start = patch.weights(a), finish = patch.weights(b);
    double enter = 0, exit = 1;
    for (int i = 0; i < 3; ++i) {
        if (start[i] < 0 && finish[i] < 0)
            return;
        if (start[i] < 0)
            enter = std::max(enter, start[i] / (start[i] - finish[i]));
        else if (finish[i] < 0)
            exit = std::min(exit, start[i] / (start[i] - finish[i]));
    }
    if (exit <= enter)
        return;
    const auto at = [&](double t) {
        const auto xy = mix(a, b, t);
        const double y = std::lerp(patch.height_ratio(start), patch.height_ratio(finish), t);
        return chart.above(chart.point(xy, y), clearance);
    };
    out.push_back({at(enter), at(exit), rim});
}
} // namespace

std::vector<RuneStroke> rune_art(const World &world, const RuneSite &site, const RuneGroundMesh &ground, std::string_view presentation_id) {
    const auto *glyph = world.catalog().visuals_content ? world.catalog().visuals_content->rune(presentation_id) : nullptr;
    if (!glyph) return {};
    const auto &terrain = world.terrain();
    const auto &h = terrain.space();
    const auto base = h.ground(site.position);
    const RuneChart chart{h, base, h.frame(base)};
    const double blast_radius = glyph->blast_tuning.empty() ? glyph->blast_radius : combat_number(world.catalog(),glyph->blast_tuning,glyph->blast_radius);
    const double trigger_radius = glyph->trigger_tuning.empty() ? glyph->trigger_radius : combat_number(world.catalog(),glyph->trigger_tuning,glyph->trigger_radius);
    const double size = chart.radial_coordinate(blast_radius);
    const double trigger = chart.radial_coordinate(trigger_radius);
    const auto patches = site.support ? std::vector<Patch>{} :
        terrain_patches(chart, blast_radius, ground);
    std::vector<RuneStroke> out;
    out.reserve(320);
    const auto stroke = [&](Point a, Point b, bool rim = false) {
        if (out.size() >= 8192) return;
        // Short chords keep long lines above the rendered triangles and follow structure edges.
        const int parts = std::max(1, static_cast<int>(std::ceil(std::hypot(b.x - a.x, b.z - a.z) / .34)));
        if (!site.support) {
            auto start = a;
            for (int part = 1; part <= parts; ++part) {
                const auto end = mix(a, b, static_cast<double>(part) / parts);
                for (const auto &patch : patches)
                    drape(out, chart, patch, start, end, rim, .067);
                start = end;
            }
            return;
        }
        auto previous = world.rune_footing(site, chart.point(a));
        for (int part = 1; part <= parts; ++part) {
            const auto next = world.rune_footing(site, chart.point(mix(a, b, static_cast<double>(part) / parts)));
            if (previous && next && out.size() < 8192)
                out.push_back({chart.above(*previous, .14), chart.above(*next, .14), rim});
            previous = next;
        }
    };
    VisualClock clock; clock.blast = size; clock.trigger = trigger;
    for (const auto &op : glyph->operations) {
        for (unsigned repetition = 0; repetition < op.repeat; ++repetition) {
            clock.index = repetition;
            const auto value = [&](const VisualScalar &s) { return evaluate_visual_scalar(s, clock); };
            const double bound = h.hyperbolic() ? std::min(12.,h.radius()*.4) : 12.;
            const auto coordinate = [&](const VisualScalar &s) { return std::clamp(value(s),-bound,bound); };
            const Point a{coordinate(op.a[0]), coordinate(op.a[2])};
            if (op.kind == VisualOpKind::Stroke)
                stroke(a, {coordinate(op.b[0]), coordinate(op.b[2])}, op.rim);
            else {
                const int sides = static_cast<int>(std::clamp(value(op.sides),3.,128.));
                const double radius = std::clamp(value(op.radius),0.,std::max(0.,bound-std::hypot(a.x,a.z)));
                for (int segment = 0; segment < sides; ++segment) {
                    const double first = segment * 2 * std::numbers::pi / sides;
                    const double last = (segment+1) * 2 * std::numbers::pi / sides;
                    stroke({a.x+radius*std::cos(first),a.z+radius*std::sin(first)},
                           {a.x+radius*std::cos(last),a.z+radius*std::sin(last)},op.rim);
                }
            }
            if (out.size() >= 8192) { out.resize(8192); return out; }
        }
    }
    return out;
}
} // namespace curved
