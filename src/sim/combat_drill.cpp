#include "sim/combat_drill.hpp"
#include "ai/combat_learner.hpp"
#include "sim/weapon.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace curved {
namespace {
using combat_ai::Intent;
constexpr auto target_id = "core:ai_test_target";
constexpr auto cover_id = "core:ai_test_cover";
constexpr std::array fighters{"core:swordsman", "core:infiltrator", "core:oathkeeper", "core:archer", "core:arcanist"};
constexpr std::array shooters{"core:archer", "core:arcanist"};
constexpr unsigned round_ticks = 8 * 30;
constexpr unsigned duel_ticks = 20 * 30;
constexpr double duel_leash = 13.;
constexpr double tau = 2 * std::numbers::pi;
constexpr double spacing = 46;
constexpr double walking_speed = 2.3;
constexpr double first_row_bias = -4;
constexpr double ambush_health = 108;
constexpr double moving_threshold = .25;
constexpr float accuracy_update = .10f;
constexpr float maximum_acquisition_bonus = .06f;

struct Look {
    double yaw, pitch;
};

std::size_t lane_columns(const CombatDrillOptions &options) {
    return std::clamp<std::size_t>(options.classes.size(), 1, 4);
}

std::size_t lane_rows(const CombatDrillOptions &options) {
    const auto columns = lane_columns(options);
    return std::max<std::size_t>(1, (options.classes.size() * options.copies + columns - 1) / columns);
}

double first_row_north(const CombatDrillOptions &options) {
    return first_row_bias - (lane_rows(options) - 1) * .5 * spacing;
}

std::pair<double, double> lane_coordinates(const CombatDrillOptions &options, std::size_t lane) {
    const auto columns = lane_columns(options);
    return {(static_cast<double>(lane % columns) - (columns - 1) * .5) * spacing,
            first_row_north(options) + static_cast<double>(lane / columns) * spacing};
}

void patrol_order(World &world, Handle actor, h3::Vec destination, double contact_range) {
    if (!world.set_tactical_order(actor, destination, 0., contact_range, true,
                                  TacticalOrder::Combat::Native, {}, contact_range > 0))
        throw std::runtime_error("Could not set an AI Test Cell patrol.");
    // A drill route is an explicit command. Script-owned actors may replace
    // tactical intentions, but preserve admitted move commands until arrival.
    if (world.externally_controlled(actor) && !world.move_to(actor,destination))
        throw std::runtime_error("Could not admit an AI Test Cell patrol route for " + world.inspect(actor)->base +
            " (distance " + std::to_string(world.terrain().space().dist(world.inspect(actor)->position,destination)) +
            ", speed " + std::to_string(world.inspect(actor)->values.effective(Value::MoveSpeed)) + ").");
}

void advance_patrol(World &world, CombatDrill::Patrol &patrol) {
    const auto *actor = world.inspect(patrol.actor);
    if (actor && world.terrain().space().dist(actor->position, patrol.ends[patrol.destination]) <= .65) {
        patrol.destination ^= 1U;
        patrol_order(world, patrol.actor, patrol.ends[patrol.destination], .5);
    }
}

void advance_target(World &world, CombatDrill::Lane &lane) {
    if (!lane.target_route || !world.inspect(lane.target))
        return;
    auto &route = *lane.target_route;
    const auto tick = world.stats().ticks;
    if (route.next_leg < route.legs.size() && tick == route.legs[route.next_leg].start_tick) {
        const auto &leg = route.legs[route.next_leg++];
        world.set_actor_value(lane.target, Value::MoveSpeed, leg.speed);
        patrol_order(world, lane.target, leg.destination, 0.);
    } else if (route.next_leg && tick == route.legs[route.next_leg - 1].stop_tick) {
        world.set_actor_value(lane.target, Value::MoveSpeed, 0.);
    }
}

double variation(std::mt19937 &random, double low, double high) {
    return low + (high - low) * std::generate_canonical<double, 32>(random);
}

template <bool EvenColumns, bool EvenRows>
double drill_height(double east, double north) {
    const double x = std::remainder(east + (EvenColumns ? spacing * .5 : 0.), spacing);
    const double z = std::remainder(north - first_row_bias + (EvenRows ? spacing * .5 : 0.), spacing);
    const double rise = std::clamp((std::hypot(x, z) - 1.) / 16.5, 0., 1.);
    return 4.5 + 5.8 * rise * rise * (3. - 2. * rise);
}

bool elevated(DrillSetup setup) { return setup == DrillSetup::Above || setup == DrillSetup::Below; }
bool blade_drill(DrillSkill skill) { return skill == DrillSkill::Facing || skill == DrillSkill::Ambush; }

double bearing(const h3::Space &space, h3::Vec from, h3::Vec to) {
    const auto local = space.frame(from);
    const auto delta = space.log(from, to);
    return std::atan2(space.dot(delta, local.east), space.dot(delta, local.north));
}

// A full-draw arrow advances at a constant ground speed with quadratic drop
// in normal height. Solve for the lower arc using the native launch frame.
double arc_pitch(const h3::Space &space, h3::Vec from, h3::Vec point, double reach, double arc) {
    const double horizontal = space.dist(space.ground(from), space.ground(point)) * space.normal_scale(from);
    const double rise = space.height(point) - space.height(from);
    const double drop = 4 * arc * std::pow(horizontal / reach, 2);
    const double discriminant = horizontal * horizontal - 4 * drop * (rise + drop);
    return std::atan2(2 * (rise + drop), horizontal + std::sqrt(std::max(0., discriminant)));
}

// A local aim point for feedback and exploration. The native collision sweep
// still determines whether any projectile or weapon reaches the target.
Look practice_look(const World &world, const Actor &actor, const Actor &target, const CombatDrill::Lane &lane) {
    const auto &space = world.terrain().space();
    const auto &unit = world.catalog().units.at(actor.base);
    const auto &attack = world.catalog().attacks.at(unit.attack);
    const auto style = weapon_style(unit, attack);
    const bool melee = blade_drill(lane.skill);
    const bool judgment = lane.skill == DrillSkill::Judgment;
    const double grip = judgment ? character_eye_height : melee ? 1.25 - (actor.sneaking ? sneak_crouch : 0.) : 1.45;
    const auto from = space.offset(actor.position, 0, grip, 0);
    auto point = target.position;
    if (lane.skill == DrillSkill::Tracking && target.values.velocity > .01) {
        const double travel = space.dist(from, point) / attack.flight_speed;
        point = world.terrain().surface(space.exp(point, target.velocity_tangent * travel));
    }
    point = space.offset(point, 0, judgment ? 1.2 : 1.1, 0);
    const double yaw = bearing(space, from, point);
    if (melee && !elevated(lane.setup))
        return {yaw, 0.};
    if (style == WeaponStyle::Bow)
        return {yaw, arc_pitch(space, from, point, attack.range, std::max(.04, attack.range * attack.arc))};
    const auto axes = space.frame(from);
    const auto ray = space.log(from, point);
    const double east = space.dot(ray, axes.east), north = space.dot(ray, axes.north);
    return {yaw, std::atan2(space.dot(ray, axes.up), std::hypot(east, north))};
}

double aim_error(Look desired, double yaw, double pitch) {
    return std::hypot(std::remainder(desired.yaw - yaw, tau), desired.pitch - pitch);
}

double alignment_limit(DrillSkill skill) {
    if (skill == DrillSkill::Ambush)
        return .12;
    return blade_drill(skill) ? .24 : .058;
}

void record_alignment(CombatDrill::AimTiming &timing, CombatDrill::Results &result,
                      std::uint64_t tick, double error, double tolerance, double maximum_rate) {
    if (!std::isfinite(error))
        return;
    if (!timing.first_sight) {
        timing.first_sight = tick;
        timing.turn_allowance = static_cast<std::uint64_t>(std::ceil(error / (maximum_rate * limits::step)));
        ++result.targets_seen;
    }
    if (error <= tolerance) {
        ++result.aligned;
        if (!timing.first_alignment) {
            timing.first_alignment = tick;
            ++result.acquisitions;
            result.acquisition_ticks += tick - *timing.first_sight;
        }
    }
}

Intent practice_action(const Actor &actor, Look desired, DrillSkill skill, WeaponStyle style) {
    const double yaw = std::remainder(desired.yaw - actor.yaw, tau);
    const double pitch = desired.pitch - actor.facing_pitch;
    if (actor.weapon.phase == WeaponPhase::Idle && actor.cooldown <= limits::step && style == WeaponStyle::Bow &&
        std::abs(yaw) <= .28 && std::abs(pitch) <= .2)
        return Intent::Primary;
    const double yaw_tolerance = skill == DrillSkill::Facing ? .26 : skill == DrillSkill::Ambush ? .12 : .065;
    if (std::abs(yaw) > yaw_tolerance || std::abs(pitch) > .082) {
        if (std::abs(yaw) >= std::abs(pitch))
            return std::abs(yaw) > .085 ? (yaw < 0 ? Intent::AimLeft : Intent::AimRight)
                                        : (yaw < 0 ? Intent::FineLeft : Intent::FineRight);
        return std::abs(pitch) > .085 ? (pitch < 0 ? Intent::AimDown : Intent::AimUp)
                                     : (pitch < 0 ? Intent::FineDown : Intent::FineUp);
    }
    switch (actor.weapon.phase) {
    case WeaponPhase::Idle:
        if (skill == DrillSkill::Judgment)
            return Intent::Secondary;
        if (actor.cooldown > limits::step)
            return Intent::Route;
        return style == WeaponStyle::Focus ? Intent::Quick : Intent::Primary;
    case WeaponPhase::Draw: return actor.weapon.elapsed >= bow_draw_time ? Intent::Release : Intent::Route;
    case WeaponPhase::Charge: return Intent::Release;
    default: return Intent::Route;
    }
}
} // namespace

