#pragma once
#include <array>
#include "world/landscape_data.hpp"
namespace curved::saltwake::survey {
inline const LandscapeTable<std::array<double,3>,14> alliance_route{"saltwake/ship-survey/alliance_route"};
inline const LandscapeTable<std::array<double,3>,13> horde_route{"saltwake/ship-survey/horde_route"};
}
