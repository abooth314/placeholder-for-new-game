#pragma once
#include "content/pack_inputs.hpp"
#include "content/prepared_lua.hpp"
#include <nlohmann/json.hpp>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace curved::bots {
using Json = nlohmann::json;
struct Policy {
    std::string id, label;
    PreparedLua entry;
    Json parameters = Json::object();
};
struct Package {
    std::map<std::string, Policy, std::less<>> policies;
    std::map<std::string, PreparedLua, std::less<>> modules;
    std::map<std::string, std::string, std::less<>> units, factions;
    std::string default_policy, fingerprint;
    PreparedLua learning_setup;
    const Policy *select(std::string_view unit, std::string_view faction) const;
};
// The caller supplies every root and manifest reference. There is no compiled
// shipped directory, script filename, policy ID, class list or fallback script.
std::shared_ptr<const Package> load_package(std::span<const PackSource> sources,
                                          std::string_view manifest);
std::shared_ptr<const Package> prepare_package(std::span<const PackSource> sources, PackInputs &inputs,
                                             std::string_view manifest);
Json parse_document(std::string_view bytes, std::string_view origin);
void fields(const Json &, std::initializer_list<std::string_view> allowed, std::string_view context);
} // namespace curved::bots
