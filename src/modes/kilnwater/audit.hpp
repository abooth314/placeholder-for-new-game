#pragma once
#include "modes/kilnwater/match.hpp"
#include <iosfwd>

namespace curved::kilnwater {
// Offline observation of the constructed field and validated actors. Coordinates
// are native Fermi parameters; the independent archive audit owns comparison.
void write_placement_audit(const Catalog &catalog, std::ostream &output);
void validate_placement_and_returns(const Catalog &catalog, const Battlefield &field);
void write_tower_support_audit(const Catalog &catalog,std::ostream &output);
}
