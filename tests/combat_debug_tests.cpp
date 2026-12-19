#include "app/runtime.hpp"
#include "app/combat_gpu.hpp"
#include "ai/combat_learner.hpp"
#include "ui/combat_inspector.hpp"
#include "ui/combat_request_debug.hpp"
#include "ui/combat_target_debug.hpp"
#include "ui/native_debug_draw.hpp"
#include "ui/ui.hpp"
#include "ui/combat_signal.hpp"
#include "ui/combat_input_help.hpp"
#include <imgui_internal.h>
#include <imgui_impl_opengl3.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <numbers>
#include <stdexcept>

using namespace curved;
namespace fs = std::filesystem;
namespace {
unsigned assertions = 0;
void require(bool condition, const char *message) {
    ++assertions;
    if (!condition)
        throw std::runtime_error(message);
}
void near(double actual, double expected, double tolerance, const char *message) {
    require(std::isfinite(actual) && std::abs(actual - expected) <= tolerance, message);
}

void native_geometry() {
    for (const auto metric : {h3::Geometry::Hyperbolic, h3::Geometry::Spherical, h3::Geometry::Flat}) {
        const h3::Space space(48, metric);
        // An off-center, raised actor catches accidental origin/chart-plane circles.
        const auto feet = space.from_fermi(26, -17, 6.5);
        const auto ring = native_debug_foot_ring(space, feet, .8);
        require(ring.size() == 65, "feet ring has a bounded closed native sampling");
        near(space.dist(ring.front(), ring.back()), 0, 1e-7, "native feet ring closes");
        for (const auto point : ring) {
            require(space.valid(point), "feet ring contains valid native points");
            near(space.height(point), 6.525, 1e-8, "feet ring follows the actor's physical normal height");
            near(space.dist(space.ground(feet), space.ground(point)), .8 / space.normal_scale(feet), 1e-7,
                 "ring radius uses local physical metres on the lifted native surface");
        }
        const auto from = space.from_fermi(-8, -16), to = space.from_fermi(21, 19);
        const auto side = native_debug_geodesic(space, from, to);
        const double length = space.dist(from, to);
        require(side.size() > 3 && side.size() <= 513, "native side sampling is bounded and physically subdivided");
        for (std::size_t i = 0; i < side.size(); ++i) {
            near(space.height(side[i]), 0, 1e-8, "ground side join stays on the native ground slice");
            near(space.dist(from, side[i]) + space.dist(side[i], to), length, 2e-7,
                 "every side point lies on the actual ground geodesic");
        }
    }
}

void signal_contracts() {
    using namespace combat_ai;
    require(bot_ui::signal(2, -3) == "2 - 3i" && bot_ui::signal(2, 3) == "2 + 3i",
            "rectangular input formatting preserves both components and readable signs");
    require(bot_ui::signal(0, -1, bot_ui::Form::Polar).find("-90.0°") != std::string::npos &&
                bot_ui::signal(0, .5f, bot_ui::Form::Polar).find("+90.0°") != std::string::npos,
            "polar inputs report magnitude and correctly signed degrees");
    require(bot_ui::signal(.5f) == "0.5", "scalar inputs remain scalars");
    for (unsigned slot = 0; slot < observed_contact_count; ++slot)
        require(focus_contact(bot_ui::focus_option(slot)) == slot,
                "numerical UI order preserves every trained target-output index");
    require(bot_ui::contact(0, 1) == "Friendly 01" && bot_ui::contact(15, -1) == "Enemy 06" &&
                bot_ui::contact(24, 0) == "Neutral 05", "contact descriptions preserve their stable group numbers");
    for (unsigned field = 0; field < RuneHoldRemaining; ++field)
        require(!bot_ui::scalar_info(field).empty(), "every scalar observation has hover information");
    for (unsigned field = 0; field < contact_features; ++field)
        require(!bot_ui::contact_info(field).empty(), "every contact feature has hover information");
    for (unsigned field = MapX; field < TerrainFeatures; ++field) {
        const auto info = bot_ui::terrain_info(field);
        require(!info.first.empty() && !info.second.empty() && info.first != "Reserved terrain input",
                "every native terrain input has a specific label and tooltip");
    }
}

void search_wire_geometry() {
    using namespace combat_ai;
    for (const auto metric : {h3::Geometry::Hyperbolic, h3::Geometry::Spherical, h3::Geometry::Flat}) {
        const h3::Space space(48, metric);
        for (const double near_radius : {0., 8.})
            for (const auto widths : {std::array{.45, .95}, std::array{2.2, 2.6},
                                     std::array{std::numbers::pi, std::numbers::pi}, std::array{0., 0.},
                                     std::array{.05, std::numbers::pi}}) {
                SearchVolume volume;
                volume.min_radius = near_radius;
                volume.max_radius = 22;
                volume.near_half_width = widths[0];
                volume.far_half_width = widths[1];
                volume.direction = std::polar(1., .65);
                volume.min_height = -2;
                volume.max_height = 5;
                const auto geometry = prepare_search_geometry(space, space.from_fermi(20, -14, 3), .4, volume);
                const auto wire = combat_search_wire(space, geometry);
                require(!wire.lower.empty() && wire.lower.size() == wire.upper.size(), "search wire has paired lower and upper curves");
                if (widths[0] == std::numbers::pi && widths[1] == std::numbers::pi)
                    require(wire.lower.size() == (near_radius > 0 ? 2U : 1U), "full-circle volume has no artificial radial seam walls");
                for (const auto *bound : {&wire.lower, &wire.upper})
                    for (const auto &curve : *bound)
                        for (const auto point : curve) {
                            require(space.valid(point), "search wire contains valid native points");
                            near(space.height(point), 3 + (bound == &wire.lower ? -2. : 5.), 2e-8,
                                 "search boundary stays on its requested normal-height surface");
                            require(search_contains(space, geometry, point), "wireframe points lie on the actual simulation search boundary");
                        }
                for (const auto &strut : wire.uprights) {
                    near(space.height(strut.front()), geometry.origin_height + geometry.volume.min_height, 2e-8,
                         "volume strut starts exactly on its lower height bound");
                    near(space.height(strut.back()), geometry.origin_height + geometry.volume.max_height, 2e-8,
                         "volume strut ends exactly on its upper height bound");
                    const auto base = space.ground(strut.front());
                    for (const auto point : strut)
                        near(space.dist(space.ground(point), base), 0., 2e-7, "every strut follows the native normal through one ground anchor");
                }
                const bool full_disk = geometry.volume.min_radius < 1e-7 && geometry.volume.far_half_width >= std::numbers::pi - 1e-7;
                if (!full_disk)
                    for (const auto corner : {geometry.near_left, geometry.near_right, geometry.far_left, geometry.far_right})
                        require(std::ranges::any_of(wire.uprights, [&](const auto &strut) {
                            return space.dist(strut.front(), space.lift(corner, geometry.origin_height + geometry.volume.min_height)) < 2e-7 &&
                                   space.dist(strut.back(), space.lift(corner, geometry.origin_height + geometry.volume.max_height)) < 2e-7;
                        }), "matching lower and upper native corners have a continuous connecting strut");
                if (near_radius > 0 && widths[0] != std::numbers::pi) {
                    const auto &side = wire.lower[2];
                    const auto first = space.ground(side.front()), last = space.ground(side.back());
                    const auto length = space.dist(first, last);
                    for (const auto point : side)
                        near(space.dist(first, space.ground(point)) + space.dist(space.ground(point), last), length, 2e-7,
                             "elevated volume sides follow lifted ground geodesics");
                }
            }
    }
    // Recorded crash reproduction: a 500 m request from off-center places
    // the far upper corner just inside the hyperboloid's numerical limit.
    const h3::Space bounded(48);
    const auto edge_geometry = prepare_search_geometry(bounded, bounded.point(80., 0., 1.), std::numbers::pi / 2 + 1.,
        SearchVolume{.max_radius = 500., .far_half_width = 1., .min_height = -30., .max_height = 35.});
    const auto edge_wire = combat_search_wire(bounded, edge_geometry);
    require(edge_wire.lower.size() == 3 && edge_wire.upper.size() == 3 && !edge_wire.uprights.empty(),
            "the wide hyperbolic sweep retains both bounds, sides and uprights");
    for (const auto *curves : {&edge_wire.lower, &edge_wire.upper, &edge_wire.uprights})
        for (const auto &curve : *curves)
            for (const auto point : curve)
                require(bounded.valid(point), "all samples in the wide hyperbolic sweep are representable");
    for (const auto &strut : edge_wire.uprights)
        for (std::size_t i = 0; i < strut.size(); ++i)
            near(bounded.height(strut[i]), std::lerp(-29., 36., static_cast<double>(i) / (strut.size() - 1)), 2e-8,
                 "near-limit uprights follow their normal at a constant physical rate");

    // The supported small sphere clips default height bounds close to its two
    // normal poles. Drawing those bounds must not choose an antipodal log.
    const h3::Space small_sphere(20, h3::Geometry::Spherical);
    const auto polar_geometry = prepare_search_geometry(small_sphere, small_sphere.from_fermi(8, -5, 2), .2,
                                                        decode_search_controls(default_search_controls));
    const auto polar_wire = combat_search_wire(small_sphere, polar_geometry);
    for (const auto *curves : {&polar_wire.lower, &polar_wire.upper, &polar_wire.uprights})
        for (const auto &curve : *curves)
            for (const auto point : curve)
                require(small_sphere.valid(point), "search wire remains valid at the small sphere's clamped normal-height bounds");
    auto beyond_pole = decode_search_controls(default_search_controls);
    beyond_pole.min_height = beyond_pole.max_height = 60;
    const auto empty_geometry = prepare_search_geometry(small_sphere, polar_geometry.origin, .2, beyond_pole);
    const auto empty_wire = combat_search_wire(small_sphere, empty_geometry);
    require(empty_wire.lower.empty() && empty_wire.upper.empty() && empty_wire.uprights.empty() && empty_wire.bearing.empty(),
            "empty native search above the normal pole does not draw a wrapped or inverted volume");
}

struct Gui {
    Gui() {
        ImGui::CreateContext();
        auto &io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.DisplaySize = {1440, 900};
        io.DeltaTime = 1.f / 60;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        ImFontConfig font;
        font.SizePixels = 26;
        io.Fonts->AddFontDefault(&font);
        require(io.Fonts->Build(), "targeting UI font atlas builds");
        io.Fonts->SetTexID(static_cast<ImTextureID>(1));
        configure_ui_scale(1);
    }
    ~Gui() { ImGui::DestroyContext(); }
};

void native_clipping() {
    Gui gui;
    for (const auto metric : {h3::Geometry::Hyperbolic, h3::Geometry::Spherical, h3::Geometry::Flat}) {
        const h3::Space space(48, metric);
        const auto eye = space.from_fermi(18, -11, 3);
        const auto basis = space.frame(eye);
        const Camera camera{eye, basis.east, basis.up, basis.north, .87, 1440. / 900., space};
        ImGui::NewFrame();
        auto *list = ImGui::GetBackgroundDrawList();
        NativeDebugDraw draw(*list, camera, 1440, 900);
        const auto behind = native_debug_geodesic(space, space.offset(eye, -4, 0, -10), space.offset(eye, 4, 0, -10));
        draw.curve(behind, IM_COL32(100, 200, 255, 255));
        require(list->VtxBuffer.empty(), "native curves behind the eye do not create reflected debug lines");
        const auto crossing = native_debug_geodesic(space, space.offset(eye, -30, 0, 12), space.offset(eye, 30, 0, 12));
        draw.curve(crossing, IM_COL32(100, 200, 255, 255));
        require(!list->VtxBuffer.empty(), "a curve crossing the viewport remains visible when both ends are off screen");
        const auto near_crossing = native_debug_geodesic(space, space.offset(eye, 0, -2, -3), space.offset(eye, 0, 2, 5));
        draw.curve(near_crossing, IM_COL32(100, 200, 255, 255));
        for (const auto &vertex : list->VtxBuffer)
            require(std::isfinite(vertex.pos.x) && std::isfinite(vertex.pos.y) && vertex.pos.x >= -6 &&
                        vertex.pos.x <= 1446 && vertex.pos.y >= -6 && vertex.pos.y <= 906,
                    "native curve clipping retains finite vertices bounded by the viewport and stroke padding");
        ImGui::Render();
    }
}

struct Scene {
    Catalog catalog;
    Terrain terrain;
    std::unique_ptr<World> world;
    Handle observer, other;
    Camera camera;
    explicit Scene(const fs::path &root) : catalog(load_catalog(root / "assets", root / "user")),
                                         terrain(recipe(catalog), 8147),
                                         world(std::make_unique<World>(catalog, terrain, false)) {
        world->ai = false;
        world->reinforce_rate = 0;
        const auto &space = terrain.space();
        observer = world->spawn("core:swordsman", 0, terrain.surface(space.from_fermi(0, 0)));
        other = world->spawn("core:archer", 1, terrain.surface(space.from_fermi(3, 9)), 0., ActorRole::Npc);
        require(observer && other, "targeting UI fixture contains two live actors");
        CameraRig rig;
        rig.focus(space.offset(world->inspect(observer)->position, 0, 1, 14), 46);
        rig.yaw = 0;
        rig.pitch = 1.1;
        camera = rig.view(space, 1440. / 900.);
        camera.projection_offset[0] = .2;
    }
    static MapRecipe recipe(const Catalog &catalog) {
        auto result = catalog.maps.at(0);
        result.relief = 0;
        result.rolling_hills = false;
        result.rivers = false;
        return result;
    }
    void debug_fixture() {
        using namespace combat_ai;
        const auto &space = terrain.space();
        for (unsigned i = 0; i < 90; ++i)
            world->step();
        const auto ally = world->spawn("core:cleric", 0, terrain.surface(space.from_fermi(-5, 7)));
        const auto neutral = world->spawn("core:swordsman", 2, terrain.surface(space.from_fermi(7, 12)));
        const auto visible_hostile = world->spawn("core:swordsman", 1, terrain.surface(space.from_fermi(-5, 18)));
        const auto removed = world->spawn("core:swordsman", 1, terrain.surface(space.from_fermi(8, 17)));
        require(ally && neutral && visible_hostile && removed && world->set_relation(0, 2, 0, true), "debug fixture has allied, neutral and hostile actors");
        // This deterministic presentation fixture writes published records only
        // in the test. Runtime drawing never mutates simulation/perception state.
        auto &actor = *const_cast<Actor *>(world->inspect(observer));
        actor.combat_contacts.resize(observed_contact_count);
        const auto record = [&](unsigned slot, Handle handle, int relation, bool visible) {
            auto &contact = actor.combat_contacts[slot];
            const auto *body = world->inspect(handle);
            contact.ref = handle.ref;
            contact.faction = body->faction;
            contact.relation = relation;
            contact.point = contact.seen_point = body->position;
            contact.first_seen = 15;
            contact.last_seen = contact.sampled = visible ? 80 : 15;
            contact.values[Present] = contact.values[EverSeen] = 1;
            contact.values[Visible] = visible;
            contact.values[Relation] = static_cast<float>(relation);
        };
        record(1, ally, 1, true);
        record(11, other, -1, false);
        record(16, visible_hostile, -1, true);
        record(19, removed, -1, true);
        actor.combat_contacts[19].confirmed_dead = true;
        actor.combat_contacts[19].values[KnownDead] = 1;
        require(world->withdraw_actor(removed) && !world->resolve(removed.ref), "removed physical actor leaves its retained lifetime identity for presentation");
        record(22, neutral, 0, true);
        actor.target = other;
        SearchVolume volume;
        volume.min_radius = 4;
        volume.max_radius = 24;
        volume.near_half_width = .35;
        volume.far_half_width = .85;
        volume.direction = std::polar(1., .17);
        volume.min_height = -.05;
        volume.max_height = 5;
        actor.combat_search.geometry = prepare_search_geometry(space, actor.position, .05, volume);
        actor.combat_search.requested = volume;
        actor.combat_search.sweep_tick = 60;
        actor.combat_search.observation_tick = 80;
        actor.combat_search.decision_tick = 57;
        actor.combat_search.scan_serial = 3;
        actor.combat_search.found = {1, 2, 1};
        actor.combat_search.admitted = {1, 2, 1};
        actor.combat_search.pending = false;
        require(world->teleport(other, terrain.surface(space.from_fermi(1, 17))), "stale physical contact moves independently of its last-seen record");
        require(world->teleport(observer, terrain.surface(space.from_fermi(-2, -1))), "selected AI moves independently of the stored scan origin");
        auto &reply = actor.combat_terrain.emplace();
        reply.request.kind = SenseKind::Route;
        reply.request.geometry_revision = world->geometry_revision();
        reply.tick = 85;
        reply.status = TerrainReply::Ready;
        reply.origin = actor.position;
        for (const auto xy : {std::array{-2., -1.}, std::array{-7., 8.}, std::array{-7., 20.}, std::array{4., 34.}})
            reply.route.push_back(terrain.surface(space.from_fermi(xy[0], xy[1])));
        reply.goal = reply.request.point = reply.route.back();
        double walked = 0;
        unsigned sample = 0;
        for (std::size_t i = 1; i < reply.route.size(); ++i) {
            const double length = space.dist(reply.route[i - 1], reply.route[i]);
            while (sample < path_samples && (2U << sample) <= walked + length) {
                const double fraction = ((2U << sample) - walked) / length;
                reply.path[sample++] = terrain.surface(space.interpolate(space.ground(reply.route[i - 1]), space.ground(reply.route[i]), fraction));
            }
            walked += length;
        }
        reply.length = walked;
        reply.travel_time = walked / 4;
        reply.path[path_samples] = reply.route[1];
        actor.combat_effects_inspection = CombatEffectsInspection{other.ref, 88, true};
    }
};

void selection_and_button(const fs::path &root) {
    Gui gui;
    Scene scene(root);
    scene.debug_fixture();
    CombatInspectorState state;
    const auto frame = [&](Handle selection, bool visible = true) {
        const auto digest = scene.world->digest();
        ImGui::NewFrame();
        draw_combat_inspector(state, *scene.world, selection, visible, scene.camera);
        const auto vertices = ImGui::GetBackgroundDrawList()->VtxBuffer.Size;
        ImGui::Render();
        require(scene.world->digest() == digest, "targeting presentation leaves native simulation and contact state unchanged");
        return vertices;
    };
    require(!state.drawing, "new inspector starts with debug drawing off");
    require(frame(scene.observer) == 0 && !state.drawing, "selecting an AI does not draw or enable debug");
    require(frame(scene.observer) == 0, "repeated selection leaves populated search/contact geometry hidden");
    auto *panel = ImGui::FindWindowByName("Bot decisions");
    require(panel && panel->Active, "selecting a scripted AI also exposes the inspector");
    ImGui::ActivateItemByID(panel->GetID("Debug###TargetingDebug"));
    frame(scene.observer);
    require(state.drawing, "pressing Debug explicitly enables this actor's overlay");
    require(frame(scene.observer) > 0, "enabled debug draws recorded volume and populated contact markers");
    frame(scene.observer);
    require(state.drawing, "unchanged selection retains the user's explicit debug choice");
    ImGui::ActivateItemByID(panel->GetID("Debug###TargetingDebug"));
    frame(scene.observer);
    require(!state.drawing, "pressing Debug again stops drawing");
    ImGui::ActivateItemByID(panel->GetID("Debug###TargetingDebug"));
    frame(scene.observer);
    require(state.drawing, "Debug can be re-enabled before testing a selection change");
    frame(scene.other);
    require(!state.drawing && state.selected == scene.other, "switching to another AI resets the drawing toggle");
    ImGui::ActivateItemByID(panel->GetID("Debug###TargetingDebug"));
    frame(scene.other);
    require(state.drawing, "second AI has an independent explicit enable action");
    frame({});
    require(!state.drawing && !state.selected, "deselection resets drawing");
    frame(scene.other);
    require(!state.drawing, "reselecting the same AI after deselection stays off");
    ImGui::ActivateItemByID(panel->GetID("Debug###TargetingDebug"));
    frame(scene.other);
    require(state.drawing && scene.world->set_ai(scene.other, false), "fixture can disable the inspected actor's AI");
    frame(scene.other);
    require(!state.drawing && !state.selected, "changing the selected actor to non-AI resets debug drawing");
    state.drawing = true;
    auto new_world_handle = scene.other;
    ++new_world_handle.epoch;
    state.select(new_world_handle);
    require(!state.drawing, "world epoch changes invalidate the selection's drawing toggle");
    state.drawing = true;
    ++new_world_handle.generation;
    state.select(new_world_handle);
    require(!state.drawing, "identity generation changes invalidate the drawing toggle");
}

void route_surface_geometry(const fs::path &root) {
    const auto catalog = load_catalog(root / "assets", root / "user");
    for (const auto geometry : {h3::Geometry::Hyperbolic, h3::Geometry::Spherical, h3::Geometry::Flat}) {
        MapRecipe recipe{.id = "test:route_drawing", .radius = 30, .relief = 0};
        recipe.geometry = geometry;
        recipe.curvature_radius = 64;
        recipe.generate_scenery = false;
        recipe.layout = TerrainLayout{.height = +[](double, double) { return 2.; }, .trail = +[](double, double) { return 0.; }};
        Terrain terrain(recipe, 8147, 64);
        const auto &space = terrain.space();
        World world(catalog, terrain, false, 12, std::span<const PropPlacement>{}, false);
        const auto at = [&](double x, double y) { return terrain.surface(space.from_fermi(x, y)); };
        const auto handle = world.spawn("core:swordsman", 0, at(0, 0));
        require(static_cast<bool>(handle), "native surface drawing fixture spawns an observer");
        auto &actor = *const_cast<Actor *>(world.inspect(handle));
        auto &reply = actor.combat_terrain.emplace();
        reply.request.kind = combat_ai::SenseKind::Route;
        reply.request.geometry_revision = world.geometry_revision();
        reply.status = combat_ai::TerrainReply::Ready;
        reply.origin = actor.position;
        reply.route = {at(0, 0), at(-3, 8), at(6, 15)};
        reply.goal = reply.request.point = reply.route.back();
        const auto digest = world.digest();
        const auto drawing = world.combat_route_drawing(handle);
        require(drawing.complete && drawing.points.size() > reply.route.size() * 20,
                "full route drawing contains a dense trace beyond the five policy samples");
        near(space.dist(drawing.points.front(), reply.route.front()), 0, 1e-7, "dense path begins at the recorded solver start");
        near(space.dist(drawing.points.back(), reply.goal), 0, 1e-7, "dense path ends at the resolved native goal");
        for (std::size_t i = 0; i < drawing.points.size(); ++i) {
            require(space.valid(drawing.points[i]) && world.supported(drawing.points[i], .45),
                    "dense route follows native supports in each metric");
            if (i)
                require(space.dist(drawing.points[i - 1], drawing.points[i]) < .35, "dense native route uses sub-metre drawing segments");
        }
        require(std::ranges::any_of(drawing.points, [&](h3::Vec point) { return space.dist(point, reply.route[1]) < 1e-7; }),
                "drawing preserves an actual navigation bend rather than joining sparse policy samples");
        require(world.digest() == digest, "native route tracing leaves simulation outcomes unchanged");
        CombatRequestDebugState state;
        update_combat_request_debug(state, world, actor);
        require(state.route.complete, "presentation cache receives the dense native path");
        ++reply.request.geometry_revision;
        update_combat_request_debug(state, world, actor);
        require(state.route.points.empty(), "stale geometry does not draw a fabricated current route");
        reply.request.geometry_revision = world.geometry_revision();
        reply.status = combat_ai::TerrainReply::Pending;
        update_combat_request_debug(state, world, actor);
        require(state.route.points.empty(), "pending route has endpoint markers without an invented connecting path");
        require(combat_effects_debug_radius(world, actor) > .94 + .3,
                "effects-request ring sits clearly outside ordinary contact and focus rings");
    }
}

void native_perception_integration(const fs::path &root) {
    using namespace combat_ai;
    Gui gui;
    Learner learner(load_profiles(root / "assets/core/combat_ai.lua"), {});
    learner.mode(Mode::Frozen);
    Scene scene(root);
    scene.world->ai = true;
    require(scene.world->set_ai(scene.other, false) && scene.world->set_god(scene.observer, true) &&
                scene.world->set_god(scene.other, true) && scene.world->set_relation(0, 1, -1, true),
            "native perception fixture uses a protected neural observer and a stationary hostile");
    scene.world->attach_combat_ai(&learner);
    CombatInspectorState state;
    const auto frame = [&] {
        ImGui::NewFrame();
        draw_combat_inspector(state, *scene.world, scene.observer, true, scene.camera);
        const auto vertices = ImGui::GetBackgroundDrawList()->VtxBuffer.Size;
        ImGui::Render();
        return vertices;
    };
    frame();
    bool acquired = false;
    for (unsigned tick = 0; tick < 120 && !acquired; ++tick) {
        scene.world->step();
        frame();
        const auto &actor = *scene.world->inspect(scene.observer);
        acquired = actor.combat_search.geometry && actor.combat_search.observation_tick && learner.inspection() &&
            std::ranges::any_of(actor.combat_contacts, [&](const auto &record) {
                return record.ref == scene.other.ref && record.last_seen == actor.combat_search.observation_tick;
            });
    }
    require(acquired, "real native perception publishes a recorded sweep, latest observation tick and retained hostile");
    const auto &actor = *scene.world->inspect(scene.observer);
    const auto digest = scene.world->digest();
    const auto sweep = actor.combat_search.scan_serial;
    auto *panel = ImGui::FindWindowByName("Bot decisions");
    ImGui::ActivateItemByID(panel->GetID("Debug###TargetingDebug"));
    require(frame() > 0 && state.drawing, "the actual Debug button draws a real neural actor's published perception");
    require(scene.world->digest() == digest && actor.combat_search.scan_serial == sweep,
            "debug drawing does not trigger a native scan or change its outcomes");
}

class RequestFixture final : public combat_ai::Compute {
  public:
    unsigned request = 0;
    bool submit_inference(std::span<const combat_ai::ModelBank>, std::span<const combat_ai::NetworkInput>) override { return false; }
    combat_ai::Poll read_inference(std::span<combat_ai::NetworkOutput>) override { return combat_ai::Poll::Failed; }
    bool submit_training(const combat_ai::Weights &, const combat_ai::Weights &, std::span<const combat_ai::Sequence>) override { return false; }
    combat_ai::Poll read_training(combat_ai::Weights &) override { return combat_ai::Poll::Failed; }
    std::string_view device() const override { return "Request visualization fixture"; }
    bool submit_expanded_inference(std::span<const combat_ai::ModelBank>, std::span<const combat_ai::NetworkInput> input,
                                    std::span<const float>, unsigned) override {
        count_ = input.size();
        queued_ = request;
        return true;
    }
    combat_ai::Poll read_expanded_inference(std::span<float> output, std::span<float> trace) override {
        using namespace combat_ai;
        const auto &layout = network_layout(NetworkSize::FullComplexDuel);
        std::ranges::fill(output, 0.f);
        std::ranges::fill(trace, 0.f);
        for (unsigned i = 0; i < count_; ++i) {
            auto row = output.subspan(i * layout.output_words(), layout.output_words());
            row[score_count + 2 * layout.memory_words() + queued_] = 10;
            auto controls = row.begin() + layout.perception_output();
            std::ranges::copy(default_search_controls, controls);
            std::fill_n(controls + search_values, observed_contact_count, 4.f);
        }
        return Poll::Ready;
    }
  private:
    unsigned queued_ = 0, count_ = 0;
};

using NativeRequestCapture = std::function<void(const Catalog &, const Terrain &, World &, Handle, Handle,
                                               std::span<const PropPlacement>)>;

void native_requests_integration(const fs::path &root, const NativeRequestCapture &capture = {}) {
    using namespace combat_ai;
    auto catalog = load_catalog(root / "assets", {});
    VisualRecipe wall{.id = "test:request_route_wall"};
    wall.parts.push_back({.primitive = Primitive::Box, .center = {0, 1.5f, 0}, .size = {8, 3, 1},
                          .color = {.42f, .47f, .51f}, .solid = true});
    catalog.visuals.emplace(wall.id, wall);
    MapRecipe recipe{.id = "test:request_route", .radius = 56, .relief = 0};
    recipe.geometry = h3::Geometry::Flat;
    recipe.generate_scenery = false;
    recipe.layout = TerrainLayout{.height = +[](double, double) { return 2.; }, .trail = +[](double, double) { return 0.; }};
    Terrain terrain(recipe, 8147);
    const auto &space = terrain.space();
    const auto at = [&](double x, double y) { return terrain.surface(space.from_fermi(x, y)); };
    auto backend = std::make_unique<RequestFixture>();
    auto *requests = backend.get();
    Learner learner(load_profiles(root / "assets/core/combat_ai.lua"), {}, std::move(backend), {.weights = WeightSet::GrokfastFullComplexDuel});
    learner.mode(Mode::Frozen);
    const std::array props{PropPlacement{wall.id, "Actual navigation detour", at(0, 10)}};
    World world(catalog, terrain, false, 12, props, false);
    world.reinforce_rate = 0;
    const auto bot = world.spawn("core:archer", 0, at(0, 0), 0.);
    const auto ally = world.spawn("core:swordsman", 0, at(-3, 0), 0., ActorRole::Npc);
    const auto enemy = world.spawn("core:swordsman", 1, at(4, 0), 0., ActorRole::Npc);
    require(bot && ally && enemy && world.set_ai(ally, false) && world.set_ai(enemy, false) && world.set_relation(0, 1, -1, true) &&
                world.set_tactical_order(bot, at(0, 0), 40, 60, true, TacticalOrder::Combat::Adaptive),
            "native request test stages an observer, effect subject and detour obstacle");
    world.attach_combat_ai(&learner);
    world.set_combat_objective(bot, {space.offset(at(0, 36), 0, 3, 0), CombatDuty::Hold});
    const auto until = [&](auto accept, const char *message) {
        for (unsigned i = 0; i < 360 && !accept(); ++i)
            world.step();
        require(accept(), message);
    };
    requests->request = first_terrain_request + terrain_targets + static_cast<unsigned>(TerrainTarget::Objective);
    until([&] {
        const auto &reply = world.inspect(bot)->combat_terrain;
        return reply && reply->request.kind == SenseKind::Route && reply->status == TerrainReply::Ready;
    }, "a real policy Route request completes in the native solver");
    requests->request = 0;
    const auto &reply = *world.inspect(bot)->combat_terrain;
    require(reply.route.size() > 2 && reply.path[0] && reply.path[4] && reply.length > 36,
            "native completion retains solver detour vertices and all five logarithmic model samples");
    near(space.dist(reply.request.point, reply.goal), 3, 1e-7,
         "native route resolves the raised requested endpoint onto its real support floor");
    const auto before = world.digest();
    const auto drawing = world.combat_route_drawing(bot);
    require(drawing.complete && drawing.points.size() > reply.route.size(), "real solver reply yields a full-resolution supported drawing");
    near(space.dist(drawing.points.back(), reply.goal), 0, 1e-7, "real dense solver route reaches its exact resolved endpoint");
    require(world.digest() == before, "drawing the actual solver route does not alter native outcomes");
    requests->request = 1;
    until([&] {
        const auto &inspection = world.inspect(bot)->combat_effects_inspection;
        return inspection && inspection->target == ally.ref && inspection->available;
    }, "native effect inspection publishes the requested actor identity and reply availability");
    requests->request = 0;
    const auto inspection = *world.inspect(bot)->combat_effects_inspection;
    for (unsigned i = 0; i < 9; ++i)
        world.step();
    require(world.inspect(bot)->combat_effects_inspection->target == inspection.target,
            "latest native effects target remains inspectable when subsequent decisions skip sensing");
    if (capture) {
        requests->request = 1 + contacts_per_side;
        until([&] {
            const auto &subject = world.inspect(bot)->combat_effects_inspection;
            return subject && subject->target == enemy.ref && subject->available;
        }, "native screenshot fixture requests the hostile contact's effects");
        requests->request = 0;
        capture(catalog, terrain, world, bot, enemy, props);
    }
}

class SearchFixture final : public combat_ai::Compute {
  public:
    combat_ai::SearchControls search = combat_ai::default_search_controls;
    bool submit_inference(std::span<const combat_ai::ModelBank>, std::span<const combat_ai::NetworkInput>) override { return true; }
    combat_ai::Poll read_inference(std::span<combat_ai::NetworkOutput> output) override {
        for (auto &row : output) {
            row = {};
            row.search = search;
            row.retention.fill(4);
        }
        return combat_ai::Poll::Ready;
    }
    bool submit_training(const combat_ai::Weights &, const combat_ai::Weights &, std::span<const combat_ai::Sequence>) override { return false; }
    combat_ai::Poll read_training(combat_ai::Weights &) override { return combat_ai::Poll::Failed; }
    std::string_view device() const override { return "Native incoming-group capture"; }
};

class MountFixture final : public combat_ai::Compute {
  public:
    unsigned action = combat_ai::mount_action;
    bool submit_inference(std::span<const combat_ai::ModelBank>, std::span<const combat_ai::NetworkInput>) override { return true; }
    combat_ai::Poll read_inference(std::span<combat_ai::NetworkOutput> output) override {
        for (auto &row : output) {
            row = {};
            row.scores[action] = 1;
        }
        return combat_ai::Poll::Ready;
    }
    bool submit_training(const combat_ai::Weights &, const combat_ai::Weights &, std::span<const combat_ai::Sequence>) override { return false; }
    combat_ai::Poll read_training(combat_ai::Weights &) override { return combat_ai::Poll::Failed; }
    std::string_view device() const override { return "Native mount capture"; }
};

void render_complex_inspector(AppRuntime &runtime, const fs::path &root, const fs::path &output) {
    using namespace combat_ai;
    Scene scene(root);
    std::string error;
    auto gpu = make_combat_gpu(error, false, NetworkSize::FullComplex384, false);
    require(gpu != nullptr, "Full Complex inspector render requires the hardware inference backend");
    Learner learner(load_profiles(root / "assets/core/combat_ai.lua"), {}, std::move(gpu), {.weights = WeightSet::GrokfastFullComplex});
    learner.mode(Mode::Frozen);
    struct Detach {
        World &world;
        ~Detach() { world.attach_combat_ai(nullptr); }
    } detach{*scene.world};
    scene.world->ai = true;
    require(scene.world->set_ai(scene.other, false) && scene.world->set_value(scene.observer, Value::MoveSpeed, 0) &&
                scene.world->set_tactical_order(scene.observer, scene.world->inspect(scene.observer)->position, 0, 0, false,
                                               TacticalOrder::Combat::Adaptive), "complex inspector actors use native commands");
    scene.world->attach_combat_ai(&learner);
    learner.inspect_actor(scene.observer.ref);
    scene.world->set_fast_forward(true);
    for (unsigned tick = 0; tick < 90; ++tick) scene.world->step();
    require(learner.inspection() && learner.inspection()->layers.components == 2,
            "inspector capture uses an actual completed Full Complex hardware decision");
    Renderer renderer(scene.catalog, scene.terrain);
    CombatInspectorState state;
    for (const std::string tab : {"Inputs", "Target"}) {
        std::string logged;
        for (unsigned frame = 0; frame < 5; ++frame) {
            runtime.new_frame();
            configure_ui_scale(.8f);
            ImGui::NewFrame();
            renderer.draw(*scene.world, scene.camera, 1440, 900);
            ImGui::LogToBuffer(0);
            draw_combat_inspector(state, *scene.world, scene.observer, true, scene.camera);
            logged = ImGui::GetCurrentContext()->LogBuffer.c_str();
            ImGui::LogFinish();
            auto *panel = ImGui::FindWindowByName("Bot decisions");
            require(panel, "complex inspector panel exists");
            ImGui::SetWindowPos(panel, {25, 15});
            ImGui::SetWindowSize(panel, {750, 865});
            const auto tab_id = ImHashStr(tab.c_str(), 0, panel->GetID("Decision details"));
            if (frame == 0) ImGui::ActivateItemByID(tab_id);
            if (tab == "Inputs")
                panel->StateStorage.SetInt(ImHashStr("Search, heading, mount and water inputs", 0, tab_id), 1);
            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            if (frame == 4)
                Renderer::screenshot(output / (tab == "Inputs" ? "complex-inputs.bmp" : "ordered-targets.bmp"), 1440, 900);
            runtime.swap();
        }
        std::ofstream(output / (tab + ".txt")) << logged;
        if (tab == "Inputs") {
            require(logged.find("Near arc") != std::string::npos && logged.find("Near arc imaginary") == std::string::npos &&
                        logged.find("Visible neutrals in search") != std::string::npos && logged.find("°") != std::string::npos,
                    "rendered complex observations use one row per input and polar degrees, including the three census scalars");
        } else {
            std::size_t after = 0;
            for (unsigned slot = 0; slot < observed_contact_count; ++slot) {
                const auto found = logged.find(bot_ui::slot(slot), after);
                require(found != std::string::npos, "rendered target list contains S01 through S25 in numerical order, including empty slots");
                after = found + 3;
            }
            require(logged.find("Friendly 01") != std::string::npos && logged.find("Neutral 05") != std::string::npos,
                    "rendered contact description column identifies group and slot number");
        }
    }
    ImVec2 hover{1050, 120};
    bool tooltip = false;
    for (unsigned frame = 0; frame < 8; ++frame) {
        runtime.new_frame();
        auto &io = ImGui::GetIO();
        io.DeltaTime = .25f;
        io.AddMousePosEvent(hover.x, hover.y);
        ImGui::NewFrame();
        renderer.draw(*scene.world, scene.camera, 1440, 900);
        ImGui::SetNextWindowPos({800, 35}, ImGuiCond_Always);
        ImGui::SetNextWindowSize({610, 300}, ImGuiCond_Always);
        ImGui::Begin("Native input hover check");
        ImGui::TextUnformatted("One input: water and breath");
        if (ImGui::BeginTable("Hover value", 2)) {
            const auto &input = learner.inspection()->input.observation;
            bot_ui::value("Water and breath", input[OwnWaterReal],
                "Magnitude: 0.5 dry, 1 wet, 1.5 mouth submerged. Angle: 0° empty breath, 90° full breath. This is one complex input from the completed hardware decision.",
                input[OwnWaterImaginary], bot_ui::Form::Polar);
            const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
            hover = {(min.x + max.x) * .5f, (min.y + max.y) * .5f};
            ImGui::EndTable();
        }
        ImGui::End();
        const auto *window = ImGui::FindWindowByName("##Tooltip_00");
        tooltip |= window && window->Active;
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (frame == 7) Renderer::screenshot(output / "complex-input-tooltip.bmp", 1440, 900);
        runtime.swap();
    }
    require(tooltip, "actual hover displays the input's explanatory tooltip");
    scene.world->attach_combat_ai(nullptr);
}

void render_typed_inspector(AppRuntime &runtime,const fs::path &root,const fs::path &output) {
    using namespace combat_ai;
    Scene scene(root);
    std::string error;
    constexpr auto family=WeightSet::AutonomousTypedClocked;
    auto gpu=make_combat_gpu(error,false,combat_model(family).size,true);
    require(gpu!=nullptr,"Typed inspector needs hardware inference");
    Learner learner(load_profiles(root/"assets/core/combat_ai.lua"),{},std::move(gpu),
                    {.weights=family,.initialization_seed=386031U});
    learner.mode(Mode::Frozen);
    struct Detach {World &world;~Detach(){world.attach_combat_ai(nullptr);}} detach{*scene.world};
    scene.world->ai=true;
    require(scene.world->set_ai(scene.other,false),"Typed inspector fixture needs one controlled observer");
    scene.world->attach_combat_ai(&learner);
    learner.inspect_actor(scene.observer.ref);
    scene.world->set_fast_forward(true);
    for(unsigned tick=0;tick<30;++tick)scene.world->step();
    const auto *decision=learner.inspection();
    require(decision && decision->autonomous && decision->autonomous->output.typed_clocked &&
            !decision->autonomous->teacher_executed,"Missing native Typed decision for the inspector");
    const auto &trace=*decision->autonomous;
    AutonomousBehavior behavior;
    std::mt19937 rng(334);
    const auto action=sample_typed_action(trace.observation,trace.output,false,trace.behavior.goal_active,
                                          trace.action.goal_index,rng,behavior);
    require(trace.action.look==action.look && trace.action.move==action.move &&
            trace.action.focus_index==action.focus_index && trace.action.goal_index==action.goal_index &&
            trace.action.semantic_requests==action.semantic_requests && trace.behavior.value==behavior.value,
            "Inspector controls diverged from the submitted observation and output");
    Renderer renderer(scene.catalog,scene.terrain);
    CombatInspectorState state;
    struct Tab {const char *name,*expected,*file;};
    for(const auto tab:{Tab{"Controls","Canonical independent requests","typed-controls"},
                        Tab{"Objects","Chosen","typed-objects"},Tab{"Memory","LSTM 3","typed-memory"},
                        Tab{"Typed inputs","13590 encoded columns","typed-inputs"}}) {
        std::string log;
        for(unsigned frame=0;frame<5;++frame) {
            runtime.new_frame();configure_ui_scale(.8f);ImGui::NewFrame();
            renderer.draw(*scene.world,scene.camera,1440,900);
            ImGui::LogToBuffer(0);
            draw_combat_inspector(state,*scene.world,scene.observer,true,scene.camera);
            log=ImGui::GetCurrentContext()->LogBuffer.c_str();ImGui::LogFinish();
            auto *panel=ImGui::FindWindowByName("Bot decisions");require(panel,"No Typed inspector window");
            ImGui::SetWindowPos(panel,{24,16});ImGui::SetWindowSize(panel,{920,865});
            if(!frame) ImGui::ActivateItemByID(ImHashStr(tab.name,0,panel->GetID("Autonomous details")));
            ImGui::Render();ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            if(frame==4)Renderer::screenshot(output/(std::string(tab.file)+".bmp"),1440,900);
            runtime.swap();
        }
        std::ofstream(output/(std::string(tab.file)+".txt"))<<log;
        require(log.find(tab.expected)!=std::string::npos,"Typed inspector did not expose the selected decision tab");
        if(std::string_view(tab.file)=="typed-inputs") {
            const auto first=log.find("| self.health | Pool |");
            require(first!=std::string::npos && log.substr(first,log.find('\n',first)-first).find("+3.14159")!=std::string::npos,
                    "Typed inspector wrapped full health to a negative phase");
        }
    }
}

void render(const fs::path &root, const fs::path &output) {
    fs::create_directories(output);
    AppRuntime runtime;
    runtime.initialize({.width = 1440, .height = 900, .hidden = true, .silent_audio = true}, root / "assets");
    Scene scene(root);
    scene.debug_fixture();
    Renderer renderer(scene.catalog, scene.terrain);
    CombatInspectorState state;
    for (int frame = 0; frame < 8; ++frame) {
        if (frame == 4) {
            auto &actor = *const_cast<Actor *>(scene.world->inspect(scene.observer));
            auto volume = actor.combat_search.geometry->volume;
            volume.near_half_width = volume.far_half_width = std::numbers::pi;
            actor.combat_search.geometry = combat_ai::prepare_search_geometry(scene.terrain.space(),
                actor.combat_search.geometry->origin, .05, volume);
            ++actor.combat_search.scan_serial;
            CameraRig overview;
            overview.focus(scene.terrain.space().offset(actor.combat_search.geometry->origin, 0, 1.2, 0), 72);
            overview.yaw = 0;
            overview.pitch = 1.25;
            scene.camera = overview.view(scene.terrain.space(), 1440. / 900.);
            scene.camera.projection_offset[0] = .24;
        }
        if (frame == 6) {
            const auto &reply = *scene.world->inspect(scene.observer)->combat_terrain;
            const auto &space = scene.terrain.space();
            CameraRig route_view;
            route_view.focus(scene.terrain.surface(space.interpolate(space.ground(reply.route.front()), space.ground(reply.goal), .5)), 52);
            route_view.yaw = 0;
            route_view.pitch = 1.3;
            scene.camera = route_view.view(space, 1440. / 900.);
            scene.camera.projection_offset[0] = .24;
        }
        runtime.new_frame();
        configure_ui_scale(1);
        ImGui::NewFrame();
        int width = 0, height = 0;
        drawable_size(runtime.window(), &width, &height);
        renderer.draw(*scene.world, scene.camera, width, height);
        draw_combat_inspector(state, *scene.world, scene.observer, true, scene.camera);
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (frame == 1) {
            require(!state.drawing, "rendered selection starts with no overlay");
            Renderer::screenshot(output / "selected-debug-off.bmp", width, height);
            auto *panel = ImGui::FindWindowByName("Bot decisions");
            ImGui::ActivateItemByID(panel->GetID("Debug###TargetingDebug"));
        }
        if (frame == 3) {
            require(state.drawing, "rendered Debug is enabled by pressing the actual button");
            Renderer::screenshot(output / "selected-debug-on.bmp", width, height);
        }
        if (frame == 5)
            Renderer::screenshot(output / "full-circle-debug-on.bmp", width, height);
        if (frame == 7)
            Renderer::screenshot(output / "path-effects-debug-on.bmp", width, height);
        runtime.swap();
    }
    native_requests_integration(root, [&](const Catalog &catalog, const Terrain &terrain, World &world, Handle bot,
                                           Handle effects_target, std::span<const PropPlacement> props) {
        Renderer native_renderer(catalog, terrain, false, props);
        CombatInspectorState native_state;
        const auto &space = terrain.space();
        const auto &reply = *world.inspect(bot)->combat_terrain;
        CameraRig rig;
        rig.focus(terrain.surface(space.interpolate(space.ground(reply.route.front()), space.ground(reply.goal), .5)), 54);
        rig.yaw = 0;
        rig.pitch = 1.3;
        auto camera = rig.view(space, 1440. / 900.);
        camera.projection_offset[0] = .26;
        for (unsigned frame = 0; frame < 12; ++frame) {
            world.step();
            if (frame == 4) {
                rig.focus(space.offset(world.inspect(effects_target)->position, 0, .65, 0), 11);
                rig.yaw = .35;
                rig.pitch = 1.;
                camera = rig.view(space, 1440. / 900.);
                camera.projection_offset[0] = .36;
            }
            if (frame == 8) {
                rig.focus(space.offset(reply.goal, 0, 1.3, 0), 14);
                rig.yaw = .65;
                rig.pitch = .9;
                camera = rig.view(space, 1440. / 900.);
                camera.projection_offset[0] = .32;
                auto *panel = ImGui::FindWindowByName("Bot decisions");
                ImGui::ActivateItemByID(panel->GetID("Path request details"));
            }
            runtime.new_frame();
            configure_ui_scale(1);
            ImGui::NewFrame();
            int width = 0, height = 0;
            drawable_size(runtime.window(), &width, &height);
            native_renderer.draw(world, camera, width, height);
            draw_combat_inspector(native_state, world, bot, true, camera);
            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            if (frame == 1) {
                auto *panel = ImGui::FindWindowByName("Bot decisions");
                ImGui::ActivateItemByID(panel->GetID("Debug###TargetingDebug"));
            }
            if (frame == 3) {
                require(native_state.drawing && native_state.requests.route.complete,
                        "native route screenshot shows the complete actual solver reply");
                Renderer::screenshot(output / "native-route-query.bmp", width, height);
            }
            if (frame == 7) {
                require(world.inspect(bot)->combat_effects_inspection->target == effects_target.ref,
                        "native effects screenshot shows the recorded requested subject");
                Renderer::screenshot(output / "native-effects-overlap.bmp", width, height);
            }
            if (frame == 11)
                Renderer::screenshot(output / "native-endpoint-detail.bmp", width, height);
            runtime.swap();
        }
    });
    using namespace combat_ai;
    for (const bool farthest : {false, true}) {
        const auto catalog = load_catalog(root / "assets", {});
        MapRecipe recipe{.id = "test:incoming_group", .radius = 550, .relief = 0};
        recipe.geometry = h3::Geometry::Flat;
        recipe.fog_density = 0;
        recipe.generate_scenery = false;
        recipe.layout = TerrainLayout{.height = +[](double, double) { return 2.; }, .trail = +[](double, double) { return 0.; }};
        const Terrain terrain(recipe, 8147, 256, 33);
        const auto &space = terrain.space();
        const auto at = [&](double x) { return terrain.surface(space.from_fermi(x, 0)); };
        auto backend = std::make_unique<SearchFixture>();
        SearchVolume volume;
        volume.farthest_first = farthest;
        volume.highest_first = farthest;
        backend->search = encode_search_volume(volume);
        Learner learner(load_profiles(root / "assets/core/combat_ai.lua"), {}, std::move(backend));
        learner.mode(Mode::Frozen);
        World world(catalog, terrain, false, 12, std::span<const PropPlacement>{}, false);
        world.reinforce_rate = 0;
        const auto bot = world.spawn("core:archer", 0, at(-180));
        require(bot && world.set_value(bot, Value::MoveSpeed, 0) && world.set_relation(0, 1, -1, true),
                "long-range render observer is admitted");
        world.attach_combat_ai(&learner);
        learner.inspect_actor(bot.ref);
        for (unsigned tick = 0; tick < 12; ++tick)
            world.step();
        std::array<Handle, 3> incoming{};
        unsigned index = 0;
        for (const auto x : {-80., 60., 220.}) {
            const auto target = world.spawn("core:swordsman", 1, at(x), 0, ActorRole::Npc);
            require(target && world.teleport(target, at(x)) && world.set_ai(target, false), "incoming-group render target is admitted");
            incoming[index++] = target;
        }
        for (unsigned tick = 0; tick < 90; ++tick)
            world.step();
        const auto &observer = *world.inspect(bot);
        if (!observer.combat_search.geometry || observer.combat_contacts[contacts_per_side].ref != incoming[farthest ? 2 : 0].ref ||
            observer.combat_search.geometry->volume.max_radius != 500)
            std::cerr << "range capture: farthest=" << farthest << " first=" << observer.combat_contacts[contacts_per_side].ref
                      << " expected=" << incoming[farthest ? 2 : 0].ref << " radius="
                      << (observer.combat_search.geometry ? observer.combat_search.geometry->volume.max_radius : -1.) << '\n';
        require(observer.combat_contacts[contacts_per_side].ref == incoming[farthest ? 2 : 0].ref &&
                    observer.combat_search.geometry && observer.combat_search.geometry->volume.max_radius == 500,
                "native long-range screenshot uses the requested nearest/farthest admission order");
        CameraRig rig;
        rig.focus(space.offset(at(20), 0, 1, 0), 270);
        rig.yaw = 0;
        rig.pitch = 1.55;
        auto camera = rig.view(space, 1440. / 900.);
        camera.fov = 1.35;
        camera.far_distance = 900;
        camera.projection_offset[0] = .3;
        Renderer range_renderer(catalog, terrain, false, std::span<const PropPlacement>{});
        CombatInspectorState range_state;
        for (unsigned frame = 0; frame < 5; ++frame) {
            runtime.new_frame();
            configure_ui_scale(1);
            ImGui::NewFrame();
            range_renderer.draw(world, camera, 1440, 900);
            draw_combat_inspector(range_state, world, bot, true, camera);
            if (range_state.drawing) {
                NativeDebugDraw labels(*ImGui::GetBackgroundDrawList(), camera, 1440, 900);
                labels.curve(native_debug_foot_ring(space, observer.position, 60), IM_COL32(210, 211, 185, 220), 1.4f, true);
                labels.label(space.offset(observer.position, 30, .1, -60), "previous 60 m limit", IM_COL32(235, 232, 201, 255));
                for (const auto target : incoming) {
                    char label[48];
                    std::snprintf(label, sizeof(label), "incoming / %.0f m", space.dist(observer.position, world.inspect(target)->position));
                    labels.label(space.offset(world.inspect(target)->position, 0, .1, 20), label, IM_COL32(255, 177, 109, 255));
                }
            }
            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            if (frame == 1) {
                auto *panel = ImGui::FindWindowByName("Bot decisions");
                ImGui::ActivateItemByID(panel->GetID("Debug###TargetingDebug"));
            }
            if (frame == 3) {
                require(range_state.drawing, "incoming-group screenshot has the actual Debug toggle enabled");
                Renderer::screenshot(output / (farthest ? "long-range-farthest.bmp" : "long-range-nearest.bmp"), 1440, 900);
            }
            runtime.swap();
        }
    }
    Scene riding(root);
    auto backend = std::make_unique<MountFixture>();
    auto *scripted = backend.get();
    Learner learner(load_profiles(root / "assets/core/combat_ai.lua"), {}, std::move(backend));
    learner.mode(Mode::Frozen);
    const auto observer_position = riding.world->inspect(riding.observer)->position;
    const auto other_position = riding.world->inspect(riding.other)->position;
    require(riding.world->teleport(riding.observer, observer_position) &&
                riding.world->teleport(riding.other, other_position) && riding.world->set_ai(riding.other, false) &&
                riding.world->set_relation(0, 1, 0, true) && riding.world->use_mount(riding.other) &&
                riding.world->set_tactical_order(riding.observer, observer_position, 0, 0, false, TacticalOrder::Combat::Adaptive),
            "native neural mount render fixture is admitted");
    riding.world->ai = true;
    riding.world->attach_combat_ai(&learner);
    learner.inspect_actor(riding.observer.ref);
    Renderer riding_renderer(riding.catalog, riding.terrain);
    CombatInspectorState riding_state;
    const auto capture = [&](const char *name) {
        for (unsigned frame = 0; frame < 3; ++frame) {
            runtime.new_frame();
            ImGui::NewFrame();
            riding_renderer.draw(*riding.world, riding.camera, 1440, 900);
            draw_combat_inspector(riding_state, *riding.world, riding.observer, true, riding.camera);
            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            if (frame == 2)
                Renderer::screenshot(output / name, 1440, 900);
            runtime.swap();
        }
    };
    for (unsigned tick = 0; tick < decision_ticks * 3 && !riding.world->inspect(riding.observer)->mount.casting(); ++tick)
        riding.world->step();
    require(riding.world->inspect(riding.observer)->mount.casting(), "rendered neural actor requests its native mount");
    scripted->action = 0;
    for (unsigned tick = 0; tick < 2 * decision_ticks; ++tick)
        riding.world->step();
    require(learner.inspection() && learner.inspection()->input.observation[OwnMountCasting],
            "rendered cast status comes from a real saved neural observation");
    capture("neural-mounting.bmp");
    auto *panel = ImGui::FindWindowByName("Bot decisions");
    ImGui::ActivateItemByID(ImHashStr("Inputs", 0, panel->GetID("Decision details")));
    capture("neural-mount-inputs.bmp");
    for (unsigned tick = 0; tick < limits::mount_cast_ticks; ++tick)
        riding.world->step();
    require(riding.world->inspect(riding.observer)->mount.riding() && riding.world->inspect(riding.other)->mount.riding() &&
                riding.world->set_relation(0, 1, -1, true), "rendered native actors complete their casts");
    for (unsigned tick = 0; tick < sight_refresh_ticks + decision_ticks; ++tick)
        riding.world->step();
    require(learner.inspection()->input.observation[OwnMounted], "rendered mounted status comes from a saved neural input");
    capture("neural-mounted-target.bmp");
    render_complex_inspector(runtime, root, output);
    render_typed_inspector(runtime,root,output);
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2 && argc != 4)
            throw std::runtime_error("Expected project root, optionally --render output-directory");
        const auto root = fs::absolute(argv[1]);
        native_geometry();
        signal_contracts();
        search_wire_geometry();
        native_clipping();
        route_surface_geometry(root);
        selection_and_button(root);
        native_perception_integration(root);
        native_requests_integration(root);
        if (argc == 4) {
            require(std::string_view(argv[2]) == "--render", "render option is explicit");
            render(root, fs::absolute(argv[3]));
        }
        std::cout << "PASS combat_debug (" << assertions << " assertions; "
                  << (argc == 4 ? "native OpenGL frames captured" : "headless geometry and UI") << ")\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL combat_debug: " << error.what() << '\n';
        return 1;
    }
}
