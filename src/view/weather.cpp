#include "view/weather.hpp"
#include "sim/world.hpp"
#include "view/camera.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace curved {
namespace {
double noise(std::uint32_t value) {
    value ^= value >> 16;
    value *= 0x7feb352dU;
    value ^= value >> 15;
    value *= 0x846ca68bU;
    return (value ^ (value >> 16)) / 4294967296.;
}

using Clip = std::array<double, 4>;

std::array<WeatherVertex, 6> quad(const Clip &head, const Clip &tail, double x, double y, float alpha) {
    const auto vertex = [=](const Clip &p, float side, float end) {
        return WeatherVertex{{static_cast<float>(p[0] + side * x * p[3]),
                              static_cast<float>(p[1] + side * y * p[3]), static_cast<float>(p[2]),
                              static_cast<float>(p[3])},
                             {side, end, alpha}};
    };
    const auto a = vertex(head, -1, 0), b = vertex(head, 1, 0);
    const auto c = vertex(tail, -1, 1), d = vertex(tail, 1, 1);
    return {a, b, c, c, b, d};
}
} // namespace

void weather_candidates(const Terrain &terrain, const Camera &camera, double time, Weather weather, int width,
                        int height, Detail detail, std::vector<WeatherParticle> &particles) {
    particles.clear();
    if (weather == Weather::Clear || width <= 0 || height <= 0)
        return;
    const auto &space = terrain.space();
    const auto [east, north, eye] = space.fermi(camera.position);
    const double limit =
        space.spherical() ? space.radius() * std::numbers::pi * .5 - .01 : 8 * space.radius();

    const bool snow = weather == Weather::Snow;
    const double spacing = snow ? 2.65 : 1.95;
    const double circumference = 2 * std::numbers::pi * space.radius();
    const int longitude_cells = static_cast<int>(std::round(circumference / spacing));
    const double longitudinal_spacing = space.spherical() ? circumference / longitude_cells : spacing;
    const int center_x = static_cast<int>(std::floor(east / spacing));
    const int center_z = static_cast<int>(std::floor(north / longitudinal_spacing));
    const int reach = (snow ? 7 : 9) + static_cast<int>(detail) + (detail == Detail::High);
    const double focal = 1 / std::tan(camera.fov * .5);
    const auto [near, far] = camera.inverse_depth_bounds();
    const double horizontal = focal / camera.aspect;
    const auto [shift_x, shift_y] = camera.projection_offset;
    const std::array column_planes{
        camera.forward,
        camera.forward * (1.10 + shift_x) + camera.right * horizontal,
        camera.forward * (1.10 - shift_x) - camera.right * horizontal,
        camera.forward * (1.10 + shift_y) + camera.up * focal,
        camera.forward * (1.10 - shift_y) - camera.up * focal,
    };
    const auto project = [&](h3::Vec p) {
        const auto q = camera.coordinates(p);
        return Clip{q[1] * focal / camera.aspect + camera.projection_offset[0] * q[3],
                    q[2] * focal + camera.projection_offset[1] * q[3],
                    ((near + far) * q[3] - 2 * q[0]) / (near - far), q[3]};
    };

    // Stable ground cells give precipitation parallax under camera movement.
    // Wrapping longitude hashes the same cell on both sides of the globe seam.
    for (int ix = center_x - reach; ix <= center_x + reach; ++ix)
        for (int iz = center_z - reach; iz <= center_z + reach; ++iz) {
            const int wrapped =
                space.spherical() ? (iz % longitude_cells + longitude_cells) % longitude_cells : iz;
            const auto seed = static_cast<std::uint32_t>(ix) * 0x9e3779b9U ^
                              static_cast<std::uint32_t>(wrapped) * 0x85ebca6bU ^ terrain.seed();
            const double variation = noise(seed);
            const double drift = std::sin(time * (snow ? 1.1 : 2.8) + 9 * variation);
            const double x = (ix + noise(seed + 1)) * spacing + drift * (snow ? .81 : .16);
            double z = (iz + noise(seed + 2)) * longitudinal_spacing + drift * (snow ? .48 : .13);
            if (space.spherical()) {
                if (std::abs(x) >= limit)
                    continue;
                z = std::remainder(z, circumference);
            } else if (std::max(std::abs(x), std::abs(z)) >= 12 * space.radius())
                continue;
            const auto ground = space.from_fermi(x, z);
            if (space.hyperbolic() && std::ranges::any_of(column_planes, [&](h3::Vec plane) {
                    // On a normal column, the signed plane coordinate divided
                    // by cosh(height/L) is dot(ground, plane) + tanh(height/L)*plane.y.
                    // Reject columns entirely outside the clip envelope before
                    // evaluating terrain or querying roof collision.
                    return space.dot(ground, plane) + std::abs(plane.y) < -1e-7;
                }))
                continue;
            const double depth = snow ? 18. : 16.;
            const double fall =
                variation * depth - time * (snow ? 1.8 + 1.05 * variation : 10.8 + 2.8 * variation);
            const double low = std::max(eye - (snow ? 14 : 12), terrain.height(ground) + .10);
            const double y = fall + depth * std::ceil((low - fall) / depth);
            if (std::abs(y) >= limit)
                continue;
            const auto particle = space.lift(ground, y);
            auto head = project(particle);
            if (head[3] < .60 / space.radius() || std::abs(head[0]) > 1.10 * head[3] ||
                std::abs(head[1]) > 1.10 * head[3])
                continue;
            const double ceiling = std::min(y + 28, limit);
            const double edge = std::min({y - low, low + depth - y, 2.0}) * .5;
            const float alpha =
                static_cast<float>((snow ? .62 + .30 * variation : .38 + .36 * variation) * edge);
            if (snow) {
                const double physical = .024 + .048 * variation;
                const double radius =
                    std::clamp(physical * height * focal / (2 * space.radius() * head[3]), .8, 5.9);
                auto tail = head;
                head[1] -= head[3] * 2 * radius / height;
                tail[1] += tail[3] * 2 * radius / height;
                particles.push_back({particle, ceiling, quad(head, tail, 2 * radius / width, 0, alpha)});
            } else {
                const double length = .47 + variation * .47;
                const auto tail =
                    project(space.offset(particle, -.14 * length, length, -.07 * length));
                if (tail[3] <= .4 / space.radius())
                    continue;
                const double dx = (tail[0] / tail[3] - head[0] / head[3]) * width;
                const double dy = (tail[1] / tail[3] - head[1] / head[3]) * height;
                const double norm = std::hypot(dx, dy);
                if (norm > 2) {
                    const double thickness = 1.35 + .48 * variation;
                    particles.push_back({particle, ceiling,
                        quad(head, tail, -dy / norm * thickness / width, dx / norm * thickness / height, alpha)});
                }
            }
        }
}

void shelter_weather(const World &world, std::span<const WeatherParticle> particles,
                     std::vector<WeatherVertex> &vertices) {
    vertices.clear();
    for (const auto &particle : particles)
        if (!world.precipitation_blocked(particle.position, particle.ceiling))
            vertices.insert(vertices.end(), particle.vertices.begin(), particle.vertices.end());
}

void sample_weather(const World &world, const Camera &camera, double time, Weather weather, int width,
                    int height, bool detailed, std::vector<WeatherVertex> &vertices) {
    std::vector<WeatherParticle> particles;
    weather_candidates(world.terrain(), camera, time, weather, width, height, detailed ? Detail::High : Detail::Low,
                       particles);
    shelter_weather(world, particles, vertices);
}

} // namespace curved