MapRecipe combat_drill_recipe(std::size_t factions, const CombatDrillOptions &options) {
    MapRecipe room;
    room.id = ai_test_cell_id;
    room.name = "AI Test Cell";
    room.description = "Parallel weapon and ability drills across different bearings and elevations.";
    room.radius = 128;
    room.curvature_radius = 128;
    room.relief = 0;
    room.grass = {.23f, .30f, .33f};
    room.road_color = {.34f, .46f, .48f};
    room.ambient_light = 1.08;
    constexpr std::array heights{drill_height<false, false>, drill_height<false, true>,
                                 drill_height<true, false>, drill_height<true, true>};
    const auto height = heights[2 * (lane_columns(options) % 2 == 0) + (lane_rows(options) % 2 == 0)];
    room.layout = TerrainLayout{
        .height = height,
        .trail = [](double east, double north) {
            return std::abs(std::remainder(east, spacing / 2)) < .3 ||
                   std::abs(std::remainder(north, spacing / 2)) < .3 ? 1. : 0.;
        },
        .grass_blades = false};
    room.layout->homes.assign(factions, {0., -112.});
    return room;
}

std::vector<PropPlacement> combat_drill_props(const Terrain &terrain, const CombatDrillOptions &options) {
    std::vector<PropPlacement> props;
    const auto count = options.classes.size() * options.copies;
    props.reserve(count);
    for (std::size_t lane = 0; lane < count; ++lane) {
        const auto [east, north] = lane_coordinates(options, lane);
        const double side = lane % 2 == 0 ? 1. : -1.;
        const auto position = terrain.surface(terrain.space().from_fermi(east + side * 4.6, north + 4.6));
        props.push_back({cover_id, "Stone cover", position, side * .48, 1., -1, false});
    }
    return props;
}

void author_combat_drill(Catalog &catalog) {
    auto target = catalog.units.at("core:practice_target");
    target.id = target_id;
    target.name = "AI practice target";
    target.capabilities = static_cast<unsigned>(Capability::Move);
    target.speed = walking_speed;
    target.health_regen = 0;
    target.health = 1200;
    catalog.units.emplace(target.id, std::move(target));
    VisualRecipe cover{cover_id, {{.primitive = Primitive::Box, .center = {0, .87f, 0}, .size = {3.f, 1.9f, .56f},
                                  .color = {.43f, .43f, .39f}, .solid = true, .finish = Finish::Masonry}}};
    catalog.visuals.emplace(cover.id, std::move(cover));
}

const char *drill_skill_name(DrillSkill skill) {
    switch (skill) {
    case DrillSkill::Aim: return "Ranged aim";
    case DrillSkill::Tracking: return "Moving target";
    case DrillSkill::Facing: return "Turn and strike";
    case DrillSkill::Judgment: return "Judgment";
    case DrillSkill::Ambush: return "Sneak and Vanish";
    case DrillSkill::Radiance: return "Radiance";
    }
    return "";
}

const char *drill_setup_name(DrillSetup setup) {
    switch (setup) {
    case DrillSetup::Level: return "Level";
    case DrillSetup::Behind: return "Behind";
    case DrillSetup::Above: return "Above";
    case DrillSetup::Below: return "Below";
    case DrillSetup::Mixed: return "Mixed";
    }
    return "";
}

const char *drill_distractions_name(DrillDistractions distractions) {
    switch (distractions) {
    case DrillDistractions::Off: return "Off";
    case DrillDistractions::Contacts: return "Contacts";
    case DrillDistractions::LiveFire: return "Live fire";
    case DrillDistractions::ClassAbilities: return "Class abilities";
    case DrillDistractions::MirrorDuels: return "Mirror duels";
    }
    return "";
}

CombatDrill::Results &CombatDrill::Results::operator+=(const Results &other) {
    autonomous_commands+=other.autonomous_commands;pitch_limit_decisions+=other.pitch_limit_decisions;
    native_receipts+=other.native_receipts;accepted_weapon_receipts+=other.accepted_weapon_receipts;
    for(unsigned i=0;i<control_sum.size();++i) {control_sum[i]+=other.control_sum[i];control_squared[i]+=other.control_squared[i];}
    pitch_sum+=other.pitch_sum;pitch_squared+=other.pitch_squared;
    rounds += other.rounds;
    attempts += other.attempts;
    hits += other.hits;
    heals+=other.heals;rounds_with_heal+=other.rounds_with_heal;
    first_heal_ticks+=other.first_heal_ticks;effective_healing+=other.effective_healing;
    decisions += other.decisions;
    aligned += other.aligned;
    moving_decisions += other.moving_decisions;
    moving_hits += other.moving_hits;
    rounds_with_moving_hit += other.rounds_with_moving_hit;
    resolved_projectiles += other.resolved_projectiles;
    projectile_hits += other.projectile_hits;
    acquisitions += other.acquisitions;
    acquisition_ticks += other.acquisition_ticks;
    targets_seen += other.targets_seen;
    aligned_first_hits += other.aligned_first_hits;
    alignment_to_hit_ticks += other.alignment_to_hit_ticks;
    rounds_with_hit += other.rounds_with_hit;
    first_hit_ticks += other.first_hit_ticks;
    turns_rewarded += other.turns_rewarded;
    primary_choices += other.primary_choices;
    release_choices += other.release_choices;
    secondary_choices += other.secondary_choices;
    judgments += other.judgments;
    sneaks += other.sneaks;
    openings += other.openings;
    vanishes += other.vanishes;
    friendly_contact_decisions += other.friendly_contact_decisions;
    multiple_hostile_decisions += other.multiple_hostile_decisions;
    projectile_threat_decisions += other.projectile_threat_decisions;
    first_side_wins += other.first_side_wins;
    second_side_wins += other.second_side_wins;
    duel_draws += other.duel_draws;
    return *this;
}

CombatDrill::Results CombatDrill::Lane::totals(DrillSetup target_setup) const {
    const auto index = static_cast<unsigned>(target_setup);
    Results total;
    for (std::size_t mode = 0; mode < independent.size(); ++mode) {
        total += independent[mode][index];
        total += demonstrations[mode][index];
    }
    return total;
}

CombatDrill::Results CombatDrill::Lane::totals() const {
    Results total;
    for (const auto setup : drill_setups)
        total += totals(setup);
    return total;
}

