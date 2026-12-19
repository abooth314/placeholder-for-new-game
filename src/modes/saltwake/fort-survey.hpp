// Numeric source anchors only. Native shapes are authored independently.
#pragma once
#include <array>
#include "world/landscape_data.hpp"
namespace curved::saltwake::survey {
struct FortPiece { unsigned id,model,team; int gate; double north,west,up,yaw; };
inline void landscape_validate_record(const FortPiece &v) {
    if(v.team>1||v.gate< -1||v.gate>2)throw std::runtime_error("Invalid Saltwake fort placement team/gate");
}
inline const LandscapeTable<FortPiece,40> forts{"saltwake/fort-survey/forts"};
}
