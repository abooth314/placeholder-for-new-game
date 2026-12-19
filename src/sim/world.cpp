#include "sim/world.hpp"
#include "content/bot_content.hpp"
#include "ai/combat_learner.hpp"
#include "sim/combat_drill.hpp"
#include "sim/weapon.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace curved {
static std::atomic<std::uint32_t> next_epoch{1};
World::World(const Catalog &catalog, const Terrain &terrain, bool populate, unsigned initial_limit,
             std::optional<std::span<const PropPlacement>> placements, bool enable_outposts, SpawnRosters rosters,
             std::optional<unsigned> per_team_limit, std::optional<ArenaRules> arena,
             SpawnPauses spawn_pauses, std::optional<std::uint32_t> arena_spawn_seed)
    : catalog_(catalog), terrain_(terrain), entities_(next_epoch++, terrain.space()),
      next_assignment_(catalog.factions.size()), fortresses_(catalog.factions.size()),
      relations_(catalog.scenario.relations), faction_stats_(catalog.factions.size()),
      castle_footprints_(catalog.factions.size()), rng_(terrain.seed() ^ 0x9e3779b9U),
      reinforcement_retry_(catalog.factions.size()) {
    if (faction_count() == 0 || faction_count() > max_factions || faction_count() != terrain_.homes().size() || relations_.size() != faction_count() ||
        (!catalog.scenario.deployment.empty() && catalog.scenario.deployment.size() != faction_count()) ||
        std::any_of(relations_.begin(), relations_.end(), [&](const auto &row) { return row.size() != faction_count(); }))
        throw std::invalid_argument("Scenario roster, terrain homes and diplomacy must agree");
    spawn_pauses_ = spawn_pauses;
    control_source_ = make_scripted_controls(catalog_, terrain_);
    set_combat_battlefield(arena ? (arena->lives_per_fighter == 1 ? "elimination" : "skirmish") : "core:sandbox");
    set_spawn_rosters(std::move(rosters));
    population_limit = std::clamp(initial_limit, static_cast<unsigned>(faction_count()),
                                  static_cast<unsigned>(limits::actors));
    if (per_team_limit)
        set_population_per_team(*per_team_limit);
    team_chat_.resize(faction_count());
    chat_readings_.resize(faction_count());
    for (int i = 0; i < static_cast<int>(faction_count()); ++i) {
        auto &fortress = fortresses_[i];
        fortress.handle = {(static_cast<RefId>(entities_.epoch()) << 32) | 0x80000000U | static_cast<unsigned>(i), 1,
                           entities_.epoch()};
        fortress.faction = i;
        fortress.position = terrain_.keep_position(i);
    }
    create_objects(placements, populate);
    for (const auto &keep : fortresses_) {
        auto &extent = castle_footprints_[keep.faction];
        extent.fill(keep.handle ? 9.5 * keep.body.scale : 0.);
        for (const auto &shape : keep.body.colliders)
            if (shape.center[1] + shape.half[1] > .05) {
                extent[0] = std::max(extent[0], std::abs(shape.center[0]) + shape.half[0]);
                extent[1] = std::max(extent[1], std::abs(shape.center[2]) + shape.half[2]);
            }
    }
    create_outposts(enable_outposts && terrain_.recipe().generate_scenery);
    if (!placements)
        create_patrol_sites();
    if (populate)
        prepare_navigation();
    for (auto &[id, b] : catalog.behaviors)
        policies_.emplace(id, std::make_unique<LuaPolicy>(b));
    projectiles_.reserve(limits::projectiles);
    runes_.reserve(limits::runes);
    effects_.reserve(limits::effects);
    events_.reserve(limits::events);
    sounds_.reserve(limits::events);
    combat_texts_.reserve(96);
    squads_.reserve(limits::squads);
    deaths_.reserve(limits::actors + limits::animals);
    corpses_.reserve(limits::corpses);
    if (arena) {
        if (const auto issue = arena->launch_issue(); !issue.empty())
            throw std::invalid_argument(std::string(issue));
        if (static_cast<unsigned>(arena->fighters_per_team) > max_population_per_team())
            throw std::invalid_argument("Too many Arena fighters for this map's team count.");
        if (arena->control_points > 0 && terrain_.recipe().arena_controls.empty())
            throw std::invalid_argument("Held-post scoring needs an Arena map with control sites.");
        for (unsigned from = 0; from < faction_count(); ++from)
            for (unsigned to = 0; to < faction_count(); ++to)
                relations_[from][to] = from == to ? 1 : -1;
        arena_match_ = std::make_unique<ArenaMatch>(*arena, arena_spawn_seed.value_or(terrain_.seed()));
        arena_match_->begin(*this);
    } else {
        if (populate && population_limit > 0)
            deploy_opening_armies();
        replan();
    }
}
World::~World() = default;

int World::deployment_site(int faction) const {
    return arena_match_ && arena_match_->rules().randomize_team_spawns ? arena_match_->spawn_sites_[faction] : faction;
}

std::array<bool, max_factions> World::deploy_opening_armies(std::optional<unsigned> fixed_quota) {
    std::array<bool, max_factions> deployed{};
    const auto &scenario = catalog_.scenario;
    std::vector<std::string> available;
    for (const auto &[id, unit] : catalog_.units)
        if (unit.spawn && unit.reinforce)
            available.push_back(id);
    if (available.empty())
        throw std::runtime_error("Scenario has no spawn-eligible units");
    for (int team = 0; team < static_cast<int>(faction_count()); ++team) {
        if (team_spawn_paused(team))
            continue;
        std::vector<std::string> classes;
        for (const auto &id : available)
            if (spawn_class_allowed(team, id))
                classes.push_back(id);
        if (classes.empty())
            continue;
        deployed[team] = true;
        const auto initial = !scenario.deployment.empty() && scenario.deployment[team]
                                 ? *scenario.deployment[team]
                                 : static_cast<unsigned>(scenario.starting_per_faction);
        const auto quota = fixed_quota.value_or(std::min<unsigned>(initial, population_limit / faction_count()));
        const auto &space = terrain_.space();
        const int site = deployment_site(team);
        const double home = space.dist(h3::origin(), terrain_.keep_base(site));
        const bool distant_keeps = terrain_.recipe().keep_ring_fraction > 0;
        const double scale = terrain_.feature_scale();
        const bool local_formation = arena_match_ &&
            (terrain_.recipe().closed_ground || !terrain_.recipe().arena_controls.empty());
        const auto columns = std::max(1u, static_cast<unsigned>(std::ceil(std::sqrt(quota))));
        const auto rows = (quota + columns - 1) / columns;
        for (unsigned i = 0; i < quota; ++i) {
            h3::Vec p;
            if (local_formation) {
                // Center a short formation in the site's native tangent frame. A polar
                // angle from the world origin cannot represent distinct global sites.
                constexpr double spacing = 2.6;
                const auto row = i / columns;
                const auto in_row = std::min(columns, quota - row * columns);
                const double east = (i % columns - (in_row - 1) * .5) * spacing;
                const double north = ((rows - 1) * .5 - row) * spacing;
                p = space.offset(deployment_position(team), east, 0, north, terrain_.keep_yaw(site));
            } else {
                const bool scouts = !patrol_sites_.empty() && i >= limits::squad_members;
                const double angle = terrain_.home_angle(site) + (scouts ? .16 + (i % 4 - 1.5) * .025
                                                                         : (i % 4 - 1.5) * .07);
                const double radius = distant_keeps ? home - (scouts ? 4. : 24. - (i / 4) * 2) * scale
                                                    : (scouts ? std::min(62., terrain_.playable_radius() * .48)
                                                              : 22 + (i / 4) * 2);
                p = space.point(std::max(1., radius), angle);
            }
            const auto &base = classes[i % classes.size()];
            if (!spawn_actor(base, team, terrain_.surface(p), false, nullptr, 0, true))
                spawn_at_castle(base, team, false);
        }
    }
    return deployed;
}

