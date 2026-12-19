// Numeric liquid control cells; no client mesh or texture.
#pragma once
#include <array>
#include "world/landscape_data.hpp"
namespace curved::saltwake::survey {
struct Liquid { unsigned key; float level,bed; };
inline const LandscapeTable<Liquid,6806> liquids{"saltwake/liquids/liquids"};
}
