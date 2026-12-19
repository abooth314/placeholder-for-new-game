#pragma once
#include "content/catalog.hpp"

namespace curved {
// Manifest-only title discovery. It deliberately does not construct a world or
// execute a pack program. Catalog preparation validates the selected content.
std::vector<SessionDef> discover_pack_sessions(const std::filesystem::path &assets,
                                               const std::filesystem::path &user,
                                               std::span<const std::filesystem::path> bundled_packs);
} // namespace curved