void World::start_combat_drill(CombatDrillOptions options) {
    if (combat_drill_)
        throw std::logic_error("AI Test Cell already started.");
    combat_drill_ = std::make_unique<CombatDrill>(*this, std::move(options));
    set_combat_battlefield("core:ai_test_cell");
}

void World::set_combat_drill_setup(DrillSetup setup) {
    if (combat_drill_)
        combat_drill_->set_setup(setup);
}

void World::set_combat_drill_distractions(DrillDistractions distractions) {
    if (combat_drill_)
        combat_drill_->set_distractions(distractions);
}

double World::random() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return rng_ / 4294967296.0;
}
Squad *World::squad(std::uint32_t id) {
    auto it = std::find_if(squads_.begin(), squads_.end(), [&](auto &s) { return s.id == id; });
    return it == squads_.end() ? nullptr : &*it;
}
Handle World::spawn(const std::string &base, int faction, std::optional<h3::Vec> near, std::optional<double> yaw,
                    ActorRole role) {
    if (arena_match_ || (yaw && !std::isfinite(*yaw)) || role == ActorRole::Animal)
        return {};
    const auto handle = near ? spawn_actor(base, faction, near, false, nullptr, 0, false, role)
                             : spawn_player_body(base, faction, {}, role);
    if (auto *actor = entities_.get(handle)) {
        actor->role = role;
        if (yaw)
            actor->yaw = near ? terrain_.space().transport_yaw(*near, actor->position, *yaw) : *yaw;
    }
    return handle;
}

void World::set_spawn_rosters(SpawnRosters rosters) {
    if (arena_match_)
        arena_match_->pending_rosters_ = std::move(rosters);
    else
        apply_spawn_rosters(std::move(rosters));
}

void World::apply_spawn_rosters(SpawnRosters rosters) {
    spawn_rosters_ = std::move(rosters);
    reinforcement_weights_.fill(0.);
    for (const auto &[id, unit] : catalog_.units)
        if (unit.spawn && unit.reinforce && unit.weight > 0.)
            for (unsigned faction = 0; faction < faction_count(); ++faction)
                if (spawn_class_allowed(faction, id))
                    reinforcement_weights_[faction] += unit.weight;
}

bool World::spawn_class_allowed(int faction, std::string_view base) const {
    if (!valid_faction(faction))
        return false;
    const auto &classes = spawn_rosters_[faction];
    return !classes || std::ranges::find(*classes, base) != classes->end();
}

const SpawnPauses &World::spawn_pauses() const {
    return arena_match_ && arena_match_->pending_pauses_ ? *arena_match_->pending_pauses_ : spawn_pauses_;
}

void World::set_team_spawn_paused(int faction, bool paused) {
    if (!valid_faction(faction) || spawn_pauses()[faction] == paused)
        return;
    if (arena_match_) {
        auto next = spawn_pauses();
        next[faction] = paused;
        arena_match_->pending_pauses_ = next;
    } else {
        spawn_pauses_[faction] = paused;
    }
}

void World::refresh_arena_lineup() {
    if (arena_match_ && !arena_match_->complete() && arena_match_->lineup_changed())
        arena_match_->begin(*this);
}

std::optional<std::size_t> World::allowed_spawn_role(int faction, std::span<const char *const> roles,
                                                    std::size_t preferred, std::size_t slot) const {
    if (preferred < roles.size() && spawn_class_allowed(faction, roles[preferred]))
        return preferred;
    for (std::size_t i = 0; i < roles.size(); ++i) {
        const auto choice = (slot + i) % roles.size();
        if (spawn_class_allowed(faction, roles[choice]))
            return choice;
    }
    return {};
}

void World::set_population_per_team(unsigned limit) {
    limit_population_per_team_ = true;
    population_limit = std::min(limit, max_population_per_team()) * static_cast<unsigned>(faction_count());
}

std::optional<unsigned> World::population_per_team() const {
    if (limit_population_per_team_)
        return population_limit / static_cast<unsigned>(faction_count());
    return {};
}

unsigned World::team_population(int faction) const {
    const auto animals = std::ranges::count_if(habitats_, [faction](const Habitat &site) {
        return site.faction == faction && site.body;
    });
    return faction_stats_[faction].alive - static_cast<unsigned>(animals);
}

bool World::has_population_capacity(int faction, unsigned count) const {
    if (const auto limit = population_per_team())
        return population() + count <= limits::actors && team_population(faction) + count <= *limit;
    return population() + count <= std::min<std::size_t>(population_limit, limits::actors);
}

