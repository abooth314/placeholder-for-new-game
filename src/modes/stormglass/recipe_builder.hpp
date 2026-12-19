#pragma once
#include "content/catalog.hpp"
#include <algorithm>
#include <cmath>
#include <span>
#include <stdexcept>

namespace curved::stormglass {

using V = std::array<float, 3>;
using A = AcousticMaterial;
using F = Finish;

inline constexpr V basalt{.255f, .213f, .327f}, pale{.64f, .58f, .66f}, pearl{.79f, .72f, .68f};
inline constexpr V bronze{.53f, .32f, .235f}, gold{.82f, .52f, .265f}, indigo{.20f, .25f, .45f};
inline constexpr V iron{.18f, .21f, .26f}, wood{.40f, .24f, .21f}, glass{.22f, .70f, .70f};

inline V xyz(double x, double y, double z) {
    return {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
}

class RecipeBuilder {
  public:
    explicit RecipeBuilder(const char *id, double normalization = 1.)
        : model_{.id = std::string("stormglass:") + id, .parts = {}, .surfaces = {}}, normalization_(normalization) {}

    PartRecipe &box(V at, V size, V color, F finish = F::Plain, bool solid = false, A material = A::Stone) {
        return part(Primitive::Box, at, size, color, finish, solid, material);
    }
    PartRecipe &cone(V at, double radius, double height, double tip, V color, int sides = 8,
                     F finish = F::Plain, bool solid = false) {
        auto &p = part(Primitive::Cone, at, xyz(radius, height, tip), color, finish, solid);
        p.sides = sides;
        return p;
    }
    PartRecipe &beam(V start, V end, double radius, V color, F finish = F::Plain) {
        auto &p = part(Primitive::Beam, start, xyz(radius, .02, .02), color, finish);
        p.end = end;
        return p;
    }
    PartRecipe &leaf(V start, V end, double width, V color) {
        auto &p = part(Primitive::Leaf, start, xyz(width, .24, .08), color, F::Foliage);
        p.end = end;
        return p;
    }
    PartRecipe &triangle(V a, V b, V c, V color) {
        auto &p = part(Primitive::Triangle, a, {.01f, .01f, .01f}, color);
        p.end = b;
        p.tip = c;
        return p;
    }
    PartRecipe &rock(V center, V radii, V color, int facets = 6, bool solid = false) {
        auto &p = part(Primitive::Ellipsoid, center, radii, color, F::Mineral, solid, A::Rubble);
        p.sides = facets;
        return p;
    }
    void roof(V eaves, V size, V color) {
        auto &p = part(Primitive::Roof, eaves, size, color, F::Shingles, true);
        p.gable_color = pale;
        p.gable_finish = F::Masonry;
    }
    void slab(double x, double top, double z, double width, double length, double depth, V color,
              F finish = F::Setts, A material = A::Paving) {
        box(xyz(x, top - depth * .5, z), xyz(width, depth, length), color, finish, true, material).walkable = true;
    }
    void wall(V at, V size, V color = pale, F finish = F::Masonry) {
        box(at, size, color, finish, true);
    }
    void rail(V at, V size, V color = bronze) {
        box(at, size, color, F::Plain, true, A::Rail);
    }
    void room(V center, V size) {
        model_.interiors.push_back({center, size});
    }
    void light(V center, V color, float range, float intensity) {
        model_.lights.push_back({center, color, range, intensity, .075f});
    }
    void support(V center, V size, double pitch, A material) {
        model_.surfaces.push_back({center, size, 0, pitch, material});
    }
    // Square treads block solids. The ramp they meet owns continuous foot travel.
    void stair(double x, double width, double z0, double y0, double z1, double y1, V color,
               F finish = F::Setts, A material = A::Stairs) {
        const double length = std::abs(z1 - z0), rise = (y1 - y0) / (z1 - z0);
        const double y = (y0 + y1) * .5, z = (z0 + z1) * .5;
        support(xyz(x, y, z), xyz(width, .02, length), rise, material);
        const int count = std::max(1, static_cast<int>(std::ceil(std::max(length / .48, std::abs(y1 - y0) / .17))));
        const double foot_recess=std::min(.12,std::abs(y1-y0)/count*.5+.05);
        for (int i = 0; i < count; ++i) {
            // Centre each tread on the continuous plane. The trailing riser
            // clears the capsule on descent as the feet cross its edge.
            const auto top = std::lerp(y0, y1, (i + .5) / count) - foot_recess;
            const auto at = std::lerp(z0, z1, (i + .5) / count);
            box(xyz(x, top - .17, at), xyz(width, .34, length / count), color, finish, true, material);
        }
    }
    void route(std::span<const std::array<double, 3>> positions) {
        model_.route_points.insert(model_.route_points.end(), positions.begin(), positions.end());
    }
    void put(Catalog &catalog) {
        if (normalization_ != 1.) {
            const auto scale = [&](auto &v) { for (auto &x : v) x /= normalization_; };
            for (auto &p : model_.parts) { scale(p.center); scale(p.end); scale(p.tip); scale(p.size); }
            for (auto &s : model_.surfaces) { scale(s.center); scale(s.size); }
            for (auto &p : model_.route_points) scale(p);
            for (auto &v : model_.interiors) { scale(v.center); scale(v.size); }
            for (auto &l : model_.lights) { scale(l.center); l.radius /= normalization_; }
        }
        const auto id = model_.id;
        if (catalog.visuals.contains(id)) return; // Prepared pack recipes are authoritative.
        if (!landscape_authoring()) throw std::runtime_error("Missing prepared landscape visual " + id);
        if (!catalog.visuals.try_emplace(id, std::move(model_)).second)
            throw std::logic_error("Duplicate Stormglass visual " + id);
    }

  private:
    PartRecipe &part(Primitive primitive, V center, V size, V color, F finish = F::Plain,
                     bool solid = false, A material = A::Stone) {
        auto &p = model_.parts.emplace_back(PartRecipe{.primitive = primitive, .center = center, .size = size,
                                                       .color = color, .solid = solid, .material = material, .finish = finish});
        return p;
    }
    VisualRecipe model_;
    double normalization_;
};

} // namespace curved::stormglass
