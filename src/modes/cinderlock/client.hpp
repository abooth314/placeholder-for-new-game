#pragma once
#include <filesystem>
#include <string>

namespace curved {
class AppRuntime;
struct CombatAiOptions;
} // namespace curved

namespace curved::cinderlock {

bool play_from_title(AppRuntime &runtime, const std::filesystem::path &assets,
                     const std::filesystem::path &user, const std::filesystem::path &output,
                     const std::string &scenario, bool no_vsync, const CombatAiOptions &combat_ai,
                     bool capture = false, const std::string &rules_id = {});

} // namespace curved::cinderlock
