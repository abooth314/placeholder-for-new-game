#pragma once
#include "sim/weapon.hpp"

namespace curved {
class World;
struct VisualsContent;

struct BootPose {
    h3::Vec sole;
    double yaw = 0, pitch = 0, bank = 0;
};

struct ActionPose {
    WeaponAction weapon;
    // Accepted native casts and the observed simulation time. These are
    // presentation inputs only; the gesture never selects a combat outcome.
    AbilityGesture gesture;
    double gesture_time = 0;
    const VisualsContent *visuals = nullptr; // Immutable for the world lifetime.
    double guard = 0;
    double bow_raise = 0, bow_seat = 0, bow_pull = 0, bow_hand_pull = 0;
    double cast = 0, charge = 0, ground_cast = 0;
    h3::Vec ground_target;
    double arm_angle = -1.24, winch = 0, stone_seat = 0;
    bool arrow = false, orb = false, stone = false;
};

struct ActorMotion {
    std::array<BootPose, 2> boots;
    std::array<double, 2> wheel{};
    std::array<double, 4> suspension{};
    ActionPose action;
    double hips_yaw = 0, compression = 0, lean = 0, bank = 0, pace = 0, walk = 0, crouch = 0;
};

// One fixed-tick presentation track per observed identity. Support points and
// weapon clocks come from the World. Nothing in this track feeds a command back.
class ActorTrack {
  public:
    void reset(const World &world, const Actor &actor, WeaponStyle style);
    void advance(const World &world, const Actor &actor, WeaponStyle style, h3::Vec before);
    ActorMotion sample(const h3::Space &space, h3::Vec before, h3::Vec after, h3::Vec position, double alpha) const;

  private:
    struct Swing {
        BootPose from, to;
        double age = 0, duration = 0, lift = 0;
        int foot = 0;
        bool traveling = false, adjusted = false;
    };
    void ground(const World &world, const Actor &actor, h3::Vec velocity, double speed);
    void air(const World &world, const Actor &actor, h3::Vec before);
    void action(const World &world, const Actor &actor, WeaponStyle style);

    ActorMotion previous_{}, current_{};
    std::optional<Swing> swing_;
    std::array<std::array<double, 3>, 2> takeoff_{};
    double air_age_ = 0, land_age_ = 1, land_depth_ = 0;
    double bow_raise_ = 0, bow_seat_ = 0, bow_pull_ = 0, relax_ = 1;
    double siege_angle_ = -1.24, siege_winch_ = 0, siege_stone_ = 0;
    int next_ = 0;
    bool airborne_ = false, released_ = false;
};

ActorMotion actor_motion_now(const World &world, const Actor &actor, WeaponStyle style);
double pose_ease(double fraction);
} // namespace curved
