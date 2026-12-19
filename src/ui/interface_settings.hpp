#pragma once
#include <nlohmann/json.hpp>
namespace curved {
class AppRuntime;
class Input;
struct Settings;
nlohmann::json observe_interface_settings(const Settings &, const Input &, const AppRuntime &);
// Validate a complete patch against a copy before changing live preferences.
void apply_interface_settings(const nlohmann::json &values, Settings &, AppRuntime &);
void apply_interface_binding(const nlohmann::json &request, Input &);
} // namespace curved
