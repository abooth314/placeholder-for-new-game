#include "modes/saltwake/arsenal.hpp"
#include "modes/saltwake/vehicle_scale.hpp"
#include "modes/saltwake/recipe.hpp"
#include "modes/saltwake/ship_art.hpp"
#include "modes/saltwake/equipment_art.hpp"
#include "modes/saltwake/coast.hpp"
#include "modes/saltwake/fort_recipes.hpp"
#include "modes/saltwake/industry.hpp"

namespace curved::saltwake {
namespace {

void define_rig(Catalog &catalog, unsigned i) {
    const auto &spec = arsenal[i];
    author_equipment(catalog,RigKind(i));

    const auto id = "saltwake:" + std::string(spec.asset);
    if (catalog.attacks.contains(id + "_shot") && catalog.units.contains(id)) return;
    if (!landscape_authoring()) throw std::runtime_error("Missing prepared landscape arsenal " + id);
    auto attack = catalog.attacks.at("core:stone");
    attack.id = id + "_shot";
    attack.damage = spec.damage;
    attack.range = spec.range;
    attack.minimum_range = spec.minimum;
    attack.cooldown = spec.cooldown;
    attack.building_multiplier = spec.structure;
    attack.arc = spec.arc;
    attack.trajectory = spec.arc == 0 ? Trajectory::Geodesic : Trajectory::Arc;
    attack.flight_speed = spec.arc == 0 ? 41. : 24.;
    attack.sound = "saltwake:ordnance";
    attack.splash = i == SiegeEngine ? .55 : i == Catapult ? 3.7 : 2.9;
    catalog.attacks.emplace(attack.id, attack);

    auto unit = catalog.units.at("core:catapult");
    unit.id = id;
    unit.name = spec.name;
    unit.appearance = id;
    unit.attack = attack.id;
    unit.pose_art.clear();
    unit.rigged = false;
    unit.health = spec.health;
    unit.speed = spec.speed;
    unit.radius = vehicle_body_radius[i]>0?vehicle_body_radius[i]:spec.body;
    catalog.units.emplace(id, std::move(unit));
}

void author_arsenal(Catalog &catalog) {
    if (!landscape_authoring()) return;
    author_alliance_ship(catalog);author_horde_ship(catalog);
    author_powder(catalog);
    for (unsigned i = 0; i < RigCount; ++i)
        define_rig(catalog, i);

    if (catalog.units.contains("saltwake:commander")) return;
    if (!landscape_authoring()) throw std::runtime_error("Missing prepared landscape commander");

    auto command = catalog.units.at("core:oathkeeper");
    command.id = "saltwake:commander";
    command.name = "Garrison Commander";
    command.health = 480;
    command.speed = 3.12;
    command.health_regen = .004;
    command.mount.clear();
    command.menu = command.discover = command.reinforce = false;
    catalog.units.emplace(command.id, std::move(command));
}
} // namespace

void author_catalog_art(Catalog &catalog) {
    LandscapeEvaluation scope(catalog.landscape_content);
    author_arsenal(catalog);
    author_alliance_headquarters(catalog);
    author_horde_headquarters(catalog);
    author_workshop(catalog);
    author_coast(catalog);
    author_dock_ship(catalog);
    author_industrial_scenery(catalog);
    author_hangar(catalog);
    author_refinery(catalog);
}

} // namespace curved::saltwake
