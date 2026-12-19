#include "content/catalog.hpp"
#include "sim/animals.hpp"
#include "sim/weapon.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace curved;
namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

Handle find_animal(const World &world, std::string_view base) {
    for (const auto handle : world.actors())
        if (world.inspect(handle)->base == base)
            return handle;
    return {};
}

void animals_on_hollow_moor(Catalog catalog, const Terrain &terrain) {
    catalog.scenario.starting_per_faction = 0;
    auto world = std::make_unique<World>(catalog, terrain);
    world->reinforce_rate = 0;
    const auto &h = terrain.space();
    const auto bat = find_animal(*world, "core:bat"), spider = find_animal(*world, "core:spider");
    const auto horse = find_animal(*world, "core:mount");
    require(bat && spider && horse && world->population() == 0,
            "Hollow Moor places live bats, cave spiders and tethered horses outside the army quota");
    require(world->object(horse)->kind == ObjectKind::Actor && world->inspect(horse)->faction == -1 &&
                world->inspect(bat)->airborne && terrain.underground(world->inspect(spider)->position),
            "tethered horses are neutral actors and the other animals begin on their native flight and floor");
    const auto bat_from = world->inspect(bat)->position, spider_from = world->inspect(spider)->position;
    for (int step = 0; step < 21; ++step)
        world->step();
    require(h.dist(bat_from, world->inspect(bat)->position) > .6 &&
                h.dist(spider_from, world->inspect(spider)->position) > .25 &&
                world->supported(world->inspect(spider)->position, .27),
            "wingbeats and skittering have moving simulation positions");
}

void animal_lifetimes(const Catalog &catalog) {
    auto recipe = catalog.maps.front();
    recipe.geometry = h3::Geometry::Flat;
    recipe.rivers = 0;
    recipe.relief = 0;
    recipe.generate_scenery = false;
    const Terrain terrain(recipe, 8147);
    auto world = std::make_unique<World>(catalog, terrain, false, 5);
    world->ai = false;
    world->reinforce_rate = 0;
    require(world->set_relation(0, 1, 0, true), "normal neutral diplomacy is active for the fixture");
    const auto &h = terrain.space();
    const auto at = [&](double x, double z) { return terrain.surface(h.from_fermi(x, z)); };
    const std::array homes{at(0, 2.05), h.offset(at(6, 10), 0, 2.6, 0), at(-5, 5)};
    constexpr std::array bases{"core:spider", "core:bat", "core:mount"};
    std::array<Handle, 3> animals{};
    for (unsigned i = 0; i < bases.size(); ++i) {
        require(world->add_animal(bases[i], homes[i], 0, i == 2 ? 1 : -1), "fixture habitat is admitted");
        animals[i] = find_animal(*world, bases[i]);
        require(animals[i] && world->object(animals[i])->health > 0, "animal starts as a live damageable actor");
    }
    const auto sword = world->spawn("core:swordsman", 0, at(0, 0));
    const auto bow = world->spawn("core:archer", 0, at(6, 0));
    const auto neutral = world->spawn("core:swordsman", 1, at(-8, 5));
    require(sword && bow && neutral && world->population() == 3, "animal sites use an independent actor allowance");
    require(!world->damage_actor(neutral, 1000, 0), "ordinary neutral soldiers retain diplomacy protection");
    require(world->set_value(sword, Value::DamageMultiplier, 20), "fixture sword can kill in one native contact");
    const auto advance = [&](unsigned steps) {
        for (unsigned tick = 0; tick < steps; ++tick)
            world->step();
    };
    advance(17);
    require(world->possess(sword), "player can wield the fixture sword");
    const auto *spider = world->inspect(animals[0]);
    const auto &spider_def = *catalog.units.at(spider->base).animal;
    const auto eye = h.offset(world->inspect(sword)->position, 0, character_eye_height, 0);
    const auto center = animal_body_center(h, spider_def, spider->position, spider->yaw);
    const auto aim = h.log(eye, h.offset(center, 0, .6 * spider_def.body_radii[1], 0));
    const auto frame = h.frame(eye);
    PlayerIntent input{};
    input.facing = true;
    input.facing_yaw = std::atan2(h.dot(aim, frame.east), h.dot(aim, frame.north));
    input.facing_pitch = std::asin(h.dot(aim, frame.up) / h.norm(aim));
    world->player_intent(input);
    advance(1);
    require(world->weapon_aim().target == animals[0] && world->weapon_aim().contact == AimContact::Neutral,
            "the player reticle recognizes a neutral animal at its real height");
    input.primary = true;
    world->player_intent(input);
    advance(1);
    input.primary = false;
    world->player_intent(input);
    require(world->use_primary(bow, animals[1]), "native arrows can be aimed at an airborne neutral bat");
    advance(45);
    require(!world->inspect(animals[0]) && world->stats().blade_contacts == 1,
            "the blade physically kills the neutral spider");
    require(!world->inspect(animals[1]), "the arrow physically kills the neutral bat");
    require(world->teleport(sword, at(-5, 3)) && world->use_primary(sword, animals[2]),
            "native blade also reaches a neutral stable horse");
    advance(22);
    require(!world->inspect(animals[2]) && world->stats().blade_contacts == 2 &&
                world->factions()[0].kills == 0 && world->factions()[1].alive == 1,
            "the horse dies without scoring an army kill");
    for (unsigned i = 0; i < bases.size(); ++i) {
        const auto &definition = *catalog.units.at(bases[i]).animal;
        require(std::ranges::count_if(world->sounds(), [&](const auto &event) {
                    return event.cue == definition.death_sound;
                }) == 1, "each animal emits its own spatial death sound once");
        const auto corpse = std::ranges::find_if(world->corpses(), [&](const auto &body) {
            return body.ref == animals[i].ref;
        });
        require(corpse != world->corpses().end() && corpse->animal_ground && !corpse->ragdoll,
                "each dead animal publishes an animated corpse and a native landing");
        if (definition.motion == AnimalMotion::Fly)
            require(h.height(corpse->position) - h.height(*corpse->animal_ground) > 2,
                    "the dead bat falls to the surface below");
    }
    require(world->teleport(sword, homes[2]), "a character can occupy the fallen horse's home");
    advance(1050);
    require(find_animal(*world, bases[1]) && !find_animal(*world, bases[0]) && !find_animal(*world, bases[2]),
            "the bat returns on its own timer while the spider and horse remain dead");
    advance(820);
    require(find_animal(*world, bases[0]) && !find_animal(*world, bases[2]),
            "the spider returns and the occupied horse site defers spawning");
    require(world->teleport(sword, at(-5, 3)), "moving the character clears the respawn site");
    advance(35);
    for (unsigned i = 0; i < bases.size(); ++i) {
        const auto replacement = find_animal(*world, bases[i]);
        const auto info = world->object(replacement);
        require(replacement && replacement != animals[i] && !world->resolve(animals[i].ref) && info &&
                    info->health == info->max_health && h.dist(info->position, homes[i]) < .05,
                "the replacement animal starts at home with full health and a fresh lifetime");
    }
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected project root");
        const std::filesystem::path root = argv[1];
        const auto catalog = load_catalog(root / "assets", root / "user");
        const auto moor = std::ranges::find_if(catalog.maps, [](const auto &map) {
            return map.id == "core:hollow_moor";
        });
        require(moor != catalog.maps.end(), "Hollow Moor is available");
        animals_on_hollow_moor(catalog, Terrain(*moor, 8147, 48.));
        animal_lifetimes(catalog);
        std::cout << "PASS animal placement, combat and respawns\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL animals: " << error.what() << '\n';
        return 1;
    }
}
