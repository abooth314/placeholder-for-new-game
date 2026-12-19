#include "content/match_sessions.hpp"
#include "content/pack_inputs.hpp"
#include "core/path.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>

namespace curved {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
bool slug(std::string_view value) {
    return !value.empty() && value.size() <= 48 &&
           value.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") == value.npos;
}
bool base_id(std::string_view value) {
    const auto colon = value.find(':');
    return colon != value.npos && slug(value.substr(0, colon)) && slug(value.substr(colon + 1));
}
void keys(const Json &object, std::initializer_list<std::string_view> allowed) {
    if (!object.is_object())
        throw std::runtime_error("Expected an object");
    for (const auto &[key, value] : object.items()) {
        (void)value;
        if (std::find(allowed.begin(), allowed.end(), key) == allowed.end())
            throw std::runtime_error("Unknown field: " + key);
    }
}
Json parse(std::string_view bytes) {
    std::vector<std::set<std::string>> names;
    return Json::parse(bytes, [&](int, Json::parse_event_t event, Json &value) {
        if (event == Json::parse_event_t::object_start)
            names.emplace_back();
        else if (event == Json::parse_event_t::object_end)
            names.pop_back();
        else if (event == Json::parse_event_t::key && !names.back().insert(value.get<std::string>()).second)
            throw std::runtime_error("Duplicate JSON key: " + value.get<std::string>());
        return true;
    });
}
} // namespace

std::vector<SessionDef> discover_pack_sessions(const fs::path &assets, const fs::path &user,
                                               std::span<const fs::path> bundled_packs) {
    std::vector<fs::path> roots{assets / "core"};
    roots.insert(roots.end(), bundled_packs.begin(), bundled_packs.end());
    if (!user.empty() && fs::exists(user / "enabled-mods.json")) {
        const auto path = user / "enabled-mods.json";
        if (fs::file_size(path) > 65536)
            throw std::runtime_error("Enabled pack list is too large");
        std::ifstream input(filesystem_io_path(path), std::ios::binary);
        const auto enabled = parse(std::string(std::istreambuf_iterator<char>(input), {}));
        keys(enabled, {"schema", "enabled"});
        if (enabled.at("schema") != 1 || !enabled.at("enabled").is_array())
            throw std::runtime_error("Unsupported enabled-mod schema");
        std::set<std::string> folders;
        for (const auto &item : enabled.at("enabled")) {
            const auto folder = item.get<std::string>();
            if (!slug(folder) || !folders.insert(folder).second)
                throw std::runtime_error("Invalid/duplicate enabled mod folder");
            roots.push_back(user / "mods" / folder);
        }
    }
    if (roots.size() > 16)
        throw std::runtime_error("Too many enabled packs");
    std::set<std::string> seen;
    std::map<std::string, fs::path> adapters;
    std::vector<SessionDef> result;
    for (const auto &root : roots) {
        try {
            PackInputs inputs;
            // Identity is validated below; containment applies even to the manifest.
            const PackSource provisional{"manifest", root, false};
            const auto document = parse(inputs.read_required(provisional, "pack.json", 2 * 1024 * 1024));
            keys(document, {"schema", "api", "id", "dependencies", "replace", "files", "sessions"});
            const auto pack = document.at("id").get<std::string>();
            if (document.at("schema") != 1 || document.at("api") != 1 || !slug(pack) || seen.contains(pack))
                throw std::runtime_error("Invalid/duplicate pack identity or schema/API");
            if (!document.at("dependencies").is_array())
                throw std::runtime_error("Invalid dependencies");
            for (const auto &dependency : document.at("dependencies"))
                if (!seen.contains(dependency.get<std::string>()))
                    throw std::runtime_error("Dependency must be loaded first: " +
                                             dependency.get<std::string>());
            seen.insert(pack);
            if (!document.contains("sessions"))
                continue;
            const auto &sessions = document.at("sessions");
            if (!sessions.is_array() || sessions.size() > 12)
                throw std::runtime_error("Invalid session collection");
            const bool bundled = std::ranges::find(bundled_packs, root) != bundled_packs.end();
            const bool replace = document.value("replace", false);
            for (const auto &row : sessions) {
                keys(row, {"id", "name", "description", "map", "scenario", "native_rules", "rules", "order"});
                SessionDef session;
                session.id = row.at("id").get<std::string>();
                session.name = row.at("name").get<std::string>();
                session.description = row.at("description").get<std::string>();
                session.map = row.value("map", "");
                session.scenario = row.value("scenario", "");
                session.native_rules = row.value("native_rules", "");
                session.rules_id = row.value("rules", "");
                const auto order = row.value("order", 100.);
                if (!std::isfinite(order) || order != std::floor(order) || order < 0 || order > 999)
                    throw std::runtime_error("Invalid session order");
                session.order = static_cast<int>(order);
                if (!base_id(session.id) || (!session.id.starts_with(pack + ':') && !replace) ||
                    session.id.size() > 32 || session.name.empty() || session.name.size() > 96 ||
                    session.description.size() > 240 || (!session.map.empty() && !base_id(session.map)) ||
                    (!session.scenario.empty() && !base_id(session.scenario)) ||
                    (!session.rules_id.empty() &&
                     (!base_id(session.rules_id) || (session.map.empty() && session.native_rules.empty()))) ||
                    (!session.native_rules.empty() &&
                     (!session.map.empty() || session.scenario.empty() ||
                      (!bundled &&
                       (!adapters.contains(session.native_rules) || session.rules_id.empty())))) ||
                    (session.native_rules.empty() && !session.scenario.empty() && session.map.empty()))
                    throw std::runtime_error("Invalid session definition: " + session.id);
                // User packs are already in the enabled ordered set. Passing a
                // user root here as another bundled source would load it twice.
                if (bundled)
                    session.bundled_pack = root;
                if (!session.native_rules.empty()) {
                    if (bundled) {
                        const auto [entry, inserted] = adapters.emplace(session.native_rules, root);
                        if (!inserted && entry->second != root)
                            throw std::runtime_error("Ambiguous physical match adapter");
                    } else
                        session.bundled_pack = adapters.at(session.native_rules);
                }
                auto prior = std::ranges::find(result, session.id, &SessionDef::id);
                if (prior != result.end()) {
                    if (!replace)
                        throw std::runtime_error("Duplicate session without replace: " + session.id);
                    *prior = std::move(session);
                } else {
                    if (result.size() >= 64)
                        throw std::runtime_error("Session budget exceeded");
                    result.push_back(std::move(session));
                }
            }
        } catch (const std::exception &error) {
            throw std::runtime_error(utf8_path(root / "pack.json") + ": " + error.what());
        }
    }
    std::stable_sort(result.begin(), result.end(),
                     [](const auto &a, const auto &b) { return a.order < b.order; });
    return result;
}
} // namespace curved
