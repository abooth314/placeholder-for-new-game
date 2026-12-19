#pragma once

#include "content/catalog.hpp"
#include "modes/saltwake/scale.hpp"
#include <array>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curved::saltwake {

using V = std::array<float, 3>;
using F = Finish;
using A = AcousticMaterial;
inline V xyz(double x, double y, double z) { return {float(x), float(y), float(z)}; }

inline constexpr V slate{.24f, .29f, .32f}, mortar{.61f, .64f, .57f}, coal{.16f, .20f, .21f};
inline constexpr V copper{.72f, .39f, .22f}, patina{.27f, .56f, .50f}, oak{.39f, .28f, .19f};
inline constexpr V cream{.77f, .75f, .63f}, linen{.83f, .79f, .62f}, amber{1.f, .63f, .27f};

class Recipe {
  public:
    explicit Recipe(std::string_view name) : visual_{.id = "saltwake:" + std::string(name), .parts = {}, .surfaces = {}} {}

    PartRecipe &part(Primitive kind, V p, V size, V color, F finish = F::Plain, bool solid = false,
                     A material = A::Stone) {
        return visual_.parts.emplace_back(PartRecipe{.primitive = kind, .center = p, .size = size,
            .color = color, .solid = solid, .material = material, .finish = finish == F::Candle ? F::Plain : finish});
    }
    PartRecipe &box(V p, V size, V color, F finish = F::Plain, bool solid = false, A material = A::Stone) {
        return part(Primitive::Box, p, size, color, finish, solid, material);
    }
    void wall(V p, V size, V color = slate, F finish = F::Masonry, A material = A::Stone) {
        box(p, size, color, finish, true, material);
    }
    void slab(double x, double top, double z, double width, double length, double thickness, V color,
              F finish = F::Setts, A material = A::Paving) {
        box(xyz(x, top - thickness * .5, z), xyz(width, thickness, length), color, finish, true, material).walkable = true;
    }
    void ramp(double x, double width, double z0, double y0, double z1, double y1, V color,
              F finish = F::Boards, A material = A::Stairs) {
        const double slope = (y1 - y0) / (z1 - z0);
        const auto center = xyz(x, (y0 + y1) * .5, (z0 + z1) * .5);
        const auto size = xyz(width, .32, std::abs(z1 - z0));
        auto &deck = box(xyz(center[0], center[1] - .16, center[2]), size, color, finish, false, material);
        deck.rise_z = {float(slope), float(slope)};
        visual_.surfaces.push_back({center, size, 0., slope, material});
        const unsigned steps = std::max(1U, unsigned(std::ceil(std::abs(y1-y0)/(.19/world_scale))));
        for (unsigned i=0;i<steps;++i) {
            const double t=(i+.5)/steps;
            box(xyz(x,std::lerp(y0,y1,t)-.13,std::lerp(z0,z1,t)),
                xyz(width,.24,std::abs(z1-z0)/steps),color,finish,true,material);
        }
        route({x, y0, z0});
        route({x, y1, z1});
    }
    void rail(V p, V size, V color = coal) { wall(p, size, color, F::Plain, A::Rail); }
    void ramp_x(double z,double width,double x0,double y0,double x1,double y1,V color,
                F finish=F::Boards,A material=A::Stairs) {
        const double slope=(y1-y0)/(x1-x0);
        const auto center=xyz((x0+x1)*.5,(y0+y1)*.5,z),size=xyz(std::abs(x1-x0),.32,width);
        auto &deck=box(xyz(center[0],center[1]-.16,center[2]),size,color,finish,false,material);
        deck.rise_x={float(slope),float(slope)};visual_.surfaces.push_back({center,size,slope,0.,material});
        const unsigned steps=std::max(1U,unsigned(std::ceil(std::abs(y1-y0)/(.19/world_scale))));
        for(unsigned i=0;i<steps;++i) {
            const double t=(i+.5)/steps;
            box(xyz(std::lerp(x0,x1,t),std::lerp(y0,y1,t)-.13,z),
                xyz(std::abs(x1-x0)/steps,.24,width),color,finish,true,material);
        }
        route({x0,y0,z});route({x1,y1,z});
    }
    PartRecipe &cone(V p, double radius, double height, double tip, V color, int sides = 8,
              F finish = F::Plain, bool solid = false) {
        auto &result = part(Primitive::Cone, p, xyz(radius, height, std::max(.005,tip)), color, finish, solid);
        result.sides = sides;
        return result;
    }
    void roof(V p, V size, V color, V gable = mortar) {
        auto &r = part(Primitive::Roof, p, size, color, F::Shingles, true);
        r.gable_color = gable;
        r.gable_finish = F::Masonry;
    }
    void beam(V a, V b, double radius, V color, F finish = F::Plain, int sides = 6) {
        auto &p = part(Primitive::Beam, a, xyz(radius, .03, .03), color, finish);
        p.end = b;
        p.sides = sides;
    }
    void rock(V p, V radius, V color, int sides = 7, bool solid = false) {
        part(Primitive::Ellipsoid, p, radius, color, F::Mineral, solid, A::Rubble).sides = sides;
    }
    void triangle(V a, V b, V c, V color, F finish = F::Weave, float tint = 0.f) {
        auto &p = part(Primitive::Triangle, a, {.01f, .01f, .01f}, color, finish);
        p.end = b;
        p.tip = c;
        p.tint = tint;
    }
    void room(V center, V size) { visual_.interiors.push_back({center, size}); }
    void route(std::array<double, 3> p) { visual_.route_points.push_back(p); }
    void light(V center, V color = amber, float radius = 6.5f) {
        visual_.lights.push_back({center, color, std::clamp(radius,1.f,14.f), .69f, .08f, VisualRecipe::Light::Emitter::Lantern});
    }
    void glow(V center, V color, float radius, float intensity) {
        visual_.lights.push_back({center, color, std::clamp(radius,1.f,14.f), intensity, 0.f, VisualRecipe::Light::Emitter::None});
    }
    void scale(double factor) {
        const auto point=[&](auto &p){for(auto &v:p)v*=factor;};
        for(auto &part:visual_.parts){point(part.center);point(part.size);point(part.end);point(part.tip);}
        for(auto &surface:visual_.surfaces){point(surface.center);point(surface.size);}
        for(auto &room:visual_.interiors){point(room.center);point(room.size);}
        for(auto &route:visual_.route_points)point(route);
        for(auto &light:visual_.lights){point(light.center);light.radius*=factor;}
    }
    void put(Catalog &catalog) {
        const auto id = visual_.id;
        if (catalog.visuals.contains(id)) return; // Installed editable JSON is authoritative.
        if (!landscape_authoring()) throw std::runtime_error("Missing prepared landscape visual " + id);
        if (!catalog.visuals.try_emplace(id, std::move(visual_)).second)
            throw std::logic_error("Duplicate visual " + id);
    }

  private:
    VisualRecipe visual_;
};

} // namespace curved::saltwake
