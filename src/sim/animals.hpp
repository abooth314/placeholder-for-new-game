#pragma once
#include "content/catalog.hpp"
#include "sim/entities.hpp"

namespace curved {
h3::Vec animal_body_center(const h3::Space &space, const AnimalDef &animal, h3::Vec feet, double yaw);
// The body is an ellipsoid in the native local tangent frame. A zero-length
// segment tests occupancy for picking and sampled projectile contacts.
std::optional<double> animal_contact(const h3::Space &space, const AnimalDef &animal, h3::Vec feet, double yaw,
                                     h3::Vec begin, h3::Vec end, double margin = 0);
} // namespace curved
