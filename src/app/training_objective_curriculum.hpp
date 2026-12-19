#pragma once
#include "sim/world.hpp"
#include "ai/combat_learner.hpp"
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <unordered_set>

namespace curved::autonomous_eval {
inline constexpr std::array curriculum_radii{2., 9., 18., 36.};
inline constexpr unsigned normal_stage = curriculum_radii.size();

// Opt-in training environment reset. This never supplies a goal, look, button,
// tactical order, reward or altered capability to a fighter.
class ObjectiveCurriculum {
  public:
    ObjectiveCurriculum(unsigned stage, std::uint32_t seed) : stage_(std::min(stage, normal_stage)), seed_(seed) {}
    unsigned stage() const { return stage_; }
    double radius() const { return stage_ < normal_stage ? curriculum_radii[stage_] : -1.; }
    unsigned placements() const { return placements_; }
    double minimum_radius() const { return placements_ ? minimum_ : -1.; }
    double maximum_radius() const { return placements_ ? maximum_ : -1.; }
    int post(unsigned team) const { return team < posts_.size() ? posts_[team] : -1; }

    void place_new_bodies(World &world, combat_ai::Learner *learner = nullptr) {
        if (stage_ == normal_stage) return;
        const auto *match = world.arena_match();
        if (!match || match->controls().size() < 2) throw std::runtime_error("Objective curriculum requires distinct native control posts");
        if (round_ != match->round()) {
            round_ = match->round(); seen_.clear(); ordinals_ = {};
            for (unsigned team = 0; team < posts_.size(); ++team)
                posts_[team] = static_cast<int>((seed_ + round_ - 1 + team) % match->controls().size());
        }
        for (const auto handle : world.actors()) {
            const auto *actor = world.inspect(handle);
            if (!actor || actor->role != ActorRole::Field || actor->faction < 0 || actor->faction >= 2 || seen_.contains(handle.ref)) continue;
            const unsigned team = static_cast<unsigned>(actor->faction);
            const auto &control = match->controls()[posts_[team]];
            const unsigned ordinal = ordinals_[team]++;
            if (!place(world, handle, control.point, ordinal))
                throw std::runtime_error("No legal objective-curriculum footing: seed=" + std::to_string(seed_) +
                    " stage=" + std::to_string(stage_) + " team=" + std::to_string(team) + " post=" + control.name);
            // A native respawn occurs inside World::step. Discard any first
            // birth-tick decision before the environment relocation can enter
            // its replay transition; the next observation starts at this reset.
            if (learner) learner->truncate(handle.ref);
            seen_.insert(handle.ref);
            const auto &space = world.terrain().space();
            const double distance = space.dist(control.point, world.inspect(handle)->position);
            minimum_ = std::min(minimum_, distance); maximum_ = std::max(maximum_, distance);
            ++placements_;
        }
    }

  private:
    bool place(World &world, Handle handle, h3::Vec post, unsigned ordinal) const {
        const auto &terrain = world.terrain(); const auto &space = terrain.space();
        const auto *actor = world.inspect(handle);
        const double body = world.catalog().units.at(actor->base).radius;
        const auto origin = space.ground(post);
        const auto frame = space.frame(origin);
        const auto home = space.log(origin, space.ground(actor->position));
        const double bearing = std::atan2(space.dot(home, frame.east), space.dot(home, frame.north));
        constexpr std::array fan{0., .85, -.85};
        const double heading = bearing + fan[ordinal % fan.size()];
        const int component = terrain.component(terrain.nearest(post));
        const double target = radius();
        for (const double distance : {target, target + 1.5, std::max(target * .8, target - 1.5), target + 3.})
            for (unsigned sample = 0; sample < 64; ++sample) {
                const int turn = sample == 0 ? 0 : sample % 2 ? int((sample + 1) / 2) : -int(sample / 2);
                const double angle = heading + turn * (2 * std::numbers::pi / 64);
                const auto base = space.exp(origin, (frame.east * std::sin(angle) + frame.north * std::cos(angle)) * distance);
                if (!terrain.valid_position(base) || !terrain.within_boundary(base)) continue;
                const auto point = terrain.surface(base);
                if (!terrain.legal(point) || !world.supported(point, body) || !world.position_clear(point, body, handle) ||
                    terrain.component(terrain.nearest(point)) != component) continue;
                // Native support and full-body clearance along a short radial
                // corridor rule out an isolated roof, an enclosed solid, and a
                // spawn that only looks close in the chart.
                auto previous = post; bool connected = true;
                const unsigned steps = std::max(1U, static_cast<unsigned>(std::ceil(distance / .5)));
                for (unsigned step = 1; step <= steps; ++step) {
                    const auto desired = space.interpolate(origin, base, double(step) / steps);
                    const auto support = world.walking_surface(desired, previous, body);
                    // walking_surface proves static body clearance. Transient
                    // fighters may occupy the yard center; only the actual
                    // spawn point must be free of those live bodies.
                    if (!support || !terrain.legal(*support)) { connected = false; break; }
                    previous = *support;
                }
                if (connected && space.dist(previous, point) < .15 && world.teleport(handle, point)) return true;
            }
        return false;
    }
    unsigned stage_, placements_ = 0;
    std::uint32_t seed_;
    std::uint64_t round_ = 0;
    std::array<int, 2> posts_{-1, -1};
    std::array<unsigned, 2> ordinals_{};
    std::unordered_set<RefId> seen_;
    double minimum_ = 1.e30, maximum_ = 0;
};

struct ObjectiveEvents {
    std::array<unsigned, max_factions> captures{};
    std::array<double, max_factions> best_progress{};
    void observe(const ArenaMatch &match) {
        if (round_ != match.round() || previous_.size() != match.controls().size()) {
            round_ = match.round(); previous_.assign(match.controls().size(), 0);
        }
        for (unsigned site = 0; site < match.controls().size(); ++site) {
            const auto &control = match.controls()[site];
            if (control.captures > previous_[site] && control.owner >= 0) {
                captures[control.owner] += control.captures - previous_[site];
                best_progress[control.owner] = 1.;
            }
            if (control.attacker >= 0 && control.duration)
                best_progress[control.attacker] = std::max(best_progress[control.attacker], double(control.progress) / control.duration);
            previous_[site] = control.captures;
        }
    }
  private:
    std::uint64_t round_ = 0;
    std::vector<unsigned> previous_;
};
} // namespace curved::autonomous_eval