CombatDrill::CombatDrill(World &world, CombatDrillOptions options)
    : options_(std::move(options)), random_(options_.seed), distraction_random_(options_.seed ^ 0x59a103c7U),
      movement_random_(options_.seed ^ 0x24cfd6abU) {
    if (world.terrain().recipe().id != ai_test_cell_id || world.faction_count() < 2 || !world.adaptive_combat(0))
        throw std::invalid_argument("AI Test Cell needs an adaptive bot faction and its drill terrain.");
    if (options_.classes.empty() || !options_.copies || options_.copies > 4 ||
        options_.classes.size() * options_.copies > 16)
        throw std::invalid_argument("Select classes and one to four lanes per class, up to 16 lanes total.");
    const auto &catalog = world.catalog();
    std::vector<WeaponStyle> styles;
    for (const auto &base : options_.classes) {
        unsigned model;
        if (!catalog.units.contains(base) || !world.combat_ai_controller()->profile(base, model))
            throw std::invalid_argument("No adaptive combat profile for " + base);
        const auto &unit = catalog.units.at(base);
        const auto &attack = catalog.attacks.at(unit.attack);
        const auto style = weapon_style(unit, attack);
        if (attack.mode != AttackMode::Melee && style != WeaponStyle::Bow && style != WeaponStyle::Focus &&
            !(style == WeaponStyle::Staff && attack.hostile_damage > 0) &&
            !(options_.experimental_siege && style == WeaponStyle::Siege))
            throw std::invalid_argument("Unsupported AI Test Cell class " + base);
        styles.push_back(style);
    }
    for (unsigned copy = 0; copy < options_.copies; ++copy) {
        for (std::size_t i = 0; i < options_.classes.size(); ++i) {
            const bool moving = options_.targets == DrillTargets::Moving ||
                                (options_.targets == DrillTargets::Mixed && copy % 2 == 1);
            const auto style = styles[i];
            auto skill = style == WeaponStyle::Staff ? DrillSkill::Radiance : moving ? DrillSkill::Tracking : DrillSkill::Aim;
            if (style == WeaponStyle::Blade) {
                skill = DrillSkill::Facing;
                const auto &unit = catalog.units.at(options_.classes[i]);
                if (copy % 2 == 1 && unit.has(Capability::Judgment))
                    skill = DrillSkill::Judgment;
                else if (copy % 2 == 1 && unit.has(Capability::Sneak))
                    skill = DrillSkill::Ambush;
            }
            lanes_.push_back({.base = options_.classes[i], .skill = skill});
        }
    }
    world.reinforce_rate = 0;
    world.ai = world.combat = true;
    world.set_relation(0, 1, -1, true);
    reset(world);
}

void CombatDrill::stage_target_route(World &world, Lane &lane) {
    const auto &terrain = world.terrain();
    const auto &space = terrain.space();
    // A practice target follows only the drill's explicit move commands.
    // Once a leg ends, an ordinary Lua combat plan would otherwise chase
    // the trainee until the next leg, even running over a newly armed rune.
    // Compiled controllers still need AI enabled to follow tactical orders.
    if (world.externally_controlled(lane.target) && !world.set_ai(lane.target, false))
        throw std::runtime_error("Could not isolate the AI Test Cell target route.");
    const auto start = world.inspect(lane.target)->position;
    auto &route = lane.target_route.emplace();
    auto &random = movement_random_;
    auto tick = world.stats().ticks + static_cast<unsigned>(variation(random, 0., 27.));
    double heading = variation(random, -std::numbers::pi, std::numbers::pi);
    const double turn = variation(random, 0., 1.) < .5 ? -1. : 1.;
    const bool crossing = options_.firing_line && lane.distractions == DrillDistractions::Off;
    const double toward = crossing ? bearing(space,start,world.inspect(lane.trainee)->position) : 0.;
    double side = turn;
    for (auto &leg : route.legs) {
        if (crossing) {
            // The target uses regular locomotion. It receives the next
            // destination only when the leg begins. The shooter sees the
            // resulting motion through its ordinary observation.
            const auto destination = terrain.surface(space.offset(start, side * 8., 0., 0., toward));
            const auto stop = tick + static_cast<unsigned>(variation(random, 61., 102.));
            leg = {destination, variation(random, 3.2, 6.5), tick, stop};
            tick = stop;
            side = -side;
            continue;
        }
        const double distance = variation(random, 1.8, 3.65);
        const auto destination = terrain.surface(space.offset(start, 0., 0., distance, heading));
        const auto stop = tick + static_cast<unsigned>(variation(random, 34., 66.));
        leg = {destination, variation(random, 1.55, 4.35), tick, stop};
        tick = stop + (variation(random, 0., 1.) < .45 ? static_cast<unsigned>(variation(random, 6., 23.)) : 0);
        const double turn_side = variation(random, 0., 1.) < .78 ? turn : -turn;
        heading += turn_side * variation(random, 1.15, 2.85);
    }
    world.set_actor_value(lane.target, Value::MoveSpeed, 0.);
    patrol_order(world, lane.target, start, 0.);
}

void CombatDrill::stage_distractions(World &world, Lane &lane, h3::Vec center, h3::Vec post, double direction,
                                     double range) {
    const auto &terrain = world.terrain();
    const auto &space = terrain.space();
    const auto ground_center = space.ground(center);
    auto &random = distraction_random_;
    const auto ground = [&](double across, double forward) {
        const auto point = space.ground(space.offset(post, across, 0, forward, direction));
        const auto offset = space.log(ground_center, point);
        const double distance = space.norm(offset);
        constexpr double lane_radius = 20.;
        return terrain.surface(distance <= lane_radius ? point : space.exp(ground_center, offset * (lane_radius / distance)));
    };
    const double side = random() % 2 ? 1. : -1.;
    const auto spawn = [&](const char *base, int faction, h3::Vec from, h3::Vec facing) {
        const auto handle = world.spawn(base, faction, from, bearing(space, from, facing));
        if (!handle)
            throw std::runtime_error(std::string("Could not deploy an AI Test Cell distraction ") + base);
        return handle;
    };
    const double crossing = std::clamp(range * variation(random, .35, .7), 2.6, 6.);
    const double ally_width = variation(random, 3.5, 5.5);
    lane.ally.ends = {ground(side * ally_width, crossing), ground(-side * ally_width, crossing + variation(random, -1.6, 1.6))};
    lane.ally.actor = spawn(fighters[random() % fighters.size()], 0, lane.ally.ends[0], lane.ally.ends[1]);
    lane.ally.destination = 1;
    world.suspend_combat_ai(lane.ally.actor, true);
    patrol_order(world, lane.ally.actor, lane.ally.ends[1], .5);
    if(!options_.lesson_levels.empty()) {
        const auto &kit=world.catalog().units.at(lane.base);
        if(kit.has(Capability::Heal)) {
            const auto *patient=world.inspect(lane.ally.actor);
            world.damage_actor(lane.ally.actor,.4*patient->values.effective(Value::MaxHealth));
            world.set_actor_value(lane.ally.actor,Value::HealthRegen,0);
        }
    }

    if (active_distractions_ == DrillDistractions::Contacts) {
        const double distance = std::max(variation(random, 14.5, 17.5), range + 4.5);
        const double width = variation(random, 4., 6.2);
        lane.other_enemy.ends = {ground(-side * width, distance), ground(side * width, distance + variation(random, -1.8, 1.8))};
        lane.other_enemy.actor = spawn(fighters[random() % fighters.size()], 1,
                                       lane.other_enemy.ends[0], lane.other_enemy.ends[1]);
        lane.other_enemy.destination = 1;
        patrol_order(world, lane.other_enemy.actor, lane.other_enemy.ends[1], .5);
    } else {
        const double lateral = variation(random, 4.8, 7.5);
        const auto point = ground(side * lateral, std::max(variation(random, 9., 12.), range + 1.));
        lane.other_enemy.actor = spawn(shooters[random() % shooters.size()], 1, point, post);
        if (!world.set_tactical_order(lane.other_enemy.actor, point, 22., 22., true,
                                      TacticalOrder::Combat::Native, post, true))
            throw std::runtime_error("Could not position the AI Test Cell supporting shooter.");
    }
}

