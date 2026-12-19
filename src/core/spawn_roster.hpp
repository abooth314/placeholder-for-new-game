#pragma once
#include "core/config.hpp"
#include <array>
#include <optional>
#include <string>
#include <vector>

namespace curved {
// An omitted roster uses the scenario's classes. An empty roster admits no field actors.
using SpawnClasses = std::optional<std::vector<std::string>>;
using SpawnRosters = std::array<SpawnClasses, max_factions>;
using SpawnPauses = std::array<bool, max_factions>;
} // namespace curved
