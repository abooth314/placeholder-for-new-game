#include "sim/animals.hpp"
#include "sim/world.hpp"
#include <cmath>

namespace curved {
h3::Vec animal_body_center(const h3::Space &space, const AnimalDef &animal, h3::Vec feet, double yaw) {
    const auto [x, y, z] = animal.body_center;
    return space.offset(feet, x, y, z, yaw);
}

std::optional<double> animal_contact(const h3::Space &space, const AnimalDef &animal, h3::Vec feet, double yaw,
                                     h3::Vec begin, h3::Vec end, double margin) {
    const auto frame = space.frame(feet, yaw);
    const std::array axes{frame.east, frame.up, frame.north};
    const auto start = space.log(feet, begin), step = space.log(feet, end) - start;
    double a = 0, b = 0, c = -1;
    for (unsigned i = 0; i < axes.size(); ++i) {
        const double radius = animal.body_radii[i] + margin;
        const double p = (space.dot(start, axes[i]) - animal.body_center[i]) / radius;
        const double v = space.dot(step, axes[i]) / radius;
        a += v * v;
        b += p * v;
        c += p * p;
    }
    if (c <= 0)
        return 0.;
    const double discriminant = b * b - a * c;
    if (a < 1e-12 || b >= 0 || discriminant < 0)
        return {};
    const double contact = c / (-b + std::sqrt(discriminant));
    return contact <= 1. ? std::optional{contact} : std::nullopt;
}

std::optional<h3::Vec> World::animal_footing(h3::Vec desired, const UnitDef &unit) const {
    const auto &space = terrain_.space();
    const bool grazer = unit.animal->motion == AnimalMotion::Graze;
    const double height = unit.animal->body_center[1] + unit.animal->body_radii[1];
    std::optional<h3::Vec> best;
    double nearest = .52;
    for (const auto point : support_points(desired)) {
        const double distance = std::abs(space.height(point) - space.height(desired));
        if (distance < nearest &&
            (grazer ? static_clear(point, unit.radius) :
                      terrain_.body_clear(point, height) && static_clear(point, unit.radius, height))) {
            nearest = distance;
            best = point;
        }
    }
    return best;
}

bool World::add_animal(const std::string &base, h3::Vec home, double yaw, int faction) {
    const auto unit = catalog_.units.find(base);
    if (unit == catalog_.units.end() || !unit->second.animal || !unit->second.spawn ||
        (faction != -1 && !valid_faction(faction)) || !terrain_.valid_position(home) ||
        !std::isfinite(yaw) || habitats_.size() >= limits::animals)
        return false;
    auto &site = habitats_.emplace_back(Habitat{&unit->second, home, yaw, faction});
    if (!spawn_animal(site))
        site.next_spawn = stats_.ticks + 30;
    return true;
}

bool World::spawn_animal(Habitat &site) {
    const auto &space = terrain_.space();
    const auto &unit = *site.unit;
    const auto &def = *unit.animal;
    const bool flying = def.motion == AnimalMotion::Fly, grazer = def.motion == AnimalMotion::Graze;
    std::optional<h3::Vec> position;
    // Admit the authored home first. If it starts within a wall or on a steep
    // grade, search a small footprint on that same storey. Respawns retry the
    // original clear site while a character occupies it.
    const int attempts = site.born ? 1 : grazer ? 72 : 36;
    auto anchor = site.home;
    for (int i = 0; i < attempts && !position; ++i) {
        if (i == 36)
            anchor = terrain_.nodes()[terrain_.nearest(site.home)].point;
        const int sample = i % 36;
        const double d = .36 * std::sqrt(sample), angle = sample * 2.399963229728653;
        const auto desired = space.offset(anchor, d * std::cos(angle), 0, d * std::sin(angle));
        if (!terrain_.valid_position(desired))
            continue;
        auto at = flying ? std::optional{desired} : animal_footing(desired, unit);
        if (!at)
            continue;
        if (flying) {
            const auto bottom = space.offset(*at, 0, -.22, 0);
            if (!terrain_.body_clear(bottom, .44) || !static_clear(bottom, unit.radius, .44))
                continue;
        }
        if (grazer && !position_clear(*at, unit.radius))
            continue;
        if (!grazer) {
            const auto center = animal_body_center(space, def, *at, site.yaw);
            const auto nearby = spatial_.query(center, 3, space);
            if (std::any_of(nearby.begin(), nearby.end(), [&](Handle handle) {
                    const auto *other = inspect(handle);
                    if (!other || !other->solid_body)
                        return false;
                    const double radius = catalog_.units.at(other->base).radius;
                    const auto bottom = flying ? space.offset(*at, 0, -.22, 0) : *at;
                    return bodies_overlap(space, bottom, unit.radius, .44, other->position, radius,
                                          std::max(1.9, 2 * radius));
                }))
                continue;
        }
        position = at;
    }
    if (!position)
        return false;
    const auto handle = entities_.create(unit.id, site.faction, *position, unit.health, unit.speed, ActorRole::Animal,
                                         stats_.ticks);
    auto *actor = entities_.get(handle);
    if (!actor)
        return false;
    actor->values = ActorValues(unit.health, unit.speed, unit.mana, unit.mana_regen, unit.stamina, unit.stamina_regen,
                                6.3, unit.value_setup);
    actor->values.set_base(Value::HealthRegen, unit.health_regen);
    actor->armor = unit.armor;
    actor->solid_body = grazer;
    actor->airborne = flying;
    actor->yaw = site.yaw = space.transport_yaw(site.home, *position, site.yaw);
    if (grazer) {
        actor->navigation_component = terrain_.component(terrain_.nearest(*position));
        remember_support(*actor, true);
    }
    site.home = *position;
    site.body = handle;
    site.born = stats_.ticks;
    site.next_move = stats_.ticks + 60 + (handle.ref & 31u);
    site.post = 0;
    spatial_.insert(*actor, space);
    if (valid_faction(site.faction)) {
        ++faction_stats_[site.faction].alive;
        ++faction_stats_[site.faction].spawned;
    }
    stats_.peak_actors = std::max(stats_.peak_actors, entities_.size());
    return true;
}

void World::move_small_animal(Actor &actor, const Habitat &site) {
    const auto &space = terrain_.space();
    const bool flying = site.unit->animal->motion == AnimalMotion::Fly;
    actor.airborne = flying;
    const double age = (stats_.ticks - *site.born) * limits::step;
    const double phase = age * (flying ? 1.95 : 1.55);
    const auto goal = space.offset(site.home, (flying ? 1.25 : .66) * std::sin(phase),
                                   flying ? .28 * std::sin(phase * 1.7) : 0,
                                   (flying ? .77 : .39) * (1 - std::cos(phase)), site.yaw);
    const auto before = actor.position;
    const double remaining = space.dist(before, goal);
    const double step = actor.values.effective(Value::MoveSpeed) * limits::step;
    const auto next = space.interpolate(before, goal, std::min(1., step / std::max(remaining, 1e-6)));
    std::optional<h3::Vec> at;
    if (flying) {
        const auto bottom = space.offset(next, 0, -.22, 0);
        if (terrain_.valid_position(next) && terrain_.body_clear(bottom, .44) &&
            static_clear(bottom, site.unit->radius, .44))
            at = next;
    } else if (auto footing = animal_footing(next, *site.unit);
               footing && space.dist(before, *footing) < .19)
        at = footing;
    actor.values.velocity = 0;
    actor.velocity_tangent = {};
    actor.moving = false;
    if (!at || space.dist(before, *at) < 1e-5)
        return;
    const auto travel = space.log(before, *at);
    const auto frame = space.frame(before);
    const double yaw = std::atan2(space.dot(travel, frame.east), space.dot(travel, frame.north));
    actor.yaw = space.transport_yaw(before, *at, yaw);
    actor.values.velocity = space.norm(travel) / limits::step;
    actor.velocity_tangent = space.transport(before, *at, travel) * (1 / limits::step);
    actor.walk += actor.values.velocity * limits::step * 12;
    actor.position = *at;
    actor.moving = true;
}

void World::step_animals() {
    for (auto &site : habitats_) {
        auto *actor = entities_.get(site.body);
        if (!actor) {
            if (stats_.ticks >= site.next_spawn && !spawn_animal(site))
                site.next_spawn = stats_.ticks + 30;
            continue;
        }
        if (!ai || !actor->ai || actor->controller == Controller::Player) {
            if (site.unit->animal->motion != AnimalMotion::Graze) {
                actor->values.velocity = 0;
                actor->velocity_tangent = {};
                actor->moving = false;
            }
            continue;
        }
        if (site.unit->animal->motion != AnimalMotion::Graze) {
            move_small_animal(*actor, site);
            continue;
        }
        if (stats_.ticks >= site.next_move) {
            constexpr std::array posts{std::array{.5, 3.1}, std::array{2.8, 1.7},
                                       std::array{-2.0, -.9}, std::array{0., 0.}};
            const auto [x, z] = posts[site.post++ % posts.size()];
            const auto &space = terrain_.space();
            const auto goal = terrain_.surface(space.offset(site.home, x, 0, z, site.yaw));
            if (terrain_.segment_legal(site.home, goal) && position_clear(goal, site.unit->radius, actor->handle))
                move_to(actor->handle, goal);
            site.next_move = stats_.ticks + 160 + ((stats_.ticks + (actor->handle.ref & 0xffffffffU)) % 90);
        }
    }
}

void World::schedule_animal_respawn(const Actor &actor) {
    for (auto &site : habitats_)
        if (site.body == actor.handle) {
            site.body = {};
            site.next_spawn = stats_.ticks + static_cast<std::uint64_t>(
                std::ceil(site.unit->animal->respawn_seconds / limits::step));
            return;
        }
}

h3::Vec World::animal_landing(h3::Vec from) const {
    const auto &space = terrain_.space();
    auto landing = from;
    const double height = space.height(from);
    double highest = -1e9;
    for (const auto point : support_points(from)) {
        const double y = space.height(point);
        if (y <= height + .02 && y > highest) {
            highest = y;
            landing = point;
        }
    }
    return landing;
}
} // namespace curved
