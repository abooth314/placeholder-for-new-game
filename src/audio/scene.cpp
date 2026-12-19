#include "audio/scene.hpp"
#include "sim/weapon.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace curved {
namespace {
bool near(const h3::Space &space, h3::Vec point, h3::Vec listener, double distance) {
    return space.distance_key(point, listener) < space.distance_limit(distance);
}
std::optional<h3::Vec> close_pass(const h3::Space &space, const Projectile &shot, h3::Vec listener,
                                double range) {
    if (shot.age <= .16 || !near(space, shot.position, listener, range + 2.7))
        return {};
    const auto motion = space.log(shot.previous, shot.position);
    const double length = space.norm(motion);
    if (length < .01)
        return {};
    const auto direction = motion * (1 / length);
    // Minimize -dot(listener, exp(previous, direction * s)) on this
    // completed native segment.
    const double offset = space.closest_along(shot.previous, direction, listener);
    if (offset < 0 || offset > length)
        return {};
    const auto point = space.exp(shot.previous, direction * offset);
    return near(space, point, listener, range) ? std::optional{point} : std::nullopt;
}
} // namespace

std::optional<FootPlant> foot_plant(const World &world, const Actor &actor, const MotionHistory &motion) {
    if (actor.airborne || actor.values.velocity < .12)
        return {};
    const auto previous = motion.pose(world, actor.handle, 0);
    const auto current = motion.pose(world, actor.handle, 1);
    if (!previous || !current || std::abs(current->walk - previous->walk) < 1e-7)
        return {};
    constexpr double pi = std::numbers::pi;
    const bool forward = current->walk > previous->walk;
    const double phase = (previous->walk - pi / 2) / pi;
    const double step = forward ? std::floor(phase) + 1 : std::ceil(phase) - 1;
    const double boundary = pi / 2 + step * pi;
    const double fraction = (boundary - previous->walk) / (current->walk - previous->walk);
    if (fraction < 0 || fraction > 1)
        return {};
    const auto pose = motion.pose(world, actor.handle, fraction);
    if (!pose)
        return {};
    const auto &h = world.terrain().space();
    const auto &unit = world.catalog().units.at(actor.base);
    const double side = std::fmod(std::abs(step), 2.) < 1 ? -.32 : .32;
    const auto foot = h.offset(pose->position, unit.radius * side, 0, forward ? .16 : -.16, pose->yaw);
    const auto support = world.acoustic_footing(foot);
    return FootPlant{support.point, support.material, support.object};
}

