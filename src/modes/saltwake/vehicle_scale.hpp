#pragma once
#include <array>
namespace curved::saltwake {
// Width fits against pinned client mesh envelopes, including display scale.
// Other proportions remain the independently authored procedural design.
// Order: Demolisher, Siege Engine, Glaive, Catapult, keep/ship cannon, turret.
inline constexpr std::array vehicle_art_scale{2.989347771428571,3.67968914795718,
    3.2801628750667926,2.4766062502401067,1.,1.,5.02491375};
// Half of the pinned client collision width, including display scale. The
// native simulation uses body capsules, not the original collision triangles.
inline constexpr std::array vehicle_body_radius{3.3093691117279653,3.556000387574028,
    1.452248883604755,2.7076654684072796,0.,0.,.27939999697282797};
}