void CombatDrill::stage_class_ability(World &world, Lane &lane, h3::Vec post, std::size_t lane_index) {
    const auto &unit = world.catalog().units.at(lane.base);
    std::array<unsigned, extra_ability_slots> slots{};
    unsigned count = 0;
    for (unsigned slot = 0; slot < extra_ability_slots; ++slot)
        if (world.class_ability(unit, slot))
            slots[count++] = slot;
    if (!count)
        return;
    auto &round = lane.ability;
    round.slot = slots[(round_ + lane_index / options_.classes.size()) % count];
    round.definition = world.class_ability(unit, round.slot);
    const auto &ability = *round.definition;
    using Kind = AbilityKind;
    const auto kind = ability.kind;
    const auto &terrain = world.terrain();
    const auto &space = terrain.space();
    const double direction = variation(random_, -std::numbers::pi, std::numbers::pi);
    const auto at = [&](double across, double forward) {
        return terrain.surface(space.offset(post, across, 0., forward, direction));
    };
    double range = 2.1, lateral = 0;
    const char *opponent = target_id;
    const bool support = kind == Kind::Intervene || kind == Kind::RallyingCry || kind == Kind::BlessingOfSacrifice ||
                         kind == Kind::WordOfGlory || kind == Kind::Renew || kind == Kind::PrayerOfMending ||
                         kind == Kind::Purify;
    switch (kind) {
    case Kind::ShieldBash:
        range = std::min(1.95, .83 * ability.range);
        opponent = "core:swordsman";
        break;
    case Kind::Intervene:
    case Kind::BlessingOfSacrifice:
    case Kind::Renew:
    case Kind::PrayerOfMending:
    case Kind::Purify:
        range = 10.;
        lateral = 1.9;
        opponent = "core:archer";
        break;
    case Kind::ConcussiveShot: range = 9.; break;
    case Kind::Camouflage: range = 12.5; break;
    case Kind::Blink:
        range = 1.4;
        lateral = 2.1;
        opponent = "core:swordsman";
        break;
    case Kind::Disengage:
        opponent = "core:swordsman";
        break;
    case Kind::Sap: range = std::min(2.09, .98 * ability.range); break;
    case Kind::Shadowstep: range = std::min(4.2, .85 * ability.range); break;
    case Kind::Consecration:
    case Kind::FrostNova: range = std::min(2.75, .82 * ability.radius); break;
    case Kind::DetonateRune: range = 8.8; break;
    default: break;
    }
    const auto target_point = at(lateral, range * variation(random_, .89, 1.));
    const double target_yaw = bearing(space, target_point, post) + (kind == Kind::Sap ? std::numbers::pi : 0.);
    lane.trainee = world.spawn(lane.base, 0, post, direction);
    lane.target = world.spawn(opponent, 1, target_point, std::remainder(target_yaw, tau), ActorRole::Npc);
    if (!lane.trainee || !lane.target ||
        !world.set_tactical_order(lane.trainee, post, 20., 22., false, TacticalOrder::Combat::Adaptive, {}, true) ||
        !world.set_ai(lane.target, false))
        throw std::runtime_error("Could not stage the AI Test Cell ability round for " + ability.name);
    lane.initial_bearing = std::remainder(bearing(space, post, target_point) - direction, tau);
    lane.elevation = space.height(target_point) - space.height(post);
    if (const auto &trainee = *world.inspect(lane.trainee); const auto pool = trainee.values.ability_pool()) {
        const auto &value = pool_values[static_cast<unsigned>(*pool)];
        const double resource = std::min(trainee.values.effective(value.capacity),
            ability.cost + (*pool == Pool::Mana ? 44. : *pool == Pool::Rage ? 14. : 18.));
        world.set_actor_value(lane.trainee, value.current, resource);
    }
    if (kind == Kind::WoundPoison)
        world.set_actor_value(lane.target, Value::HealthCurrent, 600.);
    if (kind == Kind::RallyingCry) {
        world.set_actor_value(lane.trainee, Value::StaminaCurrent, 35.);
        world.set_actor_value(lane.trainee, Value::StaminaRegen, 0.);
    }
    if (support) {
        const auto add_patient = [&](double across, double forward) {
            const double lateral = across + variation(random_, -.24, .24);
            const auto position = at(lateral, forward + variation(random_, -.24, .24));
            const auto patient = world.spawn(target_id, 0, position, direction, ActorRole::Npc);
            if (!patient || !world.set_ai(patient, false) ||
                !world.set_actor_value(patient, Value::MaxHealth, 115.) ||
                !world.set_actor_value(patient, Value::HealthCurrent, variation(random_, 68., 88.)) ||
                !world.set_actor_value(patient, Value::MaxStamina, 100.) ||
                !world.set_actor_value(patient, Value::StaminaCurrent, 25.))
                throw std::runtime_error("Could not stage an AI Test Cell partner for " + ability.name);
            return patient;
        };
        lane.ally.actor = add_patient(kind == Kind::Intervene ? 1.5 : 1.8,
                                      kind == Kind::WordOfGlory ? .35 : 3.7);
        round.patient = lane.ally.actor;
        if (kind == Kind::PrayerOfMending) {
            lane.other_enemy.actor = add_patient(3.9, 4.5);
            round.second_patient = lane.other_enemy.actor;
        }
        if (kind == Kind::RallyingCry)
            world.set_actor_value(round.patient, Value::StaminaRegen, 0.);
        if (kind == Kind::Purify && !world.apply_healing_absorb(round.patient,
                {.expires = world.stats().ticks + round_ticks, .data = {28., 0.}, .source = lane.target.ref}))
            throw std::runtime_error("Could not stage a harmful effect for Purify.");
    }
    if (kind == Kind::DetonateRune) {
        world.set_ai(lane.target, true);
        stage_target_route(world, lane);
    }
    round.next_attack = world.time() + (round.patient ? variation(random_, .6, 1.25) : variation(random_, .15, .4));
    round.attack_interval = variation(random_, .65, 1.05);
    ++lane.abilities[round.slot].rounds;
    score_class_outcome(world, lane);
}

void CombatDrill::step_class_ability(World &world, Lane &lane) {
    auto &round = lane.ability;
    const auto kind = round.definition->kind;
    using Kind = AbilityKind;
    switch (kind) {
    case Kind::ShieldBash:
    case Kind::Disengage:
    case Kind::Blink:
    case Kind::Intervene:
    case Kind::BlessingOfSacrifice:
    case Kind::Renew:
    case Kind::PrayerOfMending:
    case Kind::Purify:
        if (world.time() >= round.next_attack) {
            Handle target = round.patient ? round.patient : lane.trainee;
            if (round.second_patient) {
                const auto has_prayer = [&](Handle handle) {
                    const auto *actor = world.inspect(handle);
                    return actor && std::ranges::any_of(actor->buffs, [&](const auto &effect) {
                        return effect.id == mending_effect && effect.source == lane.trainee.ref && effect.active(world.stats().ticks);
                    });
                };
                if (has_prayer(round.second_patient))
                    target = round.second_patient;
            }
            if (world.use_primary(lane.target, target))
                round.next_attack = world.time() + round.attack_interval;
        }
        break;
    case Kind::DetonateRune: {
        const auto rune = std::ranges::find(world.runes(), lane.trainee.ref, &GroundRune::caster);
        if (rune != world.runes().end() && rune->instance != round.observed_rune) {
            round.observed_rune = rune->instance;
            if (const auto *target = world.inspect(lane.target)) {
                const auto &terrain = world.terrain();
                const auto &space = terrain.space();
                const auto center = space.ground(rune->site.position);
                const auto toward = space.log(center, space.ground(target->position));
                const auto direction = space.norm(toward) > .01 ? space.unit(toward) : space.frame(center).north;
                const auto edge = terrain.surface(space.exp(center, direction * ((rune_trigger_radius + rune_blast_radius) * .5)));
                lane.target_route.reset();
                world.set_actor_value(lane.target, Value::MoveSpeed, 5.5);
                patrol_order(world, lane.target, edge, 0.);
            }
        }
        break;
    }
    default: break;
    }
}

