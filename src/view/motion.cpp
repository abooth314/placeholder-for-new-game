#include "view/motion.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace curved {
namespace {
MotionPose native(const Actor &actor) {
    return {actor.position, actor.yaw, actor.walk};
}
bool same(h3::Vec a, h3::Vec b) {
    return a.t == b.t && a.x == b.x && a.y == b.y && a.z == b.z;
}
bool same(const MotionPose &a, const MotionPose &b) {
    return same(a.position, b.position) && a.yaw == b.yaw && a.walk == b.walk;
}
double angle(double from, double to, double alpha) {
    return std::remainder(from + alpha * std::atan2(std::sin(to - from), std::cos(to - from)),
                          2 * std::numbers::pi);
}
} // namespace

MotionHistory::MotionHistory() {
    entries_.reserve(limits::actors + limits::animals);
}
void MotionHistory::clear() {
    entries_.clear();
    departures_.clear();
    epoch_ = 0;
    tick_ = before_tick_ = stamp_ = 0;
    pending_ = false;
}
void MotionHistory::remember_departures(const World &world) {
    const double time = world.time();
    const auto &h = world.terrain().space();
    std::erase_if(departures_, [&](const auto &item) { return item.second.expires < time; });
    for (const auto &corpse : world.corpses()) {
        if (!corpse.ragdoll || corpse.age > limits::step + 1e-6 || departures_.contains(corpse.ref))
            continue;
        const auto old = entries_.find(corpse.ref);
        if (old == entries_.end() || !old->second.art)
            continue;
        const auto &entry = old->second;
        const auto point = entry.current.position;
        const auto art = entry.art->sample(h, point, point, point, 1);
        departures_.emplace(corpse.ref, Departure{entry.current, art, time + 1.1});
    }
}
bool MotionHistory::matches(const World &world) const {
    return epoch_ == world.epoch();
}
void MotionHistory::bind(const World &world) {
    if (matches(world))
        return;
    clear();
    epoch_ = world.epoch();
}
void MotionHistory::prune(const std::vector<Handle> &live) {
    ++stamp_;
    for (auto handle : live)
        if (const auto found = entries_.find(handle.ref);
            found != entries_.end() && found->second.handle == handle)
            found->second.seen = stamp_;
    // Erase before admitting new records, so storage never exceeds the native
    // actor bound even when all slots change identity in a single step.
    for (auto found = entries_.begin(); found != entries_.end();)
        if (found->second.seen != stamp_)
            found = entries_.erase(found);
        else
            ++found;
}
void MotionHistory::begin_step(const World &world) {
    bind(world);
    remember_departures(world);
    const auto live = world.actors();
    prune(live);
    for (auto handle : live) {
        if (entries_.size() >= limits::actors + limits::animals && !entries_.contains(handle.ref))
            break;
        if (const auto *actor = world.inspect(handle)) {
            auto &entry = entries_[handle.ref];
            if (entry.handle != handle || entry.revision != actor->position_revision ||
                !same(entry.current, native(*actor)) || tick_ != world.stats().ticks)
                entry.art.reset();
            entry.handle = handle;
            entry.previous = entry.current = native(*actor);
            entry.revision = actor->position_revision;
            entry.moving = false;
            entry.turn = 0;
            entry.sampled_alpha = -1;
            entry.seen = stamp_;
        }
    }
    before_tick_ = world.stats().ticks;
    pending_ = true;
}
void MotionHistory::end_step(const World &world) {
    const bool paired = pending_ && matches(world) && world.stats().ticks == before_tick_ + 1;
    bind(world);
    remember_departures(world);
    const auto live = world.actors();
    prune(live);
    const auto &space = world.terrain().space();
    for (auto handle : live) {
        if (entries_.size() >= limits::actors + limits::animals && !entries_.contains(handle.ref))
            break;
        if (const auto *actor = world.inspect(handle)) {
            auto &entry = entries_[handle.ref];
            const auto current = native(*actor);
            const bool captured = paired && entry.handle == handle && entry.revision == actor->position_revision;
            entry.handle = handle;
            entry.revision = actor->position_revision;
            entry.current = current;
            entry.seen = stamp_;
            entry.sampled_alpha = -1;
            // Ordinary speed-capped motion plus terminal falling is below 1.3 m
            // per step. Larger discontinuities have no meaningful render path.
            const bool continuous = captured && space.dist(entry.previous.position, current.position) <= 2;
            if (!continuous)
                entry.previous = current;
            entry.moving = !same(entry.previous.position, current.position);
            entry.turn = std::atan2(std::sin(current.yaw - entry.previous.yaw),
                                    std::cos(current.yaw - entry.previous.yaw));
            if (entry.moving) {
                entry.tangent = space.log(entry.previous.position, current.position);
                entry.previous_facing = space.frame(entry.previous.position, entry.previous.yaw).north;
                entry.current_facing = space.frame(current.position, current.yaw).north;
            }
            const auto &unit = world.catalog().units.at(actor->base);
            if (!unit.pose_art.empty()) {
                const auto style = weapon_style(unit, world.catalog().attacks.at(unit.attack));
                if (continuous && entry.art)
                    entry.art->advance(world, *actor, style, entry.previous.position);
                else
                    entry.art.emplace().reset(world, *actor, style);
            }
        }
    }
    tick_ = world.stats().ticks;
    pending_ = false;
}
std::optional<MotionPose> MotionHistory::pose(const World &world, Handle handle, double alpha) const {
    const auto *actor = world.inspect(handle);
    if (!actor)
        return {};
    const auto current = native(*actor);
    if (!std::isfinite(alpha) || alpha >= 1 || !matches(world) || world.stats().ticks != tick_)
        return current;
    const auto found = entries_.find(handle.ref);
    if (found == entries_.end() || found->second.handle != handle || found->second.revision != actor->position_revision ||
        !same(found->second.current, current))
        return current;
    const auto &entry = found->second;
    alpha = std::clamp(alpha, 0.0, 1.0);
    if (alpha == 0)
        return entry.previous;
    if (entry.sampled_alpha == alpha)
        return entry.sampled_pose;
    MotionPose result{current.position,
                      std::remainder(entry.previous.yaw + alpha * entry.turn, 2 * std::numbers::pi),
                      std::lerp(entry.previous.walk, current.walk, alpha)};
    if (entry.moving) {
        const auto &space = world.terrain().space();
        result.position = space.exp(entry.previous.position, entry.tangent * alpha);
        const auto frame = space.frame(result.position);
        const auto from = space.transport(entry.previous.position, result.position, entry.previous_facing);
        const auto to = space.transport(entry.current.position, result.position, entry.current_facing);
        // Both native facings first enter the observed tangent frame. Blend the
        // shortest local yaw arc there, rather than mixing chart Euler angles.
        const double first = std::atan2(space.dot(from, frame.east), space.dot(from, frame.north));
        const double last = std::atan2(space.dot(to, frame.east), space.dot(to, frame.north));
        result.yaw = angle(first, last, alpha);
    }
    entry.sampled_alpha = alpha;
    entry.sampled_pose = result;
    return result;
}

ActorMotion MotionHistory::art(const World &world, const Actor &actor, WeaponStyle style,
                               h3::Vec position, double alpha) const {
    if (matches(world) && tick_ == world.stats().ticks) {
        const auto it = entries_.find(actor.handle.ref);
        if (it != entries_.end() && it->second.handle == actor.handle && it->second.art &&
            it->second.revision == actor.position_revision && same(it->second.current, native(actor))) {
            const auto &entry = it->second;
            return entry.art->sample(world.terrain().space(), entry.previous.position, entry.current.position,
                                     position, std::isfinite(alpha) ? std::clamp(alpha, 0., 1.) : 1.);
        }
    }
    return actor_motion_now(world, actor, style);
}

const MotionHistory::Departure *MotionHistory::departure(const World &world, RefId actor) const {
    if (!matches(world))
        return nullptr;
    const auto found = departures_.find(actor);
    return found == departures_.end() ? nullptr : &found->second;
}
} // namespace curved
