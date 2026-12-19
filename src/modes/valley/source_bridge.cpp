#include "modes/valley/source_bridge.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace curved::valley {
namespace {
constexpr double east = -38.92057, north = 952.21807, elevation = 37.90369;
constexpr double direction_east = .98902, direction_north = .14781;

double source_yaw(const h3::Space &h) {
    const auto center = h.from_fermi(east, north, elevation);
    const auto direction = h.log(center, h.from_fermi(east + direction_east, north + direction_north, elevation));
    const auto frame = h.frame(center);
    return std::atan2(h.dot(direction, frame.east), h.dot(direction, frame.north));
}
double deck_height(double z) {
    // The catalog bounds part centres to 48 m. The procedural end slabs
    // consequently continue the last tread level from 47.5 m out to 60 m.
    const double graded_z = std::clamp(z, -47.5, 47.5);
    return 1.101 + (graded_z < 0 ? .0621 : -.1191) * graded_z;
}
double smooth(double v) { v = std::clamp(v, 0., 1.); return v*v*(3.-2.*v); }

MapRecipe bridge_recipe(std::shared_ptr<const LandscapeContent> content) {
    auto recipe = source_survey_recipe(content);
    recipe.id = "valley:source-bridge-slice";
    recipe.name = "North bridge source slice";
    auto &layout = *recipe.layout;
    // This callback has already retained its immutable landscape evaluation scope.
    const auto original = layout.height;
    const h3::Space h(source_survey_curvature);
    const auto center = h.from_fermi(east, north, elevation);
    const auto base_center = h.ground(center);
    const double yaw = source_yaw(h);
    const auto axes = h.frame(base_center, yaw);
    const auto floor_up = h.frame(center).up;
    // Isolate the crossing test on its first approach, not a claimed spawn.
    const auto local_home = h.fermi(h.offset(center, .085, deck_height(-64.), -64., yaw));
    layout.homes.assign(recipe.generated_homes, {local_home[0], local_home[1]});
    layout.height = [original, h, base_center, axes, floor_up](double e, double n) {
        const double source = original(e, n);
        const auto base = h.from_fermi(e, n);
        const auto delta = h.log(base_center, base);
        const double x = h.dot(delta, axes.east), z = h.dot(delta, axes.north);
        const double along = std::abs(z);
        // Only small approach tongues near and beyond both deck ends are
        // modified. The source ravine below the central span stays untouched.
        if (along <= 58. || along >= 86. || std::abs(x) >= 18.) return source;
        const double inward = smooth((along - 58.) / 2.);
        const double outward = 1. - smooth((along - 62.) / 24.);
        const double side = 1. - smooth((std::abs(x) - 10.) / 8.);
        const double weight = inward * outward * side;
        if (weight <= 0.) return source;
        // Use the bridge's tangent floor plane and asymmetric source-inspired
        // grade, 6 cm below its adapted supported deck. Continue that grade
        // only through a bounded 4 m apron before blending back to terrain.
        const double ratio = -h.dot(base, floor_up) / floor_up.y;
        const double tangent_plane = std::atanh(std::clamp(ratio, -.99, .99)) * h.radius();
        const double deck_z = std::copysign(std::min(along, 64.), z);
        const double target = tangent_plane + deck_height(deck_z) - .06;
        return std::lerp(source, target, weight);
    };
    return recipe;
}
}

SourceBridgeSlice::SourceBridgeSlice(std::shared_ptr<const LandscapeContent> content)
    : terrain(bridge_recipe(std::move(content)), 41029, source_survey_curvature),
      bridge_center(terrain.space().from_fermi(east, north, elevation)),
      bridge_yaw(source_yaw(terrain.space())) {
    props.push_back({"valley:north_bridge_fullscale", "Source north bridge", bridge_center, bridge_yaw, 1., -1});
}

h3::Vec SourceBridgeSlice::local(double x, double y, double z) const {
    return terrain.space().offset(bridge_center, x, y, z, bridge_yaw);
}
h3::Vec SourceBridgeSlice::deck(double z) const {
    return local(.085, deck_height(z), z);
}
h3::Vec SourceBridgeSlice::approach(int side) const {
    if (side != -1 && side != 1) throw std::invalid_argument("bridge approach side must be -1 or 1");
    return terrain.surface(local(.085, deck_height(side * 64.), side * 64.));
}
} // namespace curved::valley
