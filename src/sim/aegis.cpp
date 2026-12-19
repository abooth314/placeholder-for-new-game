#include "sim/world.hpp"

namespace curved {
void World::lower_aegis(Actor &actor) {
    if (!actor.aegis || actor.aegis->until == 0)
        return;
    auto &ward = *actor.aegis;
    ward.allies = {};
    ward.health = ward.until = 0;
    ward.learning_credit = {};
    ward.ready_at = time() + combat_number(catalog_, "aegis.recovery", 2.6);
}

void World::update_aegis(Actor &actor, bool holding) {
    if (!actor.aegis)
        return;
    auto &ward = *actor.aegis;
    if (!holding)
        ward.latched = false;
    const bool raised = combat && holding && actor.guard_raise >= .92 && !actor.airborne &&
                        actor.guard_broken_until <= time() && actor.stagger_until <= time();
    if (ward.until > 0 && (!raised || ward.until <= time() || ward.health <= 0))
        lower_aegis(actor);
    if (raised && !ward.latched && ward.ready_at <= time()) {
        ward.latched = true;
        if (!actor.god && !actor.values.spend_mana(combat_number(catalog_, "aegis.mana", 24.))) {
            if (actor.controller == Controller::Player)
                sound("cast-no-mana", {});
            return;
        }
        actor.mana_delay = 2.5;
        ward.learning_credit = combat_credit(actor);
        combat_reward(ward.learning_credit, -.036f);
        ward.health = combat_number(catalog_, "aegis.health", 52.);
        ward.until = time() + combat_number(catalog_, "aegis.duration", 4.);
        ++stats_.aegis_raises;
        const auto at = terrain_.space().offset(actor.position, 0, 1.2, .62, actor.yaw);
        feedback(catalog_.sounds.contains("core:ward") ? "core:ward" : "core:heal", at, Feedback::Aegis, actor.faction, "aegis-cast");
    }
}

bool World::aegis_eligible(const Actor &keeper, const Actor &ally) const {
    if (keeper.handle == ally.handle || ally.airborne || relation(keeper.faction, ally.faction) != 1)
        return false;
    const auto &h = terrain_.space();
    if (h.dist(keeper.position, ally.position) > combat_number(catalog_, "aegis.reach", 3.5))
        return false;
    const auto ray = h.log(keeper.position, ally.position);
    const auto frame = h.frame(keeper.position, keeper.yaw);
    const double behind = -h.dot(ray, frame.north);
    return behind >= .60 && std::abs(h.dot(ray, frame.east)) <= 1.05 + behind * .20 &&
           std::abs(h.dot(ray, frame.up)) <= .85 &&
           line_of_sight(h.offset(keeper.position, 0, 1.10, 0), h.offset(ally.position, 0, 1.10, 0));
}

void World::refresh_aegis(const std::vector<Handle> &handles) {
    const auto &h = terrain_.space();
    active_aegis_.clear();
    for (auto handle : handles) {
        auto *keeper = entities_.get(handle);
        if (!keeper || !keeper->aegis || keeper->aegis->until <= time())
            continue;
        if (keeper->airborne || keeper->guard_broken_until > time() || keeper->stagger_until > time()) {
            lower_aegis(*keeper);
            continue;
        }
        active_aegis_.push_back(handle);
        std::array<std::pair<double, RefId>, 2> scores{};
        scores.fill({combat_number(catalog_, "aegis.reach", 3.5) + 1, 0});
        auto &allies = keeper->aegis->allies;
        allies = {};
        for (auto nearby : spatial_.query(keeper->position, combat_number(catalog_, "aegis.reach", 3.5), h)) {
            const auto *ally = inspect(nearby);
            if (!ally || !aegis_eligible(*keeper, *ally))
                continue;
            auto score = std::pair{h.dist(keeper->position, ally->position), nearby.ref};
            for (std::size_t i = 0; i < allies.size(); ++i)
                if (score < scores[i]) {
                    std::swap(score, scores[i]);
                    std::swap(nearby, allies[i]);
                }
        }
    }
}

double World::absorb_aegis(const Actor &target, double damage, int faction, h3::Vec from, bool shield_contact) {
    if (!combat || damage <= 0 || !terrain_.valid_position(from))
        return 0;
    const auto &h = terrain_.space();
    if (h.spherical() && h.dot(target.position, from) <= -1 + 1e-12)
        return 0;
    const auto ray = h.log(target.position, from);
    const auto horizontal = ray - h.up(target.position) * h.dot(ray, h.up(target.position));
    const double length = h.norm(horizontal);
    if (length < .08)
        return 0;
    Actor *protector = nullptr;
    double closest = combat_number(catalog_, "aegis.reach", 3.5) + 1;
    for (auto handle : spatial_.query(target.position, combat_number(catalog_, "aegis.reach", 3.5), h)) {
        auto *keeper = entities_.get(handle);
        if (!keeper || !keeper->aegis || keeper->aegis->until <= time() || keeper->aegis->health <= 0 ||
            keeper->guard_broken_until > time() || keeper->stagger_until > time() ||
            relation(keeper->faction, faction) != -1)
            continue;
        const bool own_shield = handle == target.handle && shield_contact && keeper->guard_raise >= .92;
        if (!own_shield &&
            (std::find(keeper->aegis->allies.begin(), keeper->aegis->allies.end(), target.handle) ==
                 keeper->aegis->allies.end() || !aegis_eligible(*keeper, target)))
            continue;
        const double distance = h.dist(keeper->position, target.position);
        if (distance > closest || (distance == closest && protector && handle.ref > protector->handle.ref))
            continue;
        const auto forward = h.transport(keeper->position, target.position, h.frame(keeper->position, keeper->yaw).north);
        if (h.dot(horizontal, forward) < .57 * length)
            continue;
        closest = distance;
        protector = keeper;
    }
    if (!protector)
        return 0;
    auto &ward = *protector->aegis;
    const double absorbed = std::min(ward.health, damage);
    ward.health -= absorbed;
    note_combat_support(target, protector->handle.ref);
    combat_reward(ward.learning_credit, static_cast<float>(absorbed * .012));
    stats_.aegis_absorbed += absorbed;
    const auto at = h.offset(target.position, 0, 1.23, 0);
    combat_text(at, target.handle, CombatTextKind::Aegis, absorbed);
    feedback(catalog_.sounds.contains("core:ward") ? "core:ward" : "core:heal", at, Feedback::Aegis, target.faction, "aegis-absorb");
    if (ward.health <= 0)
        lower_aegis(*protector);
    return absorbed;
}
} // namespace curved