void CombatDrill::score_class_outcome(World &world, Lane &lane) {
    const auto *trainee = world.inspect(lane.trainee);
    if (!trainee || trainee->controller != Controller::SquadAI)
        return;
    auto &round = lane.ability;
    const auto &ability = *round.definition;
    auto &score = lane.abilities[round.slot];
    const auto *enemy = world.inspect(lane.target);
    const auto *ally = world.inspect(round.patient);
    const auto *second_ally = world.inspect(round.second_patient);
    const auto &space = world.terrain().space();
    const auto tick = world.stats().ticks;
    const auto snapshot = AbilitySnapshot{
        trainee->position, enemy ? space.dist(trainee->position, enemy->position) : 0.,
        trainee->values.health(), trainee->values.stamina(), enemy ? enemy->values.health() : 0.,
        ally ? ally->values.health() : 0., ally ? ally->values.stamina() : 0., ally ? world.healing_absorb(*ally) : 0.};
    const auto effect = [&](const Actor *recipient, CombatEffectId id, bool beneficial) -> const CombatEffect * {
        if (!recipient)
            return nullptr;
        const auto &effects = beneficial ? recipient->buffs : recipient->debuffs;
        const auto match = std::ranges::find_if(effects, [&](const auto &state) {
            return state.id == id && state.source == lane.trainee.ref && state.active(tick);
        });
        return match == effects.end() ? nullptr : &*match;
    };
    const auto &gesture = trainee->ability_gesture;
    const bool cast = gesture.kind == ability.kind && gesture.start > round.last_cast &&
                      gesture.start + limits::step >= world.time();
    if (cast) {
        ++score.casts;
        round.last_cast = gesture.start;
        round.before_cast = round.previous;
        round.cast_credit = round.selected_credit;
        round.selected_credit = {};
        round.renew_tick = 0;
    }
    bool achieved = false;
    if (round.last_cast >= 0. && !round.verified) {
        using Kind = AbilityKind;
        switch (ability.kind) {
        case Kind::ShieldBash:
            achieved = cast && enemy && enemy->stagger_until > world.time();
            break;
        case Kind::Intervene:
            achieved = ally && trainee->intervene_until > world.time() && trainee->guard_raise >= .9 &&
                       snapshot.stamina + 2. < round.before_cast.stamina;
            break;
        case Kind::RallyingCry:
            achieved = cast && snapshot.ally_stamina > round.previous.ally_stamina + 4.;
            break;
        case Kind::Camouflage:
            achieved = enemy && trainee->camouflage_until > world.time() &&
                       space.dist(round.before_cast.position, snapshot.position) > 1.5 && !world.sees_actor(*enemy, *trainee);
            break;
        case Kind::ConcussiveShot: achieved = effect(enemy, concussive_effect, false) != nullptr; break;
        case Kind::Disengage:
        case Kind::Blink:
            achieved = enemy && world.time() - round.last_cast <= 1.25 &&
                       snapshot.distance > round.before_cast.distance + 1.1 &&
                       space.dist(snapshot.position, round.before_cast.position) > 1.5;
            break;
        case Kind::Sap: achieved = effect(enemy, sap_effect, false) != nullptr; break;
        case Kind::WoundPoison: achieved = effect(enemy, healing_absorb_effect, false) != nullptr; break;
        case Kind::Shadowstep:
            if (cast && enemy && snapshot.distance + 1.2 < round.before_cast.distance) {
                const auto facing = space.frame(enemy->position, enemy->yaw).north;
                achieved = space.dot(facing, space.log(enemy->position, snapshot.position)) < 0.;
            }
            break;
        case Kind::Consecration:
            achieved = enemy && snapshot.enemy_health < round.previous.enemy_health &&
                std::ranges::any_of(world.consecrations_, [&](const auto &field) {
                    const auto base = space.ground(field.site.position);
                    const double recent_pulse = field.next_pulse - 1.;
                    return field.caster == lane.trainee && recent_pulse <= world.time() &&
                           recent_pulse >= world.time() - limits::step - 1e-6 &&
                           space.dist(base, space.ground(enemy->position)) <= field.radius;
                });
            break;
        case Kind::BlessingOfSacrifice:
            if (const auto *blessing = effect(ally, sacrifice_effect, true))
                achieved = blessing->data[1] < ability.amount;
            break;
        case Kind::WordOfGlory:
            achieved = cast && (snapshot.ally_health > round.previous.ally_health + 1. ||
                                snapshot.health > round.previous.health + 1.);
            break;
        case Kind::Renew:
            if (const auto *renew = effect(ally, renew_effect, true)) {
                achieved = round.renew_tick > 0. && renew->data[1] > round.renew_tick &&
                           snapshot.ally_health > round.previous.ally_health + 1.;
                round.renew_tick = renew->data[1];
            }
            break;
        case Kind::PrayerOfMending:
            for (const auto *recipient : {ally, second_ally, trainee})
                if (const auto *prayer = effect(recipient, mending_effect, true))
                    achieved |= prayer->stacks < ability.charges;
            break;
        case Kind::Purify:
            achieved = cast && round.previous.ally_absorption > 0. &&
                       snapshot.ally_absorption < round.previous.ally_absorption;
            break;
        case Kind::FrostNova: achieved = effect(enemy, frost_nova_effect, false) != nullptr; break;
        case Kind::DetonateRune:
            achieved = cast && snapshot.enemy_health + 1. < round.previous.enemy_health && round.observed_rune != 0;
            break;
        default: break;
        }
    }
    if (achieved) {
        round.verified = true;
        ++score.outcomes;
        if (options_.shaped && round.cast_credit)
            world.combat_reward(round.cast_credit, .18f);
    }
    round.previous = snapshot;
}

