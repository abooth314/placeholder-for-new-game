// Source-derived numeric anchors; procedural families are project-authored.
#pragma once
#include <array>
#include "world/landscape_data.hpp"
namespace curved::saltwake::survey {
struct Scenery { const char *id,*family; double north,west,up,yaw,scale; };
inline const LandscapeTable<Scenery,1135> scenery{"saltwake/scenery-survey/scenery"};
}
