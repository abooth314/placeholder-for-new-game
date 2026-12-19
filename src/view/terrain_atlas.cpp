#include "view/terrain_atlas.hpp"
#include "world/terrain.hpp"
#include <algorithm>
#include <cmath>

namespace curved {
std::vector<unsigned char> make_terrain_atlas(const Terrain &terrain, int size) {
    const bool strip = terrain.recipe().layout && terrain.recipe().layout->strip;
    const double center = (size - 1) * .5, chart_radius = (strip ? size : size - 1) * .46;
    const bool closed = terrain.recipe().closed_ground;
    const auto pole_color = closed ? terrain.sample({-1, 0, 0, 0}).color : std::array<float, 3>{};
    std::vector<unsigned char> pixels(size * size * 4);
    for (int i = 0; i < size * size; ++i) {
        pixels[i * 4] = strip ? 17 : 18;
        pixels[i * 4 + 1] = strip ? 28 : 35;
        pixels[i * 4 + 2] = strip ? 41 : 29;
        pixels[i * 4 + 3] = 255;
        // Every bearing at the outer rim represents the same opposite pole.
        // Color that narrow boundary region without drawing the pole fan
        // across the middle of the azimuthal chart.
        if (closed) {
            const double x = i % size - center, y = i / size - center;
            if (x * x + y * y <= chart_radius * chart_radius)
                for (int k = 0; k < 3; ++k)
                    pixels[i * 4 + k] = static_cast<unsigned char>(std::clamp(pole_color[k], 0.f, 1.f) * 255);
        }
    }
    auto xy = [&](h3::Vec p) {
        const auto k = terrain.overview_coordinates(p);
        return std::array<double, 2>{k[0] * chart_radius + center, k[1] * chart_radius + center};
    };
    for (auto &triangle : terrain.triangles()) {
        if (closed && std::any_of(triangle.nodes.begin(), triangle.nodes.end(),
                [&](int id) { return terrain.nodes()[id].base.t == -1; }))
            continue;
        std::array<std::array<double, 2>, 3> p;
        std::array<float, 3> col{};
        for (int j = 0; j < 3; ++j) {
            auto &n = terrain.nodes()[triangle.nodes[j]];
            p[j] = xy(n.point);
            const float shade = strip && !n.sample.water && !n.sample.walkable ? .76f : 1.f;
            for (int k = 0; k < 3; ++k)
                col[k] += n.sample.color[k] * shade / 3;
        }
        const int x0 = std::max(0, static_cast<int>(std::floor(std::min({p[0][0], p[1][0], p[2][0]})))),
                  x1 = std::min(size - 1, static_cast<int>(std::ceil(std::max({p[0][0], p[1][0], p[2][0]})))),
                  y0 = std::max(0, static_cast<int>(std::floor(std::min({p[0][1], p[1][1], p[2][1]})))),
                  y1 = std::min(size - 1, static_cast<int>(std::ceil(std::max({p[0][1], p[1][1], p[2][1]}))));
        const double den =
            (p[1][1] - p[2][1]) * (p[0][0] - p[2][0]) + (p[2][0] - p[1][0]) * (p[0][1] - p[2][1]);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const double a = ((p[1][1] - p[2][1]) * (x - p[2][0]) + (p[2][0] - p[1][0]) * (y - p[2][1])) /
                                 den,
                             b = ((p[2][1] - p[0][1]) * (x - p[2][0]) + (p[0][0] - p[2][0]) * (y - p[2][1])) /
                                 den;
                if (a >= -.001 && b >= -.001 && a + b <= 1.001)
                    for (int k = 0; k < 3; ++k)
                        pixels[(y * size + x) * 4 + k] =
                            static_cast<unsigned char>(std::clamp(col[k], 0.f, 1.f) * 255);
            }
    }
    return pixels;
}
} // namespace curved