Handle World::spawn_actor(const std::string &base, int faction, std::optional<h3::Vec> near, bool reinforce,
                          const Outpost *deployment, std::uint32_t company, bool castle_exterior, ActorRole role) {
    if (!deaths_.empty())
        finish_deaths();
    const auto it = catalog_.units.find(base);
    if (it == catalog_.units.end() || !it->second.spawn || !valid_faction(faction) ||
        (role == ActorRole::Field && (team_spawn_paused(faction) || !spawn_class_allowed(faction, base))))
        return {};
    if (!has_population_capacity(faction)) {
        ++stats_.actor_overflow;
        return {};
    }
    const auto &def = it->second;
    const auto &h = terrain_.space();
    auto p = near.value_or(deployment_position(faction));
    if (!terrain_.valid_position(p) || (deployment && !can_deploy(faction, deployment->building->handle)))
        return {};
    const int home_component = terrain_.component(deployment_node(faction));
    const bool exact = near && supported(*near, def.radius);
    if (!exact)
        p = terrain_.nodes()[terrain_.nearest(p, home_component)].point;
    // Spawn placement owns clearance too. Repeated spawns at one point never
    // create stacked bodies; the deterministic surface spiral finds free room.
    const auto origin = p;
    const double spawn_level = exact ? h.height(p) - terrain_.height(p) : 0;
    auto admit_spawn = [&](h3::Vec desired) -> std::optional<h3::Vec> {
        auto candidates = support_points(desired);
        std::stable_sort(candidates.begin(), candidates.end(),
                         [&](h3::Vec a, h3::Vec b) { return h.height(a) > h.height(b); });
        for (const auto point : candidates) {
            if ((castle_exterior || deployment) && !outside_castle(faction, point, def.radius))
                continue;
            if (deployment && h.dist(deployment->building->position, point) > deployment->radius)
                continue;
            if (std::abs((h.height(point) - terrain_.height(point)) - spawn_level) >= .3 ||
                !position_clear(point, def.radius))
                continue;
            // An exact lower-floor spawn may sit below an isolated roof.
            // Its level is already admitted by the native structure support.
            // Use the faction's ground component for its route search.
            const bool lower_floor = spawn_level < -.3 && terrain_.underground(point);
            const int connector = terrain_.nearest(point, lower_floor ? home_component : -1);
            if (terrain_.component(connector) != home_component)
                continue;
            // A legal but isolated plateau can snap to a distant connected
            // node. Ground deployment needs the real sampled surface segment,
            // while an explicitly requested upper storey retains its support.
            if (std::abs(spawn_level) < .3 &&
                !terrain_.segment_legal(point, terrain_.nodes()[connector].point))
                continue;
            return point;
        }
        return {};
    };
    auto admitted = admit_spawn(p);
    bool found = admitted.has_value();
    if (admitted)
        p = *admitted;
    for (int attempt = 1; !found && attempt <= 180; ++attempt) {
        const double angle = attempt * 2.399963229728653;
        const double distance = std::sqrt(attempt) * std::max(.9, def.radius * 1.5);
        const auto support =
            admit_spawn(h.offset(origin, std::cos(angle) * distance, 0, std::sin(angle) * distance));
        if (!support)
            continue;
        p = *support;
        found = true;
    }
    if (!found)
        return {};
    Squad *s = company ? squad(company) : nullptr;
    if (company && (!s || s->faction != faction || s->members.size() >= limits::squad_members))
        return {};
    const auto source = deployment ? deployment->building->handle : Handle{};
    if (!s)
        for (auto &candidate : squads_)
            if (candidate.faction == faction && candidate.rally_source == source &&
            (candidate.outpost < 0 || outposts_[candidate.outpost].garrison != candidate.id) &&
            (reinforce ? (candidate.rally_until > stats_.ticks && candidate.members.size() < 4)
                       : (candidate.rally_until == 0 && candidate.members.size() < limits::squad_members)) &&
            h.dist(reinforce ? candidate.rally_point : candidate.center, p) < (reinforce ? 17. : 24.))
                s = &candidate;
    const auto own_companies = reinforce ? std::count_if(squads_.begin(), squads_.end(),
        [&](const Squad &company) { return company.faction == faction; }) : 0;
    if (!s && (squads_.size() >= limits::squads ||
               (reinforce && own_companies >= static_cast<std::ptrdiff_t>(limits::squads / faction_count())))) {
        double nearest = std::numeric_limits<double>::infinity();
        for (auto &candidate : squads_)
            if (candidate.faction == faction && candidate.members.size() < limits::squad_members &&
                (candidate.outpost < 0 || outposts_[candidate.outpost].garrison != candidate.id)) {
                const double distance = h.dist(candidate.center, p);
                if (distance < nearest) {
                    nearest = distance;
                    s = &candidate;
                }
            }
    }
    if (!s) {
        if (squads_.size() >= limits::squads) {
            ++stats_.actor_overflow;
            return {};
        }
        squads_.push_back({next_squad_++, faction, {}, p, p});
        s = &squads_.back();
        s->assignment = next_assignment_[faction]++ % 3;
        if (reinforce) {
            s->rally_point = p;
            s->rally_source = source;
            const double cadence = catalog_.scenario.reinforce_seconds / std::max(.4, reinforce_rate);
            s->rally_until = stats_.ticks + static_cast<std::uint64_t>(
                std::clamp(2.65 * cadence, 2.7, 9.5) / limits::step);
        }
    }
    const auto handle = entities_.create(base, faction, p, def.health, def.speed, role, stats_.ticks);
    if (!handle)
        return {};
    auto *a = entities_.get(handle);
    a->values = ActorValues(def.health, def.speed, def.mana, def.mana_regen, def.stamina, def.stamina_regen,
                            def.has(Capability::Jump) ? def.jump_speed : 0, def.value_setup);
    a->values.set_base(Value::HealthRegen, def.mechanical ? 0 : def.health_regen);
    a->armor = def.armor;
    if (def.has(Capability::Aegis))
        a->aegis.emplace();
    remember_support(*a, true); // admit_spawn already validated this exact point.
    a->squad = s->id;
    a->navigation_component = home_component;
    a->yaw = std::atan2(-p.x, -p.z);
    a->think_at = stats_.ticks + ((handle.ref & 0xffffffffU) % 12);
    a->cooldown = random() * .5;
    if (!def.equipment.empty())
        for (auto modifier : catalog_.equipment.at(def.equipment).modifiers)
            a->values.add(std::move(modifier));
    s->members.push_back(handle);
    s->plan_due = true;
    spatial_.insert(*a, h);
    ++faction_stats_[faction].alive;
    ++faction_stats_[faction].spawned;
    stats_.peak_actors = std::max(stats_.peak_actors, entities_.size());
    return handle;
}
Handle World::spawn_reinforcement(const std::string &base, int faction) {
    if (arena_match_ || team_spawn_paused(faction) || !spawn_class_allowed(faction, base))
        return {};
    const auto unit = catalog_.units.find(base);
    if (unit == catalog_.units.end() || !unit->second.spawn)
        return {};
    std::uint32_t relief = 0;
    unsigned deficit = 0;
    const Outpost *staff = nullptr;
    if (!unit->second.has(Capability::Siege) && unit->second.has(Capability::Move))
        for (const auto &site : outposts_)
            if (site.owner == faction && site.defenders && site.building->enabled)
                if (const auto *company = squad(site.garrison); company && company->members.size() < site.strength) {
                    const auto needed = site.strength - static_cast<unsigned>(company->members.size());
                    if (can_deploy(faction, site.building->handle)) {
                        if (needed > deficit) {
                            deficit = needed;
                            staff = &site;
                        }
                    } else if (!relief)
                        relief = company->id;
                }
    if (staff)
        if (const auto recruit = spawn_actor(base, faction, staff->rally, true, staff, staff->garrison))
            return recruit;
    const bool besieged = castle_attacked(faction);
    const auto *preferred = besieged ? forward_deployment(faction) : nullptr;
    if (preferred)
        if (const auto recruit = spawn_actor(base, faction, preferred->rally, true, preferred, relief))
            return recruit;
    if (!outposts_.empty() && (besieged || faction_stats_[faction].spawned % 3 == 0)) {
        const auto start = faction_stats_[faction].spawned % outposts_.size();
        for (std::size_t i = 0; i < outposts_.size(); ++i) {
            const auto &site = outposts_[(i + start) % outposts_.size()];
            if (&site != preferred && can_deploy(faction, site.building->handle))
                if (const auto recruit = spawn_actor(base, faction, site.rally, true, &site, relief))
                    return recruit;
        }
    }
    return spawn_at_castle(base, faction, true, relief);
}
std::vector<Handle> World::spawn_detachment(const std::string &base, int faction, unsigned count) {
    if (arena_match_ || team_spawn_paused(faction) || count == 0 || count > 12 ||
        !valid_faction(faction) || !catalog_.units.contains(base) ||
        !catalog_.units.at(base).spawn)
        return {};
    // Reclaim casualties before checking capacity or recording the squad order
    // for rollback. The first spawn must see the same roster as the snapshot.
    if (!deaths_.empty())
        finish_deaths();
    if (!has_population_capacity(faction, count))
        return {};
    // Reserve the necessary company capacity before the atomic detachment.
    std::size_t available = (limits::squads - squads_.size()) * limits::squad_members;
    for (auto &s : squads_)
        if (s.faction == faction)
            available += limits::squad_members - s.members.size();
    if (available < count)
        return {};
    const auto prior_rng = rng_, prior_squad = next_squad_;
    const auto prior_assignment = next_assignment_[faction];
    std::vector<bool> prior_plan_due;
    for (const auto &s : squads_)
        prior_plan_due.push_back(s.plan_due);
    std::vector<Handle> made;
    for (unsigned i = 0; i < count; ++i) {
        auto h = spawn(base, faction);
        if (!h) {
            for (auto prior : made) {
                entities_.destroy(prior);
                --faction_stats_[faction].alive;
                --faction_stats_[faction].spawned;
                for (auto &s : squads_)
                    std::erase(s.members, prior);
            }
            rng_ = prior_rng;
            next_squad_ = prior_squad;
            next_assignment_[faction] = prior_assignment;
            std::erase_if(squads_, [&](auto &s) { return s.id >= prior_squad && s.members.empty(); });
            for (std::size_t j = 0; j < squads_.size(); ++j)
                squads_[j].plan_due = prior_plan_due[j];
            spatial_.rebuild(entities_, terrain_.space());
            return {};
        }
        made.push_back(h);
    }
    sound("deploy-confirmed", {}, 1, 0, 0, .22f);
    sound("deploy-confirmed", inspect(made.front())->position, .78f, .22f, .22f);
    return made;
}
int World::relation(int from, int to) const {
    if (!valid_faction(from) || !valid_faction(to))
        return 0;
    return relations_[from][to];
}
bool World::set_relation(int from, int to, int value, bool mirrored) {
    if (arena_match_ || !valid_faction(from) || !valid_faction(to) || from == to || value < -1 || value > 1)
        return false;
    relations_[from][to] = value;
    if (mirrored)
        relations_[to][from] = value;
    for (auto handle : entities_.live()) {
        auto *a = entities_.get(handle);
        if (auto *target = entities_.get(a->target)) {
            const auto mode = catalog_.attacks.at(catalog_.units.at(a->base).attack).mode;
            if (relation(a->faction, target->faction) != (mode == AttackMode::Heal ? 1 : -1))
                a->target = {};
        }
        if (auto *g = entities_.get(a->guard); g && relation(a->faction, g->faction) != 1)
            a->guard = {};
        if (a->ward_faction >= 0 && relation(a->ward_faction, a->faction) != 1) {
            a->ward_faction = -1;
            a->ward_source = 0;
            a->ward_credit = {};
            a->ward_health = a->ward_until = 0;
        }
        cancel_route(*a);
        a->think_at = 0;
    }
    plans_invalid_ = true;
    return true;
}
bool World::set_preset(const std::string &id) {
    if (arena_match_)
        return false;
    auto it =
        std::find_if(catalog_.presets.begin(), catalog_.presets.end(), [&](auto &p) { return p.id == id; });
    if (it == catalog_.presets.end())
        return false;
    for (int i = 0; i < static_cast<int>(faction_count()); ++i)
        for (int j = 0; j < static_cast<int>(faction_count()); ++j)
            if (i != j)
                set_relation(i, j, it->relations[i][j]);
    return true;
}
bool World::possess(Handle handle) {
    auto *a = entities_.get(handle);
    if (!a || !valid_faction(a->faction) || !catalog_.units.at(a->base).has(Capability::Move) ||
        (arena_match_ && !arena_match_->can_possess(handle))) {
        sound("possess-denied", {});
        return false;
    }
    const bool continuing_character = player_session_;
    const auto deployment = a->faction == player_faction_ ? player_spawn_ : Handle{};
    release();
    const auto control = combat_control_body(handle);
    if (auto *learner = combat_ai_controller(a->faction))
        learner->interrupt(learner->autonomous() && control ? control.pilot.ref : handle.ref);
    if (control)
        forget_autonomous_scene(control.pilot.ref);
    possessed_ = handle;
    a->controller = Controller::Player;
    a->combat_look.reset();
    a->combat_rune_hold_until = 0;
    a->combat_contacts.clear();
    a->combat_rotation_request = 0;
    a->combat_objective_credit = {};
    a->combat_mount_retry.reset();
    forget_autonomous_scene(handle.ref);
    a->autonomous_choice_tick = 0;
    a->autonomous_outcome = {};
    a->autonomous_motion = {};
    clear_activity(*a);
    a->duty = {};
    a->weapon = {};
    a->guard_until = 0;
    a->guard_window_until = 0;
    cancel_route(*a);
    a->state = ActorState::Player;
    a->target = {};
    a->guard = {};
    a->route.clear();
    a->moving = false;
    clear_player_input();
    if (arena_match_)
        arena_match_->player_slot_ = arena_match_->slots_.at(handle.ref);
    if (continuing_character || arena_match_) {
        player_session_ = true;
        player_base_ = a->base;
        player_faction_ = a->faction;
        player_spawn_ = deployment;
    }
    sound("possess-enter", {});
    return true;
}
void World::release() {
    if (auto *a = entities_.get(possessed_)) {
        dismount(*a, false);
        clear_activity(*a);
        if (player_noclip())
            set_player_noclip(false);
        sound("possess-release", {}, .7f);
        a->controller = Controller::SquadAI;
        a->weapon = {};
        a->guard_until = 0;
        lower_aegis(*a);
        if (a->aegis)
            a->aegis->latched = false;
        a->guard_window_until = 0;
        a->state = ActorState::Gathering;
        a->moving = false;
        a->think_at = 0;
        a->target = {};
        a->route.clear();
        a->manual_intent = false;
    }
    possessed_ = {};
    player_noclip_start_.reset();
    clear_player_input();
    player_session_ = false;
    player_base_.clear();
    player_spawn_ = {};
    respawn_at_ = 0;
}
void World::clear_player_input() {
    input_ = {};
    primary_pressed_ = secondary_pressed_ = primary_released_ = secondary_released_ = false;
    rune_placing_ = false;
    attack_buffer_until_ = 0;
    siege_aim_.reset();
    rune_aim_.reset();
    weapon_aim_ = {};
    mend_aim_ = ward_aim_ = {};
    judgment_aim_.reset();
    mount_requested_ = mount_primary_latched_ = mount_secondary_latched_ = false;
}
void World::player_intent(PlayerIntent intent) {
    if (!std::isfinite(intent.east) || !std::isfinite(intent.north) || !std::isfinite(intent.facing_yaw) ||
        !std::isfinite(intent.facing_pitch) || !std::isfinite(intent.swim_vertical) ||
        !std::isfinite(intent.blade_parallax)) {
        intent = {};
        intent.cancelled = true;
    }
    const double n = std::hypot(intent.east, intent.north);
    if (n > 1) {
        intent.east /= n;
        intent.north /= n;
    }
    intent.facing_pitch = std::clamp(intent.facing_pitch, -1.45, 1.45);
    intent.blade_parallax = std::clamp(intent.blade_parallax,-1.45,1.45);
    intent.swim_vertical = std::clamp(intent.swim_vertical, -1., 1.);
    if (!(intent.primary || intent.ability))
        mount_primary_latched_ = false;
    if (!intent.secondary)
        mount_secondary_latched_ = false;
    if (mount_primary_latched_)
        intent.primary = intent.ability = false;
    if (mount_secondary_latched_)
        intent.secondary = false;
    if (intent.cancelled) {
        if (auto *actor = entities_.get(possessed_); actor && actor->weapon.manual_release) {
            if (actor->weapon.phase == WeaponPhase::Draw)
                sound("bow-draw-cancel", actor->camouflage_until ? h3::Vec{} :
                      terrain_.space().offset(actor->position, -.25, 1.25, .28, actor->weapon.yaw), .65f);
            actor->weapon = {};
        }
        clear_player_input();
    } else {
        const bool was_held = input_.primary || input_.ability;
        const bool held = intent.primary || intent.ability;
        primary_pressed_ |= held && !was_held;
        primary_released_ |= !held && was_held;
        secondary_pressed_ |= intent.secondary && !input_.secondary;
        secondary_released_ |= !intent.secondary && input_.secondary;
        intent.extra_ability_taps = (intent.extra_ability_taps | input_.extra_ability_taps) &
                                    ((1U << extra_ability_slots) - 1);
    }
    input_ = intent;
}
bool World::queue_player_ability(Handle actor, AbilitySlot slot) {
    const auto index = static_cast<unsigned>(slot);
    const auto *body = inspect(actor);
    if (!body || actor != possessed_ || body->controller != Controller::Player || input_.cancelled ||
        index >= extra_ability_slots || catalog_.units.at(body->base).extra_abilities[index].empty())
        return false;
    input_.extra_ability_taps |= 1U << index;
    return true;
}
bool World::move_to(Handle handle, h3::Vec target) {
    auto *a = entities_.get(handle);
    if (!a || !catalog_.units.at(a->base).has(Capability::Move) || !terrain_.valid_position(target) ||
        !supported(target, catalog_.units.at(a->base).radius) ||
        !static_clear(target, catalog_.units.at(a->base).radius))
        return false;
    clear_activity(*a);
    // An explicit command retains its exact floor and destination. AI formation
    // admission may repair a blocked generated goal, but never a public request.
    a->path_request.reset();
    cancel_route(*a);
    a->manual_intent = true;
    route(*a, target);
    a->manual_intent = a->moving;
    return a->moving || terrain_.space().dist(a->position, target) <= .35;
}
bool World::use_primary(Handle handle, Handle target) {
    auto *a = entities_.get(handle);
    if (!a || !attack(*a, target))
        return false;
    clear_activity(*a);
    return true;
}
bool World::add_modifier(Handle h, Modifier m) {
    auto *values = editable_values(h);
    return values && values->add(std::move(m));
}
bool World::remove_modifier(Handle h, const std::string &source) {
    auto *values = editable_values(h);
    if (!values)
        return false;
    values->remove(source);
    return true;
}
bool World::set_value(Handle h, Value v, double n) {
    auto *values = editable_values(h);
    return values && values->set_base(v, n);
}
void World::replan() {
    spatial_.rebuild(entities_, terrain_.space());
    patrol_route_budget_ = 2;
    for (auto &s : squads_) {
        s.plan_due = false;
        plan_squad(s);
    }
    plans_invalid_ = false;
}
void World::feedback(const std::string &sound, h3::Vec p, Feedback kind, int faction, std::string_view cue,
                     Handle recipient, std::optional<h3::Vec> origin, std::string_view presentation_id) {
    if (events_.size() < limits::events)
        events_.push_back({sound, p, kind, faction, cue});
    else
        ++stats_.event_overflow;
    if (kind != Feedback::Hoof && kind != Feedback::Melee) {
        if (effects_.size() < limits::effects)
            effects_.push_back({p, kind, faction, 0,
                                kind == Feedback::Collapse ? 1.8 : kind == Feedback::Heal ? .8 :
                                kind == Feedback::Block || kind == Feedback::Scrape ? .24 :
                                kind == Feedback::Pulse || kind == Feedback::Impact ? .32 : .5, recipient, origin,
                                AbilityKind::None, AbilityStage::Cast, 0, {}, presentation_id});
        else
            ++stats_.effect_overflow;
    }
    stats_.peak_effects = std::max(stats_.peak_effects, effects_.size());
}
void World::finish_deaths() {
    for (auto dead : deaths_) {
        forget_autonomous_scene(dead.ref);
        entities_.destroy(dead);
        for (auto &s : squads_)
            std::erase(s.members, dead);
    }
    deaths_.clear();
    std::erase_if(squads_, [](auto &s) { return s.members.empty(); });
    if (possessed_ && !entities_.get(possessed_)) {
        possessed_ = {};
        player_noclip_start_.reset();
        clear_player_input();
        if (player_session_ && !arena_match_) {
            respawn_at_ = time() + 5;
            if (match_respawn_wave_) {
                if (!match_respawn_enabled_) {
                    end_player_session();
                } else {
                    const auto [period, anchor] = *match_respawn_wave_;
                    const auto elapsed = stats_.ticks > anchor ? stats_.ticks - anchor : 0;
                    const auto deadline = anchor + ((elapsed + period - 1) / period) * period;
                    respawn_at_ = deadline * limits::step;
                }
            }
        }
    }
}
unsigned World::reinforcement_quota(unsigned faction) const {
    const auto count = static_cast<unsigned>(faction_count());
    return population_limit / count + (faction < population_limit % count);
}

