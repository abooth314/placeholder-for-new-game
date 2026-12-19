// Source placement controls, independent editable procedural models.
#pragma once
#include "world/landscape_data.hpp"
namespace curved::saltwake::coast {
struct Iceberg { const char *id,*asset; double north,west,up,yaw,scale; };
inline const LandscapeTable<Iceberg,39> icebergs{"saltwake/coast-icebergs/placements"};
}