void CombatDrill::reset(World &world) {
    const auto &terrain = world.terrain();
    const auto &space = terrain.space();
    if (round_) {
        completed_round_ = CompletedRound{round_,round_started_,world.stats().ticks,demonstrating_,active_distractions_,{}};
        completed_round_->lanes.reserve(lanes_.size());
    }
    for (auto &entry : lanes_) {
        if (entry.distractions == DrillDistractions::MirrorDuels && entry.trainee && entry.target) {
            auto &score = entry.current(false);
            const bool first_alive = world.inspect(entry.trainee) != nullptr, second_alive = world.inspect(entry.target) != nullptr;
            score.first_side_wins += first_alive && !second_alive;
            score.second_side_wins += second_alive && !first_alive;
            score.duel_draws += first_alive == second_alive;
        }
        if (round_) {
            completed_round_->lanes.push_back({entry.base,entry.ability.definition?entry.ability.definition->id:std::string{},
                entry.skill,entry.setup,entry.initial_bearing,entry.elevation,entry.round_baseline,entry.current(demonstrating_),
                entry.ability_baseline,entry.ability.definition?entry.abilities[entry.ability.slot]:AbilityResults{}});
        }
        for (const auto handle : {entry.trainee, entry.target, entry.ally.actor, entry.other_enemy.actor}) {
            if (handle && world.possessed() == handle)
                world.release();
            world.withdraw_actor(handle);
        }
        entry.target_route.reset();
        entry.ally = entry.other_enemy = {};
        entry.ability = {};
    }
    world.projectiles_.clear();
    if (full_combat()) {
        world.runes_.clear();
        world.consecrations_.clear();
    }
    const bool was_mirror = active_distractions_ == DrillDistractions::MirrorDuels;
    active_distractions_ = options_.distractions;
    const bool mirror = active_distractions_ == DrillDistractions::MirrorDuels;
    if (was_mirror != mirror) {
        combat_ai::FactionModes factions{};
        factions[0] = world.combat_mode(0);
        factions[1] = mirror ? factions[0] : combat_ai::Mode::Off;
        world.attach_combat_ai(world.combat_ai_controller(), factions);
    }
    const bool live_fire = active_distractions_ == DrillDistractions::LiveFire;
    demonstrating_ = options_.supervised_demonstration || (!full_combat() && options_.shaped && world.combat_mode(0) == combat_ai::Mode::Learn && round_ % 2 == 0 &&
        (!world.combat_ai_controller(0) || !world.combat_ai_controller(0)->autonomous()));
    if (round_ % (2 * mixed_setups_.size()) == 0)
        std::ranges::shuffle(mixed_setups_, random_);
    for (const auto &prop : world.objects())
        if (prop.base == cover_id)
            world.set_prop_enabled(prop.handle, live_fire);
    for (std::size_t i = 0; i < lanes_.size(); ++i) {
        auto &entry = lanes_[i];
        const bool curriculum=!options_.lesson_levels.empty();
        const unsigned level=curriculum?options_.lesson_levels.at(i%options_.classes.size()):0;
        entry.curriculum=curriculum;
        if (entry.distractions != active_distractions_)
            entry.projectile_accuracy = .5f;
        entry.distractions = active_distractions_;
        const auto rotation = round_ / 2 + i % options_.classes.size() + i / options_.classes.size();
        entry.setup = options_.setup == DrillSetup::Mixed ? mixed_setups_[rotation % mixed_setups_.size()] : options_.setup;
        if(curriculum) {
            if(!options_.interactive_setup)
                entry.setup=level>=4?mixed_setups_[rotation%mixed_setups_.size()]:DrillSetup::Level;
            const auto &kit=world.catalog().units.at(entry.base);
            const auto style=weapon_style(kit,world.catalog().attacks.at(kit.attack));
            entry.skill=style==WeaponStyle::Blade?DrillSkill::Facing:style==WeaponStyle::Staff?DrillSkill::Radiance:
                level>=2?DrillSkill::Tracking:DrillSkill::Aim;
            if(level>=4 && round_%3==1 && kit.has(Capability::Judgment)) entry.skill=DrillSkill::Judgment;
            if(level>=4 && round_%3==2 && kit.has(Capability::Sneak)) entry.skill=DrillSkill::Ambush;
        }
        const auto [east, north] = lane_coordinates(options_, i);
        const auto center = terrain.surface(space.from_fermi(east, north));
        entry.hit_this_round = entry.moving_hit_this_round = entry.opened_this_round = false;
        entry.healed_this_round=false;
        entry.aim_timing = {};
        if (active_distractions_ == DrillDistractions::ClassAbilities) {
            stage_class_ability(world, entry, center, i);
            if (entry.ability.definition) {
                entry.setup = DrillSetup::Level;
                ++entry.current(demonstrating_).rounds;
                entry.round_baseline=entry.current(demonstrating_);
                entry.ability_baseline=entry.abilities[entry.ability.slot];
                continue;
            }
        }
        const auto &base = world.catalog().units.at(entry.base);
        const auto &attack = world.catalog().attacks.at(base.attack);
        const bool melee = blade_drill(entry.skill);
        const bool ambush = entry.skill == DrillSkill::Ambush;
        const bool firing_line = options_.firing_line && lanes_.size()==1 &&
                                 active_distractions_==DrillDistractions::Off && entry.skill==DrillSkill::Tracking;
        const double range = firing_line ? variation(random_, 32., 36.) :
                             options_.experimental_siege && base.has(Capability::Siege)
                                 ? variation(random_,std::max(16.,attack.minimum_range+4.),std::min(25.,attack.range*.75)) :
                             mirror && attack.mode == AttackMode::Melee
                                 ? variation(random_, std::max(1.8, attack.range * .9), std::max(2.5, attack.range * 1.45)) :
                             mirror ? variation(random_, std::min(attack.range * .4, 6.8), std::min(attack.range * .66, 14.)) :
                             ambush ? variation(random_, 2.03, 2.10) :
                             melee ? variation(random_, attack.range * .60, attack.range * .75) :
                             entry.skill == DrillSkill::Judgment ? variation(random_, 5.2, 7.9) :
                             variation(random_, 6.8, std::min(attack.range * .66, 14.));
        const auto positions = [&] {
            const double heading = variation(random_, -std::numbers::pi, std::numbers::pi);
            const double x = std::sin(heading), z = std::cos(heading);
            const double across = variation(random_, -3., 3.);
            // A centered chord gives Level and Behind equal heights. Shifting it
            // outward or inward puts the pair on the lane's slope at any bearing.
            const double along = elevated(entry.setup) ? (firing_line ? 4. : variation(random_, 8.5, 10.25)) *
                                                         (entry.setup == DrillSetup::Above ? 1. : -1.) : 0.;
            const double north_scale = space.cosine(east / space.radius());
            const double half = .5 * range / std::hypot(x, z * north_scale);
            const auto at = [&](double forward) {
                return terrain.surface(space.from_fermi(east + x * forward + z * across,
                                                       north + z * forward - x * across));
            };
            return std::pair{at(along - half), at(along + half)};
        };
        auto sites = positions();
        const auto *opponent = mirror ? entry.base.c_str() : live_fire ? fighters[distraction_random_() % fighters.size()] : target_id;
        if (live_fire) {
            const double radius = world.catalog().units.at(opponent).radius;
            for (unsigned retry = 0; retry < 8 && (!world.position_clear(sites.first, base.radius) ||
                                                 !world.position_clear(sites.second, radius)); ++retry)
                sites = positions();
        }
        const auto [post, point] = sites;
        const bool close_to_aim = variation(random_, 0., 1.) < 1. / 3.;
        const double turn_side = variation(random_, 0., 1.) < .5 ? -1. : 1.;
        const bool corrective_demonstration=curriculum && options_.supervised_demonstration && level==0;
        const double angle = curriculum && level==0 ? turn_side*variation(random_, corrective_demonstration?.25:.035,corrective_demonstration?1.1:.16) :
                             entry.setup == DrillSetup::Behind ? turn_side * variation(random_, 2.68, 3.10) :
                             variation(random_, -1., 1.) * (close_to_aim ? .16 : melee ? 2.4 : .76);
        entry.trainee = world.spawn(entry.base, 0, post, std::remainder(bearing(space, post, point) + angle, tau));
        if (!entry.trainee)
            throw std::runtime_error("Could not deploy AI Test Cell trainee " + entry.base);
        if(corrective_demonstration) {
            // Cover signed corrective steering before the teacher settles on
            // its target. Successful near-aligned demonstrations otherwise
            // contain almost exclusively zero pitch labels.
            auto *actor=world.entities_.get(entry.trainee);
            actor->facing_pitch=(variation(random_,0.,1.)<.5?-1.:1.)*variation(random_,.35,1.05);
        }
        const double target_yaw = bearing(space, point, post) + (mirror ? -angle : ambush && !live_fire ? std::numbers::pi : 0.);
        entry.target = world.spawn(opponent, 1, point, std::remainder(target_yaw, tau),
                                   live_fire || mirror ? ActorRole::Field : ActorRole::Npc);
        if (!entry.target)
            throw std::runtime_error("Could not deploy AI Test Cell target for " + entry.base);
        if (firing_line && !world.set_actor_value(entry.trainee, Value::MoveSpeed, 0.))
            throw std::runtime_error("Could not anchor the firing line");
        const auto duel_center = mirror ? terrain.surface(space.interpolate(post, point, .5)) : firing_line ? point : post;
        if (!world.set_tactical_order(entry.trainee, duel_center, mirror ? duel_leash : firing_line ? 52. : 20.,
                                      mirror ? 2 * duel_leash : firing_line ? 60. : 20.,
                                      !live_fire && !mirror, TacticalOrder::Combat::Adaptive, {}, true))
            throw std::runtime_error("Could not set AI Test Cell position for " + entry.base);
        const auto &trainee = *world.inspect(entry.trainee);
        const auto &target = *world.inspect(entry.target);
        entry.initial_bearing = std::remainder(bearing(space, trainee.position, target.position) - trainee.yaw, tau);
        entry.elevation = space.height(target.position) - space.height(trainee.position);
        if (mirror) {
            if (!world.set_tactical_order(entry.target, duel_center, duel_leash, 2 * duel_leash, false,
                                          TacticalOrder::Combat::Adaptive, {}, true))
                throw std::runtime_error("Could not deploy a mirror duel opponent.");
        } else if (live_fire) {
            if (!world.set_tactical_order(entry.target, post, 20., 20., false, TacticalOrder::Combat::Native, {}, true))
                throw std::runtime_error("Could not deploy an AI Test Cell opponent.");
        } else {
            if (ambush && !world.set_actor_value(entry.target, Value::HealthCurrent, ambush_health))
                throw std::runtime_error("Could not prepare the ambush target.");
            if (entry.skill == DrillSkill::Tracking)
                stage_target_route(world, entry);
            else
                world.set_ai(entry.target, false);
        }
        if ((active_distractions_ == DrillDistractions::Contacts && (!curriculum || level>=3)) || live_fire)
            stage_distractions(world, entry, center, post, bearing(space, post, point), range);
        ++entry.current(demonstrating_).rounds;
        entry.round_baseline=entry.current(demonstrating_);entry.ability_baseline={};
    }
    ++round_;
    round_started_ = world.stats().ticks;
    next_round_ = round_started_ + (mirror ? duel_ticks : round_ticks);
}

void CombatDrill::step(World &world) {
    for (auto &entry : lanes_)
        if (entry.ability.definition)
            score_class_outcome(world, entry);
    if (world.stats().ticks >= next_round_)
        reset(world);
    for (auto &entry : lanes_) {
        if (entry.ability.definition)
            step_class_ability(world, entry);
        advance_target(world, entry);
        if (entry.ability.definition)
            continue;
        advance_patrol(world, entry.ally);
        if (active_distractions_ == DrillDistractions::Contacts)
            advance_patrol(world, entry.other_enemy);
    }
}

const CombatDrill::Lane *CombatDrill::lane(RefId ref) const {
    const auto found = std::ranges::find_if(lanes_, [ref](const Lane &entry) {
        return entry.trainee.ref == ref || (entry.distractions == DrillDistractions::MirrorDuels && entry.target.ref == ref);
    });
    return found == lanes_.end() ? nullptr : &*found;
}

CombatDrill::Lane *CombatDrill::lane(RefId ref) {
    return const_cast<Lane *>(std::as_const(*this).lane(ref));
}

bool CombatDrill::allows_contact(RefId trainee, Handle contact) const {
    const auto *entry = lane(trainee);
    if (entry && entry->distractions == DrillDistractions::MirrorDuels)
        return entry->scores_target(contact, trainee);
    return !entry || contact == entry->target || contact == entry->ally.actor || contact == entry->other_enemy.actor;
}

