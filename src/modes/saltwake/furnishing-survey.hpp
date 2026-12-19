// Numerical source controls only. Procedural furniture is authored independently.
#pragma once
#include <array>
#include "world/landscape_data.hpp"
namespace curved::saltwake::furnishing {
struct Model {unsigned id;const char *asset,*family;std::array<double,3> center,size;double back,basis;};
inline const LandscapeTable<Model,39> models{"saltwake/furnishing-survey/models"};
struct Placement {const char *id,*asset,*family;unsigned parent;std::array<double,3> point;std::array<double,2> direction;double scale,yaw,floor;};
inline const LandscapeTable<Placement,375> placements{"saltwake/furnishing-survey/placements"};
}
