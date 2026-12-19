#pragma once
#include "audio/audio.hpp"
#include "view/motion.hpp"
#include <unordered_map>

namespace curved {
struct FootPlant {
    h3::Vec point;
    AcousticMaterial material;
    const WorldObject *support;
};
std::optional<FootPlant> foot_plant(const World &world, const Actor &actor, const MotionHistory &motion);

class AudioScene {
  public:
    void reset(const World &world);
    void step(Audio &audio, const World &world, const MotionHistory &motion, const Camera &listener);
    std::span<const AudioEmitter> sources(Audio &audio, const World &world, const MotionHistory &motion,
                                         const Camera &listener, double alpha, bool paused);

  private:
    struct PropSound {
        AudioEmitter emitter;
        double interval = 0;
        std::int64_t last = -1;
        std::size_t object_index = 0;
        const AudioPropRule *rule = nullptr;
    };
    struct ActorSound {
        std::uint64_t tick = 0;
        double velocity = 0, yaw = 0;
        bool airborne = false;
    };
    struct SquadSound {
        ActorState state;
        bool engaged, rallying;
        std::uint64_t tick = 0;
        double last_group = -10, last_order = -10, last_melee = -10;
    };
    struct FlightSound {
        std::uint64_t tick = 0;
        bool passed = false;
    };
    struct Candidate {
        AudioEmitter emitter;
        double rank;
    };
    void ambience(Audio &audio, const World &world, const Camera &listener, double time);
    void companies(Audio &audio, const World &world, const Camera &listener);
    void offer(const World &world, const Camera &listener, AudioEmitter source);

    std::vector<PropSound> props_;
    std::unordered_map<RefId, ActorSound> actors_;
    std::unordered_map<std::uint32_t, SquadSound> squads_;
    std::unordered_map<std::uint64_t, FlightSound> flights_;
    std::vector<Handle> near_actors_;
    std::vector<Candidate> candidates_;
    std::vector<AudioEmitter> selected_;
    std::uint32_t epoch_ = 0;
    std::array<bool, 4> wisps_{};
    std::map<std::string, double, std::less<>> last_foot_reactions_;
    double last_group_shot_ = -10, last_shield_line_ = -10, last_bridge_load_ = -10, last_chamber_ = -10,
           last_floor_battle_ = -10;
};
} // namespace curved
