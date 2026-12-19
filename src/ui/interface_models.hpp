#pragma once
#include "app/combat_model_library.hpp"
#include <nlohmann/json.hpp>

namespace curved {
std::string interface_model_key(const CombatModelId &);
const CombatModelEntry &interface_model(const CombatModelLibrary &,std::string_view);
nlohmann::json observe_interface_models(const CombatModelLibrary &,const CombatModelId &,bool details=false);
nlohmann::json observe_interface_model_updates(const CombatModelLibrary &,const nlohmann::json &);
nlohmann::json observe_interface_model_backups(const CombatModelLibrary &,const nlohmann::json &);
std::string interface_model_checkpoint_path(const CombatModelLibrary &,const nlohmann::json &);
void apply_interface_model(const nlohmann::json &,CombatModelLibrary &,CombatModelId &);
} // namespace curved
