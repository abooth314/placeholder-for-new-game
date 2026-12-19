#pragma once

#include <filesystem>
#include <string>

namespace curved {
class AppRuntime;
struct CombatAiOptions;
}

namespace curved::kilnwater {

bool play_from_title(AppRuntime &runtime, const std::filesystem::path &assets, const std::filesystem::path &user,
                     const std::filesystem::path &output, const std::string &scenario, bool no_vsync,
                     const CombatAiOptions &combat_ai, bool diagnostic = false, const std::string &rules_id = {});
void profile_match(const std::filesystem::path &assets, const std::filesystem::path &user,
                   const std::filesystem::path &output, double duration, int width, int height,
                   const CombatAiOptions &combat_ai);

} // namespace curved::kilnwater
