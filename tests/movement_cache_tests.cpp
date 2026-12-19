#include "sim/world.hpp"
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <numbers>
#include <stdexcept>

namespace {
using namespace curved;
unsigned checks = 0;
void require(bool value, const char *message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}
bool same(h3::Vec a, h3::Vec b) { return a.t == b.t && a.x == b.x && a.y == b.y && a.z == b.z; }
std::unique_ptr<World> quiet(const Catalog &catalog, const Terrain &terrain, std::span<const PropPlacement> props) {
    auto world = std::make_unique<World>(catalog, terrain, false, 96, props, false);
    world->ai = world->combat = false;
    world->reinforce_rate = 0;
    world->set_actor_control_source({});
    return world;
}
void indoor_lifetime(const Catalog &catalog, const Terrain &terrain) {
    const auto &space = terrain.space();
    const auto origin = space.from_fermi(0, 0, 4);
    const std::array props{PropPlacement{"test:cache-room", "Moving room", origin, 0, 1, -1, true, {}, true}};
    auto world = quiet(catalog, terrain, props);
    const auto body = world->objects().front().handle;
    const auto point = space.offset(origin, 0, .2, 0);
    for (unsigned i = 0; i < 40; ++i) require(world->indoors(point), "An exact indoor point remains inside its room");
    require(world->set_prop_enabled(body, false) && !world->indoors(point),
            "Disabling a room must invalidate an exact cached indoor result");
    require(world->set_prop_enabled(body, true) && world->indoors(point),
            "Reenabling the room must invalidate the cached outdoor result");
    const auto moved = space.from_fermi(30, 0, 4);
    require(world->set_prop_pose(body, moved, .7) && !world->indoors(point) &&
                world->indoors(space.offset(moved, 0, .2, 0)),
            "Moving and rotating native geometry must move its indoor result");
    auto replacement = quiet(catalog, terrain, {});
    require(!replacement->indoors(space.offset(moved, 0, .2, 0)),
            "A replacement world must not inherit another world's enclosed point");
    require(world->indoors(space.offset(moved, 0, .2, 0)),
            "Returning to the original world must recover its own geometry result");
}
void crowded_floor(const Catalog &catalog, const Terrain &terrain) {
    const auto &space = terrain.space();
    const auto deck = space.from_fermi(0, 0, 4);
    const std::array props{PropPlacement{"test:cache-deck", "Raised deck", deck}};
    auto fresh = quiet(catalog, terrain, props), cached = quiet(catalog, terrain, props), other = quiet(catalog, terrain, props);
    struct Roster { Handle player; std::vector<Handle> blockers; };
    const auto populate = [&](World &world, bool blockers) {
        const auto at = space.offset(deck, 0, .2, 0);
        Roster roster;
        roster.player = world.spawn("core:swordsman", 0, at);
        require(roster.player && world.teleport(roster.player, at) && world.possess(roster.player),
                "Floor fixture starts a real possessed actor on authored support");
        const double radius = catalog.units.at("core:swordsman").radius;
        for (unsigned i = 0; blockers && i < 6; ++i) {
            const double angle = i * std::numbers::pi / 3.;
            const auto p = space.offset(at, (radius * 2 + .035) * std::cos(angle), 0,
                                            (radius * 2 + .035) * std::sin(angle));
            const auto floor = world.walking_surface(p, at, radius);
            require(floor.has_value(), "The crowd's native floor is admitted");
            const auto blocker = world.spawn("core:swordsman", 0, *floor);
            require(blocker && world.teleport(blocker, *floor), "Crowding uses real validated live bodies");
            roster.blockers.push_back(blocker);
        }
        return roster;
    };
    const auto reference_roster = populate(*fresh, true), cached_roster = populate(*cached, true), unrelated = populate(*other, false);
    const auto start = cached->inspect(cached_roster.player)->position;
    require(fresh->digest() == cached->digest(), "Cached and fresh floor fixtures start with equal native state");
    const auto commands = [&](World &world, const Roster &roster, unsigned tick) {
        world.player_intent({.east = tick < 35 ? 1. : .5, .north = tick < 35 ? 0. : .75});
        if (tick == 60)
            for (unsigned i = 0; i < roster.blockers.size(); ++i)
                require(world.teleport(roster.blockers[i], terrain.surface(space.from_fermi(20 + i * 2., 20))),
                        "Removing blockers uses normal native relocation");
        if (tick == 85) require(world.set_prop_enabled(world.objects().front().handle, false),
                                "The live support is removed through native geometry admission");
    };
    std::vector<std::pair<std::uint64_t, h3::Vec>> replay;
    std::uint64_t fresh_work = 0, reused_work = 0;
    for (unsigned tick = 0; tick < 125; ++tick) {
        // A different live world expires this thread's pure-query memos before
        // each reference step. The comparison replay runs uninterrupted.
        other->player_intent({.east = -.3, .north = .2});
        other->step();
        (void)other->indoors(other->inspect(unrelated.player)->position);
        (void)other->walking_surface(other->inspect(unrelated.player)->position,
                                     other->inspect(unrelated.player)->position,
                                     catalog.units.at("core:swordsman").radius);
        commands(*fresh, reference_roster, tick);
        const auto before = fresh->stats().cpu.support_queries.calls;
        fresh->step();
        fresh_work += fresh->stats().cpu.support_queries.calls - before;
        replay.emplace_back(fresh->digest(), fresh->inspect(reference_roster.player)->position);
    }
    bool fell = false;
    for (unsigned tick = 0; tick < 125; ++tick) {
        commands(*cached, cached_roster, tick);
        const auto before = cached->stats().cpu.support_queries.calls;
        cached->step();
        reused_work += cached->stats().cpu.support_queries.calls - before;
        const auto *actor = cached->inspect(cached_roster.player);
        require(actor && same(actor->position, replay[tick].second) && cached->digest() == replay[tick].first,
                "Every cached tick must preserve the fresh movement, input changes and whole-world replay digest");
        fell |= tick >= 85 && actor->airborne;
    }
    require(space.dist(start, cached->inspect(cached_roster.player)->position) > .5 && fell &&
                !cached->inspect(cached_roster.player)->airborne,
            "The actor must move after live bodies clear, fall after support removal and land physically");
    const bool disabled = std::getenv("CURVED_DISABLE_SURFACE_MOVE_CACHE") ||
                          std::getenv("CURVED_DISABLE_TERRAIN_MOVE_CACHE");
    require(disabled ? reused_work == fresh_work : reused_work < fresh_work,
            "Floor-result reuse must reduce actual support queries while the diagnostic opt-out restores them");
    std::cout << "Authored-floor support queries: fresh=" << fresh_work << " reused=" << reused_work << '\n';
}
void walking_admission(const Catalog &catalog, const Terrain &terrain) {
    const auto &space = terrain.space();
    const auto origin = space.from_fermi(0, 0, 4);
    const std::array props{PropPlacement{"test:cache-deck", "Admission deck", origin}};
    auto world = quiet(catalog, terrain, props);
    const auto point = space.offset(origin, 0, .2, 0);
    const double radius = catalog.units.at("core:swordsman").radius;
    bool proof = false;
    const auto first = world->walking_surface(point, point, radius, &proof);
    require(first && proof, "Complete walking admission returns the actual authored floor and static proof");
    proof = false;
    const auto repeated = world->walking_surface(point, point, radius, &proof);
    require(repeated && same(*first, *repeated) && proof,
            "A reused admission returns the exact native point and its static-clearance proof");
    const std::vector<const WorldObject *> restricted;
    proof = true;
    require(!world->walking_surface(point, point, radius, &proof, &restricted) && !proof,
            "An explicitly restricted candidate list must not borrow the complete floor result");
    proof = true;
    require(!world->walking_surface(point, terrain.surface(point), radius, &proof) && !proof,
            "A changed previous height must use its own physical rise admission");
    require(world->walking_surface(point, point, radius, &proof) && proof,
            "Restricted and failed admissions must not poison the original complete result");
}
void sight_lifetime(const Catalog &catalog, const Terrain &terrain) {
    const auto &space = terrain.space();
    const std::array props{PropPlacement{"test:cache-wall", "Moving wall", space.from_fermi(0, 0, 2),
                                        0, 1, -1, true, {}, true}};
    auto world = quiet(catalog, terrain, props);
    const auto wall = world->objects().front().handle;
    const auto from = space.from_fermi(-3, 0, 3.5), to = space.from_fermi(3, 0, 3.5);
    require(!world->visible_at(from, to), "The initial native ray meets the actual wall");
    const auto narrow = world->queries().structure_narrow;
    for (unsigned i = 0; i < 30; ++i)
        require(!world->visible_at(from, to), "Repeated structure rays retain the blocked result");
    require(std::getenv("CURVED_DISABLE_STRUCTURE_SIGHT_CACHE") ? world->queries().structure_narrow > narrow :
                                                                 world->queries().structure_narrow == narrow,
            "Exact static rays reuse narrow work and the opt-out restores the complete trace");
    require(world->visible_at(from, to, wall) && !world->visible_at(from, to),
            "A different ignored identity must not borrow the previous ray verdict");
    require(world->set_prop_enabled(wall, false) && world->visible_at(from, to),
            "Disabling the wall must immediately invalidate a blocked sight result");
    require(world->set_prop_enabled(wall, true) && !world->visible_at(from, to),
            "Restoring the wall must immediately invalidate a clear sight result");
    require(world->set_prop_pose(wall, space.from_fermi(20, 0, 2), .5) && world->visible_at(from, to),
            "A moving native wall must stop blocking its old ray");
    auto replacement = quiet(catalog, terrain, props);
    require(!replacement->visible_at(from, to) && world->visible_at(from, to),
            "Interleaved worlds must retain their independent geometry and sight results");
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2) throw std::runtime_error("Expected project root");
        auto catalog = load_catalog(std::filesystem::path(argv[1]) / "assets", {});
        VisualRecipe deck;
        deck.id = "test:cache-deck";
        deck.parts.push_back({Primitive::Box, {0, 0, 0}, {12, .4f, 12}, {.4f, .3f, .2f}});
        deck.parts.front().solid = deck.parts.front().walkable = true;
        deck.interiors.push_back({{0, 2, 0}, {12, 4, 12}});
        catalog.visuals.emplace(deck.id, deck);
        auto room = deck;
        room.id = "test:cache-room";
        room.parts.front().solid = room.parts.front().walkable = false;
        catalog.visuals.emplace(room.id, room);
        VisualRecipe wall;
        wall.id = "test:cache-wall";
        wall.parts.push_back({Primitive::Box, {0, 2, 0}, {.5f, 4, 8}, {.4f, .4f, .4f}});
        wall.parts.front().solid = true;
        catalog.visuals.emplace(wall.id, wall);
        for (const auto geometry : {h3::Geometry::Flat, h3::Geometry::Hyperbolic}) {
            MapRecipe recipe{.id = "test:movement-cache", .radius = 68, .relief = 0};
            recipe.geometry = geometry;
            recipe.curvature_radius = 96;
            recipe.generate_scenery = false;
            recipe.layout = TerrainLayout{.height = +[](double, double) { return 2.; },
                                          .trail = +[](double, double) { return 0.; }};
            Terrain terrain(recipe, 92217);
            indoor_lifetime(catalog, terrain);
            crowded_floor(catalog, terrain);
            walking_admission(catalog, terrain);
            sight_lifetime(catalog, terrain);
        }
        std::cout << "PASS native movement and indoor cache lifetime (" << checks << " checks)\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL movement cache: " << error.what() << '\n';
        return 1;
    }
}
