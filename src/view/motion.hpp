#pragma once
#include "sim/entities.hpp"
#include "view/actor_motion.hpp"
#include <optional>
#include <unordered_map>

namespace curved {
class World;
struct MotionPose {
    h3::Vec position;
    double yaw = 0, walk = 0;
};
// Observer history for exactly one completed native step. Capture immediately
// around World::step; alpha=1 selects current state while paused. New identities,
// unobserved commands and discontinuities always use their current native pose.
class MotionHistory {
  public:
    MotionHistory();
    void begin_step(const World &world);
    void end_step(const World &world);
    std::optional<MotionPose> pose(const World &world, Handle handle, double alpha) const;
    ActorMotion art(const World &world, const Actor &actor, WeaponStyle style, h3::Vec position, double alpha) const;
    struct Departure {
        MotionPose body;
        ActorMotion art;
        double expires;
    };
    const Departure *departure(const World &world, RefId actor) const;
    void clear();
    std::size_t size() const {
        return entries_.size();
    }

  private:
    struct Entry {
        Handle handle;
        MotionPose previous, current;
        h3::Vec tangent{}, previous_facing{}, current_facing{};
        double turn = 0;
        std::uint64_t seen = 0;
        std::uint32_t revision = 0;
        bool moving = false;
        mutable double sampled_alpha = -1;
        mutable MotionPose sampled_pose;
        std::optional<ActorTrack> art;
    };
    bool matches(const World &world) const;
    void bind(const World &world);
    void prune(const std::vector<Handle> &live);
    void remember_departures(const World &world);
    std::unordered_map<RefId, Entry> entries_;
    std::unordered_map<RefId, Departure> departures_;
    std::uint32_t epoch_ = 0;
    std::uint64_t tick_ = 0, before_tick_ = 0, stamp_ = 0;
    bool pending_ = false;
};
} // namespace curved
