#pragma once
#include "content/combat_content.hpp"
#include <cstdint>
#include <memory>
#include <vector>

namespace curved {
struct CombatScriptContext {
    std::uint64_t source = 0, target = 0;
    double health = 0, max_health = 0;
};
struct CombatPlanEntry {
    unsigned operation = 0;
};
// One sandbox per prepared ability per world, with the callable held in Lua's registry.
class CombatScriptVm {
  public:
    explicit CombatScriptVm(const CombatAbility &);
    ~CombatScriptVm();
    CombatScriptVm(const CombatScriptVm &) = delete;
    CombatScriptVm &operator=(const CombatScriptVm &) = delete;
    std::vector<CombatPlanEntry> plan(const CombatScriptContext &);
  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace curved
