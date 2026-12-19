#pragma once
#include "world/terrain.hpp"
namespace curved::tideglass {
std::vector<LiquidTriangle> liquid_faces(const h3::Space &space);
}
