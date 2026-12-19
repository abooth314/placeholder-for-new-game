#pragma once
#include "content/matches_content.hpp"
#include "sim/entities.hpp"

namespace curved {
class World;
// Shared native pickup actions and tick scheduler. Modes own contact/reappearance;
// this owner validates actor values, lifetimes, atomic modifier capacity and pulses.
class MatchPickups {
  public:
    void bind(World &, std::string_view rules);
    bool has(std::string_view id) const;
    bool apply(std::string_view id, Handle actor);
    void step();
    double remaining(std::string_view id, Handle actor) const;

  private:
    struct Pulse {
        Handle actor;
        const MatchPickupDef *definition;
        MatchTick next, end;
    };
    void restore(const MatchPickupDef &, Handle);
    World *world_ = nullptr;
    const MatchDefinition *definition_ = nullptr;
    std::vector<Pulse> pulses_;
};
} // namespace curved
