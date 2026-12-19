#include "ai/combat_perception.hpp"
#include <algorithm>
#include <cmath>

namespace curved::combat_ai {
namespace {
constexpr double pi = std::numbers::pi, epsilon = 1e-7;

double half_width(std::complex<double> arc) {
    if (std::abs(arc) < epsilon)
        return pi;
    const double phase = std::abs(std::arg(arc));
    return phase < epsilon ? pi : pi - phase;
}

std::array<double, 3> polar(const h3::Space &space, double radius, double angle) {
    double first = 1, scale = radius;
    if (!space.flat()) {
        const double arc = radius / space.radius();
        first = space.spherical() ? std::cos(arc) : std::cosh(arc);
        scale = space.spherical() ? std::sin(arc) : std::sinh(arc);
    }
    return {first, scale * std::cos(angle), scale * std::sin(angle)};
}

std::array<double, 3> cross(const std::array<double, 3> &a, const std::array<double, 3> &b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

h3::Vec endpoint(const h3::Space &space, h3::Vec ground, const h3::Frame &frame, double radius, double angle) {
    return space.exp(ground, frame.north * (radius * std::cos(angle)) + frame.east * (radius * std::sin(angle)));
}

bool monotone_join(const h3::Space &space, double near, double far, double difference) {
    if (space.flat())
        return far * std::cos(difference) >= near - epsilon;
    const double a = near / space.radius(), b = far / space.radius();
    const double ca = space.spherical() ? std::cos(a) : std::cosh(a);
    const double cb = space.spherical() ? std::cos(b) : std::cosh(b);
    const double sa = space.spherical() ? std::sin(a) : std::sinh(a);
    const double sb = space.spherical() ? std::sin(b) : std::sinh(b);
    const double c = std::cos(difference);
    return ca * sb * c - sa * cb >= -epsilon && ca * sb - sa * cb * c >= -epsilon;
}

void constrain_join(const h3::Space &space, SearchVolume &volume) {
    if (volume.max_radius - volume.min_radius < epsilon) {
        volume.near_half_width = volume.far_half_width;
        return;
    }
    if (volume.min_radius < epsilon)
        return;
    const double difference = std::abs(volume.near_half_width - volume.far_half_width);
    if (monotone_join(space, volume.min_radius, volume.max_radius, difference))
        return;
    double low = 0, high = difference;
    for (unsigned i = 0; i < 40; ++i) {
        const double middle = (low + high) * .5;
        if (monotone_join(space, volume.min_radius, volume.max_radius, middle))
            low = middle;
        else
            high = middle;
    }
    const double sign = volume.near_half_width > volume.far_half_width ? 1. : -1.;
    volume.near_half_width = volume.far_half_width + sign * low;
}

double boundary_angle(const h3::Space &space, const SearchGeometry &search, double radius) {
    const auto &volume = search.volume;
    if (volume.min_radius < epsilon)
        return volume.far_half_width;
    if (radius <= volume.min_radius + epsilon)
        return volume.near_half_width;
    if (radius >= volume.max_radius - epsilon)
        return volume.far_half_width;
    if (std::abs(volume.near_half_width - volume.far_half_width) < epsilon)
        return volume.near_half_width;
    const auto point = polar(space, radius, 0);
    const auto &plane = search.side_plane;
    const double norm = std::hypot(plane[1], plane[2]);
    if (norm * std::abs(point[1]) < 1e-14)
        return std::min(volume.near_half_width, volume.far_half_width);
    const double cosine = std::clamp(-plane[0] * point[0] / (norm * point[1]), -1., 1.);
    const double phase = std::atan2(plane[2], plane[1]), offset = std::acos(cosine);
    const double low = std::min(volume.near_half_width, volume.far_half_width) - 1e-6;
    const double high = std::max(volume.near_half_width, volume.far_half_width) + 1e-6;
    for (const double angle : {phase + offset, phase - offset}) {
        const double wrapped = std::remainder(angle, 2 * pi);
        if (wrapped >= low && wrapped <= high)
            return std::clamp(wrapped, 0., pi);
    }
    return std::min(volume.near_half_width, volume.far_half_width);
}
} // namespace

SearchVolume decode_search_controls(const SearchControls &controls, const SearchVolume &previous) {
    if (!std::ranges::all_of(controls, [](float value) { return std::isfinite(value); }))
        return previous;
    SearchVolume volume;
    const std::complex<double> near{controls[0], controls[1]}, far{controls[2], controls[3]};
    volume.min_radius = max_search_radius * std::min(1., std::abs(near));
    volume.max_radius = max_search_radius * std::min(1., std::abs(far));
    volume.near_half_width = half_width(near);
    volume.far_half_width = half_width(far);
    volume.farthest_first = volume.min_radius > volume.max_radius;
    if (volume.min_radius > volume.max_radius) {
        std::swap(volume.min_radius, volume.max_radius);
        std::swap(volume.near_half_width, volume.far_half_width);
    }
    const std::complex<double> direction{controls[4], controls[5]};
    const double magnitude = std::abs(direction);
    volume.direction = magnitude >= epsilon ? direction / magnitude : previous.direction;
    volume.min_height = max_search_height * std::clamp<double>(controls[6], -1, 1);
    volume.max_height = max_search_height * std::clamp<double>(controls[7], -1, 1);
    volume.highest_first = volume.min_height > volume.max_height;
    if (volume.min_height > volume.max_height)
        std::swap(volume.min_height, volume.max_height);
    return volume;
}

SearchGeometry prepare_search_geometry(const h3::Space &space, h3::Vec origin, double body_yaw, SearchVolume volume) {
    SearchGeometry search;
    search.origin = origin;
    search.ground = space.ground(origin);
    search.origin_height = space.height(origin);
    // The hyperboloid's finite coordinate domain is centered on the world
    // origin, not on the observer. Reserve room for both the off-center ground
    // footprint and its lifted height interval before constructing endpoints.
    const double ground_distance = space.hyperbolic() ? space.dist(h3::origin(), search.ground) : 0.;
    double height_limit = (space.spherical() ? pi * .5 : 10.) * space.radius() - 1e-5;
    if (space.hyperbolic())
        height_limit = std::min(height_limit, space.radius() *
            std::acosh(std::max(1., std::cosh(12.) / std::cosh(ground_distance / space.radius()))) - 1e-5);
    volume.min_height = std::max(volume.min_height, -height_limit - search.origin_height);
    volume.max_height = std::min(volume.max_height, height_limit - search.origin_height);
    // On a sphere the shortest radial arc must stop before its antipode.
    double radius_limit = (space.spherical() ? pi : 12.) * space.radius() - 1e-5;
    if (space.hyperbolic()) {
        const double height = std::max(std::abs(search.origin_height + volume.min_height),
                                       std::abs(search.origin_height + volume.max_height));
        const double ground_limit = space.radius() *
            std::acosh(std::max(1., std::cosh(12.) / std::cosh(height / space.radius())));
        radius_limit = std::max(0., ground_limit - ground_distance - 1e-5);
    }
    volume.max_radius = std::min(volume.max_radius, radius_limit);
    volume.min_radius = std::min(volume.min_radius, volume.max_radius);
    constrain_join(space, volume);
    search.volume = volume;
    search.yaw = space.transport_yaw(origin, search.ground, body_yaw) + std::arg(volume.direction);
    search.frame = space.frame(search.ground, search.yaw);
    search.near_left = endpoint(space, search.ground, search.frame, volume.min_radius, -volume.near_half_width);
    search.near_right = endpoint(space, search.ground, search.frame, volume.min_radius, volume.near_half_width);
    search.far_left = endpoint(space, search.ground, search.frame, volume.max_radius, -volume.far_half_width);
    search.far_right = endpoint(space, search.ground, search.frame, volume.max_radius, volume.far_half_width);
    search.side_plane = cross(polar(space, volume.min_radius, volume.near_half_width),
                              polar(space, volume.max_radius, volume.far_half_width));
    return search;
}

bool search_contains(const h3::Space &space, const SearchGeometry &search, h3::Vec point) {
    const auto &volume = search.volume;
    const double height = space.height(point) - search.origin_height;
    if (height < volume.min_height - epsilon || height > volume.max_height + epsilon)
        return false;
    const auto ground = space.ground(point);
    const double radius = space.dist(search.ground, ground);
    if (radius < volume.min_radius - epsilon || radius > volume.max_radius + epsilon)
        return false;
    if (radius < epsilon)
        return true;
    const auto delta = space.log(search.ground, ground);
    const double angle = std::abs(std::atan2(space.dot(delta, search.frame.east), space.dot(delta, search.frame.north)));
    return angle <= boundary_angle(space, search, radius) + epsilon;
}

SearchControls encode_search_volume(const SearchVolume &volume) {
    auto near = std::polar(volume.min_radius / max_search_radius, pi - volume.near_half_width);
    auto far = std::polar(volume.max_radius / max_search_radius, pi - volume.far_half_width);
    if (volume.farthest_first)
        std::swap(near, far);
    const double low = volume.highest_first ? volume.max_height : volume.min_height;
    const double high = volume.highest_first ? volume.min_height : volume.max_height;
    return {static_cast<float>(near.real()), static_cast<float>(near.imag()),
            static_cast<float>(far.real()), static_cast<float>(far.imag()),
            static_cast<float>(volume.direction.real()), static_cast<float>(volume.direction.imag()),
            static_cast<float>(low / max_search_height), static_cast<float>(high / max_search_height)};
}

double search_candidate_priority(const SearchVolume &volume, double ground_distance, double relative_height) {
    const double radial = volume.farthest_first ? ground_distance : -ground_distance;
    const double height_span = volume.max_height - volume.min_height;
    const double height = height_span > epsilon ?
        std::clamp((relative_height - volume.min_height) / height_span, 0., 1.) : .5;
    const double budget = std::min(5., .05 * std::max(0., volume.max_radius - volume.min_radius));
    return radial + budget * (volume.highest_first ? height : 1 - height);
}
} // namespace curved::combat_ai