void World::step_reinforcements() {
    const auto per_team = population_per_team();
    if (arena_match_ || reinforce_rate <= 0 || per_team == 0u) {
        reinforcement_slots_ = 0;
        return;
    }
    const auto alive = [&](unsigned team) {
        return per_team ? team_population(static_cast<int>(team)) : faction_stats_[team].alive;
    };
    reinforce_clock_ += limits::step * std::clamp(reinforce_rate, 0.0, 3.0);
    if (reinforce_clock_ >= catalog_.scenario.reinforce_seconds) {
        reinforce_clock_ -= catalog_.scenario.reinforce_seconds;
        reinforcement_slots_ = static_cast<unsigned>(faction_count());
        for (unsigned team = 0; team < faction_count(); ++team)
            if (!team_spawn_paused(team) && 2 * alive(team) < reinforcement_quota(team))
                reinforcement_slots_ += 2;
    }
    const bool respawning = player_respawning();
    const auto capacity = per_team ? limits::actors : population_limit;
    if (reinforcement_slots_ == 0 || population() + respawning >= capacity)
        return;
    unsigned chosen = faction_count();
    unsigned largest_deficit = 0;
    for (unsigned i = 0; i < faction_count(); ++i) {
        const unsigned team = (reinforcement_team_ + i) % faction_count();
        const auto quota = reinforcement_quota(team);
        const bool reserve_player = per_team && respawning && static_cast<int>(team) == player_faction_;
        const auto occupied = alive(team) + reserve_player;
        if (!team_spawn_paused(team) && reinforcement_weights_[team] > 0 &&
            stats_.ticks >= reinforcement_retry_[team] && quota > occupied &&
            quota - occupied > largest_deficit) {
            chosen = team;
            largest_deficit = quota - occupied;
        }
    }
    if (chosen == faction_count())
        return;
    --reinforcement_slots_;
    reinforcement_team_ = (chosen + 1) % faction_count();
    double choice = random() * reinforcement_weights_[chosen];
    for (const auto &[id, unit] : catalog_.units)
        if (unit.spawn && unit.reinforce && unit.weight > 0 && spawn_class_allowed(chosen, id) && (choice -= unit.weight) <= 0) {
            if (!spawn_reinforcement(id, static_cast<int>(chosen)))
                reinforcement_retry_[chosen] = stats_.ticks + 12;
            break;
        }
}
void World::set_fast_forward(bool enabled) {
    fast_forward_ = enabled;
    for (auto *learner : combat_active_learners_)
        learner->set_fast_forward(enabled);
    if (enabled) {
        clear_sounds();
        remnants_.clear();
    }
}

