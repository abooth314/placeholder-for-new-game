#include "modes/cinderlock/routes.hpp"
#include "modes/cinderlock/survey.hpp"
#include <algorithm>
#include <cmath>

namespace curved::cinderlock {
namespace {
using Point = survey::Point;
Point shifted(Point p, Point a, Point b) {
    return {p.east + b.east - a.east, p.north + b.north - a.north, p.height + b.height - a.height};
}
Point spline(Point p, Point a, Point b, Point q, double t) {
    const auto value = [&](double v, double w, double x, double y) {
        return std::lerp(w, x, t * t * (3. - 2. * t)) +
               .5 * t * (1. - t) * ((1. - t) * (x - v) - t * (y - w));
    };
    return {value(p.east, a.east, b.east, q.east), value(p.north, a.north, b.north, q.north),
            value(p.height, a.height, b.height, q.height)};
}
} // namespace
RailCurve::RailCurve(const Terrain &terrain, std::span<const Point> stations, std::optional<Point> lead_in,
                     std::optional<Point> lead_out, bool overhead) {
    LandscapeEvaluation content_scope(terrain.recipe().layout->landscape_content);
    const auto &space = terrain.space();
    const auto position = [&](Point p) {
        const auto base = space.from_fermi(p.east, p.north, p.height);
        if (overhead)
            return base;
        if (const auto deck = bridge_height(p.east, p.north, 4.2))
            return space.from_fermi(p.east, p.north, *deck);
        return terrain.surface(base);
    };
    const auto append = [&](Point p) {
        const auto point = position(p);
        if (!points_.empty() && space.dist(point, points_.back()) < 1e-8)
            return;
        lengths_.push_back(points_.empty() ? 0. : lengths_.back() + space.dist(points_.back(), point));
        points_.push_back(point);
    };
    append(stations.front());
    for (std::size_t i = 1; i < stations.size(); ++i) {
        const auto a = stations[i - 1], b = stations[i];
        const auto p = i > 1 ? stations[i - 2] : lead_in.value_or(shifted(a, b, a));
        const auto q = i + 1 < stations.size() ? stations[i + 1] : lead_out.value_or(shifted(b, a, b));
        const int panels = std::max(8, int(std::ceil(space.dist(position(a), position(b)) / .24)));
        for (int j = 1; j <= panels; ++j)
            append(spline(p, a, b, q, double(j) / panels));
    }
}
h3::Vec RailCurve::point_at(const h3::Space &space, double metres) const {
    const auto next = std::upper_bound(lengths_.begin(), lengths_.end(), metres);
    if (next == lengths_.begin())
        return points_.front();
    if (next == lengths_.end())
        return points_.back();
    const auto i = std::size_t(next - lengths_.begin());
    return space.interpolate(points_[i - 1], points_[i],
                             (metres - lengths_[i - 1]) / (lengths_[i] - lengths_[i - 1]));
}
RailPose RailCurve::sample(const h3::Space &space, double metres) const {
    const auto point = point_at(space, metres);
    const double ahead = std::min(metres + .19, length());
    const double yaw = ahead > metres
                           ? heading(space, point, point_at(space, ahead))
                           : space.transport_yaw(point_at(space, length() - .19), point,
                                                 heading(space, point_at(space, length() - .19), point));
    return {point, yaw};
}
RailNetwork::RailNetwork(const Terrain &terrain) {
    LandscapeEvaluation content_scope(terrain.recipe().layout->landscape_content);
    const auto fork = [&](std::size_t line, const auto &common, const auto &left, const auto &right) {
        const auto before = common[common.size() - 2], at = common.back(),
                   continuation = shifted(at, before, at);
        stem[line] = RailCurve(terrain, common, {}, continuation);
        branches[line][0] = RailCurve(terrain, left, shifted(left[1], continuation, before));
        branches[line][1] = RailCurve(terrain, right, shifted(right[1], continuation, before));
    };
    fork(0, survey::north_stem, survey::north_west, survey::north_east);
    fork(1, survey::east_stem, survey::east_south, survey::east_north);
    stem[2] = RailCurve(terrain, survey::south);
    overhead[0] = RailCurve(terrain, survey::overhead_0, {}, {}, true);
    overhead[1] = RailCurve(terrain, survey::overhead_1, {}, {}, true);
    overhead[2] = RailCurve(terrain, survey::overhead_2, {}, {}, true);
}
} // namespace curved::cinderlock
