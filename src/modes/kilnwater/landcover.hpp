#pragma once
#include <array>

namespace curved::kilnwater {
// Procedural vector-region weights: road, crop, snow, rock, shore.
std::array<double,5> landcover_weights(double west,double north);
}
