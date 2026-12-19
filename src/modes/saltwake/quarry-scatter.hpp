// Source placement controls, independently authored blue rock recipes.
#pragma once
#include "world/landscape_data.hpp"
namespace curved::saltwake::quarry {
struct Scatter { const char *id,*asset; double north,west,up,yaw,scale; };
inline const LandscapeTable<Scatter,39> rocks{"saltwake/quarry-scatter/placements"};
}
