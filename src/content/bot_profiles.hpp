#pragma once
#include "ai/combat_profiles.hpp"
#include "content/prepared_lua.hpp"

namespace curved {
struct Catalog;
// The file-based compatibility loader remains an explicit tool/test entry.
// Ordinary application consumers resolve the prepared provider from content.
combat_ai::Profiles load_prepared_bot_profiles(const PreparedLua &, std::string_view origin);
combat_ai::Profiles bot_learning_profiles(const Catalog &);
combat_ai::Profiles bot_learning_profiles(const std::filesystem::path &assets,
                                         const std::filesystem::path &user = {});
} // namespace curved