void AudioScene::step(Audio &audio, const World &world, const MotionHistory &motion, const Camera &listener) {
    if (epoch_ != world.epoch())
        reset(world);
    const auto &h = world.terrain().space();
    const auto tick = world.stats().ticks;
    const auto time = world.time();
    const auto player = listener.spectator ? listener.spectator : world.possessed();
    const double nearby = h.distance_limit(34);
    const auto *content = world.catalog().audio_content.get();
    const auto binding = [&](std::string_view id) { return audio_binding(content, id); };
    const auto cooldown = [&](std::string_view id) { const auto *b = binding(id); return b ? b->cooldown : 1e10; };
    const auto attached = [&](std::string_view id, const Actor &actor, float gain = 1.f) {
        if (const auto *b = binding(id))
            audio.emit_bound(id, h.offset(actor.position, b->position[0], b->position[1], b->position[2], actor.yaw), false, true, gain);
    };
    const auto cue_bound = [&](std::string_view id, std::string_view cue, h3::Vec point, float gain, float rate) {
        if (const auto *b = binding(id))
            audio.emit({cue, point, b->gain * gain, b->delay, b->offset, b->duration, b->range, b->priority,
                        b->rate * rate, b->ambience, b->audience});
    };
    near_actors_.clear();
    unsigned bridge_steps = 0;
    h3::Vec bridge_point{};
    for (auto handle : world.actors()) {
        const auto *a = world.inspect(handle);
        if (!a || (handle != player && h.distance_key(a->position, listener.position) > nearby))
            continue;
        near_actors_.push_back(handle);
        auto &memory = actors_[handle.ref];
        const auto velocity = a->values.velocity;
        const auto &unit = world.catalog().units.at(a->base);
        if (a->mount.traveling()) {
            memory.tick = tick;
            memory.velocity = velocity;
            memory.yaw = a->yaw;
            memory.airborne = a->airborne;
            continue;
        }
        if (const auto &animal = unit.animal) {
            if (content) for (const auto &rule : content->animals) {
                if (rule.motion != static_cast<unsigned>(animal->motion) ||
                    (!rule.unit.empty() && rule.unit != a->base) ||
                    velocity <= rule.minimum_speed || velocity >= rule.maximum_speed) continue;
                const auto *b = binding(rule.binding);
                if (b && tick % b->period_ticks == (handle.ref & 0xffffffffu) % b->period_ticks)
                    attached(rule.binding, *a);
            }
            if (animal->motion != AnimalMotion::Graze) {
                memory.tick = tick;
                continue;
            }
        }
        const bool siege = unit.has(Capability::Siege);
        if (memory.tick + 1 != tick)
            memory = {tick, velocity, a->yaw, a->airborne};
        if (siege) {
            if (memory.velocity > .15 && velocity <= .15)
                audio.emit_bound("core:chassis-stop", a->position);
        } else if (!unit.footstep_sound.empty()) {
            if (const auto plant = foot_plant(world, *a, motion))
                cue_bound("core:unit-footstep", unit.footstep_sound, plant->point, 1, 1);
        } else if (const auto plant = foot_plant(world, *a, motion)) {
            const bool self = handle == player;
            const float gain = (self ? 1.f : .73f) * (a->sneaking ? .41f : 1.f) *
                               static_cast<float>(std::clamp(.54 + velocity * .05, .55, 1.12));
            const float rate = static_cast<float>(std::clamp(.94 + velocity * .011, .94, 1.10)) *
                               (((handle.ref ^ tick) & 1u) ? .96f : 1.04f);
            cue_bound(a->sneaking ? "core:step-quiet" : self ? "core:step-self" : "core:step-world",
                      material_cue(world.catalog(), plant->material), plant->point, gain, rate);
            if (plant->material == AcousticMaterial::Bridge) {
                ++bridge_steps;
                bridge_point = plant->point;
            }
            if (plant->support && world.catalog().audio_content)
                for (const auto &rule : world.catalog().audio_content->foot_reactions) {
                    auto [last, fresh] = last_foot_reactions_.try_emplace(rule.id, -10.);
                    (void)fresh;
                    if (plant->support->base == rule.visual && plant->material == rule.material &&
                        h.height(plant->point) - h.height(plant->support->position) > rule.minimum_height &&
                        time - last->second > rule.cooldown) {
                        audio.emit_bound(rule.binding, plant->point);
                        last->second = time;
                    }
                }
            if (near(h, plant->point, listener.position, 12)) {
                if (const auto *b = binding("core:armor-motion"))
                    cue_bound(b->id, armor_gear_cue(world.catalog(), a->armor),
                              h.offset(a->position, b->position[0], b->position[1], b->position[2]), gain, rate);
                const auto style = weapon_style(unit, world.catalog().attacks.at(unit.attack));
                if (style == WeaponStyle::Bow)
                    attached("core:quiver-motion", *a, gain);
                else if (unit.has(Capability::Shield))
                    audio.emit_bound("core:shield-motion", native_shield(h, a->position, a->yaw, a->guard_raise).center,
                                     false, true, gain);
                else if (style == WeaponStyle::Staff || style == WeaponStyle::Focus)
                    attached(style == WeaponStyle::Staff ? "core:staff-motion" : "core:focus-motion", *a, gain);
                if (plant->material == AcousticMaterial::Leaves)
                    if (const auto *b = binding("core:brush-contact"))
                        audio.emit_bound(b->id, h.offset(plant->point, b->position[0], b->position[1], b->position[2]),
                                         false, true, gain);
            }
        } else if (!a->airborne && !memory.airborne && memory.velocity > 1.4 && velocity < .16 &&
                   std::abs(std::remainder(a->yaw - memory.yaw, 2 * std::numbers::pi)) < 1.4)
            audio.emit_bound("core:foot-pivot", a->position);
        memory.tick = tick;
        memory.velocity = velocity;
        memory.yaw = a->yaw;
        memory.airborne = a->airborne;
    }
    std::erase_if(actors_, [tick](const auto &item) { return item.second.tick != tick; });
    if (bridge_steps >= 2 && time - last_bridge_load_ > cooldown("core:bridge-load")) {
        audio.emit_bound("core:bridge-load", bridge_point);
        last_bridge_load_ = time;
    }

    unsigned arrows = 0, shields = 0;
    h3::Vec volley{}, line{};
    for (const auto &event : world.events()) {
        if (event.kind == Feedback::Arrow && (!arrows || near(h, volley, event.position, 14))) {
            volley = arrows ? h.interpolate(volley, event.position, 1. / (arrows + 1)) : event.position;
            ++arrows;
        }
        const bool impact = event.kind == Feedback::Stone || event.kind == Feedback::Block ||
                            event.kind == Feedback::Impact || event.kind == Feedback::Scrape;
        if (impact && world.terrain().recipe().crypt && time - last_chamber_ > cooldown("core:chamber-response") &&
            world.terrain().underground(event.position) &&
            near(h, event.position, world.terrain().crypt_remote_floor(), 8)) {
            audio.emit_bound("core:chamber-response", event.position);
            last_chamber_ = time;
        }
        if (impact && time - last_floor_battle_ > cooldown("core:floor-response") && near(h, event.position, listener.position, 11) &&
            std::abs(h.height(event.position) - h.height(listener.position)) > 2.2 &&
            !world.visible_at(listener.position, event.position)) {
            audio.emit_bound("core:floor-response", event.position);
            last_floor_battle_ = time;
        }
    }
    for (const auto &event : world.sounds())
        if (binding("core:shield-observation") && event.cue == binding("core:shield-observation")->cue && (!shields || near(h, line, event.position, 8))) {
            line = shields ? h.interpolate(line, event.position, 1. / (shields + 1)) : event.position;
            ++shields;
        }
    if (arrows >= 3 && time - last_group_shot_ > cooldown("core:volley")) {
        audio.emit_bound("core:volley", volley);
        last_group_shot_ = time;
    }
    if (shields >= 3 && time - last_shield_line_ > cooldown("core:shield-line")) {
        audio.emit_bound("core:shield-line", line);
        last_shield_line_ = time;
    }
    companies(audio, world, listener);
}

