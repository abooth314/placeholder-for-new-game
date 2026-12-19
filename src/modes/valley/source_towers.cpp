#include "modes/valley/source_towers.hpp"
#include "modes/valley/source_survey.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace curved::valley {
namespace {
struct SourceTower { double east, north, height, entry_east, entry_north; };
constexpr std::array towers{
    SourceTower{16.70052, -973.51044, 92.35382, .199368, -.979925},
    SourceTower{66.77279, -978.48701, 92.06971, -.913545, -.406737},
    SourceTower{12.38216, -248.18427, 53.21128, .731354, .681998},
    SourceTower{113.25130, -444.04365, 69.09747, -.891007, .453990}};

h3::Vec center(const h3::Space &space, const SourceTower &tower) {
    return space.from_fermi(tower.east, tower.north, tower.height);
}
double heading(const h3::Space &space, const SourceTower &tower) {
    const auto p = center(space, tower);
    const auto toward = space.from_fermi(tower.east + tower.entry_east,
                                          tower.north + tower.entry_north, tower.height);
    const auto direction = space.log(p, toward);
    const auto axes = space.frame(p);
    return std::atan2(space.dot(direction, axes.east), space.dot(direction, axes.north));
}
double smooth(double t) {
    t = std::clamp(t, 0., 1.);
    return t * t * (3. - 2. * t);
}
MapRecipe fixture_recipe(std::shared_ptr<const LandscapeContent> content) {
    auto recipe = source_survey_recipe(std::move(content));
    if (!recipe.layout || !recipe.layout->height)
        throw std::runtime_error("Source tower fixture needs sampled terrain");
    auto &layout = *recipe.layout;
    const auto original = layout.height; // scoped to retained LandscapeContent
    const h3::Space space(source_survey_curvature);
    struct Pad { h3::Vec base, floor_up; h3::Frame axes; double east, north, height; };
    std::array<Pad, towers.size()> pads;
    for (std::size_t i = 0; i < towers.size(); ++i) {
        const auto &tower = towers[i];
        const auto base = center(space, tower);
        pads[i] = {base, space.frame(base).up, space.frame(base, heading(space, tower)),
                   tower.east, tower.north, tower.height};
    }
    // The ground pads are explicit local gameplay adaptations. A short entry
    // apron blends to the original field over an 8 m verge. Each pad samples
    // the same original height and blend in deterministic source-record order.
    layout.height = [original, space, pads](double east, double north) {
        const double source = original(east, north);
        double height = source;
        for (const auto &pad : pads) {
            if (std::abs(east - pad.east) > 55. || std::abs(north - pad.north) > 55.) continue;
            const auto point = space.from_fermi(east, north, pad.height);
            const auto delta = space.log(pad.base, point);
            const double x = space.dot(delta, pad.axes.east);
            const double z = space.dot(delta, pad.axes.north);
            const double dx = std::max(0., std::abs(x) - 11.);
            const double dz = std::max({0., -11. - z, z - 18.});
            const double distance = std::hypot(dx, dz);
            if (distance >= 8.) continue;
            // Intersect the ground-normal ray with the tower's floor plane;
            // the 6 cm inset avoids rendering terrain through the floor slab.
            const auto ground = space.from_fermi(east, north);
            const double ratio = -space.dot(ground, pad.floor_up) / pad.floor_up.y;
            const double plane = std::atanh(std::clamp(ratio, -.99, .99)) * space.radius() - .06;
            height = std::lerp(plane, height, smooth(distance / 8.));
        }
        return height;
    };
    recipe.id = "valley:source-tower-fixture";
    recipe.name = "Southern source tower fixture";
    recipe.description = "Source terrain with four locally adapted tower foundations";
    return recipe;
}
} // namespace

SourceTowers::SourceTowers(std::shared_ptr<const LandscapeContent> content, unsigned seed)
    : terrain(fixture_recipe(std::move(content)), seed, source_survey_curvature) {
    const auto &space = terrain.space();
    constexpr std::array names{"Source west tower", "Source east tower",
                               "Source Iceblood tower", "Source Tower Point"};
    for (std::size_t i = 0; i < towers.size(); ++i) {
        centers[i] = center(space, towers[i]);
        yaws[i] = heading(space, towers[i]);
        props.push_back({"valley:southern_tower_fullscale", names[i],
                         centers[i], yaws[i], 1.});
    }
}
h3::Vec SourceTowers::local(std::size_t tower, double x, double y, double z) const {
    if (tower >= towers.size()) throw std::out_of_range("Source tower index");
    return terrain.space().offset(centers[tower], x, y, z, yaws[tower]);
}
h3::Vec SourceTowers::approach(std::size_t tower) const {
    return terrain.surface(local(tower, -6., 0., 18.));
}
} // namespace curved::valley
