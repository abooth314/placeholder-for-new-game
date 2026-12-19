#pragma once
#include "content/catalog.hpp"

namespace curved::test {
inline constexpr char guardian_base[] = "fixture:guardian";

inline void add_guardian(Catalog &catalog) {
    auto guardian = catalog.units.at("core:swordsman");
    guardian.id = guardian_base;
    guardian.name = "Fixture Guardian";
    guardian.appearance = "wardens:guardian_mesh";
    guardian.behavior = "wardens:guardian_policy";
    guardian.equipment = "wardens:travelling_kit";
    guardian.formation_depth = -2;
    guardian.weight = 1;
    catalog.units.emplace(guardian_base, std::move(guardian));
}
} // namespace curved::test