void AudioScene::companies(Audio &audio, const World &world, const Camera &listener) {
    const auto &h = world.terrain().space();
    const auto time = world.time();
    const auto tick = world.stats().ticks;
    const auto cooldown = [&](std::string_view id) {
        const auto *b = audio_binding(world.catalog().audio_content.get(), id); return b ? b->cooldown : 1e10;
    };
    for (const auto &squad : world.squads()) {
        const bool engaged = static_cast<bool>(squad.engagement), rallying = squad.rally_until != 0;
        auto [it, fresh] = squads_.try_emplace(squad.id, SquadSound{squad.state, engaged, rallying});
        auto &prior = it->second;
        prior.tick = tick;
        const auto *opponent = world.inspect(squad.engagement);
        const bool hostile = opponent && world.relation(squad.faction, opponent->faction) == -1;
        if (!world.combat || !hostile)
            prior.last_melee = -10;
        else if (std::any_of(squad.members.begin(), squad.members.end(), [&](Handle member) {
            const auto *actor = world.inspect(member);
            return actor && actor->weapon.phase == WeaponPhase::Blade &&
                   (actor->weapon.contact == BladeContact::Body || actor->weapon.contact == BladeContact::Shield);
        }))
            prior.last_melee = time;
        const bool in_range = h.valid(squad.center) && near(h, squad.center, listener.position, 68);
        if (in_range && !fresh && squad.members.size() >= 2 && time - prior.last_order > cooldown("core:company-order")) {
            std::string_view cue;
            if (prior.rallying && !rallying)
                cue = "core:company-muster";
            else if (squad.state == ActorState::Retreating && prior.state != squad.state)
                cue = "core:company-retreat";
            else if (prior.state == ActorState::Retreating && squad.state != prior.state)
                cue = "core:company-rally";
            else if (engaged && !prior.engaged) {
                cue = "core:company-rush";
                if (prior.state == ActorState::Scouting) {
                    if (const auto *scout = world.inspect(squad.members.front()))
                        audio.emit_bound("core:scout-warning", h.offset(scout->position, 0, 1.5, 0));
                }
            } else if ((squad.state == ActorState::Gathering || squad.state == ActorState::Holding) &&
                       squad.state != prior.state)
                cue = "core:company-stages";
            if (!cue.empty()) {
                audio.emit_bound(cue, cue == "core:company-muster" ? world.deployment_position(squad.faction) : squad.center);
                prior.last_order = time;
            }
        }
        if (in_range && !engaged && squad.members.size() >= 3 &&
            !near(h, squad.center, listener.position, 13) && time - prior.last_group > cooldown("core:company-march") &&
            (squad.state == ActorState::Scouting || squad.state == ActorState::Advancing)) {
            unsigned moving = 0;
            for (auto member : squad.members)
                if (const auto *actor = world.inspect(member); actor && actor->values.velocity > 1.)
                    ++moving;
            if (moving >= 3) {
                audio.emit_bound(squad.state == ActorState::Scouting ? "core:scout-patrol" : "core:company-march", squad.center);
                prior.last_group = time;
            }
        }
        prior.state = squad.state;
        prior.engaged = engaged;
        prior.rallying = rallying;
    }
    std::erase_if(squads_, [tick](const auto &item) { return item.second.tick != tick; });
}

