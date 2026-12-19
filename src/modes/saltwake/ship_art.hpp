#pragma once
#include "content/catalog.hpp"
#include <array>
#include <span>
namespace curved::saltwake {
// Measured broad deck candidates, checked against the retained source views.
// Transport control points retain their source root; deck height is not zero.
inline constexpr double ship_deck(unsigned team){return team?7.55:4.51;}
inline constexpr double horde_crew_floor=30.095*.22;
inline double horde_deck_at(double z) {
    if(z>=-4.5)return ship_deck(1);
    if(z<=-8.)return horde_crew_floor;
    return ship_deck(1)+(horde_crew_floor-ship_deck(1))*(-4.5-z)/3.5;
}
struct ShipArtPart {const char *asset;std::array<double,3> offset;double scale=1.,yaw=0.;};
inline const LandscapeTable<ShipArtPart,1> alliance_ship_parts{"saltwake/controls-ship_art-hpp/alliance_ship_parts"};
inline const LandscapeTable<ShipArtPart,3> horde_ship_parts{"saltwake/controls-ship_art-hpp/horde_ship_parts"};
std::span<const ShipArtPart> ship_art_parts(unsigned team);
void author_alliance_ship(Catalog &);
void author_horde_ship(Catalog &);
}