void World::step() {
    if (arena_match_ && !arena_match_->ready()) {
        refresh_arena_lineup();
        return;
    }
    const auto started = std::chrono::steady_clock::now();
    if (combat_drill_)
        combat_drill_->step(*this);
    events_.clear();
    ++stats_.ticks;
    control_inputs_.clear();
    if (stats_.ticks % 60 == 0 && !combat_rewards_.empty())
        std::erase_if(combat_rewards_, [&](const auto &entry) {
            const auto &record = entry.second;
            return stats_.ticks - std::max(record.damage_tick, record.heal_tick) > 900 || !inspect(record.target);
        });
    lua_plans_ = 0;
    steering_check_budget_ = 8;
    for (auto &e : effects_)
        e.age += limits::step;
    for (auto &item : combat_texts_)
        item.age += limits::step;
    std::erase_if(combat_texts_, [](const auto &item) { return item.age >= 1.05; });
    for (auto &link : healing_links_)
        link.age += limits::step;
    std::erase_if(healing_links_, [](const auto &link) { return link.age >= link.life; });
    std::erase_if(effects_, [](auto &e) { return e.age >= e.life; });
    step_fortresses();
    if (arena_match_) {
        arena_match_->respawn(*this);
        arena_match_->plan_objectives(*this);
    } else
        step_reinforcements();
    step_corpses();
    step_animals();
    sync_vehicle_passengers();
    const auto handles = entities_.live();
    for (auto handle : handles)
        if (auto *actor = entities_.get(handle)) {
            actor->values.expire(stats_.ticks);
            refresh_water(*actor);
        }
    spatial_.rebuild(entities_, terrain_.space());
    patrol_route_budget_ = 2;
    for (auto &s : squads_)
        if (plans_invalid_ || s.plan_due || stats_.ticks % 23 == s.id % 23) {
            s.plan_due = false;
            plan_squad(s);
        }
    plans_invalid_ = false;
    // Route service updates goals and path state, leaving sight endpoints
    // and contact ranges intact. Team chat can replace a tactical order.
    if (!chat_model_enabled_ && gpu_combat_sight_available())
        prepare_combat_sight(handles);
    service_routes();
    if (chat_model_enabled_)
        plan_team_chat(handles);
    plan_combat_ai(handles);
    for (auto handle : handles) {
        auto *a = entities_.get(handle);
        if (!a)
            continue;
        expire_combat_effects(*a);
        step_ability_status(*a);
        a = entities_.get(handle);
        if (!a) continue;
        const double previous_cooldown = a->cooldown;
        a->cooldown = std::max(0.0, a->cooldown - limits::step);
        const auto &unit = catalog_.units.at(a->base);
        if (!unit.mechanical) {
            const double maximum = a->values.effective(Value::MaxHealth);
            const double recovery = maximum * a->values.effective(Value::HealthRegen) * limits::step;
            if (recovery > 0 && a->values.health() < maximum && stats_.ticks > a->health_regen_after)
                heal_actor(*a, recovery);
            else if (recovery < 0 && !a->god && a->values.health() > 1)
                a->values.damage(std::min(-recovery, a->values.health() - 1));
        }
        const bool player = a->controller == Controller::Player;
        const auto mana_cost = player ? catalog_.attacks.at(unit.attack).mana_cost : 0.;
        if (player && previous_cooldown > 0 && a->cooldown == 0)
            sound("ability-ready", {}, .46f);
        a->flash = std::max(0.0, a->flash - limits::step);
        a->attack_flash = std::max(0.0, a->attack_flash - limits::step);
        a->mana_delay = std::max(0.0, a->mana_delay - limits::step);
        if (a->role == ActorRole::Animal && !a->solid_body)
            continue;
        const double mana_before = a->values.mana();
        if (a->weapon.phase != WeaponPhase::Charge)
            a->values.regenerate(limits::step, a->mana_delay > 0 ? .25 : 1);
        a->values.regenerate_class_resources(limits::step);
        if (player && mana_before < mana_cost && a->values.mana() >= mana_cost)
            sound("mana-ready", {}, .64f);
        if (a->vehicle)
            continue;
        if (a->attached_to) {
            a->moving=false;
            if (player) {
                a->facing_requested=input_.facing;
                a->facing_yaw=input_.facing_yaw;a->facing_pitch=input_.facing_pitch;
                if (input_.facing)a->yaw=input_.facing_yaw;
            } else if (externally_controlled(handle)) {
                prepare_actor_controls(*a);
                a->moving = false;
                update_guard(*a);
                orient_actor(*a);
            } else if (autonomous_policy(handle)) {
                const auto previous = a->position;
                const double yaw = a->yaw, pitch = a->facing_pitch;
                update_combat_look(*a);
                update_guard(*a);
                orient_actor(*a);
                a->facing_yaw = a->yaw;
                record_autonomous_motion(*a, previous, yaw, pitch);
            }
            continue;
        }
        const bool was_sprinting = a->sprinting;
        a->sprinting = false;
        update_activity(*a);
        if (a->controller == Controller::Player) {
            a->state = ActorState::Player;
            const auto &h = terrain_.space();
            const double n = std::hypot(input_.east, input_.north);
            a->facing_requested = input_.facing;
            a->facing_yaw = input_.facing_yaw;
            a->facing_pitch = input_.facing_pitch;
            if (n > .01) {
                a->moving = true;
                a->manual_intent = false;
                a->move_goal = h.offset(a->position, input_.east * 2, 0, input_.north * 2);
                a->route.clear();
            } else if (!a->manual_intent)
                a->moving = false;
            if (a->weapon.phase == WeaponPhase::Blade && a->weapon.thrust && !a->weapon.sneak_attack &&
                a->weapon.elapsed < thrust_windup && !a->airborne) {
                a->moving = true;
                a->manual_intent = false;
                a->move_goal = h.offset(a->position, 0, 0, .9, a->weapon.yaw);
            }
        } else if (externally_controlled(handle)) {
            prepare_actor_controls(*a);
        } else if (!ai || !a->ai) {
            a->moving = false;
            a->values.velocity = 0;
        } else if (a->role != ActorRole::Animal && (!a->manual_intent || !a->moving) && stats_.ticks >= a->think_at)
            plan_actor(*a);
        const double old_yaw = a->yaw, old_pitch = a->facing_pitch;
        if (!player && combat_ai_ && !externally_controlled(handle))
            update_combat_look(*a);
        if (a->vehicle)
            continue; // A validated use can transfer this pilot into a rig.
        // Local learned steps borrow the movement goal for this step. Keep the
        // company's route, pending search and waypoint intact for the next tick.
        const bool native_moving = a->moving;
        const auto native_goal = a->move_goal;
        const auto native_waypoint = a->waypoint;
        bool follow_route = false;
        const auto policy_goal = combat_move_goal(*a, follow_route);
        const bool local_step = policy_goal && !follow_route;
        // Autonomous route following can consume reached native nodes while
        // producing this local heading. Preserve that committed progress when
        // the temporary movement target is returned to its owner below.
        const auto autonomous_waypoint = a->waypoint;
        const auto *choice = combat_choice(*a);
        const bool score_pressure = choice && choice->pressure != combat_ai::MeleePressure::None;
        const bool policy_sprint = policy_goal && choice && (choice->autonomous
            ? choice->autonomous->pressed(combat_ai::AutoSprint)
            : (choice->intent == combat_ai::Intent::Sprint || choice->intent == combat_ai::Intent::Thrust));
        std::vector<int> native_route;
        if (policy_goal) {
            if (local_step) native_route.swap(a->route);
            a->move_goal = *policy_goal;
            a->moving = true;
        }
        const bool hold_cast = !player && a->mount.casting() &&
            (!combat_policy_owns(*a) || (!policy_goal && !a->manual_intent));
        const bool hold_step = combat_holds_position(*a) || a->sap_until > time() || hold_cast;
        if (hold_step)
            a->moving = false;
        if (player || a->mount.phase != MountPhase::Foot)
            step_mount_intent(*a, policy_goal && !hold_step ? choice : nullptr);
        orient_actor(*a);
        if (combat_drill_ && choice && choice->tick == stats_.ticks)
            combat_drill_->observe_choice(*this, *a, *choice, old_yaw, old_pitch);
        // Sprint is a native movement request. Empty pools must recover to
        // a reserve before a held key can restart it.
        const double capacity = a->values.effective(Value::MaxStamina);
        const double cost = a->values.effective(Value::SprintDrain) * limits::step;
        update_guard(*a);
        const bool player_sprint = a->controller == Controller::Player && input_.sprint && !input_.secondary;
        const bool scripted_sprint = actor_controls(handle) && actor_controls(handle)->sprint;
        if ((player_sprint || policy_sprint || scripted_sprint) && a->moving && a->sneaking)
            reveal_sneak(*a, {});
        const bool ai_sprint = a->controller == Controller::SquadAI && ai && a->ai &&
                               !combat_policy_owns(*a) && !externally_controlled(handle) &&
                               a->state == ActorState::Retreating && !a->blocked_at &&
                               unit.radius < 1 && a->guard_raise < .10;
        const bool wants_sprint = (player_sprint || ai_sprint || policy_sprint || scripted_sprint) && !a->manual_intent && !a->sneaking &&
                                  a->weapon.phase == WeaponPhase::Idle && !a->action_disabled(time()) &&
                                  !a->mount.traveling();
        a->sprinting = wants_sprint && a->moving && !a->airborne && !a->water.swimming() &&
                       a->water.mode != water::Mode::Wade && !a->step_target && capacity > 0 &&
                       (a->god || cost == 0 ||
                        a->values.stamina() >= std::max(cost, was_sprinting ? 0. : capacity * .12));
        const auto before_move = a->position;
        const auto before_walk = a->walk;
        const bool was_airborne = a->airborne;
        move(*a, local_step);
        record_autonomous_motion(*a, before_move, old_yaw, old_pitch);
        step_breath(*a);
        if (!a->values.alive())
            continue;
        step_mount_travel(*a, before_move);
        if (policy_goal || hold_step) {
            a->move_goal = native_goal;
            a->moving = native_moving;
            if (local_step) {
                a->route.swap(native_route);
                a->waypoint = choice && choice->autonomous ? autonomous_waypoint : native_waypoint;
            }
        }
        if (unit.has(Capability::Sneak) || a->camouflage_until) {
            const double half_pi = std::numbers::pi * .5;
            if (was_airborne && !a->airborne)
                sneak_noise(*a, 8.);
            else if (!a->airborne && std::floor((before_walk - half_pi) / std::numbers::pi) !=
                                     std::floor((a->walk - half_pi) / std::numbers::pi))
                sneak_noise(*a, a->sneaking ? 2.6 : a->sprinting ? 8.4 : 5.5);
        }
        if (player)
            carry_player_intent(*a, before_move);
        else if (a->combat_look) {
            a->combat_look->yaw = terrain_.space().transport_yaw(before_move, a->position, a->combat_look->yaw);
            a->facing_yaw = a->yaw;
        }
        if (const auto *current = score_pressure ? combat_choice(*a) : nullptr)
            reward_combat_pressure(*a, *current, before_move);
        if (!player && a->combat_travel.active)
            reward_combat_travel(*a, before_move);
        if (a->sprinting) {
            if (choice && choice->autonomous && choice->autonomous->pressed(combat_ai::AutoSprint))
                a->autonomous_outcome.accepted_triggers |= 1U << combat_ai::AutoSprint;
            if (policy_sprint) {
                combat_ai_controller(a->faction)->note_sprint();
                combat_reward(combat_credit(*a), -.004f);
            }
            if (!a->god)
                a->values.drain(Value::StaminaCurrent, cost);
            a->stamina_delay = 1;
        } else if (a->stamina_delay > 0)
            a->stamina_delay = std::max(0.0, a->stamina_delay - limits::step);
        else if (a->values.stamina() < capacity)
            a->values.restore(Value::StaminaCurrent, a->values.effective(Value::StaminaRegen) * limits::step);
        if (was_sprinting && !a->sprinting && !a->airborne)
            sound(player_sprint && a->values.stamina() < cost ? "breathing-depleted" : "breathing-recovery",
                  terrain_.space().offset(a->position, 0, 1.55, 0), player ? .82f : .49f);
    }
    sync_vehicle_passengers();
    spatial_.rebuild(entities_, terrain_.space());
    {
        ScopedNativeTiming timer(stats_.cpu.combat);
        update_awareness(handles);
        refresh_aegis(handles);
        step_runes();
        step_ability_fields();
        if (primary_pressed_)
            attack_buffer_until_ = stats_.ticks + 3;
        for (auto handle : handles) {
            auto *a = entities_.get(handle);
            if (!a || a->role == ActorRole::Animal || a->vehicle)
                continue;
            if (a->mount.traveling()) {
                if (externally_controlled(handle)) apply_actor_controls(*a);
                if (combat && !a->action_disabled(time()) && combat_policy_owns(*a))
                    apply_combat_action(*a);
                continue;
            }
            if (a->controller == Controller::Player && !input_.cancelled) {
                const auto &unit = catalog_.units.at(a->base);
                bool used_class_ability = false;
                for (unsigned slot = 0; slot < extra_ability_slots; ++slot)
                    if ((input_.extra_ability_taps & (1U << slot)) != 0 && cast_extra_ability(*a, slot)) {
                        used_class_ability = true;
                        break;
                    }
                if (used_class_ability)
                    continue;
                bool use_secondary = secondary_pressed_;
                if (unit.has(Capability::Rune)) {
                    rune_placing_ |= combat && secondary_pressed_;
                    use_secondary = rune_placing_ && secondary_released_ && !input_.secondary;
                    if (!combat || !input_.secondary)
                        rune_placing_ = false;
                }
                if (use_secondary && secondary(*a, {}, a->facing_requested))
                    continue;
            }
            // Resolve the optical ray after movement, including the physical
            // step during a thrust. No renderer, actor ID or target point
            // enters the simulation through this input.
            if(handle==possessed_ && a->controller==Controller::Player && a->facing_requested &&
               input_.facing && !input_.cancelled && input_.blade_parallax!=0)
                a->facing_pitch=player_blade_elevation(*a,input_.blade_parallax);
            const bool policy_owned = combat_policy_owns(*a);
            if (advance_weapon(*a) || a->action_disabled(time()))
                continue;
            if (!combat) {
                // A live objective drill may disable attacks independently.
                if (const auto *command = actor_controls(handle); command && command->interact && externally_controlled(handle))
                    apply_actor_controls(*a);
                continue;
            }
            if (a->controller == Controller::Player) {
                const auto &unit = catalog_.units.at(a->base);
                if (primary_pressed_ && a->cooldown > 1e-9)
                    sound("ability-cooling", {}, .6f);
                const bool buffered = attack_buffer_until_ >= stats_.ticks && unit.has(Capability::Melee);
                if (!input_.cancelled && (input_.primary || input_.ability || buffered) &&
                    attack(*a, input_.target, true))
                    attack_buffer_until_ = 0;
            } else if (externally_controlled(handle)) {
                apply_actor_controls(*a);
            } else if (policy_owned) {
                apply_combat_action(*a);
            } else if (ai && a->ai) {
                if (a->sneaking && stats_.ticks < a->sneak_cover_until)
                    continue;
                const bool check_secondary = a->sneak_vanish_ready || (stats_.ticks + (handle.ref & 0xffffffffU)) % 7 == 0;
                if (check_secondary && secondary(*a, a->target, false, true))
                    continue;
                const auto &unit = catalog_.units.at(a->base);
                bool used_class_ability = false;
                for (unsigned slot = 0; check_secondary && slot < extra_ability_slots; ++slot)
                    if (const auto *ability = class_ability(unit, slot); ability && plan_class_ability(*a, slot, *ability)) {
                        used_class_ability = true;
                        break;
                    }
                if (!used_class_ability)
                    attack(*a, a->target, false, true);
            }
        }
        primary_pressed_ = secondary_pressed_ = primary_released_ = secondary_released_ = false;
        input_.extra_ability_taps = 0;
        if (!fast_forward_)
            step_remnants();
        step_projectiles();
        finish_deaths();
        if (!fast_forward_)
            update_weapon_aim();
    }
    update_outposts();
    if (!arena_match_ && player_respawning() && time() >= respawn_at_) {
        const auto base = player_base_;
        const auto faction = player_faction_;
        if (!spawn_class_allowed(faction, base)) {
            end_player_session();
        } else if (auto body = spawn_player_body(base, faction, player_spawn_)) {
            possess(body);
            sound("player-respawn", {}, .93f);
            player_session_ = true;
            player_base_ = base;
            player_faction_ = faction;
        } else
            respawn_at_ = time() + 1;
    }
    // The small practice lanes have few repeat contacts per volume pair.
    // Spend their unpaced ticks on live queries instead of speculative proofs.
    if (!(fast_forward_ && combat_drill_) && adaptive_combat() && ai && combat &&
        std::chrono::steady_clock::now() - started < std::chrono::milliseconds(24)) {
        sight_table_.compile(terrain_, structures_, geometry_revision_, stats_.ticks);
        sight_stats_.table_rows = sight_table_.compiled();
    }
    if (arena_match_)
        arena_match_->advance(*this);
    stats_.last_tick_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
}
std::uint64_t World::digest() const {
    std::uint64_t hash = 1469598103934665603ULL;
    auto add = [&](std::uint64_t v) {
        hash ^= v;
        hash *= 1099511628211ULL;
    };
    const auto add_real = [&](double value) {
        std::uint64_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        add(bits);
    };
    const auto add_position = [&](h3::Vec position) {
        for (double coordinate : {position.t, position.x, position.y, position.z})
            add_real(coordinate);
    };
    add(rng_);
    add(stats_.ticks);
    add(ai);
    add(combat);
    add(combat_miss_penalty);
    add(population_limit);
    add(limit_population_per_team_);
    add_real(reinforce_rate);
    for (std::size_t faction = 0; faction < faction_count(); ++faction)
        add(spawn_pauses_[faction]);
    if (arena_match_ && arena_match_->rules().randomize_team_spawns)
        for (int faction = 0; faction < static_cast<int>(faction_count()); ++faction)
            add(deployment_site(faction));
    if (arena_match_ && !arena_match_->controls().empty()) {
        add(0x4152454e414350U);
        add(arena_match_->round());
        for (unsigned team = 0; team < faction_count(); ++team)
            add(static_cast<std::uint64_t>(arena_match_->score(team)));
        for (const auto &control : arena_match_->controls()) {
            add(control.owner + 1);
            add(control.attacker + 1);
            add(control.progress);
            add(control.contested);
            add(control.captures);
        }
    }
    add(possessed_.ref & 0xffffffffU);
    add(player_noclip());
    add(battleground_stealth_);
    for (auto &row : relations_)
        for (int r : row)
            add(r + 1);
    for (auto handle : entities_.live()) {
        auto *a = entities_.get(handle);
        add(handle.ref & 0xffffffff);
        for (char ch : a->base)
            add(static_cast<unsigned char>(ch));
        add(a->faction);
        add(static_cast<unsigned>(a->armor));
        add(static_cast<unsigned>(a->controller));
        add(a->ai);
        add(a->god);
        add(a->immortal);
        add(a->sprinting);
        add(static_cast<unsigned>(a->weapon.phase));
        add(a->weapon.reverse);
        add(a->weapon.left_hand);
        add(a->alternate_swing);
        add(a->weapon.manual_release);
        add(a->weapon.thrust);
        if (a->weapon.keep_only)
            add(0x4b454550U);
        add(static_cast<unsigned>(a->weapon.contact));
        add(a->guard_timing_armed);
        add(a->ward_faction + 1);
        add(a->traffic_until);
        add(a->airborne);
        add(static_cast<unsigned>(a->water.mode));
        add(a->water.mouth_wet);
        add(a->water.ascend_until);
        add(a->water.breath.remaining);
        add(a->water.breath.drowning_clock);
        add(a->stepping_off);
        if (a->contact_support)
            add(0x434f4e54U);
        add(a->health_regen_after);
        add(a->sneaking);
        if (a->combat_state.active(stats_.ticks))
            add(a->combat_state.since);
        add(a->combat_state.until);
        if (a->mount.phase != MountPhase::Foot) {
            add(static_cast<unsigned>(a->mount.phase));
            add(a->mount.since);
            add(a->mount.indoor_until);
            add_real(a->mount.gait);
            add_real(a->mount.special_at);
            if (a->mount.neural) {
                add(0x4d4f554eU);
                add_position(a->mount.start);
            }
        }
        if (a->combat_mount_retry) {
            add(0x4d525452U);
            add_position(*a->combat_mount_retry);
        }
        if (a->ward_active(time()))
            add(a->ward_source & 0xffffffffU);
        add(a->weapon.sneak_attack);
        if (a->aegis) {
            add(a->aegis->latched);
            for (const auto ally : a->aegis->allies)
                add(ally.ref & 0xffffffffU);
            for (double value : {a->aegis->health, a->aegis->until, a->aegis->ready_at})
                add_real(value);
        }
        if (catalog_.units.at(a->base).has(Capability::Sneak)) {
            add(a->sneak_finish_target.ref & 0xffffffffU);
            add(a->sneak_finish_before);
            add(a->sneak_vanish_ready);
            add(a->sneak_cover_until);
            for (double value : {a->sneak_ready_at, a->noise_until, a->noise_range, a->noise_point.t,
                                 a->noise_point.x, a->noise_point.y, a->noise_point.z})
                add_real(value);
        }
        add(a->awareness.size());
        for (const auto &contact : a->awareness) {
            add(contact.target.ref & 0xffffffffU);
            add(static_cast<unsigned>(contact.state));
            for (double value : {contact.suspicion, contact.expires_at, contact.seen_at, contact.stimulated_at, contact.last_known.t,
                                 contact.last_known.x, contact.last_known.y, contact.last_known.z})
                add_real(value);
        }
        for (double v :
             {a->position.t, a->position.x, a->position.y, a->position.z, a->values.health(),
              a->values.morale, a->cooldown, a->values.mana(), a->mana_delay, a->yaw, a->vertical_speed,
              a->air_velocity.t, a->air_velocity.x, a->air_velocity.y, a->air_velocity.z,
              a->values.stamina(), a->stamina_delay, a->weapon.elapsed, a->weapon.yaw,
              a->weapon.pitch, a->weapon.ready_at, a->weapon.contact_at, a->guard_raise, a->guard_window_until,
              a->guard_broken_until, a->stagger_until, a->secondary_ready_at, a->ward_until, a->ward_health,
              a->ward_recast_at}) {
            add_real(v);
        }
        for (const auto resource : class_resource_pools) {
            const auto &pool = pool_values[static_cast<unsigned>(resource)];
            add_real(a->values.effective(pool.current));
            add_real(a->values.effective(pool.capacity));
            add_real(a->values.effective(pool.regen));
        }
        add_real(a->values.effective(Value::RagePerMeleeHit));
        for (unsigned slot = 0; slot < a->ability_ready_at.size(); ++slot)
            if (a->ability_ready_at[slot] > time()) {
                add(0x4142494cU);
                add(slot);
                add_real(a->ability_ready_at[slot]);
            }
        for (double until : {a->camouflage_until, a->camouflage_quiet_until, a->intervene_until, a->sap_until,
                             a->primed_arrow_until, a->primed_poison_until})
            add_real(until > time() ? until : 0.);
        add(a->judged_by & 0xffffffffU);
        if (a->arrow_shield_hit_tick && stats_.ticks - a->arrow_shield_hit_tick < arrow_shield_memory_ticks) {
            add(0x424c4f43U);
            add(a->arrow_shield_hit_tick);
        }
        for (const auto *effects : {&a->buffs, &a->debuffs}) {
            for (const auto &effect : *effects) {
                if (!effect.active(stats_.ticks))
                    continue;
                add(effects == &a->buffs ? 0x42554646U : 0x44454246U);
                add(effect.id);
                add(effect.source & 0xffffffffU);
                add(effect.expires);
                add(effect.stacks);
                add(effect.next_pulse);
                add_real(effect.modifier_factor);
                for (double value : effect.data)
                    add_real(value);
            }
        }
    }
    for (auto &p : projectiles_) {
        add(p.source & 0xffffffff);
        add(static_cast<std::uint64_t>(p.age * 1e9));
        if (p.stone) {
            const auto &stone = *p.stone;
            add(stone.grounded);
            for (double value : {p.position.t, p.position.x, p.position.y, p.position.z, stone.velocity.t,
                                 stone.velocity.x, stone.velocity.y, stone.velocity.z, stone.age, stone.still}) {
                std::uint64_t bits;
                std::memcpy(&bits, &value, sizeof(bits));
                add(bits);
            }
            for (const auto handle : stone.struck)
                add(handle.ref & 0xffffffff);
        }
    }
    for (const auto &rune : runes_) {
        add(rune.caster & 0xffffffffU);
        add(rune.site.support.ref & 0xffffffffU);
        add(rune.site.patch);
        for (double value : {rune.site.position.x, rune.site.position.y, rune.site.position.z,
                             rune.arms_at, rune.expires_at, rune.damage})
            add(static_cast<std::int64_t>(value * 1e5));
    }
    for (const auto &field : consecrations_) {
        add(field.instance);
        add(field.caster.ref & 0xffffffffU);
        add(field.site.support.ref & 0xffffffffU);
        add(field.site.patch);
        for (double value : {field.site.position.t, field.site.position.x, field.site.position.y, field.site.position.z,
                             field.expires, field.next_pulse, field.radius, field.damage, field.period})
            add_real(value);
        add(static_cast<unsigned>(field.damage_type));
    }
    for (const auto &f : fortresses_) {
        add_real(f.health());
        add_real(f.max_health());
        add_real(f.values.effective(Value::HealthRegen));
        add_real(f.values.effective(Value::DamageTakenMultiplier));
        add(f.health_regen_after);
        add(static_cast<unsigned>(f.armor));
        add(f.god);
        add(f.immortal);
    }
    for (const auto &company : squads_) {
        add(company.id);
        add(company.rally_until);
        add(company.raid_keep + 1);
        add(company.outpost + 1);
        add_real(company.claim_since);
    }
    for (const auto &site : outposts_) {
        add(site.owner + 1);
        add(site.garrison);
        add(site.defenders);
        add_real(site.attacked_until);
    }
    for (const auto &site : habitats_) {
        add(site.body.ref & 0xffffffffU);
        add(site.next_spawn);
        add(site.next_move);
        add(site.post);
    }
    return hash;
}
} // namespace curved
