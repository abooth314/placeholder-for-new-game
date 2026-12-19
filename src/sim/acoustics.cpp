#include "sim/world.hpp"
#include <cmath>

namespace curved {
void World::sound(std::string_view cue, h3::Vec position, float gain, float delay, float offset, float duration) {
    if (!fast_forward_ && sounds_.size() < limits::events)
        sounds_.push_back({cue, position, gain, delay, offset, duration});
}
AcousticMaterial World::ground_material(h3::Vec position) const {
    using M = AcousticMaterial;
    const auto surface = terrain_.sample(position);
    if (terrain_.underground(position))
        return M::Crypt;
    if (surface.bridge)
        return M::Bridge;
    if (surface.water)
        return M::Water;
    if (terrain_.recipe().rivers && surface.height < terrain_.flood_line() + .33)
        return M::Mud;
    if (surface.road)
        return M::Road;
    return M::Grass;
}
std::optional<AcousticFooting> World::authored_footing(h3::Vec position) const {
    const auto &space = terrain_.space();
    const double height = space.height(position);
    std::optional<AcousticFooting> result;
    double tolerance = .32;
    for (const auto *object : structures_.query(position, .2))
        if (object->enabled && !object->walk_surfaces.empty())
            for (const auto &support : structure_support_samples(*object, space, position)) {
                const double distance = std::abs(space.height(support.point) - height);
                if (distance <= tolerance) {
                    tolerance = distance;
                    result = AcousticFooting{support.point, object->walk_surfaces[support.surface].material, object,
                                             support.normal, support.surface};
                }
            }
    return result;
}
AcousticFooting World::acoustic_footing(h3::Vec position) const {
    using M = AcousticMaterial;
    const auto &space = terrain_.space();
    const auto ground = ground_material(position);
    const auto surface = terrain_.surface(position);
    const double ground_delta = std::abs(space.height(surface) - space.height(position));
    const AcousticFooting result{ground_delta <= .32 && !terrain_.ground_hole(position) ? surface : position, ground};
    if (ground == M::Bridge && ground_delta <= .32)
        return result;
    if (const auto authored = authored_footing(position))
        return *authored;
    if (ground != M::Grass)
        return result;
    const auto near = [&](h3::Vec p, double metres) {
        return space.distance_key(p, position) < space.distance_limit(metres);
    };
    for (const auto &fort : fortresses_)
        if (fort.ruined && near(fort.position, 7))
            return {result.point, M::Rubble};
    for (const auto *object : structures_.query(position, 3))
        if (object->base.starts_with("core:tree") && near(object->position, 3.4))
            return {result.point, M::Leaves};
    return result;
}
} // namespace curved