void AudioScene::offer(const World &world, const Camera &listener, AudioEmitter source) {
    const auto &h = world.terrain().space();
    if (!source.centered && !near(h, source.point, listener.position, source.range))
        return;
    const double distance = source.centered ? 0 : h.dist(listener.position, source.point);
    candidates_.push_back({source, source.priority * 2 - distance / std::max(3.f, source.range * .19f)});
}

std::span<const AudioEmitter> AudioScene::sources(Audio &audio, const World &world, const MotionHistory &motion,
                                                 const Camera &listener, double alpha, bool paused) {
    if (epoch_ != world.epoch())
        reset(world);
    const auto &h = world.terrain().space();
    candidates_.clear();
    selected_.clear();
    const double time = std::max(0., world.time() - (1 - alpha) * limits::step);
    ambience(audio, world, listener, time);
    const auto bound_offer = [&](std::string_view id, h3::Vec point, std::uint64_t source,
                                 float gain = 1.f, float rate = 1.f) {
        if (const auto emitter = audio.bound_emitter(id, point, source, gain, rate)) offer(world, listener, *emitter);
    };
    if (!paused) {
        const auto tick = world.stats().ticks;
        const auto listener_actor = listener.spectator ? listener.spectator : world.possessed();
        for (const auto &shot : world.projectiles()) {
            if (!shot.audio_id)
                continue;
            const auto point = alpha >= 1 ? shot.position : h.interpolate(shot.previous, shot.position, alpha);
            if (shot.stone) {
                const double speed = h.norm(shot.stone->velocity);
                if (shot.stone->grounded && speed > .45)
                    bound_offer("core:stone-roll", point, shot.audio_id, static_cast<float>(std::min(.84, speed * .105)),
                                static_cast<float>(std::clamp(.68 + speed * .052, .7, 1.4)));
                continue;
            }
            bound_offer(shot.siege ? "core:flight-siege" : shot.magical ? "core:flight-magic" : "core:flight-arrow", point, shot.audio_id);
            auto &flight = flights_[shot.audio_id];
            flight.tick = tick;
            if (!flight.passed)
                if (const auto pass = close_pass(h, shot, listener.position, shot.siege ? 6.2 : shot.magical ? 4.2 : 3.0)) {
                    audio.emit_bound(shot.siege ? "core:pass-siege" : shot.magical ? "core:pass-magic" : "core:pass-arrow", *pass);
                    flight.passed = true;
                }
        }
        std::erase_if(flights_, [tick](const auto &entry) { return entry.second.tick != tick; });
        for (const auto &link : world.healing_links())
            if (link.audio_id)
                bound_offer("core:healing-link", h.interpolate(link.from, link.to, link.age / link.life), link.audio_id);
        for (const auto handle : near_actors_)
            if (const auto *actor = world.inspect(handle)) {
                const auto pose = motion.pose(world, handle, alpha);
                const auto p = pose ? pose->position : actor->position;
                const auto &unit = world.catalog().units.at(actor->base);
                if (actor->values.alive() && actor->weapon.phase == WeaponPhase::Charge &&
                    (handle == listener_actor || world.visible_to_player(*actor, -1, listener.spectator))) {
                    const auto &attack = world.catalog().attacks.at(unit.attack);
                    if (weapon_style(unit, attack) == WeaponStyle::Focus) {
                        const double elapsed = std::max(0., actor->weapon.elapsed - (1 - alpha) * limits::step);
                        const double charge = magic_power(*actor, attack, elapsed);
                        const double yaw = h.spherical() ? h.transport_yaw(actor->position, p, actor->weapon.yaw)
                                                         : actor->weapon.yaw;
                        const auto focus = unit.staff_cast ? staff_cast_pose(h, p, yaw, actor->weapon.pitch, false).tip
                                                           : h.offset(p, -.24, 1.37, .34, yaw);
                        // A view at the actor's eyes hears its own focus
                        // centered. Other views hear the crystal in world space.
                        const bool local = handle == listener_actor &&
                            near(h, h.offset(p, 0, character_eye_height, 0), listener.position, .65);
                        const float gain = static_cast<float>((local ? .48 : .34) + charge * (local ? .42 : .33));
                        const float rate = static_cast<float>(.79 + charge * .44);
                        bound_offer(local ? "core:charge-self" : "core:charge-world", focus, handle.ref, gain, rate);
                    }
                }
                if (unit.has(Capability::Siege) && actor->values.velocity > .13) {
                    const auto material = world.acoustic_footing(actor->position).material;
                    const auto cue = material_binding(world.catalog(), "wheels", material);
                    bound_offer(cue, h.offset(p, 0, .45, 0), handle.ref, 1,
                        static_cast<float>(std::clamp(.67 + actor->values.velocity * .24, .7, 1.35)));
                } else if (actor->sprinting)
                    bound_offer(handle == listener_actor ? "core:sprint-self" : "core:sprint-world", h.offset(p, 0, 1.55, 0), handle.ref);
                else if (actor->values.velocity < 1.3 &&
                         actor->values.health() < actor->values.effective(Value::MaxHealth) * .27)
                    bound_offer("core:wounded-breath", h.offset(p, 0, 1.55, 0), handle.ref);
                if (handle == listener_actor && actor->values.health() < actor->values.effective(Value::MaxHealth) * .22)
                    bound_offer("core:wounded-heart", listener.position, handle.ref);
            }
        if (world.combat)
            for (const auto &squad : world.squads()) {
                const auto state = squads_.find(squad.id);
                if (state != squads_.end() && time - state->second.last_melee < 1.1 &&
                    squad.members.size() >= 3 && h.valid(squad.center) &&
                    !near(h, squad.center, listener.position, 24))
                    bound_offer("core:distant-melee", squad.center, 0x40000000ull + squad.id);
            }
    }
    constexpr std::size_t max_sources = 12;
    const auto count = std::min(candidates_.size(), max_sources);
    std::partial_sort(candidates_.begin(), candidates_.begin() + static_cast<std::ptrdiff_t>(count),
                      candidates_.end(), [](const auto &a, const auto &b) { return a.rank > b.rank; });
    for (std::size_t i = 0; i < count; ++i)
        selected_.push_back(candidates_[i].emitter);
    return selected_;
}
} // namespace curved
