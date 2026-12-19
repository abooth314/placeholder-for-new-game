#include "modes/saltwake/match.hpp"
#include <algorithm>

namespace curved::saltwake {
namespace {
constexpr std::uint64_t bomb_key = 0x10000000ULL;
constexpr std::uint64_t sally_key(unsigned team, bool outside) { return 1 + team * 2 + outside; }
constexpr std::uint64_t hangar_key(unsigned team, bool post) { return 100 + team * 2 + post; }
float seconds_left(Tick deadline, Tick tick) {
    return static_cast<float>((deadline - std::min(deadline, tick)) * limits::step);
}
}

bool Match::autonomous_touch(Handle handle, h3::Vec point, double radius, Handle ignore) const {
    const auto *actor = world_.inspect(handle);
    const auto &space = field_.terrain.space();
    return actor && !actor->vehicle && !actor->boardable && !actor->airborne && !actor->step_target &&
        !actor->mount.traveling() && !actor->action_disabled(world_.time()) &&
        !(handle == world_.possessed() && world_.player_noclip()) && near(handle, point, radius) &&
        world_.visible_at(space.offset(actor->position, 0, 1.25, 0), space.offset(point, 0, .85, 0), ignore);
}

void Match::observe_autonomous(Handle pilot, Handle body, std::vector<AutonomousObject> &objects) const {
    const auto *actor = world_.inspect(pilot);
    if (phase_ != Phase::Battle || !actor || actor->faction < 0 || actor->faction >= int(teams))
        return;
    const int team = actor->faction;
    const auto &space = field_.terrain.space();
    const auto *controlled = world_.inspect(body);
    const auto from = controlled ? controlled->position : actor->position;
    const double radius = world_.catalog().units.at(actor->base).radius;
    const auto approach = [&](h3::Vec point, double distance, double yaw = 0.) {
        std::array<h3::Vec, 8> candidates;
        unsigned index = 0;
        for (const auto offset : std::array<std::array<double, 2>, 8>{{
                 {1., 0.}, {-.70710678, .70710678}, {0., 1.}, {.70710678, .70710678},
                 {-1., 0.}, {.70710678, -.70710678}, {0., -1.}, {-.70710678, -.70710678}}}) {
            candidates[index++] = space.offset(point, offset[0] * distance, 0, offset[1] * distance, yaw);
        }
        std::stable_sort(candidates.begin(), candidates.end(), [&](auto a, auto b) {
            return space.distance_key(from, a) < space.distance_key(from, b);
        });
        for (const auto desired : candidates) {
            if (const auto foot = world_.walking_surface(desired, point, radius);
                foot && world_.position_clear(*foot, radius, pilot)) return foot;
        }
        return std::optional<h3::Vec>{};
    };
    for (unsigned i = 0; i < NodeCount; ++i) {
        const auto &node = nodes_[i];
        AutonomousObject objective{.id = autonomous_object_id(AutonomousKind::Site, i + 1),
            .kind = AutonomousKind::Site, .point = field_.nodes[i].flag, .team = node.owner,
            .knowledge = AutonomousKnowledge::Public};
        objective.available = i < WestGrave || keep_open(i - WestGrave);
        objective.occupied = node.channel.has_value();
        objective.contested = node.claim >= 0;
        objective.interactable = objective.available && !node.channel && node.claim != team &&
            (node.owner != team || node.claim >= 0);
        objective.progress = node.claim >= 0 ? 1.f - seconds_left(node.finishes, now()) /
            static_cast<float>(rules_.capture * limits::step) : 0.f;
        objective.seconds = seconds_left(node.channel ? node.channel->finishes : node.finishes, now());
        objective.variant = static_cast<int>(i);
        objective.use_radius = 3.;
        objective.approach = approach(objective.point, 2.);
        objects.push_back(objective);
    }
    for (unsigned t = 0; t < teams; ++t) {
        for (unsigned g = 0; g < gate_count; ++g) {
            const auto &gate = gates_[t][g];
            const auto info = world_.object(gate.body);
            AutonomousObject objective{.id = autonomous_object_id(AutonomousKind::Gate, gate.body.ref),
                .kind = AutonomousKind::Gate, .point = info ? info->position : field_.keeps[t].gates[g].point,
                .team = static_cast<int>(t), .knowledge = AutonomousKnowledge::Public};
            objective.available = !gate.breached;
            objective.breached = gate.breached;
            objective.health = static_cast<float>(gate.health / rules_.gate_health);
            objective.variant = static_cast<int>(g);
            objective.interactable = int(t) != team && carrying(pilot) && !gate.breached;
            objective.use_radius = 5.;
            objective.approach = field_.keeps[t].gates[g].approach;
            objects.push_back(objective);
        }
        const auto *commander = world_.inspect(commanders_[t]);
        AutonomousObject objective{.id = autonomous_object_id(AutonomousKind::Commander, commanders_[t].ref),
            .kind = AutonomousKind::Commander, .point = commander ? commander->position : field_.keeps[t].commander,
            .team = static_cast<int>(t), .knowledge = AutonomousKnowledge::Landmark};
        objective.available = commander && keep_open(t);
        objective.breached = keep_open(t);
        objective.health = commander ? static_cast<float>(commander->values.health() / rules_.commander_health) : 0.f;
        objective.use_radius = 0;
        objects.push_back(objective);
    }
    for (unsigned i = 0; i < supplies_.size(); ++i) {
        AutonomousObject objective{.id = autonomous_object_id(AutonomousKind::Supply, i + 1),
            .kind = AutonomousKind::Supply, .point = field_.supplies[i].point, .team = field_.supplies[i].keep,
            .knowledge = AutonomousKnowledge::Landmark};
        objective.available = now() >= supplies_[i] && field_.supplies[i].keep != team && !carrying(pilot);
        objective.interactable = true;
        objective.variant = i >= 3;
        objective.seconds = seconds_left(supplies_[i], now());
        objective.use_radius = 2.5;
        objective.approach = approach(objective.point, 1.8);
        objects.push_back(objective);
    }
    if (const auto it = std::ranges::find(carried_, pilot, &Carried::actor); it != carried_.end()) {
        AutonomousObject load{.id = autonomous_object_id(AutonomousKind::Supply, pilot.ref),
            .kind = AutonomousKind::Supply, .point = actor->position, .team = team,
            .knowledge = AutonomousKnowledge::Public};
        load.carried = true;
        load.available = false;
        load.variant = it->heavy;
        objects.push_back(load);
    }
    for (const auto &bomb : bombs_) {
        AutonomousObject objective{.id = autonomous_object_id(AutonomousKind::Supply, bomb_key + bomb.serial),
            .kind = AutonomousKind::Supply, .point = bomb.point, .team = bomb.team,
            .knowledge = AutonomousKnowledge::Local};
        objective.available = bomb.explodes != 0;
        objective.occupied = bomb.disarming.has_value();
        objective.interactable = bomb.team != team && (!bomb.disarming || bomb.disarming->actor == pilot);
        objective.variant = bomb.heavy ? 3 : 2;
        objective.seconds = seconds_left(bomb.explodes, now());
        objective.parent = autonomous_object_id(AutonomousKind::Gate, bomb.gate.ref);
        objective.use_radius = 3.;
        objects.push_back(objective);
    }

    const auto vehicle = [&](Handle handle, AutonomousKind kind, int variant) {
        const auto *rig = world_.inspect(handle);
        if (!rig) return;
        AutonomousObject objective{.id = autonomous_object_id(kind, handle.ref), .kind = kind,
            .point = rig->position, .team = rig->faction, .knowledge = AutonomousKnowledge::Local};
        objective.available = !rig->driver && rig->faction == team;
        objective.occupied = bool(rig->driver);
        objective.interactable = objective.available;
        objective.health = static_cast<float>(rig->values.health() / rig->values.effective(Value::MaxHealth));
        objective.variant = variant;
        objective.parent = rig->attached_to ? autonomous_object_id(AutonomousKind::Vehicle, rig->attached_to.ref) : 0;
        objective.velocity = rig->attached_to && now() - std::min(now(), rig->platform_velocity_tick) <= 1
            ? rig->platform_velocity : rig->velocity_tangent;
        const auto *carrier=rig->attached_to?world_.inspect(rig->attached_to):nullptr;
        const double body_radius=world_.catalog().units.at(carrier?carrier->base:rig->base).radius;
        if(carrier) {
            // The independently selectable seat is entered at its carrying
            // body's hull; the gun's high mount is not a walking destination.
            objective.point=carrier->position;
            objective.velocity=carrier->velocity_tangent;
        }
        objective.use_radius = 4.+body_radius;
        objective.approach = approach(objective.point,std::max(2.8,body_radius+.9),carrier?carrier->yaw:rig->yaw);
        const auto &definition = world_.catalog().units.at(rig->base);
        const auto &attack = world_.catalog().attacks.at(definition.attack);
        objective.move_speed = static_cast<float>(world_.movement_propulsion(handle).forward);
        objective.weapon_range = static_cast<float>(attack.reach(rig->values));
        objective.mobile = !rig->attached_to && definition.has(Capability::Move) && objective.move_speed > 0;
        objective.has_launcher = rig->vehicle_launcher;
        objects.push_back(objective);
    };
    for (unsigned i = 0; i < ground_vehicles; ++i)
        vehicle(vehicles_[i].body, AutonomousKind::Vehicle, ground_kind[i]);
    for (const auto &row : cannons_)
        for (unsigned i = 0; i < row.size(); ++i)
            vehicle(row[i], AutonomousKind::Seat, i >= 2 ? ShipCannon : KeepCannon);
    for (const auto seat : engine_stations_)
        vehicle(seat, AutonomousKind::Seat, SiegeTurret);

    const auto portal = [&](std::uint64_t local, h3::Vec point, bool available, int variant) {
        AutonomousObject objective{.id = autonomous_object_id(AutonomousKind::Portal, local),
            .kind = AutonomousKind::Portal, .point = point, .team = team,
            .knowledge = AutonomousKnowledge::Landmark};
        objective.available = available;
        objective.interactable = true;
        objective.variant = variant;
        objective.use_radius = variant == 0 ? 3. : 4.;
        objective.approach = approach(point, 1.8);
        objects.push_back(objective);
    };
    portal(sally_key(team, false), field_.keeps[team].sally_in, true, 0);
    portal(sally_key(team, true), field_.keeps[team].sally_out, true, 0);
    portal(hangar_key(team, false), field_.nodes[Hangar].flag, active_owner(Hangar) == team, 1);
    portal(hangar_key(team, true), field_.boarding_post, active_owner(Hangar) == team, 1);
    const auto *rig = world_.inspect(body);
    if (pilot != body && rig && rig->driver == pilot) {
        AutonomousObject exit{.id = autonomous_object_id(AutonomousKind::Exit, body.ref),
            .kind = AutonomousKind::Exit, .point = rig->position, .team = team,
            .knowledge = AutonomousKnowledge::Public};
        exit.interactable = true;
        exit.variant = rig->vehicle_launcher;
        objects.push_back(exit);
    } else {
        for (unsigned t = 0; t < teams; ++t) {
            const auto ship = field_.ship_pose(t, ship_time());
            AutonomousObject exit{.id = autonomous_object_id(AutonomousKind::Exit, prop(field_.ships[t]).ref),
                .kind = AutonomousKind::Exit, .point = field_.local(ship.point, ship.yaw, 0, ship_deck(t), 0),
                .team = int(t), .knowledge = AutonomousKnowledge::Local};
            exit.interactable = true;
            exit.variant = 2;
            exit.use_radius = 10.;
            objects.push_back(exit);
        }
    }
}

bool Match::interact_object(Handle pilot, Handle body, std::uint64_t id, combat_ai::Credit decision) {
    const auto *actor = world_.inspect(pilot);
    if (phase_ != Phase::Battle || !actor || actor->faction < 0 || actor->faction >= int(teams)) return false;
    const int team = actor->faction;
    bool rostered = false;
    for (unsigned i = 0; i < rules_.population_cap; ++i) rostered |= roster_[team][i].body == pilot;
    if (!rostered) return false;
    if (body != pilot) {
        const auto *rig = world_.inspect(body);
        if (!rig || rig->driver != pilot || actor->vehicle != body ||
            id != autonomous_object_id(AutonomousKind::Exit, body.ref) || rig->action_disabled(world_.time())) return false;
        if (rig->vehicle_launcher) {
            if (!world_.launch_vehicle_passenger(body)) return false;
            ++stats_.launches;
            return true;
        }
        return world_.leave_vehicle(pilot);
    }
    if (actor->vehicle || actor->boardable) return false;
    for (unsigned i = 0; i < NodeCount; ++i) {
        if (id != autonomous_object_id(AutonomousKind::Site, i + 1)) continue;
        auto &node = nodes_[i];
        if ((i >= WestGrave && !keep_open(i - WestGrave)) ||
            !autonomous_touch(pilot, field_.nodes[i].flag, 3.) ||
            (node.owner == team && node.claim < 0) || node.claim == team || node.channel) return false;
        node.channel = Channel{pilot, actor->position, now(), now() + rules_.opening, damage_[pilot.ref],
                               0, int(i), world_.retain_objective_credit(decision)};
        return true;
    }
    for (auto &bomb : bombs_) {
        if (id != autonomous_object_id(AutonomousKind::Supply, bomb_key + bomb.serial)) continue;
        if (bomb.team == team || !bomb.explodes || !autonomous_touch(pilot, bomb.point, 3.) ||
            (bomb.disarming && bomb.disarming->actor != pilot)) return false;
        if (!bomb.disarming)
            bomb.disarming = Channel{pilot, actor->position, now(), now() + rules_.disarm, damage_[pilot.ref],
                                     0, -1, world_.retain_objective_credit(decision)};
        return true;
    }
    for (unsigned g = 0; g < gate_count; ++g) {
        const auto &gate = gates_[1 - team][g];
        if (id != autonomous_object_id(AutonomousKind::Gate, gate.body.ref)) continue;
        const auto carried = std::ranges::find(carried_, pilot, &Carried::actor);
        const auto info = world_.object(gate.body);
        if (gate.breached || carried == carried_.end() || !info ||
            !autonomous_touch(pilot, info->position, 5., gate.body)) return false;
        bombs_.push_back({actor->position, gate.body, team, carried->heavy, now() + rules_.bomb_fuse, {},
                          ++next_bomb_id_, world_.retain_objective_credit(decision), pilot.ref});
        carried_.erase(carried);
        events_.push_back({Cue::Bomb, team});
        return true;
    }
    for (unsigned i = 0; i < supplies_.size(); ++i) {
        if (id != autonomous_object_id(AutonomousKind::Supply, i + 1)) continue;
        if (now() < supplies_[i] || field_.supplies[i].keep == team || carrying(pilot) ||
            !autonomous_touch(pilot, field_.supplies[i].point, 2.5)) return false;
        carried_.push_back({pilot, i >= 3});
        supplies_[i] = now() + rules_.supply_respawn;
        show(field_.supplies[i].prop, false);
        ++stats_.pickups;
        ++stats_.pickups_by_team[team];
        events_.push_back({Cue::Supply, team, int(i)});
        return true;
    }
    const auto board = [&](Handle handle, AutonomousKind kind) {
        const auto *rig = world_.inspect(handle);
        if (!rig || id != autonomous_object_id(kind, handle.ref) ||
            !world_.board_vehicle(pilot, handle)) return false;
        ++stats_.boardings;
        ++stats_.boardings_by_team[team];
        events_.push_back({Cue::Board, team});
        return true;
    };
    for (const auto &vehicle : vehicles_) if (board(vehicle.body, AutonomousKind::Vehicle)) return true;
    for (const auto &row : cannons_) for (const auto seat : row) if (board(seat, AutonomousKind::Seat)) return true;
    for (const auto seat : engine_stations_) if (board(seat, AutonomousKind::Seat)) return true;
    const auto &keep = field_.keeps[team];
    for (bool outside : {false, true})
        if (id == autonomous_object_id(AutonomousKind::Portal, sally_key(team, outside)))
            return autonomous_touch(pilot, outside ? keep.sally_out : keep.sally_in, 3.) &&
                world_.teleport(pilot, outside ? keep.sally_in : keep.sally_out);
    for (bool post : {false, true})
        if (id == autonomous_object_id(AutonomousKind::Portal, hangar_key(team, post))) {
            if (active_owner(Hangar) != team || !autonomous_touch(pilot, post ? field_.boarding_post : field_.nodes[Hangar].flag, 4.)) return false;
            const auto ship = field_.ship_pose(team, ship_time());
            return world_.teleport(pilot, field_.authored_local(ship.point, ship.yaw, 0, ship_deck(team), -1.8));
        }
    for (unsigned t = 0; t < teams; ++t) {
        if (id != autonomous_object_id(AutonomousKind::Exit, prop(field_.ships[t]).ref)) continue;
        const auto ship = field_.ship_pose(t, ship_time());
        if (!autonomous_touch(pilot, field_.authored_local(ship.point, ship.yaw, 0, ship_deck(t), 0), 10., prop(field_.ships[t]))) return false;
        const auto frame = field_.terrain.space().frame(actor->position, actor->yaw);
        return world_.launch_actor(pilot, frame.north * 5. + frame.up * 2., true);
    }
    return false;
}
} // namespace curved::saltwake
