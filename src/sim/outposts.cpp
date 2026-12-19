#include "sim/world.hpp"
#include <cmath>
#include <limits>
#include <numbers>

namespace curved {
namespace {
constexpr double claim_time = 1.5, abandon_time = 8, attack_hold = 5;
constexpr double sight_radius = 14, attack_margin = 5;

bool on_duty(const Actor *actor) {
    return actor && actor->ai && actor->controller == Controller::SquadAI;
}
} // namespace

void World::create_outposts(bool occupiable) {
    const auto &h = terrain_.space();
    for (const auto *owner : scene_objects_) {
        const auto &building = *owner;
        const auto &visual = catalog_.visuals.at(building.base);
        const auto &recipe = visual.outpost;
        if ((!recipe && visual.amenities.empty()) || !building.enabled)
            continue;
        const auto at = [&](const auto &p) {
            return h.offset(building.position, p[0] * building.scale, p[1] * building.scale,
                            p[2] * building.scale, building.yaw);
        };
        const double radius = recipe ? recipe->radius * building.scale : 0;
        std::vector<GarrisonPost> posts;
        for (const auto &post : recipe ? recipe->posts : visual.amenities) {
            const auto approach = at(post.approach);
            const bool usable = usable_activity(post.activity);
            const auto point = walking_surface(approach, approach, usable ? .60 : .57);
            if (!point || std::abs(h.height(*point) - h.height(approach)) >= .29 ||
                !terrain_.body_clear(*point, 1.9))
                continue;
            const auto pose = at(post.pose);
            const double yaw = h.transport_yaw(building.position, pose, building.yaw + post.yaw);
            GarrisonPost placed{*point, {pose, yaw, post.activity}};
            if (usable) {
                placed.amenity = static_cast<int>(amenities_.size());
                amenities_.push_back({owner, *point, placed.pose, {}});
            }
            if (recipe && h.dist(*point, building.position) <= radius)
                posts.push_back(placed);
        }
        if (!recipe || !occupiable)
            continue;
        const auto entry = at(recipe->entrance);
        const auto component = terrain_.component(terrain_.nearest(terrain_.surface(entry)));
        const auto clear_ground = [&](h3::Vec desired) -> std::optional<h3::Vec> {
            const auto p = terrain_.surface(desired);
            if (h.dist(p, building.position) > radius - .35 || !terrain_.legal(p) || !static_clear(p, .63))
                return {};
            const int node = terrain_.nearest(p);
            if (terrain_.component(node) != component || !terrain_.segment_legal(p, terrain_.nodes()[node].point))
                return {};
            return p;
        };
        auto rally = clear_ground(entry);
        for (int i = 0; i < 28 && !rally; ++i) {
            const double angle = i * 2.399963229728653, d = 1.3 * std::sqrt(i + 1.);
            rally = clear_ground(h.offset(entry, std::cos(angle) * d, 0, std::sin(angle) * d));
        }
        if (!rally)
            continue;
        auto &site = outposts_.emplace_back(Outpost{&building, building.name, *rally, component, radius,
                                                   recipe->strength, std::move(posts), {*rally}});
        for (int i = 0; i < 8; ++i) {
            const double angle = i * std::numbers::pi / 4, d = radius * .83;
            if (const auto waypoint = clear_ground(h.offset(building.position, std::cos(angle) * d, 0,
                                                             std::sin(angle) * d, building.yaw)))
                if (h.dist(*waypoint, building.position) <= radius && h.dist(*waypoint, *rally) >= 2)
                    site.patrol.push_back(*waypoint);
        }
    }
    for (auto &site : outposts_) {
        unsigned count = 0, ordinal = 0;
        for (const auto &other : outposts_)
            if (site.building->name == other.building->name) {
                ++count;
                if (other.building->handle.ref <= site.building->handle.ref)
                    ++ordinal;
            }
        if (count > 1)
            site.name += " " + std::to_string(ordinal);
    }
}

const Outpost *World::outpost(Handle building) const {
    const auto found = std::find_if(outposts_.begin(), outposts_.end(), [&](const auto &site) {
        return site.building->handle == building;
    });
    return found == outposts_.end() ? nullptr : &*found;
}

bool World::outpost_attacked(const Outpost &site, int faction) const {
    if (site.owner == faction && site.attacked_until > time())
        return true;
    const auto &h = terrain_.space();
    const double range = site.radius + attack_margin;
    for (auto handle : spatial_.query(site.building->position, range, h))
        if (const auto *actor = inspect(handle); actor &&
            (relation(actor->faction, faction) == -1 || relation(faction, actor->faction) == -1) &&
            h.dist(site.building->position, actor->position) <= range)
            return true;
    return false;
}

bool World::castle_attacked(int faction) const {
    const auto &keep = fortresses_[faction];
    if (!keep.handle)
        return false;
    if (keep.ruined || keep.attacked_until > time())
        return true;
    const auto &h = terrain_.space();
    const double range = std::max(20., std::hypot(castle_footprints_[faction][0], castle_footprints_[faction][1]) + 5.);
    for (auto handle : spatial_.query(keep.position, range, h))
        if (const auto *actor = inspect(handle); actor && relation(actor->faction, faction) == -1 &&
            h.dist(keep.position, actor->position) <= range)
            return true;
    return false;
}

bool World::can_deploy(int faction, Handle deployment) const {
    if (!valid_faction(faction))
        return false;
    if (!deployment || deployment == fortresses_[faction].handle)
        return true;
    const auto *site = outpost(deployment);
    if (!site || !site->building->enabled || !shares_deployment(faction, site->owner) ||
        outpost_attacked(*site, site->owner) || (site->owner != faction && outpost_attacked(*site, faction)))
        return false;
    const auto company = std::find_if(squads_.begin(), squads_.end(), [&](const Squad &s) {
        return s.id == site->garrison;
    });
    if (company == squads_.end())
        return false;
    return std::any_of(company->members.begin(), company->members.end(), [&](Handle handle) {
        const auto *guard = inspect(handle);
        return on_duty(guard) && terrain_.space().dist(guard->position, site->building->position) <= site->radius;
    });
}

bool World::shares_deployment(int faction, int owner) const {
    return relation(faction, owner) == 1 && relation(owner, faction) == 1;
}

const Outpost *World::forward_deployment(int faction) const {
    const Outpost *best = nullptr;
    double distance = std::numeric_limits<double>::infinity();
    for (const auto &site : outposts_)
        if (shares_deployment(faction, site.owner) && can_deploy(faction, site.building->handle)) {
            const double d = terrain_.space().dist(fortresses_[faction].position, site.rally);
            if (!best || (site.owner == faction && best->owner != faction) ||
                ((site.owner == faction) == (best->owner == faction) && d < distance)) {
                best = &site;
                distance = d;
            }
        }
    return best;
}

void World::update_outposts() {
    if (outposts_.empty())
        return;
    const auto &h = terrain_.space();
    for (auto &site : outposts_) {
        if (site.owner < 0)
            continue;
        auto *company = squad(site.garrison);
        unsigned guards = 0, present = 0;
        if (company)
            for (auto handle : company->members)
                if (const auto *actor = inspect(handle); on_duty(actor)) {
                    ++guards;
                    present += h.dist(actor->position, site.building->position) <= site.radius;
                }
        site.under_attack = outpost_attacked(site, site.owner);
        site.defenders = present;
        site.empty_since = present ? -1 : site.empty_since < 0 ? time() : site.empty_since;
        if (!site.building->enabled || !guards ||
            (!present && (site.under_attack || time() >= site.empty_since + abandon_time))) {
            if (company) {
                company->outpost = -1;
                company->outpost_retry = time() + 20;
                company->plan_due = true;
                for (auto handle : company->members)
                    if (auto *actor = entities_.get(handle)) {
                        clear_activity(*actor);
                        actor->duty = {};
                        actor->think_at = stats_.ticks;
                    }
            }
            site.owner = -1;
            site.garrison = site.defenders = 0;
            site.under_attack = false;
            site.attacked_until = 0;
            site.empty_since = -1;
        }
    }
    if (!ai)
        return;
    for (auto &company : squads_) {
        if (company.outpost < 0)
            continue;
        auto &site = outposts_[company.outpost];
        if (site.owner >= 0 || !site.building->enabled)
            continue;
        unsigned present = 0;
        for (auto handle : company.members)
            if (const auto *actor = inspect(handle); on_duty(actor) && !actor->airborne &&
                !catalog_.units.at(actor->base).has(Capability::Siege) &&
                h.dist(actor->position, site.building->position) <= site.radius - .25)
                ++present;
        if (!present || outpost_attacked(site, company.faction)) {
            company.claim_since = -1;
            continue;
        }
        if (company.claim_since < 0)
            company.claim_since = time();
        if (time() >= company.claim_since + claim_time) {
            site.owner = company.faction;
            site.garrison = company.id;
            site.defenders = present;
            company.plan_due = true;
            if (adaptive_combat()) {
                std::vector<combat_ai::Credit> claimers;
                for (auto handle : company.members)
                    if (const auto *actor = inspect(handle); on_duty(actor) && !actor->airborne &&
                        !catalog_.units.at(actor->base).has(Capability::Siege) &&
                        h.dist(actor->position, site.building->position) <= site.radius - .25)
                        claimers.push_back(objective_credit(handle));
                reward_objective_pool(claimers, 1.35f);
            }
        }
    }
}

bool World::plan_outpost(Squad &s) {
    const auto &h = terrain_.space();
    const auto relief = [&](const Outpost &site) {
        return s.assignment == 1 && site.owner != s.faction && site.under_attack &&
               shares_deployment(s.faction, site.owner);
    };
    const auto eligible = [&](const Outpost &site) {
        return site.building->enabled && site.component == terrain_.component(deployment_node(s.faction)) &&
               (site.owner < 0 || relation(s.faction, site.owner) == -1 || relief(site));
    };
    if (s.outpost >= 0) {
        const auto &site = outposts_[s.outpost];
        const double distance = h.dist(s.center, site.rally);
        if (distance + 2 < s.outpost_best) {
            s.outpost_best = distance;
            s.outpost_deadline = time() + 24;
        }
        if (!eligible(site) || time() >= s.outpost_deadline) {
            s.outpost = -1;
            s.outpost_retry = time() + 18;
            s.claim_since = -1;
            s.raid_route.clear();
        }
    }
    if (s.outpost < 0 && time() >= s.outpost_retry && (s.assignment == 2 || s.assignment == 1) &&
        std::any_of(s.members.begin(), s.members.end(), [&](Handle handle) {
            const auto *actor = inspect(handle);
            return on_duty(actor) && catalog_.units.at(actor->base).has(Capability::Move) &&
                   !catalog_.units.at(actor->base).has(Capability::Siege);
        })) {
        double best = std::numeric_limits<double>::infinity();
        const bool expedition = (s.id + s.outpost_orders) % 5 == 0;
        const bool prefer_raid = (s.id + s.outpost_orders) % 3 == 0;
        const bool nearby_vacancy = std::any_of(outposts_.begin(), outposts_.end(), [&](const Outpost &site) {
            return site.owner < 0 && eligible(site) && h.dist(s.center, site.rally) < 38;
        });
        for (int i = 0; i < static_cast<int>(outposts_.size()); ++i) {
            const auto &site = outposts_[i];
            if (!eligible(site) || (s.assignment == 1 && !relief(site)))
                continue;
            double supply = h.dist(fortresses_[s.faction].position, site.rally);
            for (const auto &base : outposts_)
                if (shares_deployment(s.faction, base.owner) && base.defenders && !base.under_attack)
                    supply = std::min(supply, h.dist(base.rally, site.rally));
            const double travel = h.dist(s.center, site.rally);
            if (relief(site) && travel > 38)
                continue;
            double score = expedition ? .25 * travel + std::abs(supply - .75 * terrain_.playable_radius())
                                      : .7 * travel + .8 * supply;
            if (site.owner >= 0 && !relief(site))
                score += (prefer_raid ? -6 : 14) + (nearby_vacancy ? 20 : 0);
            if (site.owner < 0 && !expedition)
                score -= std::max(0., 38 - travel) * .65;
            for (const auto &other : squads_)
                if (other.id != s.id && shares_deployment(s.faction, other.faction) && other.outpost == i)
                    score += 120;
            if (score < best) {
                best = score;
                s.outpost = i;
            }
        }
        if (s.outpost >= 0) {
            ++s.outpost_orders;
            s.outpost_best = h.dist(s.center, outposts_[s.outpost].rally);
            s.outpost_deadline = time() + 24;
            s.raid_keep = -1;
            s.raid_route.clear();
        }
    }
    if (s.outpost < 0)
        return false;
    const auto &site = outposts_[s.outpost];
    s.state = ActorState::Advancing;
    const auto waypoint = s.raid_waypoint;
    follow_company_route(s, {site.rally, site.component, false}, true);
    if (s.raid_waypoint > waypoint)
        s.outpost_deadline = time() + 24;
    return true;
}

void World::plan_garrison(Actor &a, const Squad &company, const Outpost &site) {
    const auto &h = terrain_.space();
    const auto handle = site.building->handle;
    const auto &unit = catalog_.units.at(a.base);
    auto &duty = a.duty;
    if (duty.site != handle) {
        duty = {};
        duty.site = handle;
    }
    const bool siege = unit.has(Capability::Siege);
    const bool archer = unit.has(Capability::Projectile) && !catalog_.attacks.at(unit.attack).magical && !siege;
    const bool alerted = duty.alerted_until > time();
    if (a.activity && !alerted && a.weapon.phase == WeaponPhase::Idle)
        return;
    clear_activity(a);
    duty.post_yaw.reset();
    if (duty.post >= 0 && site.posts[duty.post].amenity >= 0 &&
        (!amenity_available(site.posts[duty.post].amenity, a.handle) || alerted)) {
        duty.post = -1;
        duty.change_at = time();
    }
    if (duty.change_at <= time()) {
        const bool rotated_out = duty.post >= 0 && site.posts[duty.post].pose.activity != PostActivity::Lookout;
        duty.post = -1;
        duty.change_at = time() + 9 + random() * 9;
        ++duty.patrol_leg;
        std::array<bool, 12> taken{};
        unsigned indoors = 0, guards = 0;
        for (auto member : company.members)
            if (const auto *other = inspect(member); on_duty(other)) {
                ++guards;
                if (member != a.handle && other->duty.site == handle && other->duty.post >= 0 &&
                    other->duty.change_at > time()) {
                    ++indoors;
                    taken[other->duty.post] = true;
                }
            }
        if (!siege && !alerted && !rotated_out && !site.posts.empty()) {
            const auto first = static_cast<std::size_t>((a.handle.ref & 0xffffffffU) + duty.patrol_leg) % site.posts.size();
            for (std::size_t i = 0; i < site.posts.size(); ++i) {
                const auto index = (i + first) % site.posts.size();
                const auto &post = site.posts[index];
                const bool lookout = post.pose.activity == PostActivity::Lookout;
                const unsigned room = std::max(1U, (guards + (lookout ? 1 : 0)) / 2);
                if ((lookout && !archer) || indoors >= room || taken[index] ||
                    (post.amenity >= 0 && !amenity_available(post.amenity, a.handle)) ||
                    !position_clear(post.approach, unit.radius, a.handle))
                    continue;
                if (duty.post < 0 || (lookout && (site.posts[duty.post].pose.activity != PostActivity::Lookout ||
                    h.height(post.approach) > h.height(site.posts[duty.post].approach))))
                    duty.post = static_cast<int>(index);
            }
            if (duty.post >= 0)
                duty.change_at = time() + 22 + random() * 14;
        }
    }
    const auto *post = duty.post >= 0 ? &site.posts[duty.post] : nullptr;
    auto goal = post ? post->approach : site.patrol[(duty.patrol_leg + (a.handle.ref & 0xffffffffU)) % site.patrol.size()];
    if (!post && h.dist(a.position, goal) < 1 && site.patrol.size() > 1) {
        ++duty.patrol_leg;
        goal = site.patrol[(duty.patrol_leg + (a.handle.ref & 0xffffffffU)) % site.patrol.size()];
    }
    // A nearby patrol can check a reported attack within the perimeter.
    if (!post && alerted && company.ratio >= .85 && h.dist(duty.alert_point, site.building->position) < site.radius - 2)
        goal = duty.alert_point;
    const bool arrived = h.dist(a.position, goal) <= (post ? .36 : .75);
    a.state = post ? ActorState::Guarding : ActorState::Scouting;
    if (!arrived) {
        queue_route(a, goal);
        return;
    }
    cancel_route(a);
    a.moving = false;
    a.route.clear();
    if (post && !alerted && a.weapon.phase == WeaponPhase::Idle) {
        if (post->amenity >= 0) {
            if (!start_activity(a, post->amenity, false)) {
                duty.post = -1;
                duty.change_at = time() + 3;
            }
        } else
            duty.post_yaw = h.transport_yaw(post->pose.position, a.position, post->pose.yaw);
    }
}

std::optional<h3::Vec> World::nearby_lookout(const Actor &actor, const Squad &company, const Actor *enemy) const {
    const auto &h = terrain_.space();
    const auto &unit = catalog_.units.at(actor.base);
    if (enemy && h.dist(actor.position, enemy->position) < 6)
        return {};
    const double reach = catalog_.attacks.at(unit.attack).reach(actor.values);
    std::optional<h3::Vec> goal;
    double best = 17;
    for (const auto &site : outposts_) {
        if (!site.building->enabled || site.garrison ||
            (site.owner >= 0 && !shares_deployment(actor.faction, site.owner)) ||
            h.dist(company.center, site.building->position) > 19)
            continue;
        for (const auto &post : site.posts) {
            if (post.pose.activity != PostActivity::Lookout)
                continue;
            const auto p = post.approach;
            const double d = h.dist(actor.position, p);
            if (d >= best || (actor.path_failed && actor.path_request && h.dist(*actor.path_request, p) < 1 &&
                              stats_.ticks - actor.path_at < 180) ||
                !position_clear(p, unit.radius, actor.handle))
                continue;
            if (enemy && (h.dist(p, enemy->position) > reach || !sees_actor(p, enemy->position)))
                continue;
            const bool claimed = std::any_of(company.members.begin(), company.members.end(), [&](Handle handle) {
                const auto *other = inspect(handle);
                return other && other != &actor && other->queued_goal && h.dist(*other->queued_goal, p) < .5;
            });
            if (!claimed) {
                best = d;
                goal = p;
            }
        }
    }
    return goal;
}

void World::alert_garrison(Actor &guard) {
    auto *company = squad(guard.squad);
    if (!company || company->outpost < 0)
        return;
    auto &site = outposts_[company->outpost];
    const auto &h = terrain_.space();
    if (site.garrison != company->id || h.dist(site.building->position, guard.position) > site.radius + attack_margin)
        return;
    site.attacked_until = time() + attack_hold;
    clear_activity(guard);
    for (auto handle : company->members)
        if (auto *ally = entities_.get(handle); on_duty(ally) &&
            (ally == &guard || (h.dist(ally->position, guard.position) <= sight_radius && sees_actor(*ally, guard)))) {
            if (ally->duty.site != site.building->handle) {
                ally->duty = {};
                ally->duty.site = site.building->handle;
            }
            clear_activity(*ally);
            ally->duty.alerted_until = time() + 3.5;
            ally->duty.alert_point = guard.position;
            ally->think_at = std::min(ally->think_at, stats_.ticks + 1);
        }
}
} // namespace curved
