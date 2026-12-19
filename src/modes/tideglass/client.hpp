#pragma once
#include <filesystem>
#include <string>

namespace curved {
class AppRuntime;
struct CombatAiOptions;
}

namespace curved::tideglass {

bool play_from_title(AppRuntime &runtime, const std::filesystem::path &assets, const std::filesystem::path &user,
                     const std::filesystem::path &output, const std::string &scenario, bool no_vsync,
                     const CombatAiOptions &adaptive, bool diagnostic = false, const std::string &rules_id = {});
void profile_match(const std::filesystem::path &assets, const std::filesystem::path &user,
                   const std::filesystem::path &output, double seconds, int width, int height,
                   const CombatAiOptions &adaptive, bool native_cpu_profile = false, bool cpu_terrain_rebase = false);

} // namespace curved::tideglass
