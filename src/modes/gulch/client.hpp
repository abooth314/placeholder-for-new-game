#pragma once
#include <filesystem>
#include <string>

namespace curved {
class AppRuntime;
struct CombatAiOptions;
} // namespace curved

namespace curved::gulch {

bool play_from_title(AppRuntime &runtime, const std::filesystem::path &assets,
                     const std::filesystem::path &user, const std::filesystem::path &output,
                     const std::string &scenario, bool no_vsync, const CombatAiOptions &combat_ai,
                     bool entry_diagnostic = false, const std::string &rules_id = {},
                     bool field_exhibition = false);
void capture_diagnostic(const std::filesystem::path &assets, const std::filesystem::path &output, int width,
                        int height, bool hud_only = false);
void profile_match(const std::filesystem::path &assets, const std::filesystem::path &user,
                   const std::filesystem::path &output, double seconds, int width, int height,
                   const CombatAiOptions &combat_ai, bool field_exhibition = false);

} // namespace curved::gulch
