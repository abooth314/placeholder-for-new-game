// Numeric background controls; no imported client mesh. See background-survey.json.
#pragma once
#include <array>
#include "world/landscape_data.hpp"
namespace curved::saltwake::background {
inline constexpr unsigned width=156,depth=121;
inline const LandscapeTable<float,18876> heights{"saltwake/background-survey/heights"};
}
