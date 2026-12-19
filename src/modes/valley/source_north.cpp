#include "modes/valley/source_north.hpp"
#include <algorithm>
#include <cmath>

namespace curved::valley {
namespace {
constexpr double east = -235.489, north = 1033.261, elevation = 50.621;
constexpr double direction_east = .28402, direction_north = -.95882;

// Direction is a source-chart tangent, not a fixed native yaw. The Fermi
// metric changes the physical heading; resolve it using the actual H3 log.
double source_yaw(const h3::Space &h) {
    const auto at = h.from_fermi(east, north, elevation);
    const auto target = h.from_fermi(east + direction_east, north + direction_north, elevation);
    const auto tangent = h.log(at, target);
    const auto frame = h.frame(at);
    return std::atan2(h.dot(tangent, frame.east), h.dot(tangent, frame.north));
}

double smooth(double value) {
    value = std::clamp(value, 0., 1.);
    return value * value * (3. - 2. * value);
}

MapRecipe north_recipe(std::shared_ptr<const LandscapeContent> content) {
    auto recipe = source_survey_recipe(content);
    recipe.id = "valley:source-north-slice";
    recipe.name = "North stronghold source slice";
    auto &layout = *recipe.layout;
    const auto original = layout.height; // already retains its own immutable content scope
    const h3::Space h(source_survey_curvature);
    const auto center = h.from_fermi(east, north, elevation);
    const auto ground_center = h.ground(center);
    const auto axes = h.frame(ground_center, source_yaw(h));
    const auto floor_up = h.frame(center).up;
    // This isolated fixture tests the hall locally. The unmodified survey's
    // default deployments sit in another terrain component; placing these
    // diagnostic homes at the approach does not claim a map-wide route.
    const auto local_home = h.fermi(h.offset(center, 0., 0., 39., source_yaw(h)));
    layout.homes.assign(recipe.generated_homes, {local_home[0], local_home[1]});
    layout.height = [original, h, ground_center, axes, floor_up](double e, double n) {
        const double source = original(e, n);
        const auto base = h.from_fermi(e, n);
        const auto delta = h.log(ground_center, base);
        const double x = h.dot(delta, axes.east), z = h.dot(delta, axes.north);
        // Flatten beneath the hall, its wings and +Z porch, then blend over 16 m.
        // This local cut/pad is a playable adaptation to sampled source terrain.
        const double dx = std::max(0., std::abs(x) - 33.);
        const double dz = std::max({0., -24. - z, z - 31.});
        const double distance = std::hypot(dx, dz);
        if (distance >= 16.) return source;
        // The recipe's walkable slab is a tangent support plane, not constant
        // Fermi height. Place terrain 6 cm beneath that plane to avoid bleed.
        const double ratio = -h.dot(base, floor_up) / floor_up.y;
        const double plane = std::atanh(std::clamp(ratio, -.99, .99)) * h.radius() - .06;
        return std::lerp(plane, source, smooth(distance / 16.));
    };
    return recipe;
}
} // namespace

SourceNorthSlice::SourceNorthSlice(std::shared_ptr<const LandscapeContent> content)
    : terrain(north_recipe(std::move(content)), 41029, source_survey_curvature),
      hall_center(terrain.space().from_fermi(east, north, elevation)),
      hall_yaw(source_yaw(terrain.space())) {
    props.push_back({"valley:iron_fullscale_stronghold", "Source north stronghold", hall_center, hall_yaw, 1., 0});
    approach = terrain.surface(local(0, 0, 39));
}

h3::Vec SourceNorthSlice::local(double x, double y, double z) const {
    return terrain.space().offset(hall_center, x, y, z, hall_yaw);
}
} // namespace curved::valley
