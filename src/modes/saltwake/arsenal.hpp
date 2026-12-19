#pragma once
#include "world/landscape_data.hpp"

#include <array>

namespace curved::saltwake {

enum RigKind { Demolisher, SiegeEngine, Glaive, Catapult, KeepCannon, ShipCannon, SiegeTurret, RigCount };
struct RigPlan {
    const char *asset, *name, *role;
    double health, speed, body, range, minimum, cooldown, damage, structure, arc;
};
inline const LandscapeTable<RigPlan,7> arsenal{"saltwake/controls-arsenal-hpp/arsenal"};

inline constexpr std::array ground_kind{Demolisher, Demolisher, Demolisher, Demolisher, SiegeEngine,
                                         Glaive, Glaive, Glaive, Catapult, Catapult};

} // namespace curved::saltwake
