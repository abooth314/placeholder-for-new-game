#pragma once
#include <filesystem>
#include <string>

namespace curved { class AppRuntime; struct CombatAiOptions; }

namespace curved::coppermere {

// True when the player returns to the title. Closing the window ends the application.
bool play_from_title(AppRuntime &runtime, const std::filesystem::path &assets, const std::filesystem::path &settings,
                     const std::filesystem::path &output, const std::string &scenario, bool no_vsync,
                     const CombatAiOptions &combat_ai, bool entry_diagnostic = false, const std::string &rules_id = {},
                     bool field_exhibition = false);
void capture_diagnostic(const std::filesystem::path &assets, const std::filesystem::path &output, bool grass_blades = true,
                        const std::filesystem::path &team_chat_model = {}, bool hud_only = false, bool camera_only = false,
                        bool water_only = false, const std::string &fidelity_batch = {});
void run_match_diagnostic(const std::filesystem::path &assets, const std::filesystem::path &output);
void profile_match(const std::filesystem::path &assets, const std::filesystem::path &user,
                   const std::filesystem::path &output, double seconds, const CombatAiOptions &combat_ai,
                   const std::string &profile_camera, bool native_cpu_profile, bool cpu_terrain_rebase,
                   bool field_exhibition = false);

} // namespace curved::coppermere