void CombatDrill::sample(const World &world, const Actor &actor, const combat_ai::Profile &profile,
                         combat_ai::Sample &sample) {
    auto *entry = lane(actor.handle.ref);
    if (!entry)
        return;
    auto &result = entry->current(demonstrating_);
    if (world.autonomous_policy(actor.handle)) {
        auto &physical = sample.autonomous_observation;
        const bool receipt=physical.self[combat_ai::AutoOutcomeBegin+combat_ai::autonomous_triggers]>0;
        result.native_receipts+=receipt;
        // Independent typed buttons leave the older categorical weapon at
        // Route. Count a physical acceptance once even if both paths agree.
        constexpr unsigned weapons=(1U<<combat_ai::AutoPrimary)|(1U<<combat_ai::AutoSecondary)|
            (1U<<combat_ai::AutoQuick)|(1U<<combat_ai::AutoRelease)|(1U<<combat_ai::AutoRightBumper)|
            (1U<<combat_ai::AutoLeftBumper)|(1U<<combat_ai::AutoBothBumpers)|
            (((1U<<combat_ai::typed_requests)-1) & ~((1U<<combat_ai::autonomous_triggers)-1));
        result.accepted_weapon_receipts+=receipt &&
            (physical.self[combat_ai::AutoOutcomeBegin+combat_ai::autonomous_triggers+1]!=0 ||
             (physical.typed.self.accepted & weapons)!=0);
        unsigned friendly = 0, hostile = 0;
        bool visible_target = false, moving_target = false;
        for (unsigned row = 0; row < combat_ai::autonomous_actor_rows; ++row) {
            const auto &contact = physical.objects[row];
            if (!contact[combat_ai::AutoPresent] || !contact[combat_ai::AutoVisible])
                continue;
            friendly += contact[combat_ai::AutoRelation] > 0;
            hostile += contact[combat_ai::AutoRelation] < 0;
            // Score only contacts actually delivered on this decision. The
            // drill's target identities stay out of observations and rewards.
            const auto handle = world.resolve(sample.autonomous_ids[row]);
            if (handle && entry->scores_target(handle, actor.handle.ref)) {
                visible_target = true;
                const auto *seen = world.inspect(handle);
                moving_target |= seen && seen->values.velocity > moving_threshold;
            }
        }
        auto &timing = entry->timing(actor.handle.ref);
        if (visible_target && !timing.first_sight) {
            timing.first_sight = world.stats().ticks;
            ++result.targets_seen;
        }
        result.moving_decisions += moving_target;
        result.friendly_contact_decisions += friendly > 0;
        result.multiple_hostile_decisions += hostile > 1;
        if (entry->ability.definition &&
            ((physical.weapon_mask & (1U << (static_cast<unsigned>(Intent::RightBumper) + entry->ability.slot))) ||
             (physical.trigger_mask & (1U << (combat_ai::AutoRightBumper + entry->ability.slot)))))
            ++entry->abilities[entry->ability.slot].opportunities;
        if (!full_combat()) {
            // A basic lesson offers only its weapon controls, just as it does
            // for other models. Full combat and ordinary worlds keep the full
            // body controls. No observed geometry selects an action or turn.
            const auto bit = [](Intent intent) { return 1U << static_cast<unsigned>(intent); };
            auto weapons = bit(Intent::Route);
            auto buttons = 0U;
            if (entry->skill == DrillSkill::Judgment) {
                weapons |= bit(Intent::Secondary);
                buttons |= 1U << combat_ai::AutoSecondary;
            } else {
                weapons |= bit(Intent::Primary) | bit(Intent::Quick) | bit(Intent::Release);
                buttons |= (1U << combat_ai::AutoPrimary) | (1U << combat_ai::AutoQuick) | (1U << combat_ai::AutoRelease);
                if (entry->skill == DrillSkill::Ambush)
                    weapons |= bit(Intent::Sneak) | bit(Intent::Vanish);
                if(entry->curriculum && world.catalog().units.at(actor.base).has(Capability::Heal)) weapons|=bit(Intent::Heal);
                if(options_.experimental_siege&&world.catalog().units.at(actor.base).has(Capability::Siege)) weapons|=bit(Intent::Bombard);
            }
            physical.weapon_mask &= weapons;
            physical.trigger_mask &= buttons;
        }
        // Autonomous practice uses raw body observations and native hit results.
        // No target error or computed alignment enters sampled RL replay.
        // Explicit curriculum labels are attached later to their own pool.
        ++result.decisions;
        return;
    }
    const auto &observation = sample.input.observation;
    result.friendly_contact_decisions += observation[combat_ai::FriendlyContacts] > 0.f;
    result.multiple_hostile_decisions += observation[combat_ai::HostileContacts] > 1.f / combat_ai::contacts_per_side;
    result.projectile_threat_decisions += observation[combat_ai::ProjectileThreat] > 0.f;
    if (full_combat()) {
        if (entry->ability.definition &&
            (sample.mask & (1U << combat_ai::ability_action(entry->ability.slot))))
            ++entry->abilities[entry->ability.slot].opportunities;
        const auto target = world.resolve(sample.contacts.enemy);
        if (target && entry->scores_target(target, actor.handle.ref) && sample.aim_rate_limit > 0.) {
            const auto &unit = world.catalog().units.at(actor.base);
            const auto style = weapon_style(unit, world.catalog().attacks.at(unit.attack));
            record_alignment(entry->timing(actor.handle.ref), result, world.stats().ticks,
                             std::abs(combat_ai::aim_error_vector(sample.aim_reference)),
                             style == WeaponStyle::Blade ? .24 : .058, sample.aim_rate_limit);
        }
        ++result.decisions;
        return;
    }
    sample.input.focus_mask = 0;
    unsigned focus = 1;
    unsigned aim_focus = 0;
    const bool yaw_only = blade_drill(entry->skill) && !elevated(entry->setup);
    const bool ambush = entry->skill == DrillSkill::Ambush;
    const bool judgment = entry->skill == DrillSkill::Judgment;
    for (unsigned i = 1; i < combat_ai::profile_action_count(profile); ++i) {
        const auto intent = profile.intents[i];
        const bool turn = intent == Intent::AimLeft || intent == Intent::AimRight ||
                          intent == Intent::FineLeft || intent == Intent::FineRight;
        if (yaw_only ? turn : combat_ai::is_aim_intent(intent)) {
            aim_focus |= 1U << (combat_ai::aim_score(intent) - combat_ai::hold_aim);
            focus |= 1U << i;
        } else if ((judgment ? intent == Intent::Secondary : intent == Intent::Primary ||
                intent == Intent::Release || intent == Intent::Quick) ||
            (ambush && (intent == Intent::Vanish ||
                (intent == Intent::Sneak && !actor.sneaking && !entry->opened_this_round))))
            focus |= 1U << i;
    }
    sample.mask &= focus;
    sample.aim_mask &= aim_focus;
    if (active_distractions_ == DrillDistractions::Off)
        sample.sense_contacts.fill(0);
    const auto offer = [&](Intent action) {
        const auto aim = combat_ai::aim_score(action);
        const bool legal_aim = aim > combat_ai::hold_aim && (sample.aim_mask & (1U << (aim - combat_ai::hold_aim)));
        for (unsigned i = 0; i < combat_ai::profile_action_count(profile); ++i) {
            if (profile.intents[i] == action && ((sample.mask & (1U << i)) || legal_aim)) {
                sample.practice_action = legal_aim ? aim : i;
                sample.practice_demonstration = demonstrating_;
                if (action == Intent::Primary || action == Intent::Quick || action == Intent::Secondary)
                    sample.practice_commit = combat_ai::PracticeCommit::Attack;
                else if (action == Intent::Release)
                    sample.practice_commit = combat_ai::PracticeCommit::Release;
                return true;
            }
        }
        return false;
    };
    const bool guided = options_.shaped && world.combat_mode(actor.faction) == combat_ai::Mode::Learn;
    if (ambush && actor.sneak_vanish_ready) {
        ++result.decisions;
        if (guided)
            offer(Intent::Vanish);
        return;
    }
    const auto *dummy = world.inspect(entry->target);
    if (!dummy || sample.contacts.enemy != entry->target.ref)
        return;
    const auto look = practice_look(world, actor, *dummy, *entry);
    ++result.decisions;
    const auto yaw_error = std::remainder(look.yaw - actor.yaw, tau);
    const auto pitch_error = yaw_only ? 0. : look.pitch - actor.facing_pitch;
    const double maximum_rate = actor.guard_raise > .15 ? shield_turn_speed : actor_turn_speed;
    record_alignment(entry->timing(actor.handle.ref), result, world.stats().ticks, std::hypot(yaw_error, pitch_error),
                     alignment_limit(entry->skill), maximum_rate);
    const auto &unit = world.catalog().units.at(actor.base);
    const auto &attack = world.catalog().attacks.at(unit.attack);
    const auto style = weapon_style(unit, attack);
    if (sample.aim_mask) {
        sample.aim_objective = world.combat_ai_controller()->aim_objective(false);
        if (sample.aim_objective == combat_ai::AimObjective::Fourier ||
            sample.aim_objective == combat_ai::AimObjective::Complex) {
            world.observe_combat_aim(actor, *dummy, attack, style, world.combat_mode(actor.faction) == combat_ai::Mode::Learn,
                                     sample);
        } else if (sample.aim_objective != combat_ai::AimObjective::Combat) {
            sample.aim_reference = combat_ai::geometric_aim_scores(static_cast<float>(yaw_error / std::numbers::pi),
                                                                   static_cast<float>(pitch_error / std::numbers::pi));
            sample.aim_targets = sample.aim_reference;
            sample.aim_rate_limit = maximum_rate;
        }
    }
    result.moving_decisions += dummy->values.velocity > moving_threshold;
    if (!guided || (ambush && !entry->opened_this_round && !actor.sneaking && offer(Intent::Sneak)))
        return;
    offer(practice_action(actor, look, entry->skill, style));
}

