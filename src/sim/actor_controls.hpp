#pragma once
#include "sim/entities.hpp"
#include "core/ability_slot.hpp"
#include "sim/autonomous_objectives.hpp"
#include <memory>
#include <optional>
#include <string>

namespace curved {
class World;

// Commands, never tactical outcomes. This interface has no Lua, content ID,
// role name, targeting heuristic, preferred distance or default policy.
struct ActorControls {
    enum class Movement { Stop, Route, Local } movement = Movement::Stop;
    std::optional<h3::Vec> destination;
    Handle focus{};
    Handle secondary_target{};
    std::array<Handle, extra_ability_slots> ability_targets{};
    bool facing = false;
    double yaw = 0, pitch = 0;
    bool primary = false, release = false, secondary = false, guard = false;
    bool sprint = false, jump = false, mount = false, dismount = false;
    unsigned abilities = 0;
    std::uint64_t interact = 0;
};
struct ControllerObject {
    AutonomousObject object;
    bool visible = false, state_known = false;
};
struct ActorControlReport {
    std::string policy, label, reason, error, source_fingerprint;
    std::uint64_t plans = 0, failures = 0, deferred = 0, last_tick = 0;
};
struct ActorControlMatch {
    bool present = false, active = true;
    AutonomousMatchContext context;
};

class ActorControlSource {
  public:
    virtual ~ActorControlSource() = default;
    virtual bool owns(const World &, Handle) const noexcept = 0;
    virtual ActorControls sample(const World &, Handle) = 0;
    virtual std::optional<ActorControlReport> report(Handle) const { return {}; }
};
} // namespace curved
