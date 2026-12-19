#pragma once
#include "content/catalog.hpp"

namespace curved {
enum class MountPart : unsigned { Body, Head, Tail, UpperLeg, LowerLeg, Knee, Foot, Count };
std::array<VisualRecipe, static_cast<unsigned>(MountPart::Count)> mount_recipes(const MountDef &design);
} // namespace curved
