#include "sim/world.hpp"
#include <cmath>

namespace curved {
namespace {
constexpr unsigned reconsider_ticks = 30;

bool fits(ChatRole role, const UnitDef &unit) {
    const bool melee = unit.has(Capability::Melee);
    switch (role) {
    case ChatRole::Any: return true;
    case ChatRole::Healer: return unit.has(Capability::Heal);
    case ChatRole::Rogue: return unit.has(Capability::Sneak);
    case ChatRole::Archer: return unit.has(Capability::Projectile) && !unit.staff_cast && !unit.has(Capability::Siege);
    case ChatRole::Soldier: return melee && unit.has(Capability::Guard) && !unit.has(Capability::Sneak);
    case ChatRole::Tank: return melee && (unit.armor == ArmorType::Heavy || unit.has(Capability::Aegis));
    case ChatRole::Siege: return unit.has(Capability::Siege);
    case ChatRole::Caster: return unit.has(Capability::Rune);
    }
    return false;
}

double temperament(RefId ref, unsigned seed, ChatKind kind) {
    // Stable across reconsiderations, independent of the combat RNG and tool timing.
    auto bits = static_cast<std::uint32_t>(ref) * 0x9e3779b9U + seed + static_cast<unsigned>(kind) * 0x85ebca6bU;
    bits ^= bits >> 16;
    bits *= 0x7feb352dU;
    return 15. * (static_cast<double>(bits & 255U) / 255. - .5);
}

struct Opportunity {
    double value;
    unsigned responders;
};

Opportunity opportunity(ChatKind kind, unsigned count) {
    switch (kind) {
    case ChatKind::Incoming: return {38. + 7. * std::min(count, 6U), std::min(4U, (count + 2) / 2)};
    case ChatKind::Threat: return {39., 1};
    case ChatKind::Support: return {64., 1};
    case ChatKind::Cover: return {56., 1};
    case ChatKind::Rotate: return {49., 2};
    case ChatKind::Follow: return {57., 1};
    case ChatKind::Move: return {30., 1};
    default: return {0., 0};
    }
}

double health_fraction(const Actor &actor) {
    return actor.values.health() / std::max(1., actor.values.effective(Value::MaxHealth));
}
} // namespace

bool World::set_battleground_order(Handle handle, const TacticalOrder &order, ChatDuty duty) {
    if (!chat_model_enabled_)
        return apply_tactical_order(handle, order);
    if (!inspect(handle))
        return false;
    auto &agent = chat_agents_[handle.ref];
    agent.body = handle;
    agent.native = order;
    agent.duty = duty;
    if (!duty.essential && !duty.contested && combat && ai && !agent.response.empty())
        return true;
    agent.response.clear();
    agent.destination = {};
    return apply_tactical_order(handle, order);
}

bool World::chat_engaged(const Actor &actor, const UnitDef &unit) const {
    if (actor.hurt_until > time() || actor.state == ActorState::Retreating ||
        (actor.weapon.phase != WeaponPhase::Idle && actor.weapon.phase != WeaponPhase::Recover))
        return true;
    const auto &space = terrain_.space();
    const auto &attack = catalog_.attacks.at(unit.attack);
    const double engagement = std::max(11., attack.reach(actor.values) + 4.);
    if (const auto *target = inspect(actor.target); target && space.dist(actor.position, target->position) <= engagement) {
        if (relation(actor.faction, target->faction) < 0 && sees_actor(actor, *target))
            return true;
        if (unit.has(Capability::Heal) && relation(actor.faction, target->faction) == 1 &&
            health_fraction(*target) < .86)
            return true;
    }
    if (actor.state == ActorState::Healing || actor.state == ActorState::Melee)
        return true;
    for (auto body : spatial_.query(actor.position, 13., space))
        if (const auto *other = inspect(body); other && relation(actor.faction, other->faction) < 0 &&
            space.dist(actor.position, other->position) <= 13. && sees_actor(actor, *other))
            return true;
    return false;
}

void World::plan_team_chat(std::span<const Handle> actors) {
    if (chat_agents_.empty())
        return;
    const auto now = stats_.ticks;
    const auto &space = terrain_.space();
    const bool any_signal = std::any_of(chat_signals_.begin(), chat_signals_.end(),
                                        [](const auto &signals) { return !signals.empty(); });
    const bool any_response = std::any_of(chat_agents_.begin(), chat_agents_.end(),
                                          [](const auto &entry) { return !entry.second.response.empty(); });
    if (!any_signal && !any_response && now % reconsider_ticks != 0)
        return;
    for (auto &signals : chat_signals_)
        std::erase_if(signals, [now](const ChatSignal &signal) { return signal.expires <= now; });
    if (now % reconsider_ticks == 0)
        std::erase_if(chat_agents_, [&](const auto &item) { return !inspect(item.second.body); });
    for (const auto body : actors) {
        const auto *actor = inspect(body);
        auto entry = chat_agents_.find(body.ref);
        if (!actor || externally_controlled(body) || entry == chat_agents_.end())
            continue;
        auto &agent = entry->second;
        const auto resume = [&] {
            if (!agent.response.empty())
                apply_tactical_order(body, agent.native);
            agent.response.clear();
            agent.destination = {};
        };
        if (!ai || !combat || !actor->ai || actor->controller == Controller::Player || agent.duty.essential ||
            agent.duty.contested || actor->manual_intent || actor->duty.site) {
            resume();
            continue;
        }
        const auto signals = chat_signals(actor->faction);
        if (signals.empty()) {
            resume();
            continue;
        }
        const auto active = std::find_if(signals.begin(), signals.end(),
                                         [&](const auto &signal) { return signal.id == agent.response; });
        if (active != signals.end()) {
            const auto *partner = inspect(active->kind == ChatKind::Follow ? active->actor : active->source);
            const bool mobile = active->kind == ChatKind::Support || active->kind == ChatKind::Follow ||
                                active->kind == ChatKind::Move;
            if (mobile && (!partner || partner->faction != actor->faction))
                resume();
        } else
            resume();
        if ((now + (body.ref & 0xffffffffU)) % reconsider_ticks != 0)
            continue;

        const auto &unit = catalog_.units.at(actor->base);
        if (!unit.has(Capability::Move))
            continue;
        if (actor->airborne || actor->step_target || chat_engaged(*actor, unit))
            continue;
        if (!agent.response.empty() && actor->path_failed && actor->path_request && actor->tactical_order &&
            space.dist(*actor->path_request, actor->tactical_order->destination) < 6.) {
            agent.unavailable = agent.response;
            agent.reconsider_at = now + 8 * reconsider_ticks;
            resume();
        }

        auto post = agent.duty.post;
        if (const auto *site = chat_site(agent.duty.site); site && !post)
            post = site->point;
        unsigned guards = 0, other_healers = 0;
        bool post_in_combat = false;
        const bool at_post = post && space.dist(actor->position, *post) < 26.;
        if (post && agent.duty.reserve) {
            for (auto friend_handle : spatial_.query(*post, 29., space)) {
                const auto *ally = inspect(friend_handle);
                if (!ally || ally->faction != actor->faction || friend_handle == body ||
                    space.dist(*post, ally->position) > 29.)
                    continue;
                const auto *other_agent = chat_assignment(friend_handle);
                const bool leaving = other_agent && !other_agent->response.empty() &&
                                     (agent.duty.site.empty() || other_agent->destination != agent.duty.site);
                if (!leaving) {
                    ++guards;
                    other_healers += catalog_.units.at(ally->base).has(Capability::Heal);
                    post_in_combat |= ally->hurt_until > time();
                }
            }
        }

        const ChatSignal *best = nullptr;
        h3::Vec best_goal{};
        double best_score = 32.;
        if (post && agent.duty.reserve)
            best_score += 9. + (at_post ? 7. : 0.);
        if (space.dist(actor->position, agent.native.destination) < 10.)
            best_score += 5.;
        for (const auto &signal : signals) {
            const bool continuing = signal.id == agent.response;
            if (combat_relief_managed_ && adaptive_combat(actor->faction) &&
                (signal.kind == ChatKind::Incoming || signal.kind == ChatKind::Threat))
                continue;
            if (signal.source == body || signal.kind == ChatKind::Clear ||
                (signal.id == agent.unavailable && now < agent.reconsider_at))
                continue;
            if (signal.kind == ChatKind::Support && !fits(signal.role, unit))
                continue;
            if (signal.kind == ChatKind::Cover && signal.actor && signal.actor != body)
                continue;
            if (signal.kind == ChatKind::Follow && signal.actor == body)
                continue;
            if (!continuing && !agent.response.empty() && now - agent.since < 3 * reconsider_ticks)
                continue;
            const bool leaves_post = post && (agent.duty.site.empty() || signal.site != agent.duty.site);
            if (leaves_post && agent.duty.reserve &&
                ((at_post && (guards < agent.duty.reserve || post_in_combat)) ||
                 (unit.has(Capability::Heal) && at_post && !other_healers && guards >= 2 &&
                  (post_in_combat || std::any_of(signals.begin(), signals.end(), [&](const ChatSignal &warning) {
                      return warning.site == agent.duty.site && warning.kind == ChatKind::Incoming;
                  })))))
                continue;

            const auto *location = chat_site(signal.site);
            const auto *partner = inspect(signal.kind == ChatKind::Follow ? signal.actor : signal.source);
            const bool follows_actor = signal.kind == ChatKind::Follow || signal.kind == ChatKind::Move;
            if ((!location && !follows_actor && signal.kind != ChatKind::Support) ||
                ((follows_actor || signal.kind == ChatKind::Support) && (!partner || partner->faction != actor->faction)))
                continue;
            auto destination = location ? location->point : actor->position;
            const bool near_partner = partner &&
                                      (follows_actor || (signal.kind == ChatKind::Support &&
                                                         (!location || space.dist(partner->position, destination) < 25.))) &&
                                      space.dist(actor->position, partner->position) <= 36. &&
                                      sees_actor(*actor, *partner);
            if (near_partner) {
                const auto flank = space.offset(partner->position, (body.ref & 1U) ? 2.6 : -2.6, 0., -3., partner->yaw);
                destination = walking_surface(flank, partner->position, unit.radius).value_or(partner->position);
            } else if (!location || (follows_actor && !continuing)) {
                continue;
            }
            const double distance = space.dist(actor->position, destination);
            const double travel = distance / std::max(2., actor->values.effective(Value::MoveSpeed));
            if (travel > (signal.expires - now) * limits::step + 5.)
                continue;
            if (!agent.duty.site.empty() && signal.site == agent.duty.site &&
                signal.kind != ChatKind::Support && signal.kind != ChatKind::Follow)
                continue;
            if (!follows_actor && signal.kind != ChatKind::Support &&
                space.dist(agent.native.destination, destination) < 12.)
                continue;

            const unsigned count = signal.count ? signal.count->min + (signal.count->max - signal.count->min) / 2 : 1;
            auto [value, demand] = opportunity(signal.kind, count);
            if (!demand)
                continue;
            if (signal.kind == ChatKind::Support) {
                value += signal.role == ChatRole::Any ? 0. : 13.;
                if (near_partner)
                    value += 19. * (1. - health_fraction(*partner));
                if (near_partner && signal.role == ChatRole::Any && health_fraction(*partner) < .4)
                    ++demand;
            }
            if (signal.kind == ChatKind::Cover && signal.actor)
                value += 18.;
            if (signal.kind == ChatKind::Rotate && !signal.instead_of.empty() && signal.instead_of == agent.duty.site)
                value += 8.;
            if (signal.kind == ChatKind::Incoming || signal.kind == ChatKind::Threat) {
                unsigned corroboration = 0, clear = 0;
                for (const auto &other : signals) {
                    if (other.site != signal.site || other.source == signal.source)
                        continue;
                    corroboration += other.kind == ChatKind::Incoming || other.kind == ChatKind::Threat;
                    clear += other.kind == ChatKind::Clear && other.tick >= signal.tick;
                }
                value += std::min(2U, corroboration) * 6. - std::min(2U, clear) * 13.;
                if (agent.duty.reserve && leaves_post && count <= 1 && !corroboration)
                    value -= 8.;
                if (signal.kind == ChatKind::Threat && unit.has(Capability::Sneak))
                    value += 6.;
            }

            unsigned committed = 0;
            for (const auto &[ref, other] : chat_agents_) {
                if (ref == body.ref || other.response.empty())
                    continue;
                const auto *ally = inspect(other.body);
                if (ally && ally->faction == actor->faction && ally->ai && ally->controller != Controller::Player &&
                    (other.response == signal.id || (signal.role == ChatRole::Any && !signal.site.empty() &&
                                                      other.destination == signal.site)))
                    ++committed;
            }
            if (location && !follows_actor && (signal.kind == ChatKind::Incoming || signal.kind == ChatKind::Threat)) {
                for (auto other : spatial_.query(location->point, 18., space))
                    if (const auto *ally = inspect(other); ally && other != body && ally->faction == actor->faction &&
                        space.dist(location->point, ally->position) <= 18.) {
                        const auto *assignment = chat_assignment(other);
                        if (!assignment || assignment->destination != signal.site || assignment->response.empty())
                            ++committed;
                    }
            }
            if (committed >= demand && !continuing)
                continue;
            const double score = value + temperament(body.ref, terrain_.seed(), signal.kind) -
                                 1.23 * travel - .58 * (now - signal.tick) * limits::step -
                                 27. * (1. - health_fraction(*actor)) + (continuing ? 12. : 0.);
            if (score > best_score) {
                best = &signal;
                best_score = score;
                best_goal = destination;
            }
        }
        if (!best) {
            resume();
            continue;
        }
        const double reach = catalog_.attacks.at(unit.attack).reach(actor->values);
        const TacticalOrder response{best_goal, 0., std::max(12., reach + 3.), false, agent.native.combat, {}, true};
        if (apply_tactical_order(body, response)) {
            if (agent.response != best->id)
                agent.since = now;
            agent.response = best->id;
            agent.destination = best->site;
        }
    }
}
} // namespace curved
