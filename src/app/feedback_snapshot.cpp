#include "app/feedback_snapshot.hpp"
#include "audio/audio.hpp"
#include "view/renderer.hpp"
#include <algorithm>
#include <nlohmann/json.hpp>

namespace curved {
namespace {
using Json = nlohmann::json;
Json vec(h3::Vec p) { return {p.t, p.x, p.y, p.z}; }
Json position(const h3::Space &space, h3::Vec p) {
    return {{"native_txyz", vec(p)}, {"fermi_m", space.fermi(p)}};
}
Json actor_snapshot(const World &world, const Actor &a, bool detailed) {
    const auto &space = world.terrain().space();
    Json data{{"ref", a.handle.ref}, {"base", a.base}, {"faction", a.faction}, {"squad", a.squad},
              {"controller", static_cast<int>(a.controller)}, {"state", static_cast<int>(a.state)},
              {"position", position(space, a.position)}, {"yaw", a.yaw}, {"target", a.target.ref},
              {"velocity_tangent", vec(a.velocity_tangent)}, {"speed_mps", a.values.velocity},
              {"health", a.values.health()}, {"max_health", a.values.effective(Value::MaxHealth)},
              {"mana", a.values.mana()}, {"stamina", a.values.stamina()}, {"airborne", a.airborne},
              {"rage", a.values.effective(Value::RageCurrent)}, {"focus", a.values.effective(Value::FocusCurrent)},
              {"energy", a.values.effective(Value::EnergyCurrent)},
              {"contact_support", a.contact_support}, {"vertical_speed", a.vertical_speed},
              {"moving", a.moving}, {"route_nodes", a.route.size()}, {"waypoint", a.waypoint},
              {"weapon_phase", static_cast<int>(a.weapon.phase)}, {"path_failed", a.path_failed}};
    if (!detailed)
        return data;
    const auto &def = world.catalog().units.at(a.base);
    data["body"] = {{"radius", def.radius}, {"height", std::max(1.9, def.radius * 2)}, {"armor", static_cast<int>(a.armor)},
                    {"appearance", def.appearance}, {"pose_art", def.pose_art}, {"capabilities", def.capabilities},
                    {"ai", a.ai}, {"god", a.god}, {"immortal", a.immortal}};
    data["movement"] = {{"stepping_off", a.stepping_off}, {"air_velocity", vec(a.air_velocity)},
                        {"goal", vec(a.move_goal)}, {"facing_yaw", a.facing_yaw}, {"facing_pitch", a.facing_pitch},
                        {"manual_intent", a.manual_intent}, {"sprinting", a.sprinting}, {"sneaking", a.sneaking},
                        {"stair_stall", a.stair_stall}, {"step_backtrack", a.step_backtrack}, {"blocked_at", a.blocked_at},
                        {"route", a.route}, {"navigation_component", a.navigation_component},
                        {"support_known", a.support_known}, {"support_verdict", a.support_verdict},
                        {"support_revision", a.support_revision}, {"position_revision", a.position_revision}};
    if (a.step_target)
        data["movement"]["step_target"] = position(space, *a.step_target);
    data["combat"] = {{"attack", def.attack}, {"cooldown", a.cooldown}, {"phase_seconds", a.weapon.elapsed},
                      {"guard", a.guard_raise}, {"stagger_until", a.stagger_until}, {"ward_health", a.ward_health},
                      {"awareness_contacts", a.awareness.size()}};
    for (unsigned i = 0; i < static_cast<unsigned>(Value::Count); ++i) {
        const auto id = static_cast<Value>(i);
        auto &value = data["values"][std::string(ActorValues::name(id))];
        value["effective"] = a.values.effective(id);
        if (ActorValues::writable(id))
            value["base"] = a.values.base(id);
    }
    data["modifiers"] = Json::array();
    for (const auto &m : a.values.modifiers())
        data["modifiers"].push_back({{"source", m.source}, {"value", ActorValues::name(m.value)}, {"add", m.additive},
                                     {"multiply", m.multiplier}, {"expires", m.expires}});
    return data;
}

Json object_snapshot(const WorldObject &o, const h3::Space &space, h3::Vec focus, double radius) {
    Json colliders = Json::array(), surfaces = Json::array(), support = Json::array();
    for (const auto &c : o.colliders)
        colliders.push_back({{"center", c.center}, {"half", c.half}, {"round", c.round}, {"pitched", c.pitched},
                             {"walkable_roof", c.walkable_roof}, {"stair_ramp", c.stair_ramp},
                             {"stair_landing", c.stair_landing}, {"material", static_cast<int>(c.material)}});
    for (const auto &s : o.walk_surfaces)
        surfaces.push_back({{"center", s.center}, {"half", s.half}, {"rise", {s.rise_x, s.rise_z}},
                            {"material", static_cast<int>(s.material)}});
    for (const auto p : structure_supports(o, space, focus))
        support.push_back(position(space, p));
    return {{"ref", o.handle.ref}, {"base", o.base}, {"name", o.name}, {"position", position(space, o.position)},
            {"yaw", o.yaw}, {"scale", o.scale}, {"enabled", o.enabled}, {"faction", o.faction},
            {"overlaps_flight_body", o.enabled && object_body_overlap(o, space, focus, radius, std::max(1.9, radius * 2), true)},
            {"colliders", std::move(colliders)}, {"surfaces", std::move(surfaces)}, {"support_at_focus", std::move(support)}};
}
} // namespace

Json feedback_settings(const Settings &s, const Input &input) {
    Json controls = Json::object();
    for (unsigned i = 0; i < static_cast<unsigned>(Action::Count); ++i) {
        const auto action = static_cast<Action>(i);
        const auto key = input.binding(action);
        controls[action_name(action)] = {{"scancode", key}, {"name", SDL_GetScancodeName(key)}};
    }
    return {{"settings", {{"audio", {{"master", s.master}, {"effects", s.effects}, {"ambience", s.ambience},
                                     {"music", s.music}, {"mute", s.mute}}},
                          {"window", {s.width, s.height}}, {"ui_scale", s.ui_scale},
                          {"mouse_aim_sensitivity", s.mouse_aim_sensitivity},
                          {"controller_aim_sensitivity", s.controller_aim_sensitivity},
                          {"graphics", {{"preset", graphics_preset_names[static_cast<unsigned>(matching_preset(s.graphics))]},
                                        {"scene_resolution_percent", s.graphics.scene.resolution_percent},
                                        {"scenery_detail", static_cast<int>(s.graphics.scene.scenery)},
                                        {"actor_detail", static_cast<int>(s.graphics.scene.actors)},
                                        {"effect_detail", static_cast<int>(s.graphics.scene.effects)},
                                        {"frame_limit", s.graphics.frame_limit}, {"show_fps", s.show_fps}}},
                          {"health_bars", s.overhead_resource_bars}, {"nameplates", s.nameplates},
                          {"map_index", s.map}, {"seed", s.seed},
                          {"curvature_override", {static_cast<int>(s.curvature.mode), s.curvature.radius}},
                          {"simulation_speed", s.speed},
                          {"population", s.population},
                          {"population_per_team", s.population_per_team ? Json(*s.population_per_team) : Json(nullptr)},
                          {"reinforcement_rate", s.reinforce_rate}, {"combat", s.combat},
                          {"adaptive_combat", static_cast<int>(s.combat_ai_mode)}, {"first_person", s.character_first_person},
                          {"weather", static_cast<int>(s.weather)}, {"load_error", s.error}}},
            {"controls", std::move(controls)}};
}

Json feedback_battle(const World &world, const Camera &view, const RenderStats &r, const AudioStats &a, Handle selected) {
    const auto &terrain = world.terrain();
    const auto &space = terrain.space();
    const auto &s = world.stats();
    const auto &q = world.queries();
    const auto &catalog = world.catalog();
    const auto actors = world.actors();
    Json data{{"map", {{"id", terrain.recipe().id}, {"name", terrain.recipe().name}, {"seed", terrain.seed()},
                       {"geometry", space.flat() ? "flat" : space.spherical() ? "spherical" : "hyperbolic"},
                       {"curvature_radius_m", space.flat() ? Json(nullptr) : Json(space.radius())},
                       {"sectional_curvature_m2_inverse", space.curvature()},
                       {"playable_radius_m", terrain.playable_radius()}, {"closed_ground", terrain.recipe().closed_ground},
                       {"catalog_fingerprint", catalog.fingerprint}, {"enabled_packs", catalog.packs}}},
              {"simulation", {{"tick", s.ticks}, {"seconds", world.time()}, {"step_seconds", limits::step},
                              {"digest", world.digest()}, {"epoch", world.epoch()}, {"geometry_revision", world.geometry_revision()},
                              {"ai", world.ai}, {"combat", world.combat}, {"reinforce_rate", world.reinforce_rate},
                              {"population_limit", world.population_limit}, {"last_tick_ms", s.last_tick_ms},
                              {"actors", actors.size()}, {"peak_actors", s.peak_actors}, {"melee", s.melee}, {"shots", s.shots},
                              {"hits", s.hits}, {"heals", s.heals}, {"ruins", s.ruins}, {"rebuilds", s.rebuilds},
                              {"paths", s.paths}, {"path_failures", s.path_failures}, {"lua_calls", s.lua_calls},
                              {"lua_errors", s.lua_errors}, {"lua_budget_skips", s.lua_budget_skips},
                              {"route_yields", s.route_yields}, {"stair_recoveries", s.stair_recoveries},
                              {"overflow", {s.actor_overflow, s.projectile_overflow, s.effect_overflow, s.event_overflow}}}},
              {"collision_queries", {{"structure_candidates", q.structure_candidates}, {"structure_narrow", q.structure_narrow},
                                     {"projectile_structure_narrow", q.projectile_structure_narrow},
                                     {"projectile_actor_narrow", q.projectile_actor_narrow}}},
              {"player", {{"possessed_ref", world.possessed().ref}, {"selected_ref", selected.ref},
                          {"view_faction", world.player_view_faction()}, {"noclip", world.player_noclip()},
                          {"respawning", world.player_respawning()}, {"respawn_seconds", world.respawn_remaining()},
                          {"aim_target", world.weapon_aim().target.ref}}},
              {"camera", {{"spectated_ref", view.spectator.ref},
                          {"position", position(space, view.position)}, {"right", vec(view.right)}, {"up", vec(view.up)},
                          {"forward", vec(view.forward)}, {"aspect", view.aspect}, {"fov", view.fov}, {"far", view.far_distance}}},
              {"renderer", {{"gpu", r.gpu}, {"opengl", r.version}, {"draw_calls", r.draw_calls}, {"triangles", r.triangles},
                            {"scene_resolution", {r.scene_width, r.scene_height}}, {"simplified_actors", r.simplified_actors},
                            {"precipitation_triangles", r.precipitation_triangles},
                            {"visible_actors", r.visible_actors}, {"models", r.models}, {"buffers", r.buffers}, {"textures", r.textures},
                            {"mesh_bytes", r.mesh_bytes}, {"instance_bytes", r.instance_bytes}, {"submit_ms", r.submit_ms},
                            {"gpu_ms", r.gpu_ms}, {"gpu_samples", r.gpu_samples}, {"terrain_ms", r.terrain_ms},
                            {"props_ms", r.props_ms}, {"actors_ms", r.actors_ms}, {"effects_ms", r.effects_ms},
                            {"weather_ms", r.weather_ms}, {"gpu_terrain_rebase", r.gpu_terrain_rebase},
                            {"terrain_rebase_note", r.terrain_rebase_note}, {"terrain_uploads", r.terrain_uploads}}},
              {"audio", {{"device_open", a.device}, {"driver", a.driver}, {"error", a.error}, {"voices", a.voices},
                         {"peak_voices", a.peak_voices}, {"played", a.played}, {"dropped", a.dropped}, {"samples", a.samples},
                         {"cached_bytes", a.cached_bytes}, {"active_sources", a.active_sources}}},
              {"recent_faults", world.errors()}};
    if (const auto limit = world.population_per_team())
        data["simulation"]["population_per_team"] = *limit;
    auto &names = data["catalog_names"] = Json::array();
    for (const auto &[id, unit] : catalog.units)
        names.push_back(unit.name);
    for (const auto &faction : catalog.factions)
        names.push_back(faction.name);
    for (const auto &map : catalog.maps)
        names.push_back(map.name);
    auto &player = data["player"];
    const auto *body = world.inspect(world.possessed());
    if (body)
        player["body"] = actor_snapshot(world, *body, true);
    if (const auto *target = world.inspect(selected); target && target != body)
        player["selected_actor"] = actor_snapshot(world, *target, true);
    const auto focus = body ? body->position : view.position;
    const double radius = body ? catalog.units.at(body->base).radius : .58;
    const auto ground = terrain.surface(focus);
    data["footing"] = {{"focus", position(space, focus)}, {"terrain_surface", position(space, ground)},
                       {"terrain_walkable", terrain.legal(focus)}, {"terrain_hole", terrain.ground_hole(focus)},
                       {"underground", terrain.underground(focus)}, {"terrain_solid", terrain.solid_at(focus, -1e-5)},
                       {"terrain_overhead", terrain.terrain_overhead(focus)},
                       {"authored_support_at_focus", world.supported(focus, radius)}};
    auto &objects = data["nearby_physical_objects"] = Json::array();
    std::vector<std::pair<double, const WorldObject *>> nearby;
    auto consider = [&](const WorldObject &o) {
        if (o.colliders.empty() && o.walk_surfaces.empty())
            return;
        const double distance = space.dist(o.position, focus) - o.collision_bound;
        if (distance <= 15)
            nearby.emplace_back(distance, &o);
    };
    for (const auto &o : world.objects())
        consider(o);
    auto &keeps = data["keeps"] = Json::array();
    for (const auto &f : world.fortresses()) {
        if (!f.body.handle)
            continue;
        consider(f.body);
        keeps.push_back({{"ref", f.handle.ref}, {"faction", f.faction}, {"health", f.health()}, {"maximum", f.max_health()},
                         {"position", position(space, f.position)}, {"ruined", f.ruined}, {"rebuild_at", f.rebuild_at}});
    }
    std::stable_sort(nearby.begin(), nearby.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    for (std::size_t i = 0; i < std::min<std::size_t>(nearby.size(), 16); ++i)
        objects.push_back(object_snapshot(*nearby[i].second, space, focus, radius));
    auto &roster = data["actors"] = Json::array();
    for (const auto handle : actors)
        if (const auto *actor = world.inspect(handle))
            roster.push_back(actor_snapshot(world, *actor, false));
    auto &factions = data["factions"] = Json::array();
    for (std::size_t i = 0; i < world.factions().size(); ++i) {
        const auto &f = world.factions()[i];
        factions.push_back({{"id", catalog.factions[i].id}, {"alive", f.alive}, {"kills", f.kills},
                            {"losses", f.losses}, {"spawned", f.spawned}, {"healing", f.healing}});
    }
    auto &events = data["current_tick_events"] = Json::array();
    for (const auto &e : world.events())
        events.push_back({{"cue", e.cue}, {"sound", e.sound}, {"kind", static_cast<int>(e.kind)},
                          {"faction", e.faction}, {"position", vec(e.position)}});
    auto &projectiles = data["projectiles"] = Json::array();
    for (const auto &p : world.projectiles())
        projectiles.push_back({{"position", vec(p.position)}, {"previous", vec(p.previous)}, {"source", p.source},
                               {"age", p.age}, {"duration", p.duration}, {"visual", p.visual}, {"damage", p.damage},
                               {"radius", p.radius}, {"faction", p.faction}});
    auto &paths = data["recent_path_failures"] = Json::array();
    const auto &failures = world.path_failure_details();
    for (std::size_t i = failures.size() - std::min<std::size_t>(failures.size(), 16); i < failures.size(); ++i) {
        const auto &f = failures[i];
        paths.push_back({{"tick", f.tick}, {"ref", f.actor}, {"from", vec(f.from)}, {"requested", vec(f.requested)},
                         {"admitted", vec(f.admitted)}, {"reason", f.reason}, {"component", f.component},
                         {"search_nodes", f.search.graph_nodes}, {"reached_nodes", f.search.reached_nodes}});
    }
    return data;
}
} // namespace curved