void CombatDrill::observe_choice(World &world, const Actor &actor, const combat_ai::Choice &choice,
                                 double old_yaw, double old_pitch) {
    auto *entry = lane(actor.handle.ref);
    if (!entry)
        return;
    auto &result = entry->current(demonstrating_);
    if (entry->ability.definition) {
        const auto action = static_cast<unsigned>(Intent::RightBumper) + entry->ability.slot;
        const bool selected = choice.autonomous
            ? choice.autonomous->weapon == action || choice.autonomous->pressed(
                static_cast<combat_ai::AutonomousTrigger>(combat_ai::AutoRightBumper + entry->ability.slot))
            : static_cast<unsigned>(choice.intent) == action;
        if (selected) {
            ++entry->abilities[entry->ability.slot].choices;
            entry->ability.selected_credit = world.combat_credit(actor);
        }
    }
    if (choice.autonomous) {
        const auto &action=*choice.autonomous;
        ++result.autonomous_commands;result.pitch_limit_decisions+=std::abs(actor.facing_pitch)>=1.4;
        result.pitch_sum+=actor.facing_pitch;result.pitch_squared+=actor.facing_pitch*actor.facing_pitch;
        const std::array controls{action.look.real(),action.look.imag(),action.move.real(),action.move.imag()};
        for(unsigned i=0;i<controls.size();++i) {result.control_sum[i]+=controls[i];result.control_squared[i]+=double(controls[i])*controls[i];}
        result.primary_choices += choice.autonomous->pressed(combat_ai::AutoPrimary) ||
            choice.autonomous->weapon == static_cast<unsigned>(Intent::Primary);
        result.release_choices += choice.autonomous->pressed(combat_ai::AutoRelease) ||
            choice.autonomous->weapon == static_cast<unsigned>(Intent::Release);
        result.secondary_choices += choice.autonomous->pressed(combat_ai::AutoSecondary) ||
            choice.autonomous->weapon == static_cast<unsigned>(Intent::Secondary);
        return;
    }
    result.primary_choices += choice.intent == Intent::Primary || choice.intent == Intent::Quick;
    result.release_choices += choice.intent == Intent::Release;
    result.secondary_choices += choice.intent == Intent::Secondary || choice.intent == Intent::Sneak ||
                                choice.intent == Intent::Vanish;
    if (full_combat() || !options_.shaped || !choice.credit || !combat_ai::is_aim_intent(choice.aim))
        return;
    const auto *dummy = world.inspect(entry->target);
    if (!dummy || choice.contacts.enemy != entry->target.ref)
        return;
    const auto look = practice_look(world, actor, *dummy, *entry);
    const double error = aim_error(look, actor.yaw, actor.facing_pitch);
    const double improvement = aim_error(look, old_yaw, old_pitch) - error;
    result.turns_rewarded += improvement > .001;
    world.combat_reward(choice.credit, static_cast<float>(std::clamp(improvement * .95, -.13, .13)));
}

void CombatDrill::attempt(World &world, const Actor &actor, combat_ai::Credit credit) {
    auto *entry = actor.controller == Controller::SquadAI ? lane(actor.handle.ref) : nullptr;
    if (!entry)
        return;
    ++entry->current(demonstrating_).attempts;
    const auto *dummy = world.inspect(entry->target);
    if (!world.autonomous_policy(actor.handle) && !full_combat() && options_.shaped && credit && dummy && blade_drill(entry->skill)) {
        const auto look = practice_look(world, actor, *dummy, *entry);
        if (aim_error(look, actor.yaw, actor.facing_pitch) <= alignment_limit(entry->skill))
            world.combat_reward(credit, .025f);
    }
}

void CombatDrill::healed(World &world,combat_ai::Credit credit,Handle target,double effective) {
    auto *entry=lane(credit.source);
    if(!entry || !entry->curriculum || target!=entry->ally.actor || effective<=0) return;
    auto &result=entry->current(demonstrating_);++result.heals;result.effective_healing+=effective;
    if(!std::exchange(entry->healed_this_round,true)) {
        ++result.rounds_with_heal;result.first_heal_ticks+=world.stats().ticks-round_started_;
    }
}
void CombatDrill::hit(World &world, combat_ai::Credit credit, Handle target, bool projectile) {
    auto *entry = lane(credit.source);
    if (!entry)
        return;
    if (!entry->scores_target(target, credit.source))
        return;
    auto &result = entry->current(demonstrating_);
    ++result.hits;
    if (!entry->hit_this_round) {
        entry->hit_this_round = true;
        ++result.rounds_with_hit;
        result.first_hit_ticks += world.stats().ticks - round_started_;
    }
    auto &timing = entry->timing(credit.source);
    const bool first_hit = !std::exchange(timing.hit, true);
    if (first_hit && timing.first_alignment) {
        ++result.aligned_first_hits;
        result.alignment_to_hit_ticks += world.stats().ticks - *timing.first_alignment;
    }
    // In full combat either hostile can be the victim. Use its measured
    // speed at impact even when this lane awards no practice bonuses.
    const auto *victim = full_combat() || entry->skill == DrillSkill::Tracking ? world.inspect(target) : nullptr;
    const bool moving_hit = victim && victim->values.velocity > moving_threshold;
    const bool first_moving_hit = moving_hit && !entry->moving_hit_this_round;
    result.moving_hits += moving_hit;
    result.rounds_with_moving_hit += first_moving_hit;
    entry->moving_hit_this_round |= moving_hit;
    if (full_combat())
        return;
    if (options_.shaped) {
        const float accuracy_scale = projectile && !demonstrating_ ? .85f + .15f * entry->projectile_accuracy : 1.f;
        float bonus = .22f * accuracy_scale + (first_moving_hit ? .08f : 0.f);
        if (!demonstrating_ && first_hit && timing.first_alignment) {
            const double delay = static_cast<double>(*timing.first_alignment - *timing.first_sight) - timing.turn_allowance;
            bonus += maximum_acquisition_bonus * static_cast<float>(1. - std::clamp(delay * limits::step / 2., 0., 1.));
        }
        world.combat_reward(credit, bonus);
    }
}

bool CombatDrill::scores_projectile_target(RefId source, Handle target) const {
    const auto *entry = lane(source);
    return entry && entry->scores_target(target, source);
}

void CombatDrill::projectile_resolved(RefId source, bool hit) {
    auto *entry = lane(source);
    if (!entry)
        return;
    auto &result = entry->current(demonstrating_);
    ++result.resolved_projectiles;
    result.projectile_hits += hit;
    if (!full_combat() && !demonstrating_)
        entry->projectile_accuracy += accuracy_update * (static_cast<float>(hit) - entry->projectile_accuracy);
}

void CombatDrill::judgment(const Actor &actor, Handle target) {
    if (auto *entry = lane(actor.handle.ref); actor.controller == Controller::SquadAI && entry && entry->scores_target(target, actor.handle.ref))
        ++entry->current(demonstrating_).judgments;
}

void CombatDrill::enter_sneak(const Actor &actor, bool vanished) {
    if (auto *entry = lane(actor.handle.ref); actor.controller == Controller::SquadAI && entry &&
        (full_combat() || entry->skill == DrillSkill::Ambush)) {
        if (vanished)
            ++entry->current(demonstrating_).vanishes;
        else
            ++entry->current(demonstrating_).sneaks;
    }
}

void CombatDrill::sneak_opening(const Actor &actor, Handle target) {
    if (auto *entry = lane(actor.handle.ref); actor.controller == Controller::SquadAI && entry && entry->scores_target(target, actor.handle.ref)) {
        entry->opened_this_round = true;
        ++entry->current(demonstrating_).openings;
    }
}

float CombatDrill::miss_scale(RefId source) const {
    return !full_combat() && options_.shaped && lane(source) ? .1f : 1.f;
}
} // namespace curved
