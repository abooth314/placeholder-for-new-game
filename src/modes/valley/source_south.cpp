#include "modes/valley/source_south.hpp"
#include "modes/valley/source_survey.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace curved::valley {
namespace {
constexpr double hall_east = -21.564352, hall_north = -1042.990653, hall_height = 99.369557;
// Direction of the source +X entry axis after changing X north/Y west to
// chart east/north. Derive the physical heading at the hall, not at the origin.
constexpr double entry_east = .9510565162951535, entry_north = .30901699437494745;

h3::Vec center(const h3::Space &space) {
    return space.from_fermi(hall_east, hall_north, hall_height);
}
double heading(const h3::Space &space) {
    const auto p = center(space);
    const auto q = space.from_fermi(hall_east + entry_east, hall_north + entry_north, hall_height);
    const auto direction = space.log(p, q);
    const auto axes = space.frame(p);
    return std::atan2(space.dot(direction, axes.east), space.dot(direction, axes.north));
}
double smooth(double t) {
    t = std::clamp(t, 0., 1.);
    return t * t * (3. - 2. * t);
}
MapRecipe fixture_recipe(std::shared_ptr<const LandscapeContent> content) {
    auto recipe = source_survey_recipe(content);
    if (!recipe.layout || !recipe.layout->height)
        throw std::runtime_error("Source south fixture needs a sampled terrain heightfield");
    auto &layout = *recipe.layout;
    auto source_height = layout.height; // already retains its LandscapeContent scope
    const h3::Space space(source_survey_curvature);
    const auto base = center(space);
    const double yaw = heading(space);
    const auto axes = space.frame(base, yaw);
    const auto floor_up = space.frame(base).up;
    // The diagnostic deployments use the local approach component. They
    // are not source faction spawns or evidence of a whole-map route.
    const auto local_home = space.fermi(space.offset(base, 0., 0., 66., yaw));
    layout.homes.assign(recipe.generated_homes, {local_home[0], local_home[1]});
    // The source floor candidate is raised relative to the sampled terrain.
    // This temporary adaptation fits the hall, side bastions and vestibule,
    // then blends to original sampled ground, with a longer entry ramp. It is not a
    // reconstruction of source terrain, stairs, or the actual approach.
    layout.height = [source_height = std::move(source_height), space, base, axes, floor_up](double east, double north) {
        const double original = source_height(east, north);
        // Cheap conservative rejection keeps full-field sampling bounded.
        if (std::abs(east - hall_east) > 100. || std::abs(north - hall_north) > 100.) return original;
        const auto point = space.from_fermi(east, north, hall_height);
        const auto delta = space.log(base, point);
        const double x = space.dot(delta, axes.east), z = space.dot(delta, axes.north);
        const double outside_x = std::max(0., std::abs(x) - 36.) / 8.;
        const double outside_z = std::max(0., -24. - z) / 8. + std::max(0., z - 38.2) / 28.;
        const double outside = std::hypot(outside_x, outside_z);
        if (outside >= 1.) return original;
        // Intersect this ground-normal ray with the actual tangent floor plane.
        const auto ground = space.from_fermi(east, north);
        const double ratio = -space.dot(ground, floor_up) / floor_up.y;
        const double floor_height = std::atanh(std::clamp(ratio, -.99, .99)) * space.radius() - .06;
        return std::lerp(floor_height, original, smooth(outside));
    };
    recipe.id = "valley:source-south-fixture";
    recipe.name = "Southern source hall fixture";
    recipe.description = "Sampled source terrain with a bounded hall foundation adaptation";
    return recipe;
}
} // namespace

SourceSouth::SourceSouth(std::shared_ptr<const LandscapeContent> content, unsigned seed)
    : terrain(fixture_recipe(std::move(content)), seed, source_survey_curvature),
      hall_center(center(terrain.space())), hall_yaw(heading(terrain.space())) {
    props.push_back({"valley:southern_hall_fullscale", "Southern source hall fixture", hall_center, hall_yaw, 1.});
}
h3::Vec SourceSouth::hall_point(double x, double y, double z) const {
    return terrain.space().offset(hall_center, x, y, z, hall_yaw);
}
h3::Vec SourceSouth::approach() const {
    const auto point = hall_point(0., 0., 66.);
    return terrain.surface(point);
}
} // namespace curved::valley
