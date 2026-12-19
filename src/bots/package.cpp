#include "package.hpp"
#include <set>
#include <stdexcept>

namespace curved::bots {
namespace {
void require(bool condition, const std::string &message) {
    if (!condition) throw std::runtime_error(message);
}
std::string text(const Json &j, const char *key, std::size_t maximum = 160) {
    require(j.contains(key) && j.at(key).is_string(), std::string("Expected string: ") + key);
    auto value = j.at(key).get<std::string>();
    require(!value.empty() && value.size() <= maximum && value.find('\0') == std::string::npos,
            std::string("Invalid string: ") + key);
    return value;
}
void identity(const std::string &id) {
    require(id.size() <= 128 && id.find(':') != std::string::npos &&
        id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_:-./") == std::string::npos,
        "Invalid namespaced identity: " + id);
}
}
void fields(const Json &j, std::initializer_list<std::string_view> allowed, std::string_view context) {
    require(j.is_object(), std::string(context) + ": expected object");
    for (const auto &[key, value] : j.items()) {
        (void)value;
        require(std::find(allowed.begin(), allowed.end(), key) != allowed.end(),
                std::string(context) + ": unknown field " + key);
    }
}
Json parse_document(std::string_view bytes, std::string_view origin) {
    std::vector<std::set<std::string>> keys;
    try {
        return Json::parse(bytes, [&](int depth, Json::parse_event_t event, Json &value) {
            if (depth > 12) throw std::runtime_error("JSON nesting allowance exceeded");
            if (event == Json::parse_event_t::object_start) keys.emplace_back();
            else if (event == Json::parse_event_t::key) {
                const auto key = value.get<std::string>();
                if (!keys.back().insert(key).second) throw std::runtime_error("Duplicate JSON key: " + key);
            } else if (event == Json::parse_event_t::object_end) keys.pop_back();
            return true;
        });
    } catch (const std::exception &e) { throw std::runtime_error(std::string(origin) + ": " + e.what()); }
}
const Policy *Package::select(std::string_view unit, std::string_view faction) const {
    const std::string *selected = &default_policy;
    if (auto it = factions.find(faction); it != factions.end()) selected = &it->second;
    if (auto it = units.find(unit); it != units.end()) selected = &it->second;
    const auto found = policies.find(*selected);
    return found == policies.end() ? nullptr : &found->second;
}
std::shared_ptr<const Package> load_package(std::span<const PackSource> sources, std::string_view manifest) {
    PackInputs inputs(sources);
    return prepare_package(sources, inputs, manifest);
}
std::shared_ptr<const Package> prepare_package(std::span<const PackSource> sources, PackInputs &inputs, std::string_view manifest) {
    auto candidate = std::make_shared<Package>();
    for (const auto &source : sources) {
        const auto bytes = inputs.read_optional(source, manifest, 128 * 1024);
        if (!bytes) continue;
        const auto origin = source.id + "/" + std::string(manifest);
        const auto j = parse_document(*bytes, origin);
        fields(j, {"schema", "policies", "modules", "bindings", "learning"}, origin);
        require(j.at("schema").is_number_integer() && j.at("schema") == 1, origin + ": unsupported schema");
        std::set<std::string> local_modules, local_policies;
        if (j.contains("learning")) {
            const auto &learning = j.at("learning");
            fields(learning, {"source"}, origin);
            require(!candidate->learning_setup || source.replace, "Learning setup replacement needs replace:true");
            const auto path = text(learning, "source");
            candidate->learning_setup = prepare_lua(inputs.read_required(source, path, 64 * 1024), source.id + "/" + path);
        }
        if (j.contains("modules")) {
            require(j.at("modules").is_array(), origin + ": modules must be an array");
            for (const auto &module : j.at("modules")) {
                fields(module, {"id", "source"}, origin);
                auto id = text(module, "id"); identity(id);
                require(local_modules.insert(id).second, "Duplicate module within one manifest: " + id);
                require(!candidate->modules.contains(id) || source.replace, "Duplicate module " + id);
                const auto path = text(module, "source");
                candidate->modules[id] = prepare_lua(inputs.read_required(source, path, 64 * 1024), source.id + "/" + path);
            }
        }
        if (j.contains("policies")) {
            require(j.at("policies").is_array(), origin + ": policies must be an array");
            for (const auto &record : j.at("policies")) {
                fields(record, {"id", "label", "source", "parameters"}, origin);
                Policy policy;
                policy.id = text(record, "id"); identity(policy.id);
                require(local_policies.insert(policy.id).second, "Duplicate policy within one manifest: " + policy.id);
                policy.label = text(record, "label");
                require(!candidate->policies.contains(policy.id) || source.replace, "Duplicate policy " + policy.id);
                const auto path = text(record, "source");
                policy.entry = prepare_lua(inputs.read_required(source, path, 64 * 1024), source.id + "/" + path);
                if (record.contains("parameters")) {
                    require(record.at("parameters").is_object() && record.at("parameters").dump().size() <= 16 * 1024,
                            "Policy parameters must be an object within 16 KiB");
                    policy.parameters = record.at("parameters");
                }
                candidate->policies[policy.id] = std::move(policy);
            }
        }
        if (j.contains("bindings")) {
            const auto &b = j.at("bindings"); fields(b, {"default", "units", "factions"}, origin);
            if (b.contains("default")) {
                require(b.at("default").is_null() || b.at("default").is_string(), "Invalid default binding");
                candidate->default_policy = b.at("default").is_null() ? "" : b.at("default").get<std::string>();
            }
            const auto map = [&](const char *name, auto &destination) {
                if (!b.contains(name)) return;
                require(b.at(name).is_object() && b.at(name).size() <= 256, "Invalid binding map");
                for (const auto &[key, value] : b.at(name).items()) {
                    identity(key);
                    require(value.is_null() || value.is_string(), "Invalid policy binding " + key);
                    destination[key] = value.is_null() ? "" : value.template get<std::string>();
                }
            };
            map("units", candidate->units); map("factions", candidate->factions);
        }
        require(candidate->policies.size() <= 64 && candidate->modules.size() <= 32, "Policy/module inventory exceeded");
    }
    const auto validate = [&](const std::string &id) {
        require(id.empty() || candidate->policies.contains(id), "Missing selected policy " + id);
    };
    validate(candidate->default_policy);
    for (const auto &[id, selection] : candidate->units) { (void)id; validate(selection); }
    for (const auto &[id, selection] : candidate->factions) { (void)id; validate(selection); }
    candidate->fingerprint = inputs.fingerprint();
    return candidate;
}
} // namespace curved::bots
