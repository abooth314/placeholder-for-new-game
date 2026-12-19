#include "world/terrain.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace curved {
namespace {
constexpr double ramp_length = 13;
constexpr double ramp_rise = 3;
constexpr double branch_lane = 3.6;
}

void Terrain::build_crypt_passages() {
    const auto point = [&](const CryptPassage &room, double x, double y, double z) {
        return space_.offset(room.position, x, y, z, room.yaw);
    };
    const auto add = [&](CryptRoom room, h3::Vec position, double yaw, double reach) {
        const auto base = space_.ground(position);
        CryptPassage section{room, position, base, yaw, space_.frame(position, yaw), space_.frame(base, yaw), reach, 0, 0};
        if (room == CryptRoom::Ramp) {
            const auto lip = point(section, 0, ramp_rise, ramp_length);
            section.rim_station = crypt_ramp_coordinates(section, space_.ground(lip))[1];
            section.rim_height = space_.height(lip);
        }
        crypt_passages_.push_back(section);
    };
    const auto barrow = crypt_floor(), chamber = crypt_remote_floor();
    add(CryptRoom::Barrow, barrow, 0, 7);
    add(CryptRoom::Chamber, chamber, 0, 6.25);
    for (double side : {-1., 1.}) {
        add(CryptRoom::Ramp, space_.offset(barrow, 0, 0, side * 5.97),
            side > 0 ? 0 : std::numbers::pi, 15.5);
        // The two thresholds fix the line and elevation of the whole branch.
        // Their equal normal components make the midpoint tangent horizontal.
        const auto entry = space_.offset(barrow, 0, 0, side * branch_lane);
        const auto exit = space_.offset(chamber, 0, 0, side * branch_lane);
        const auto middle = space_.interpolate(entry, exit, .5);
        const auto axes = space_.frame(middle);
        const auto forward = space_.log(middle, exit);
        add(CryptRoom::Branch, middle, std::atan2(space_.dot(forward, axes.east), space_.dot(forward, axes.north)), 17);
    }
    add(CryptRoom::Ramp, space_.offset(chamber, 1.065, 0, 0), std::numbers::pi / 2, 15.5);
}

std::array<double, 2> Terrain::crypt_ramp_coordinates(const CryptPassage &ramp, h3::Vec base) const {
    if (space_.flat()) {
        const auto tangent = space_.log(ramp.base, base);
        return {space_.dot(tangent, ramp.ground_frame.east), space_.dot(tangent, ramp.ground_frame.north)};
    }
    const auto [east, up, north] = ramp.ground_frame;
    const double x = space_.dot(base, east), z = space_.dot(base, north);
    const double t = space_.dot(base, ramp.base), L = space_.radius();
    if (space_.spherical())
        return {L * std::atan2(x, std::hypot(t, z)), L * std::atan2(z, t)};
    return {L * std::asinh(x), L * std::asinh(z / std::hypot(1., x))};
}

h3::Vec Terrain::crypt_ramp_base(const CryptPassage &ramp, const std::array<double, 2> &coordinates) const {
    const auto [x, z] = coordinates;
    if (space_.flat())
        return space_.exp(ramp.base, ramp.ground_frame.east * x + ramp.ground_frame.north * z);
    const auto local = space_.from_fermi(x, z);
    return space_.ground(ramp.base * local.t + ramp.ground_frame.east * local.x + ramp.ground_frame.north * local.z);
}

bool Terrain::crypt_ground_hole(h3::Vec point, double tolerance) const {
    if (crypt_passages_.empty())
        return false;
    const auto base = point.y == 0 ? point : space_.ground(point);
    for (const auto &ramp : crypt_passages_) {
        if (ramp.room != CryptRoom::Ramp ||
            space_.distance_key(base, ramp.base) > space_.distance_limit(ramp.reach + std::abs(tolerance)))
            continue;
        const auto [x, z] = crypt_ramp_coordinates(ramp, base);
        if (std::abs(x) < crypt_shaft_half_width + tolerance && z > .10 - tolerance &&
            z < ramp.rim_station + tolerance)
            return true;
    }
    return false;
}

bool Terrain::crypt_air(h3::Vec point, double margin, bool covered_only) const {
    for (const auto &room : crypt_passages_) {
        if ((covered_only && room.room == CryptRoom::Ramp) ||
            space_.distance_key(point, room.position) > space_.distance_limit(room.reach + std::abs(margin)))
            continue;
        const auto v = space_.log(room.position, point);
        const double x = std::abs(space_.dot(v, room.frame.east)), y = space_.dot(v, room.frame.up),
                     z = space_.dot(v, room.frame.north);
        // The carved volume extends into the masonry. The native solids own
        // its actual contact boundary and close it around the shared floor.
        if (x > 1.51 - margin)
            continue;
        switch (room.room) {
        case CryptRoom::Ramp:
            if (z >= -.36 + margin && z <= ramp_length + .15 - margin &&
                y >= std::max(0., z) * (ramp_rise / ramp_length) - .28 + margin)
                return true;
            break;
        case CryptRoom::Barrow:
        case CryptRoom::Branch:
        case CryptRoom::Chamber: {
            const double half = room.room == CryptRoom::Barrow ? 6.19 : room.room == CryptRoom::Branch ? 15.72 : 5.32;
            if (std::abs(z) <= half - margin && y >= -.25 + margin && y <= 2.38 - margin)
                return true;
            break;
        }
        }
    }
    return false;
}

double Terrain::crypt_grade(h3::Vec base, double height) const {
    if (crypt_passages_.empty() || !space_.spherical())
        return height;
    const auto blend = [&](h3::Vec center, double flat, double edge) {
        if (space_.distance_key(center, base) >= space_.distance_limit(edge))
            return 0.;
        const double t = std::clamp((space_.dist(center, base) - flat) / (edge - flat), 0., 1.);
        return 1 - t * t * (3 - 2 * t);
    };
    const double local = std::max(blend(crypt_passages_[0].base, 20, 32), blend(crypt_passages_[1].base, 15, 23));
    return std::lerp(height, 4.22, local);
}

double Terrain::crypt_cover(h3::Vec base, double height) const {
    double cover = 0;
    for (const auto &room : crypt_passages_) {
        if (room.room == CryptRoom::Ramp) {
            if (space_.distance_key(room.base, base) > space_.distance_limit(room.reach + 6.))
                continue;
            const auto lip = crypt_ramp_base(room, {0, room.rim_station});
            if (space_.distance_key(lip, base) <= space_.distance_limit(6)) {
                const double t = std::clamp((space_.dist(lip, base) - 2.4) / 3.6, 0., 1.);
                height = std::lerp(room.rim_height - .035, height, t * t * (3 - 2 * t));
            }
            continue;
        }
        if (!space_.spherical() || height >= 4.22 ||
            space_.distance_key(room.base, base) > space_.distance_limit(room.reach + 3.))
            continue;
        const auto delta = space_.log(room.base, base);
        const double cross = std::abs(space_.dot(delta, room.ground_frame.east));
        const double along = std::abs(space_.dot(delta, room.ground_frame.north));
        const double half = room.room == CryptRoom::Barrow ? 6.1 : room.room == CryptRoom::Branch ? 16.3 : 5.3;
        const double t = std::clamp(std::max((cross - 1.9) / 2.3, (along - half) / 2.2), 0., 1.);
        cover = std::max(cover, 1 - t * t * (3 - 2 * t));
    }
    return std::lerp(height, std::max(height, 4.22), cover);
}
} // namespace curved
