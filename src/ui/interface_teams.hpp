#pragma once
#include "core/spawn_roster.hpp"
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <span>
#include <string>
namespace curved {
class World;class CombatModelLibrary;struct Settings;
struct InterfaceTeamChanges {bool combat=false,spawn=false;std::optional<SpawnPauses> pauses;};
nlohmann::json observe_interface_teams(const Settings &,const World &,std::size_t count,std::span<const std::string> classes,bool can_pause);
InterfaceTeamChanges apply_interface_teams(const nlohmann::json &,Settings &,const World &,const CombatModelLibrary &,std::size_t count,std::span<const std::string> classes,bool can_pause);
}
