#pragma once
#include <filesystem>
#include <map>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

namespace curved::interface_ui {
using Json = nlohmann::json;
std::string bounded_read(const std::filesystem::path &root, std::string_view relative, std::size_t limit);
std::string escape_rml(std::string_view text);
bool identifier(std::string_view text);
void validate_json(const Json &value, std::size_t limit = 65536);
struct ReportDefinition {
    Json bindings;
    std::string document,script;
};
struct Package {
    std::filesystem::path root;
    Json manifest;
    std::string shell, style, script;
    std::map<std::string, std::string, std::less<>> documents, templates, immediate;
    std::shared_ptr<const ReportDefinition> report;
    static Package load(const std::filesystem::path &root);
    std::string expand(std::string_view name, const Json &rows) const;
    void validate_plan(const Json &plan) const;
};
} // namespace curved::interface_ui
