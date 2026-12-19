#pragma once

#include "world/objects.hpp"
#include <string_view>

namespace curved {
inline constexpr std::string_view testing_room_id = "core:testingroom";
class World;
MapRecipe testing_room_recipe(std::size_t factions);
std::vector<PropPlacement> testing_room_props(const Terrain &terrain);
void author_testing_room(Catalog &catalog, const Terrain &terrain);
void populate_testing_room(World &world);
} // namespace curved
