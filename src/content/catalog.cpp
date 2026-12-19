#include "content/catalog.hpp"
#include "content/combat_content.hpp"
#include "content/bot_content.hpp"
#include "content/lua_policy.hpp"
#include "core/path.hpp"
#include "sim/class_abilities.hpp"
#include "sim/rune.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <set>
#include <sstream>
#include <stdexcept>

namespace curved {
using Json = nlohmann::json;
namespace fs = std::filesystem;
constexpr std::size_t static_visual_budget = 86, bundled_visual_budget = 256, pose_visual_budget = 16;
constexpr std::size_t sound_recipe_budget = 34, bundled_sound_budget = 18;
static void keys(const Json &j, std::initializer_list<const char *> allowed) {
    if (!j.is_object())
        throw std::runtime_error("Expected object");
    for (auto it = j.begin(); it != j.end(); ++it) {
        bool found = false;
        for (auto key : allowed)
            if (it.key() == key)
                found = true;
        if (!found)
            throw std::runtime_error("Unknown field: " + it.key());
    }
}
static Json parse_json(std::string_view bytes) {
    std::vector<std::set<std::string>> stack;
    return Json::parse(bytes, [&](int, Json::parse_event_t event, Json &parsed) {
        if (event == Json::parse_event_t::object_start)
            stack.emplace_back();
        if (event == Json::parse_event_t::key && !stack.back().insert(parsed.get<std::string>()).second)
            throw std::runtime_error("Duplicate JSON key: " + parsed.get<std::string>());
        if (event == Json::parse_event_t::object_end)
            stack.pop_back();
        return true;
    });
}
static Json read_json(const fs::path &path) {
    PackInputs inputs;
    const PackSource source{"@manifest", fs::absolute(path).parent_path(), false};
    return parse_json(inputs.read_required(source, utf8_path(path.filename()), 2 * 1024 * 1024));
}
static std::string id(const Json &j) {
    const auto s = j.at("id").get<std::string>();
    const auto p = s.find(':');
    if (p == std::string::npos || p == 0 || p + 1 == s.size() || s.size() > 96 ||
        s.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789:_-") != std::string::npos)
        throw std::runtime_error("Invalid namespaced BaseId: " + s);
    return s;
}
static double number(const Json &j, const char *key, double low, double high, double fallback) {
    const double n = j.value(key, fallback);
    if (!std::isfinite(n) || n < low || n > high)
        throw std::runtime_error(std::string("Out-of-range ") + key);
    return n;
}
static ActorValueSetup unit_value_setup(const Json &j, const UnitDef &unit) {
    ActorValueSetup setup;
    constexpr std::array names{"rage", "focus", "energy"};
    for (unsigned i = 0; i < names.size(); ++i) {
        auto &resource = setup.class_resources[i];
        resource.capacity = number(j, names[i], 0, 10000, 0);
        const std::string rate_name = std::string(names[i]) + "_regen";
        resource.regen = number(j, rate_name.c_str(), -100, 100, 0);
        if ((resource.capacity == 0 && resource.regen != 0) ||
            (resource.capacity > 0 && resource.capacity < 1))
            throw std::runtime_error(std::string(names[i]) + " requires a capacity of at least 1");
    }
    setup.rage_per_melee_hit = number(j, "rage_per_melee_hit", 0, 10000, 0);
    if (setup.rage_per_melee_hit > 0 && setup.class_resources[0].capacity == 0)
        throw std::runtime_error("rage_per_melee_hit requires a Rage pool");
    if (const auto initial = j.find("initial_values"); initial != j.end()) {
        if (!initial->is_object())
            throw std::runtime_error("Expected an object for initial_values");
        std::array<double, pool_values.size()> capacities{unit.health, unit.mana, unit.stamina};
        for (unsigned i = 0; i < class_resource_pools.size(); ++i)
            capacities[static_cast<unsigned>(class_resource_pools[i])] = setup.class_resources[i].capacity;
        for (const auto &entry : initial->items()) {
            const auto value = ActorValues::resolve(entry.key());
            if (value == Value::Morale) {
                setup.initial_morale = number(*initial, entry.key().c_str(), 0, 10, 1);
            } else if (const auto pool = value ? ActorValues::current_pool(*value) : std::nullopt) {
                const auto index = static_cast<unsigned>(*pool);
                setup.initial_pools[index] =
                    number(*initial, entry.key().c_str(), *pool == Pool::Health ? 1 : 0, capacities[index], 0);
            } else {
                throw std::runtime_error("Unknown initial actor value: " + entry.key());
            }
        }
    }
    return setup;
}
static std::array<float, 3> triple(const Json &j, const char *key, float low, float high) {
    const auto a = j.at(key).get<std::vector<float>>();
    if (a.size() != 3)
        throw std::runtime_error(std::string(key) + " needs 3 entries");
    for (float n : a)
        if (!std::isfinite(n) || n < low || n > high)
            throw std::runtime_error(std::string("Invalid ") + key);
    return {a[0], a[1], a[2]};
}
template <std::size_t N>
static std::array<double, N> coordinates(const Json &row, const char *key, double limit) {
    const auto &values = row.at(key);
    if (!values.is_array() || values.size() != N)
        throw std::runtime_error(std::string("Invalid coordinate count for ") + key);
    const auto result = values.get<std::array<double, N>>();
    for (const double value : result)
        if (!std::isfinite(value) || std::abs(value) > limit)
            throw std::runtime_error(std::string("Invalid coordinate in ") + key);
    return result;
}
static ExcavationRecipe excavation(const Json &row) {
    keys(row, {"bounds", "opening", "bottom"});
    const ExcavationRecipe recipe{coordinates<4>(row, "bounds", 27), coordinates<4>(row, "opening", 27),
                                 number(row, "bottom", -12, -.5, 0)};
    if (!recipe.valid())
        throw std::runtime_error("Invalid building excavation bounds or opening");
    return recipe;
}
unsigned capability_from_name(const std::string &n) {
    static const std::map<std::string, Capability> caps = {
        {"move", Capability::Move}, {"melee", Capability::Melee}, {"projectile", Capability::Projectile},
        {"heal", Capability::Heal}, {"siege", Capability::Siege}, {"guard", Capability::Guard},
        {"jump", Capability::Jump}, {"shield", Capability::Shield}, {"rune", Capability::Rune},
        {"aegis", Capability::Aegis}, {"sneak", Capability::Sneak}, {"judgment", Capability::Judgment}};
    auto it = caps.find(n);
    if (it == caps.end())
        throw std::runtime_error("Unknown capability: " + n);
    return static_cast<unsigned>(it->second);
}
template <class T>
static void insert(std::map<std::string, T> &map, T def, bool replace, std::size_t budget = 64) {
    const auto key = def.id;
    if (map.contains(key) && !replace)
        throw std::runtime_error("Duplicate definition without replace permission: " + key);
    if (!map.contains(key) && map.size() >= budget)
        throw std::runtime_error("Definition budget exceeded: " + key);
    map.insert_or_assign(key, std::move(def));
}
static DiplomacyMatrix relations(const Json &j) {
    if (!j.is_array() || j.empty() || j.size() > max_factions)
        throw std::runtime_error("Diplomacy matrix must have one row per scenario faction");
    DiplomacyMatrix result;
    for (const auto &row : j) {
        if (!row.is_array() || row.size() != j.size())
            throw std::runtime_error("Diplomacy matrix must have one column per scenario faction");
        for (const auto &attitude : row)
            if (!attitude.is_number_integer() || (attitude != -1 && attitude != 0 && attitude != 1))
                throw std::runtime_error("Directional diplomacy attitudes must be -1, 0 or 1");
        auto values = row.get<std::vector<int>>();
        if (values[result.size()] != 1)
            throw std::runtime_error("A faction must be allied with itself");
        result.push_back(std::move(values));
    }
    return result;
}

static std::vector<std::string> roster(const Json &row) {
    if (!row.contains("factions"))
        return {};
    auto factions = row.at("factions").get<std::vector<std::string>>();
    if (factions.empty() || factions.size() > max_factions ||
        std::set<std::string>(factions.begin(), factions.end()).size() != factions.size())
        throw std::runtime_error("Scenario faction roster is empty, oversized or duplicated");
    return factions;
}

static ScenarioDef scenario_definition(const Json &row) {
    keys(row, {"id", "starting_per_faction", "reinforce_seconds", "relations", "factions", "deployment_script"});
    return {static_cast<int>(number(row, "starting_per_faction", 0, 48, 16)),
            number(row, "reinforce_seconds", .5, 30, 2.5), relations(row.at("relations")), roster(row), {}};
}

template <class T>
static void insert_records(std::vector<T> &records, T record, bool replace, std::size_t budget) {
    auto found =
        std::find_if(records.begin(), records.end(), [&](const T &old) { return old.id == record.id; });
    if (found != records.end()) {
        if (!replace)
            throw std::runtime_error("Duplicate definition without replace permission: " + record.id);
        *found = std::move(record);
    } else {
        if (records.size() >= budget)
            throw std::runtime_error("Definition budget exceeded: " + record.id);
        records.push_back(std::move(record));
    }
}
static std::vector<fs::path> enabled_packs(const fs::path &user) {
    std::vector<fs::path> dirs;
    if (!user.empty()) {
        const auto file = user / "enabled-mods.json";
        if (!fs::exists(file))
            return dirs;
        const auto enabled = read_json(file);
        keys(enabled, {"schema", "enabled"});
        if (enabled.at("schema") != 1)
            throw std::runtime_error("Unsupported enabled-mod schema");
        if (!enabled.at("enabled").is_array() || enabled.at("enabled").size() > 15)
            throw std::runtime_error("Invalid/oversized enabled mod collection");
        std::set<std::string> enabled_names;
        for (auto &item : enabled.at("enabled")) {
            auto name = item.get<std::string>();
            if (name.empty() ||
                name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") != std::string::npos ||
                !enabled_names.insert(name).second)
                throw std::runtime_error("Invalid/duplicate enabled mod folder");
            dirs.push_back(user / "mods" / name);
        }
    }
    return dirs;
}

static Json pack_manifest(const fs::path &dir) {
    const auto manifest = read_json(dir / "pack.json");
    keys(manifest, {"schema", "api", "id", "dependencies", "replace", "files", "sessions"});
    if (manifest.at("schema") != 1 || manifest.at("api") != 1)
        throw std::runtime_error("Unsupported pack schema/API");
    const auto pack = manifest.at("id").get<std::string>();
    if (pack.empty() || pack.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") != std::string::npos)
        throw std::runtime_error("Invalid pack identity");
    if (pack.size() > 96 || !manifest.at("dependencies").is_array() || manifest.at("dependencies").size() > 16 ||
        !manifest.at("files").is_array() || manifest.at("files").size() > 16 ||
        (manifest.contains("replace") && !manifest.at("replace").is_boolean()))
        throw std::runtime_error("Invalid/oversized pack collections or replace permission");
    std::set<std::string> dependencies, files;
    for (const auto &dependency : manifest.at("dependencies")) {
        const auto name = dependency.get<std::string>();
        if (name.empty() || name == pack || !dependencies.insert(name).second ||
            name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") != std::string::npos)
            throw std::runtime_error("Invalid/duplicate pack dependency");
    }
    for (const auto &file : manifest.at("files"))
        if (!files.insert(file.get<std::string>()).second)
            throw std::runtime_error("Duplicate pack definition file");
    return manifest;
}

// Session parsing/discovery belongs to the matches content owner. Preserve the
// original public catalog entry for current callers and schema-v1 packs.
std::vector<SessionDef> discover_pack_sessions(const fs::path &assets, const fs::path &user,
                                             std::span<const fs::path> bundled_packs);
std::vector<SessionDef> discover_sessions(const fs::path &assets, const fs::path &user,
                                          std::span<const fs::path> bundled_packs) {
    return discover_pack_sessions(assets, user, bundled_packs);
}

static bool mount_slug(std::string_view id) {
    return !id.empty() && id.size() <= 48 && id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") ==
           std::string_view::npos;
}

static void read_mount_atelier(Catalog &catalog, const fs::path &root, PackInputs &inputs) {
    const PackSource source{"@mounts", root, false};
    const auto read = [&](const char *name, auto load) {
        const auto path = root / name;
        try {
            const auto document = parse_json(inputs.read_required(source, name, 2 * 1024 * 1024));
            if (document.at("schema") != 1)
                throw std::runtime_error("Unsupported mount recipe schema");
            load(document);
        } catch (const std::exception &error) {
            throw std::runtime_error(utf8_path(path) + ": " + error.what());
        }
    };
    std::set<std::string> cues;
    read("sounds.json", [&](const Json &doc) {
        keys(doc, {"schema", "description", "patches", "cues"});
        const auto &rows = doc.at("cues");
        if (!rows.is_array() || rows.empty() || rows.size() > 32)
            throw std::runtime_error("Invalid mount cue count");
        for (auto &row : rows) {
            const auto id = row.at("id").get<std::string>();
            if (!mount_slug(id) || !cues.insert(id).second)
                throw std::runtime_error("Invalid or duplicate mount sound: " + id);
        }
    });
    read("designs.json", [&](const Json &doc) {
        keys(doc, {"schema", "units", "axis", "mounts"});
        constexpr std::array families{"horse", "stag", "ram", "lynx", "panther", "boar", "drake"};
        constexpr std::array colors{"coat", "light", "dark", "mane", "cloth", "metal", "trim", "leather", "eye"};
        const auto &rows = doc.at("mounts");
        if (!rows.is_array() || rows.empty() || rows.size() > 16 || doc.at("units") != "metres")
            throw std::runtime_error("Invalid mount design count or units");
        const auto &axis = doc.at("axis");
        keys(axis, {"up", "forward", "mount_side"});
        if (axis.at("up") != "+y" || axis.at("forward") != "+z" || axis.at("mount_side") != "-x")
            throw std::runtime_error("Invalid mount design frame");
        for (const auto &row : rows) {
            keys(row, {"id", "name", "family", "affinity", "description", "body", "body_y", "leg_width",
                       "head", "seat_y", "colors", "details", "gait", "sounds"});
            const auto id = row.at("id").get<std::string>();
            const auto name = row.at("name").get<std::string>();
            const auto family = std::ranges::find(families, row.at("family").get<std::string>());
            if (!mount_slug(id) || name.empty() || name.size() > 64 || family == families.end())
                throw std::runtime_error("Invalid mount design: " + id);
            const auto body = coordinates<3>(row, "body", 2);
            const auto head = coordinates<2>(row, "head", 3.5);
            const auto &gait = row.at("gait");
            const auto &sounds = row.at("sounds");
            keys(gait, {"stride", "lift", "cycle", "weight"});
            keys(sounds, {"step", "voice", "tack"});
            keys(row.at("colors"), {"coat", "light", "dark", "mane", "cloth", "metal", "trim", "leather", "eye"});
            MountDef mount{id, name, static_cast<MountFamily>(family - families.begin()), body,
                           number(row, "body_y", .6, 2.5, 0), number(row, "leg_width", .1, .8, 0),
                           head, number(row, "seat_y", 1.25, 3, 0), {}, row.at("details"),
                           number(gait, "stride", .1, 1.5, 0), number(gait, "lift", .02, .8, 0),
                           number(gait, "cycle", .35, 3, 0), number(gait, "weight", .2, 2, 0),
                           sounds.at("step"), sounds.at("voice"), sounds.at("tack")};
            if (std::ranges::any_of(body, [](double size) { return size < .15; }) || head[0] < .2 || head[1] < .5 ||
                mount.details.size() > 16 || std::ranges::any_of(mount.details, [](const auto &label) {
                    return !mount_slug(label);
                }) || !cues.contains(mount.step_sound) || !cues.contains(mount.voice_sound) ||
                !cues.contains(mount.tack_sound))
                throw std::runtime_error("Invalid dimensions, details or sounds for " + id);
            for (std::size_t i = 0; i < colors.size(); ++i) {
                const auto hex = row.at("colors").at(colors[i]).get<std::string>();
                if (hex.size() != 7 || hex[0] != '#' || hex.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos)
                    throw std::runtime_error("Invalid mount color for " + id);
                for (std::size_t channel = 0; channel < 3; ++channel)
                    mount.palette[i][channel] = std::stoi(hex.substr(1 + 2 * channel, 2), nullptr, 16) / 255.f;
            }
            insert(catalog.mounts, std::move(mount), false, 16);
        }
    });
    read("motion.json", [&](const Json &doc) {
        keys(doc, {"schema", "description", "mount", "dismount", "stationary_special", "locomotion"});
        auto &motion = catalog.riding_motion;
        const auto clip = [&](const char *id, std::vector<RiderKey> &target, double &seconds) {
            const auto &row = doc.at(id);
            keys(row, {"seconds", "keys"});
            seconds = number(row, "seconds", .2, 6, 0);
            const auto &frames = row.at("keys");
            if (!frames.is_array() || frames.size() < 2 || frames.size() > 24)
                throw std::runtime_error("Invalid mount clip key count");
            for (const auto &key : frames) {
                keys(key, {"t", "hip", "left", "right", "reach", "lean"});
                const double time = number(key, "t", 0, 1, -1);
                if (time < 0 || (!target.empty() && time <= target.back().time))
                    throw std::runtime_error("Mount clip keys must be in time order");
                target.push_back({time, coordinates<3>(key, "hip", 2.5), coordinates<3>(key, "left", 2.5),
                                  coordinates<3>(key, "right", 2.5), number(key, "reach", 0, 1, 0),
                                  number(key, "lean", -.6, .6, 0)});
            }
            if (target.front().time != 0 || target.back().time != 1)
                throw std::runtime_error("Mount clip must cover time 0 through 1");
        };
        clip("mount", motion.mount, motion.mount_seconds);
        clip("dismount", motion.dismount, motion.dismount_seconds);
        const auto &gait = doc.at("locomotion");
        keys(gait, {"stance_fraction", "leg_phase", "turn_crossing", "body_bob", "body_roll", "idle_breath",
                    "idle_head", "tail_sway"});
        motion.stance = number(gait, "stance_fraction", .2, .8, .62);
        const auto &phase = gait.at("leg_phase");
        keys(phase, {"front_left", "front_right", "rear_left", "rear_right"});
        constexpr std::array labels{"front_left", "front_right", "rear_left", "rear_right"};
        for (std::size_t i = 0; i < labels.size(); ++i)
            motion.phase[i] = number(phase, labels[i], 0, 1, -1);
        motion.body_bob = number(gait, "body_bob", 0, .3, .035);
        motion.body_roll = number(gait, "body_roll", 0, .3, .035);
        motion.idle_breath = number(gait, "idle_breath", 0, .3, .018);
        motion.idle_head = number(gait, "idle_head", 0, .3, .035);
        motion.tail_sway = number(gait, "tail_sway", 0, .9, .16);
        const auto &special = doc.at("stationary_special");
        keys(special, {"seconds", "rise_until", "hold_until", "rear_angle", "front_lift", "head_toss"});
        motion.special_seconds = number(special, "seconds", .25, 4, 1.75);
        motion.rise_until = number(special, "rise_until", .05, .7, .34);
        motion.hold_until = number(special, "hold_until", motion.rise_until, .9, .52);
        motion.rear_angle = number(special, "rear_angle", 0, .6, .24);
        motion.front_lift = number(special, "front_lift", 0, .8, .46);
        motion.head_toss = number(special, "head_toss", 0, .6, .16);
    });
}

Catalog load_catalog(const fs::path &assets, const fs::path &user, const fs::path &bundled_pack,
                     const std::string &scenario, const std::string &map) {
    Catalog c;
    const std::size_t visual_budget = static_visual_budget + (bundled_pack.empty() ? 0 : bundled_visual_budget);
    const std::size_t sound_budget = sound_recipe_budget + (bundled_pack.empty() ? 0 : bundled_sound_budget);
    bool have_scenario = false;
    std::map<std::string, std::string> origins;
    std::map<std::string, ScenarioDef> scenarios;
    std::map<std::string, ScriptSource> deployment_scripts;
    std::vector<fs::path> dirs = {assets / "core"};
    if (!bundled_pack.empty())
        dirs.push_back(bundled_pack);
    const auto mods = enabled_packs(user);
    dirs.insert(dirs.end(), mods.begin(), mods.end());
    if (dirs.size() > 16)
        throw std::runtime_error("Too many enabled packs");
    PackInputs inputs;
    for (const auto &dir : dirs) {
        std::string context = utf8_path(dir / "pack.json");
        try {
            const auto manifest = pack_manifest(dir);
            const auto pack = manifest.at("id").get<std::string>();
            if (std::find(c.packs.begin(), c.packs.end(), pack) != c.packs.end())
                throw std::runtime_error("Duplicate pack identity");
            for (const auto &dep : manifest.at("dependencies"))
                if (std::find(c.packs.begin(), c.packs.end(), dep.get<std::string>()) == c.packs.end())
                    throw std::runtime_error("Dependency must be loaded first: " + dep.get<std::string>());
            const bool replace = manifest.value("replace", false);
            const PackSource source{pack, fs::weakly_canonical(fs::absolute(dir)), replace};
            inputs.add_source(source);
            if (parse_json(inputs.read_required(source, "pack.json", 2 * 1024 * 1024)) != manifest)
                throw std::runtime_error("Pack manifest changed during preparation");
            c.pack_sources.push_back(source);
            const auto origin = [&](const std::string &relative) {
                return utf8_path(source.root / fs::path(std::u8string(relative.begin(), relative.end())));
            };
            const auto read_scenario = [&](const Json &row, const std::string &key) {
                auto definition = scenario_definition(row);
                if (row.contains("deployment_script")) {
                    const auto relative = row.at("deployment_script").get<std::string>();
                    auto text = inputs.read_required(source, relative, 65536);
                    auto prepared = prepare_lua(text, origin(relative));
                    deployment_scripts.insert_or_assign(key, ScriptSource{key, std::move(text), origin(relative),
                                                                          std::move(prepared)});
                } else
                    deployment_scripts.erase(key);
                return definition;
            };
            auto definition_files = manifest.at("files");
            for (const auto &relative : landscape_definition_files(source, inputs)) definition_files.push_back(relative);
            for (auto &name : definition_files) {
                const auto relative = name.get<std::string>();
                const fs::path file = source.root / fs::path(std::u8string(relative.begin(), relative.end()));
                context = utf8_path(file);
                const auto data = parse_json(inputs.read_required(source, relative, 2 * 1024 * 1024));
                keys(data, {"schema", "factions", "attacks", "units", "visuals", "sounds", "behaviors",
                            "equipment", "maps", "scenario", "scenarios", "presets", "abilities"});
                if (data.at("schema") != 1)
                    throw std::runtime_error("Unsupported definition schema");
                auto rows = [&](const char *key) -> Json {
                    auto records = data.contains(key) ? data.at(key) : Json::array();
                    if (!records.is_array() || records.size() > 64)
                        throw std::runtime_error(std::string("Invalid/oversized record collection: ") + key);
                    return records;
                };
                for (const char *category : {"factions", "attacks", "units", "visuals", "sounds", "behaviors",
                                             "equipment", "maps", "presets", "abilities"})
                    for (const auto &record : rows(category))
                        origins[std::string(category) + "/" + id(record)] =
                            utf8_path(file) + " [" + id(record) + "]";
                for (auto &d : rows("factions")) {
                    context = utf8_path(file) + " [" + id(d) + "]";
                    keys(d, {"id", "name", "short", "color"});
                    context = utf8_path(file) + " [" + id(d) + "]";
                    insert_records(c.factions,
                                   FactionDef{id(d), d.at("name"), d.at("short"), triple(d, "color", 0, 1)},
                                   replace, 64);
                }
                for (auto &d : rows("attacks")) {
                    context = utf8_path(file) + " [" + id(d) + "]";
                    keys(d, {"id", "mode", "damage", "range", "cooldown", "flight_speed", "arc", "splash",
                             "building_multiplier", "sound", "mana_cost", "projectile_visual",
                             "projectile_radius", "magical", "damage_type", "trajectory", "impact_sound",
                             "minimum_range", "melee_action", "melee_visual", "hostile_damage", "minimum_charge"});
                    context = utf8_path(file) + " [" + id(d) + "]";
                    const std::string mode = d.at("mode");
                    if (mode != "melee" && mode != "projectile" && mode != "heal" && mode != "none")
                        throw std::runtime_error("Unknown attack primitive");
                    const bool magical = d.value("magical", false);
                    const double hostile_damage = number(d, "hostile_damage", 0, 500, 0);
                    const double minimum_charge = number(d, "minimum_charge", 0, .8, 0);
                    if (minimum_charge > 0 && (mode != "projectile" || !magical))
                        throw std::runtime_error("Minimum charge requires a magical projectile attack");
                    if (hostile_damage > 0 && (mode != "heal" || !magical))
                        throw std::runtime_error("Hostile damage requires a magical heal attack");
                    const auto damage = combat_type<DamageType>(d.value("damage_type", "normal"), damage_types);
                    const std::string trajectory = d.value("trajectory", magical ? "geodesic" : "arc");
                    if (!damage || (trajectory != "arc" && trajectory != "geodesic") ||
                        (mode != "projectile" && hostile_damage == 0 && d.contains("trajectory")) ||
                        (hostile_damage > 0 && trajectory != "geodesic"))
                        throw std::runtime_error("Invalid damage type or projectile trajectory");
                    const double range = number(d, "range", .5, 80, 2);
                    const double minimum_range = number(d, "minimum_range", 0, range, 0);
                    if (minimum_range >= range || (minimum_range > 0 && mode != "projectile"))
                        throw std::runtime_error("Minimum range must be below the projectile's maximum range");
                    const auto melee = d.value("melee_action", std::string("slash"));
                    if ((melee != "slash" && melee != "thrust" && melee != "overhead") ||
                        (mode != "melee" && (d.contains("melee_action") || d.contains("melee_visual"))))
                        throw std::runtime_error("Invalid melee action or weapon visual");
                    insert(c.attacks,
                           AttackDef{id(d), mode == "none" ? std::string{} : d.at("sound").get<std::string>(),
                                     mode == "melee"  ? AttackMode::Melee
                                     : mode == "heal" ? AttackMode::Heal
                                     : mode == "none" ? AttackMode::None
                                                      : AttackMode::Projectile,
                                     number(d, "damage", 0, 500, mode == "none" ? 0. : 10.), range,
                                     number(d, "cooldown", .1, 30, 1), number(d, "flight_speed", 5, 80, 26),
                                     number(d, "arc", 0, .5, .1), number(d, "splash", 0, 10, 0),
                                     number(d, "building_multiplier", 0, 10, 1),
                                     number(d, "mana_cost", 0, 1000, 0),
                                     d.value("projectile_visual", std::string("core:projectile")),
                                     number(d, "projectile_radius", .02, 1, .045), magical, *damage,
                                     trajectory == "geodesic" ? Trajectory::Geodesic : Trajectory::Arc,
                                     d.value("impact_sound", std::string("core:impact")), minimum_range,
                                     melee == "thrust" ? MeleeAction::Thrust
                                         : melee == "overhead" ? MeleeAction::Overhead : MeleeAction::Slash,
                                     d.value("melee_visual", std::string{}), hostile_damage, minimum_charge},
                           replace);
                }
                for (const auto &d : rows("abilities")) {
                    context = utf8_path(file) + " [" + id(d) + "]";
                    keys(d, {"id", "name", "kind", "cost", "cooldown", "range", "duration", "amount", "radius", "factor", "charges", "description"});
                    const auto kind = std::ranges::find(ability_kind_names, d.at("kind").get<std::string>());
                    if (kind == ability_kind_names.end() || kind == ability_kind_names.begin())
                        throw std::runtime_error("Unknown native ability kind");
                    const unsigned charges = d.value("charges", 1U);
                    if (charges < 1 || charges > 8)
                        throw std::runtime_error("Ability charges must be 1 through 8");
                    const auto description = d.value("description", std::string{});
                    if (description.size() > 320)
                        throw std::runtime_error("Ability description exceeds 320 bytes");
                    insert(c.abilities, AbilityDef{id(d), d.at("name"),
                        static_cast<AbilityKind>(kind - ability_kind_names.begin()),
                        number(d, "cost", 0, 10000, 0), number(d, "cooldown", .1, 120, 8),
                        number(d, "range", 0, 60, 0), number(d, "duration", 0, 120, 0),
                        number(d, "amount", 0, 500, 0), number(d, "radius", 0, 20, 0),
                        number(d, "factor", 0, 1, 1), charges, description}, replace);
                }
                for (auto &d : rows("units")) {
                    context = utf8_path(file) + " [" + id(d) + "]";
                    keys(d, {"id",        "name",           "attack",   "appearance", "behavior",
                             "equipment", "capabilities",   "health",   "speed",      "formation_depth", "footstep_sound",
                             "radius",    "weight",         "discover", "menu",       "spawn",
                             "reinforce", "ignore_injured", "mana",     "mana_regen", "jump_speed",
                             "stamina", "stamina_regen", "armor", "rigged", "pose_art", "shield_visual", "offhand_visual",
                             "staff_cast", "health_regen", "mechanical", "extra_abilities", "animal", "initial_values",
                             "rage", "rage_regen", "rage_per_melee_hit", "focus", "focus_regen", "energy", "energy_regen",
                             "mount"});
                    context = utf8_path(file) + " [" + id(d) + "]";
                    UnitDef u;
                    u.id = id(d);
                    u.name = d.at("name");
                    if (u.name.empty() || u.name.size() > 64)
                        throw std::runtime_error("Invalid display name");
                    u.attack = d.at("attack");
                    u.appearance = d.at("appearance");
                    u.behavior = d.value("behavior", "");
                    u.equipment = d.value("equipment", "");
                    u.footstep_sound = d.value("footstep_sound", "");
                    u.mount = d.value("mount", "");
                    if (const auto animal = d.find("animal"); animal != d.end()) {
                        keys(*animal, {"motion", "body_center", "body_radii", "respawn_seconds", "death_sound"});
                        const auto motion = animal->at("motion").get<std::string>();
                        if (motion != "graze" && motion != "crawl" && motion != "fly")
                            throw std::runtime_error("Unknown animal motion");
                        u.animal = AnimalDef{motion == "fly" ? AnimalMotion::Fly :
                                             motion == "crawl" ? AnimalMotion::Crawl : AnimalMotion::Graze,
                                             triple(*animal, "body_center", -3, 3),
                                             triple(*animal, "body_radii", .05f, 3),
                                             number(*animal, "respawn_seconds", 5, 600, 60),
                                             animal->at("death_sound")};
                    }
                    if (const auto slots = d.find("extra_abilities"); slots != d.end()) {
                        if (!slots->is_object())
                            throw std::runtime_error("Expected an object for extra_abilities");
                        for (auto slot = slots->begin(); slot != slots->end(); ++slot) {
                            const auto name = std::find(ability_slot_names.begin(), ability_slot_names.end(), slot.key());
                            if (name == ability_slot_names.end())
                                throw std::runtime_error("Unknown extra ability slot: " + slot.key());
                            auto attack = slot->get<std::string>();
                            if (attack.empty())
                                throw std::runtime_error("An extra ability must reference an attack");
                            u.extra_abilities[static_cast<unsigned>(name - ability_slot_names.begin())] = std::move(attack);
                        }
                    }
                    for (auto &cap : d.at("capabilities"))
                        u.capabilities |= capability_from_name(cap.get<std::string>());
                    u.health = number(d, "health", 1, 10000, 100);
                    u.health_regen = number(d, "health_regen", -1, 1, u.health_regen);
                    u.mechanical = d.value("mechanical", false);
                    u.speed = number(d, "speed", 0, 20, 3);
                    u.formation_depth = number(d, "formation_depth", -20, 5, 0);
                    u.radius = number(d, "radius", .2, u.mechanical ? 6 : 3, .6);
                    u.weight = number(d, "weight", 0, 20, 1);
                    u.mana = number(d, "mana", 0, 10000, u.has(Capability::Aegis) ? 72 : 0);
                    u.mana_regen = number(d, "mana_regen", 0, 100, u.has(Capability::Aegis) && u.mana > 0 ? 5 : 0);
                    u.jump_speed = number(d, "jump_speed", 0, 9, 6.3);
                    const auto armor = combat_type<ArmorType>(d.value("armor", "unarmored"), armor_types);
                    if (!armor)
                        throw std::runtime_error("Unknown armor type");
                    u.armor = *armor;
                    u.rigged = d.value("rigged", false);
                    u.staff_cast = d.value("staff_cast", false);
                    u.pose_art = d.value("pose_art", std::string{});
                    u.shield_visual = d.value("shield_visual", std::string{});
                    u.offhand_visual = d.value("offhand_visual", std::string{});
                    u.stamina = number(d, "stamina", 0, 10000, u.has(Capability::Move) ? 100 : 0);
                    u.stamina_regen = number(d, "stamina_regen", 0, 100, u.stamina > 0 ? 19 : 0);
                    u.value_setup = unit_value_setup(d, u);
                    u.discover = d.value("discover", true);
                    u.menu = d.value("menu", true);
                    u.spawn = d.value("spawn", true);
                    u.reinforce = d.value("reinforce", true);
                    u.ignore_injured = d.value("ignore_injured", false);
                    insert(c.units, std::move(u), replace);
                }
                for (auto &d : rows("visuals")) {
                    context = utf8_path(file) + " [" + id(d) + "]";
                    keys(d, {"id", "parts", "surfaces", "lights", "material", "finish", "outpost", "route_points",
                             "amenities", "interiors"});
                    context = utf8_path(file) + " [" + id(d) + "]";
                    VisualRecipe recipe{id(d), {}, {}};
                    if (const auto inside = d.find("interiors"); inside != d.end()) {
                        if (!inside->is_array() || inside->size() > 16)
                            throw std::runtime_error("Interior volume budget exceeded");
                        for (const auto &volume : *inside) {
                            keys(volume, {"center", "size"});
                            recipe.interiors.push_back({triple(volume, "center", -32, 32), triple(volume, "size", .1f, 64)});
                        }
                    }
                    const auto material = [&](const Json &row) {
                        const auto name = row.value("material", d.value("material", std::string("stone")));
                        using M = AcousticMaterial;
                        constexpr std::array choices{
                            std::pair{"stone", M::Stone}, std::pair{"paving", M::Paving}, std::pair{"stairs", M::Stairs},
                            std::pair{"wood", M::Wood}, std::pair{"bridge", M::Bridge}, std::pair{"rubble", M::Rubble},
                            std::pair{"furniture", M::Furniture}, std::pair{"barrel", M::Barrel},
                            std::pair{"rail", M::Rail}, std::pair{"grave", M::Grave}, std::pair{"crypt", M::Crypt}};
                        for (const auto &[label, value] : choices)
                            if (name == label)
                                return value;
                        throw std::runtime_error("Unknown acoustic material " + name);
                    };
                    material(d);
                    const auto finish = [](const std::string &name) {
                        using F = Finish;
                        constexpr std::array choices{
                            std::pair{"plain", F::Plain}, std::pair{"masonry", F::Masonry}, std::pair{"boards", F::Boards},
                            std::pair{"shingles", F::Shingles}, std::pair{"weave", F::Weave}, std::pair{"mineral", F::Mineral},
                            std::pair{"bark", F::Bark}, std::pair{"birch", F::Birch}, std::pair{"foliage", F::Foliage},
                            std::pair{"filaments", F::Filaments},
                            std::pair{"slate", F::Slate}, std::pair{"setts", F::Setts},
                            std::pair{"waterfall", F::Waterfall}, std::pair{"candle", F::Candle}};
                        for (const auto &[label, value] : choices)
                            if (name == label)
                                return value;
                        throw std::runtime_error("Unknown surface finish " + name);
                    };
                    const auto default_finish = d.value("finish", std::string("plain"));
                    finish(default_finish);
                    if (!d.at("parts").is_array() || d.at("parts").empty() || d.at("parts").size() > 640)
                        throw std::runtime_error("Mesh part budget exceeded");
                    for (auto &p : d.at("parts")) {
                        keys(p, {"primitive", "center", "size", "color", "tint", "motion", "sides", "end",
                                 "solid", "walkable", "material", "finish", "opacity", "joint",
                                 "gable_color", "gable_finish", "lining_color", "latitude_bands", "square_profile",
                                 "rise_x", "rise_z", "tip", "carvings", "collision_only"});
                        const std::string primitive = p.at("primitive");
                        Primitive k;
                        if (primitive == "box")
                            k = Primitive::Box;
                        else if (primitive == "cone")
                            k = Primitive::Cone;
                        else if (primitive == "roof")
                            k = Primitive::Roof;
                        else if (primitive == "beam")
                            k = Primitive::Beam;
                        else if (primitive == "ellipsoid")
                            k = Primitive::Ellipsoid;
                        else if (primitive == "canopy")
                            k = Primitive::Canopy;
                        else if (primitive == "leaf")
                            k = Primitive::Leaf;
                        else if (primitive == "flame")
                            k = Primitive::Flame;
                        else if (primitive == "beacon")
                            k = Primitive::Beacon;
                        else if (primitive == "triangle")
                            k = Primitive::Triangle;
                        else if (primitive == "gourd")
                            k = Primitive::Gourd;
                        else
                            throw std::runtime_error("Unknown geometry evaluator");
                        PartRecipe part{k,
                                        triple(p, "center", -48, 48),
                                        k == Primitive::Triangle ? std::array{.01f, .01f, .01f} :
                                                                   triple(p, "size", .001f, 48),
                                        triple(p, "color", 0, 1),
                                        {},
                                        static_cast<float>(number(p, "tint", 0, 1, 0)),
                                        static_cast<float>(number(p, "motion", 0, 9, 0)),
                                        static_cast<int>(number(p, "sides", 3, 16, 7))};
                        if (p.contains("latitude_bands")) {
                            if (k != Primitive::Ellipsoid || !p.at("latitude_bands").is_number_integer())
                                throw std::runtime_error("latitude_bands requires an ellipsoid and an integer");
                            part.latitude_bands = static_cast<int>(number(p, "latitude_bands", 4, 16, 4));
                        }
                        if (k == Primitive::Beam || k == Primitive::Leaf || k == Primitive::Triangle)
                            part.end = triple(p, "end", -48, 48);
                        if (k == Primitive::Leaf && part.center == part.end)
                            throw std::runtime_error("Leaf must have distinct root and tip");
                        if (k == Primitive::Triangle) {
                            part.tip = triple(p, "tip", -48, 48);
                            if (part.center == part.end || part.center == part.tip || part.end == part.tip)
                                throw std::runtime_error("Triangle needs three distinct points");
                        } else if (p.contains("tip"))
                            throw std::runtime_error("Tip is a triangle vertex");
                        if (const auto carvings = p.find("carvings"); carvings != p.end()) {
                            if (k != Primitive::Gourd || !carvings->is_array() || carvings->size() > 4)
                                throw std::runtime_error("A gourd accepts up to four carving outlines");
                            for (const auto &outline : *carvings) {
                                if (!outline.is_array() || outline.size() < 3 || outline.size() > 24)
                                    throw std::runtime_error("A carving outline needs 3 to 24 points");
                                auto &points = part.carvings.emplace_back();
                                for (const auto &point : outline) {
                                    const auto pair = point.get<std::array<float, 2>>();
                                    if (!point.is_array() || point.size() != 2 ||
                                        !std::isfinite(pair[0]) || !std::isfinite(pair[1]) ||
                                        std::hypot(pair[0], pair[1]) > .89f)
                                        throw std::runtime_error("Carvings must stay inside the front of the gourd");
                                    points.push_back(pair);
                                }
                            }
                        }
                        part.solid = p.value("solid", false);
                        part.collision_only = p.value("collision_only", false);
                        if(part.collision_only && !part.solid)
                            throw std::runtime_error("collision_only requires a solid part");
                        part.square_profile = p.value("square_profile", false);
                        if (part.square_profile && (k != Primitive::Cone || part.sides != 4 || part.solid))
                            throw std::runtime_error("A square profile requires a visual-only four-sided cone");
                        if (part.solid && k != Primitive::Box && k != Primitive::Cone &&
                            k != Primitive::Ellipsoid && k != Primitive::Roof)
                            throw std::runtime_error(
                                "Solid parts use box, cone, roof or ellipsoid colliders");
                        part.walkable = p.value("walkable", false);
                        if (p.contains("rise_x") || p.contains("rise_z")) {
                            if (k != Primitive::Box || part.solid || part.walkable)
                                throw std::runtime_error("Part slopes require a visual-only box");
                            const auto slopes = [&](const char *key) {
                                if (!p.contains(key))
                                    return std::array<float, 2>{};
                                const auto axis = coordinates<2>(p, key, 2);
                                return std::array{static_cast<float>(axis[0]), static_cast<float>(axis[1])};
                            };
                            part.rise_x = slopes("rise_x");
                            part.rise_z = slopes("rise_z");
                            const float taper = std::abs(part.rise_x[1] - part.rise_x[0]) * part.size[0] +
                                                std::abs(part.rise_z[1] - part.rise_z[0]) * part.size[2];
                            if (taper * .5f >= part.size[1])
                                throw std::runtime_error("Sloped box faces must have positive separation");
                        }
                        part.material = material(p);
                        part.finish = finish(p.value("finish", default_finish));
                        part.opacity = static_cast<float>(number(p, "opacity", .05, 1, k == Primitive::Flame ? .88 : 1));
                        if (k == Primitive::Flame) {
                            if (part.opacity >= 1 || *std::max_element(part.size.begin(), part.size.end()) > 3)
                                throw std::runtime_error("Flames are translucent effects up to three metres per axis");
                            part.finish = Finish::Flame;
                        }
                        if (k == Primitive::Beacon) {
                            if (part.opacity >= 1 || part.motion != 0)
                                throw std::runtime_error("Beacon columns require translucent, static parts");
                            part.finish = Finish::Beacon;
                        }
                        if (p.contains("gable_color") || p.contains("gable_finish") || p.contains("lining_color")) {
                            if (k != Primitive::Roof)
                                throw std::runtime_error("Gable and lining finishes require a pitched roof");
                            if (p.contains("gable_color"))
                                part.gable_color = triple(p, "gable_color", 0, 1);
                            if (p.contains("lining_color"))
                                part.lining_color = triple(p, "lining_color", 0, 1);
                            if (part.gable_color || p.contains("gable_finish"))
                                part.gable_finish = finish(p.value("gable_finish", std::string("plain")));
                        }
                        if (p.contains("joint")) {
                            constexpr std::array names{"root", "pelvis", "torso", "head", "thigh", "shin",
                                                       "boot", "upper_arm", "forearm", "hand", "wheel"};
                            static_assert(names.size() == static_cast<std::size_t>(ArtJoint::Count));
                            const auto joint = p.at("joint").get<std::string>();
                            const auto found = std::find(names.begin(), names.end(), joint);
                            if (found == names.end() || part.solid || part.walkable || part.motion != 0 || part.opacity < 1)
                                throw std::runtime_error("Pose joints require an opaque, non-solid, untagged part");
                            part.joint = static_cast<ArtJoint>(found - names.begin());
                        }
                        if (part.walkable && (!part.solid || (k != Primitive::Box && k != Primitive::Roof) ||
                                              part.motion != 0))
                            throw std::runtime_error("Walkable parts use static solid boxes or pitched roofs");
                        recipe.parts.push_back(part);
                    }
                    if (d.contains("surfaces")) {
                        const auto &surfaces = d.at("surfaces");
                        if (!surfaces.is_array() || surfaces.size() > 32)
                            throw std::runtime_error("Walk surface budget exceeded");
                        for (const auto &surface : surfaces) {
                            keys(surface, {"center", "size", "rise_x", "rise_z", "material"});
                            recipe.surfaces.push_back(
                                {triple(surface, "center", -20, 20), triple(surface, "size", .001f, 48),
                                 number(surface, "rise_x", -2, 2, 0), number(surface, "rise_z", -2, 2, 0),
                                 material(surface)});
                        }
                    }
                    if (d.contains("lights")) {
                        const auto &lights = d.at("lights");
                        if (!lights.is_array() || lights.size() > 8)
                            throw std::runtime_error("Visual light budget exceeded");
                        for (const auto &light : lights) {
                            keys(light, {"center", "color", "radius", "intensity", "flicker", "emitter", "daylight_normal"});
                            using E = VisualRecipe::Light::Emitter;
                            const auto name = light.value("emitter", std::string{});
                            const auto emitter = name == "torch" ? E::Torch : name == "candle" ? E::Candle :
                                                 name == "lantern" ? E::Lantern : E::None;
                            if (!name.empty() && emitter == E::None)
                                throw std::runtime_error("Unknown light audio emitter " + name);
                            recipe.lights.push_back({triple(light, "center", -20, 20), triple(light, "color", 0, 1),
                                                     static_cast<float>(number(light, "radius", 1, 14, 5)),
                                                     static_cast<float>(number(light, "intensity", 0, 2, .8)),
                                                     static_cast<float>(number(light, "flicker", 0, .8, .25)), emitter});
                            if (light.contains("daylight_normal")) {
                                const auto normal = triple(light, "daylight_normal", -1, 1);
                                const double length_sq = normal[0] * normal[0] + normal[1] * normal[1] +
                                                         normal[2] * normal[2];
                                if (length_sq < .25 || emitter != E::None || recipe.lights.back().flicker != 0)
                                    throw std::runtime_error("Daylight openings need a nonzero normal and no flame or flicker");
                                recipe.lights.back().daylight_normal = normal;
                            }
                        }
                    }
                    const auto read_posts = [&](const Json &posts, std::vector<GarrisonPostRecipe> &result) {
                        if (!posts.is_array() || posts.size() > 12)
                            throw std::runtime_error("Building post budget exceeded");
                        constexpr std::array activities{"stand", "sit", "eat", "drink", "sleep", "lookout",
                                                        "read", "smith", "tend_fire", "pray", "stock"};
                        for (const auto &post : posts) {
                            keys(post, {"approach", "pose", "yaw", "activity"});
                            const auto name = post.at("activity").get<std::string>();
                            const auto use = std::find(activities.begin(), activities.end(), name);
                            if (use == activities.end())
                                throw std::runtime_error("Unknown building activity " + name);
                            result.push_back({triple(post, "approach", -25, 25), triple(post, "pose", -25, 25),
                                              number(post, "yaw", -6.29, 6.29, 0),
                                              static_cast<PostActivity>(use - activities.begin())});
                        }
                    };
                    if (d.contains("outpost")) {
                        const auto &site = d.at("outpost");
                        keys(site, {"entrance", "radius", "strength", "posts"});
                        auto &outpost = recipe.outpost.emplace(OutpostRecipe{
                            triple(site, "entrance", -25, 25), number(site, "radius", 5, 26, 12),
                            static_cast<unsigned>(number(site, "strength", 2, 8, 4)), {}});
                        if (site.contains("posts"))
                            read_posts(site.at("posts"), outpost.posts);
                    }
                    if (d.contains("amenities")) {
                        if (recipe.outpost)
                            throw std::runtime_error("Put amenities in the building's outpost posts");
                        read_posts(d.at("amenities"), recipe.amenities);
                        if (std::any_of(recipe.amenities.begin(), recipe.amenities.end(), [](const auto &post) {
                                return !usable_activity(post.activity);
                            }))
                            throw std::runtime_error("A standalone amenity requires a usable activity");
                    }
                    if (d.contains("route_points")) {
                        const auto &points = d.at("route_points");
                        if (!points.is_array() || points.size() > 128)
                            throw std::runtime_error("Visual route point budget exceeded");
                        for (const auto &point : points) {
                            if (!point.is_array() || point.size() != 3)
                                throw std::runtime_error("Route points need three local coordinates");
                            const auto p = point.get<std::array<double, 3>>();
                            if (std::any_of(p.begin(), p.end(), [](double n) { return !std::isfinite(n) || std::abs(n) > 48; }))
                                throw std::runtime_error("Invalid local route point");
                            recipe.route_points.push_back(p);
                        }
                    }
                    // The final cross-reference pass enforces the individual
                    // budgets after every unit and pose recipe is known.
                    insert(c.visuals, std::move(recipe), replace, visual_budget + pose_visual_budget);
                }
                for (auto &d : rows("sounds")) {
                    context = utf8_path(file) + " [" + id(d) + "]";
                    keys(d, {"id", "duration", "frequency", "end_frequency", "noise", "tone", "gain",
                             "priority", "brightness", "damping"});
                    context = utf8_path(file) + " [" + id(d) + "]";
                    insert(c.sounds,
                           SoundRecipe{id(d), number(d, "duration", .02, 2, .2),
                                       number(d, "frequency", 15, 12000, 400),
                                       number(d, "end_frequency", 15, 12000, 120),
                                       number(d, "noise", 0, 1, .3), number(d, "tone", 0, 1, .5),
                                       number(d, "gain", 0, 1, .4),
                                       static_cast<int>(number(d, "priority", 0, 10, 1)),
                                       number(d, "brightness", -1, 1, 0), number(d, "damping", 4, 36, 18), pack},
                           replace, sound_budget);
                }
                for (auto &d : rows("behaviors")) {
                    context = utf8_path(file) + " [" + id(d) + "]";
                    keys(d, {"id", "file"});
                    const auto relative = d.at("file").get<std::string>();
                    context = origin(relative) + " [" + id(d) + "]";
                    BehaviorDef b{id(d), inputs.read_required(source, relative, 65536), origin(relative)};
                    b.prepared = prepare_lua(b.source, b.location);
                    LuaPolicy::validate(b);
                    insert(c.behaviors, std::move(b), replace, 16);
                }
                for (auto &d : rows("equipment")) {
                    context = utf8_path(file) + " [" + id(d) + "]";
                    keys(d, {"id", "modifiers"});
                    EquipmentDef e{id(d), {}};
                    for (auto &m : d.at("modifiers")) {
                        keys(m, {"value", "additive", "multiplier"});
                        auto v = ActorValues::resolve(m.at("value").get<std::string>());
                        if (!v || !ActorValues::writable(*v))
                            throw std::runtime_error("Unknown or read-only equipment actor value");
                        e.modifiers.push_back({"equipment:" + e.id, *v, number(m, "additive", -1000, 1000, 0),
                                               number(m, "multiplier", 0, 10, 1), 0});
                    }
                    if (e.modifiers.size() > 8)
                        throw std::runtime_error("Equipment modifier budget");
                    insert(c.equipment, std::move(e), replace);
                }
                for (auto &d : rows("maps")) {
                    context = utf8_path(file) + " [" + id(d) + "]";
                    keys(d, {"id", "name", "description", "radius", "relief", "rivers", "grass", "water",
                             "area_scale", "keep_ring_fraction", "rolling_hills", "crypt", "fog_density",
                             "fog_color", "road_color", "ambient_light", "underground_light", "geometry",
                             "curvature_radius", "keep_scale", "closed_ground", "water_level", "keep_cellar",
                             "buildings", "home_sites", "generate_scenery", "arena_controls"});
                    MapRecipe map{id(d), d.at("name"), d.at("description"),
                                  number(d, "radius", 40, 94, 70), number(d, "relief", 0, 8, 3),
                                  static_cast<int>(number(d, "rivers", 0, 3, 0)),
                                  triple(d, "grass", 0, 1), triple(d, "water", 0, 1),
                                  number(d, "area_scale", 1, max_terrain_area_scale, 1)};
                    const auto geometry = d.value("geometry", std::string("hyperbolic"));
                    if (geometry == "spherical") {
                        map.geometry = h3::Geometry::Spherical;
                        map.curvature_radius = number(d, "curvature_radius", 4, 1024, 0);
                        map.closed_ground = d.value("closed_ground", false);
                        const h3::Space space(map.curvature_radius, map.geometry);
                        if (map.closed_ground && space.radius() < minimum_closed_sphere_radius)
                            throw std::runtime_error("Closed spherical map curvature radius is too small for its sites");
                        if (!map.closed_ground && (!(map.radius <= spherical_map_radius_ratio * space.radius()) ||
                            !(map.playable_radius(space) <= spherical_map_radius_ratio * space.radius())))
                            throw std::runtime_error("Spherical map exceeds the supported cap radius");
                    } else if (geometry != "hyperbolic" || d.contains("curvature_radius") || d.contains("closed_ground")) {
                        throw std::runtime_error("Invalid map geometry or authored curvature radius");
                    }
                    map.keep_ring_fraction = number(d, "keep_ring_fraction", 0, .8, 0);
                    map.keep_scale = number(d, "keep_scale", 1, 1.5, 1);
                    if (d.contains("water_level")) {
                        if (!map.rivers)
                            throw std::runtime_error("A water level requires a river");
                        map.water_level = number(d, "water_level", 1, 2.6, 2.18);
                    }
                    map.rolling_hills = d.value("rolling_hills", false);
                    map.crypt = d.value("crypt", false);
                    map.generate_scenery = d.value("generate_scenery", true);
                    map.fog_density = number(d, "fog_density", 0, .1, 0);
                    if (d.contains("fog_color"))
                        map.fog_color = triple(d, "fog_color", 0, 1);
                    if (d.contains("road_color"))
                        map.road_color = triple(d, "road_color", 0, 1);
                    map.ambient_light = number(d, "ambient_light", .1, 1, 1);
                    map.underground_light = number(d, "underground_light", .1, 1, 1);
                    if (d.contains("keep_cellar")) {
                        const auto &keep = d.at("keep_cellar");
                        keys(keep, {"keep_visual", "cellar_visual", "excavation", "ruin_visual"});
                        map.keep_cellar = KeepCellarRecipe{keep.at("keep_visual"), keep.at("cellar_visual"),
                                                         excavation(keep.at("excavation")),
                                                         keep.value("ruin_visual", std::string{})};
                    }
                    if (d.contains("buildings")) {
                        const auto &sites = d.at("buildings");
                        if (!sites.is_array() || sites.size() > max_building_sites)
                            throw std::runtime_error("Building site budget exceeded");
                        for (const auto &site : sites) {
                            keys(site, {"visual", "name", "site", "yaw", "pad_radius", "excavation"});
                            BuildingSiteRecipe building{site.at("visual"), site.at("name"),
                                coordinates<2>(site, "site", 96), number(site, "yaw", -6.29, 6.29, 0),
                                number(site, "pad_radius", 6, 30, 8), {}};
                            if (building.name.empty() || building.name.size() > 96)
                                throw std::runtime_error("Invalid building name");
                            if (site.contains("excavation"))
                                building.excavation = excavation(site.at("excavation"));
                            map.buildings.push_back(std::move(building));
                        }
                    }
                    if (d.contains("arena_controls")) {
                        const auto &controls = d.at("arena_controls");
                        if (!controls.is_array() || controls.empty() || controls.size() > max_building_sites ||
                            !map.id.starts_with("arena:") || map.closed_ground)
                            throw std::runtime_error("Arena controls require one to three sites on an open Arena map");
                        for (const auto &control : controls) {
                            keys(control, {"building", "radius", "capture_seconds"});
                            const auto &index = control.at("building");
                            if (!index.is_number_unsigned() || index.get<unsigned>() >= map.buildings.size())
                                throw std::runtime_error("Arena control needs an existing building index");
                            const auto building = index.get<unsigned>();
                            if (std::ranges::any_of(map.arena_controls, [building](const auto &site) {
                                    return site.building == building;
                                }))
                                throw std::runtime_error("Arena control buildings must be distinct");
                            map.arena_controls.push_back({building, number(control, "radius", 3, 12, 7),
                                                          number(control, "capture_seconds", 2, 30, 6)});
                        }
                    }
                    if (d.contains("home_sites")) {
                        const auto &homes = d.at("home_sites");
                        if (!homes.is_array() || homes.empty() || homes.size() > max_factions)
                            throw std::runtime_error("Invalid deployment site collection");
                        for (const auto &home : homes) {
                            if (!home.is_array() || home.size() != 2)
                                throw std::runtime_error("Deployment site needs two Fermi coordinates");
                            const auto point = home.get<std::array<double, 2>>();
                            if (!std::isfinite(point[0]) || !std::isfinite(point[1]) ||
                                std::abs(point[0]) > 256 || std::abs(point[1]) > 256)
                                throw std::runtime_error("Invalid deployment coordinates");
                            map.home_sites.push_back(point);
                        }
                    }
                    insert_records(c.maps, std::move(map), replace, 12);
                }
                if (data.contains("scenario")) {
                    context = utf8_path(file) + " [scenario]";
                    if (have_scenario && !replace)
                        throw std::runtime_error("Scenario replacement requires replace:true");
                    c.scenario = read_scenario(data.at("scenario"), "default scenario");
                    origins["scenario"] = context;
                    have_scenario = true;
                }
                for (const auto &d : rows("scenarios")) {
                    const auto key = id(d);
                    context = utf8_path(file) + " [" + key + "]";
                    if (scenarios.contains(key) && !replace)
                        throw std::runtime_error("Duplicate scenario without replace permission");
                    if (!scenarios.contains(key) && scenarios.size() >= 24)
                        throw std::runtime_error("Scenario budget exceeded");
                    auto definition = read_scenario(d, key);
                    if (definition.factions.empty())
                        throw std::runtime_error("A named scenario needs a faction roster");
                    scenarios.insert_or_assign(key, std::move(definition));
                    origins["scenarios/" + key] = context;
                }
                for (auto &d : rows("presets")) {
                    context = utf8_path(file) + " [" + id(d) + "]";
                    keys(d, {"id", "name", "relations", "factions"});
                    insert_records(c.presets,
                                   DiplomacyPreset{id(d), d.at("name"), relations(d.at("relations")), roster(d)},
                                   replace, 16);
                }
            }
            c.packs.push_back(pack);
        } catch (const std::exception &e) {
            throw std::runtime_error(context + ": " + e.what());
        }
    }
    // Domains publish only into this candidate. Landscape resolves generated
    // recipes before all existing reference/shape checks and input hashing.
    prepare_landscape_content(c, inputs);
    prepare_combat_content(c, inputs);
    prepare_matches_content(c, inputs);
    prepare_visuals_content(c, inputs);
    prepare_audio_content(c, inputs);
    prepare_bot_content(c, inputs);
    for (const auto &[key, unit] : c.units) {
        (void)unit;
        origins.try_emplace("units/" + key, "prepared content [" + key + "]");
    }
    for (const auto &[key, attack] : c.attacks) {
        (void)attack;
        origins.try_emplace("attacks/" + key, "prepared content [" + key + "]");
    }
    if (std::ranges::any_of(c.units, [](const auto &entry) { return !entry.second.mount.empty(); }))
        read_mount_atelier(c, assets / "mounts", inputs);
    std::set<std::string> posed_visuals;
    for (const auto &[id, visual] : c.visuals)
        if (std::any_of(visual.parts.begin(), visual.parts.end(), [](const auto &p) { return p.joint != ArtJoint::Root; }))
            posed_visuals.insert(id);
    for (const auto &[key, unit] : c.units) {
        (void)key;
        if (!unit.pose_art.empty() && c.visuals.contains(unit.pose_art))
            posed_visuals.insert(unit.pose_art);
    }
    if (!have_scenario || c.factions.empty() || c.maps.empty() || c.maps.size() > 12 || c.units.empty() ||
        c.units.size() > 64 || c.attacks.size() > 64 || c.visuals.size() - posed_visuals.size() > visual_budget ||
        posed_visuals.size() > pose_visual_budget || c.sounds.size() > sound_budget ||
        c.behaviors.size() > 16)
        throw std::runtime_error("Catalog shape/budget invalid");
    const auto resolve_faction = [&](const std::string &key) -> const FactionDef & {
        const auto found = std::find_if(c.factions.begin(), c.factions.end(), [&](const auto &def) { return def.id == key; });
        if (found == c.factions.end())
            throw std::runtime_error("Unknown faction: " + key);
        return *found;
    };
    const auto validate_roster = [&](const std::vector<std::string> &factions, const DiplomacyMatrix &matrix) {
        if (factions.size() != matrix.size())
            throw std::runtime_error("Diplomacy matrix and roster size differ");
        for (const auto &key : factions)
            resolve_faction(key);
    };
    if (c.scenario.factions.empty()) {
        if (c.factions.size() < c.scenario.relations.size())
            throw std::runtime_error("Default scenario is missing factions");
        for (std::size_t i = 0; i < c.scenario.relations.size(); ++i)
            c.scenario.factions.push_back(c.factions[i].id);
    }
    try {
        validate_roster(c.scenario.factions, c.scenario.relations);
    } catch (const std::exception &error) {
        throw std::runtime_error(origins.at("scenario") + ": " + error.what());
    }
    const auto resolve_deployment = [&](const std::string &key, ScenarioDef &definition) {
        if (const auto script = deployment_scripts.find(key); script != deployment_scripts.end()) {
            try {
                definition.deployment = lua_deployment_plan(script->second, definition.factions);
            } catch (const std::exception &error) {
                throw std::runtime_error(script->second.location + ": " + error.what());
            }
        }
    };
    resolve_deployment("default scenario", c.scenario);
    for (auto &[key, definition] : scenarios) {
        try {
            validate_roster(definition.factions, definition.relations);
            resolve_deployment(key, definition);
        } catch (const std::exception &error) {
            throw std::runtime_error(origins.at("scenarios/" + key) + ": " + error.what());
        }
    }
    for (auto &preset : c.presets) {
        if (preset.factions.empty())
            preset.factions = c.scenario.factions;
        try {
            validate_roster(preset.factions, preset.relations);
        } catch (const std::exception &error) {
            throw std::runtime_error(origins.at("presets/" + preset.id) + ": " + error.what());
        }
    }
    if (!scenario.empty()) {
        const auto found = scenarios.find(scenario);
        if (found == scenarios.end())
            throw std::runtime_error("Unknown scenario: " + scenario);
        c.scenario = found->second;
    }
    std::vector<FactionDef> factions;
    for (const auto &key : c.scenario.factions)
        factions.push_back(resolve_faction(key));
    c.factions = std::move(factions);
    std::erase_if(c.presets, [&](const auto &preset) { return preset.factions != c.scenario.factions; });
    std::set<std::string> unique;
    for (auto &m : c.maps) {
        m.generated_homes = c.factions.size();
        if (!unique.insert(m.id).second)
            throw std::runtime_error("Duplicate map");
        const auto validate_building = [&](const std::string &visual) {
            if (!c.visuals.contains(visual) || posed_visuals.contains(visual))
                throw std::runtime_error(m.id + ": unresolved building visual " + visual);
        };
        if (m.keep_cellar) {
            validate_building(m.keep_cellar->keep_visual);
            validate_building(m.keep_cellar->cellar_visual);
            if (const auto &ruin = m.keep_cellar->ruin_visual; !ruin.empty()) {
                validate_building(ruin);
                const auto &visual = c.visuals.at(ruin);
                if (visual.outpost ||
                    std::none_of(visual.parts.begin(), visual.parts.end(), [](const auto &part) { return part.solid; }))
                    throw std::runtime_error(m.id + ": keep ruins require a solid visual without an outpost");
            }
        }
        for (const auto &building : m.buildings)
            validate_building(building.visual);
    }
    std::erase_if(c.maps, [&](const auto &entry) {
        return (!map.empty() && entry.id != map) ||
               (!entry.home_sites.empty() && entry.home_sites.size() != c.factions.size());
    });
    if (c.maps.empty())
        throw std::runtime_error(map.empty() ? "No maps fit the scenario roster"
                                            : "Missing map or incompatible deployment roster: " + map);
    for (auto &[key, u] : c.units) {
        if (!c.attacks.contains(u.attack) || !c.visuals.contains(u.appearance) || posed_visuals.contains(u.appearance) ||
            (!u.behavior.empty() && !c.behaviors.contains(u.behavior)) ||
            (!u.equipment.empty() && !c.equipment.contains(u.equipment)))
            throw std::runtime_error(origins.at("units/" + key) + ": unresolved definition reference");
        if (!u.mount.empty() && (!c.mounts.contains(u.mount) || u.pose_art.empty() || u.animal || u.mechanical ||
                                 !u.has(Capability::Move) || u.has(Capability::Siege)))
            throw std::runtime_error(origins.at("units/" + key) + ": mount requires a known riding design and a posed humanoid");
        if (!u.pose_art.empty()) {
            const auto art = c.visuals.find(u.pose_art);
            if (!u.rigged || art == c.visuals.end())
                throw std::runtime_error(origins.at("units/" + key) + ": unresolved rigged pose_art reference");
            const auto &recipe = art->second;
            const bool siege = u.has(Capability::Siege);
            const auto has = [&](ArtJoint joint) {
                return std::any_of(recipe.parts.begin(), recipe.parts.end(),
                                   [joint](const auto &p) { return p.joint == joint; });
            };
            if ((siege && (!has(ArtJoint::Root) || !has(ArtJoint::Wheel))) ||
                (!siege && (!has(ArtJoint::Torso) || !has(ArtJoint::Head) || !has(ArtJoint::Thigh) ||
                            !has(ArtJoint::Shin) || !has(ArtJoint::Boot) || !has(ArtJoint::UpperArm) ||
                            !has(ArtJoint::Forearm) || !has(ArtJoint::Hand))))
                throw std::runtime_error(origins.at("units/" + key) + ": pose_art is missing required joint meshes");
            if (!recipe.surfaces.empty() || !recipe.lights.empty() ||
                std::any_of(recipe.parts.begin(), recipe.parts.end(), [](const auto &p) {
                    return p.solid || p.walkable || p.motion != 0 || p.opacity < 1;
                }))
                throw std::runtime_error(origins.at("units/" + key) + ": pose_art is presentation-only geometry");
        }
        if (!u.shield_visual.empty() && (!u.has(Capability::Shield) || u.pose_art.empty() ||
                                         !c.visuals.contains(u.shield_visual) || posed_visuals.contains(u.shield_visual)))
            throw std::runtime_error(origins.at("units/" + key) + ": unresolved posed shield visual");
        if ((u.mana == 0 && u.mana_regen != 0) || c.attacks.at(u.attack).mana_cost > u.mana)
            throw std::runtime_error(origins.at("units/" + key) +
                                     ": attack mana cost exceeds actor pool, or regeneration without mana");
        const auto &attack = c.attacks.at(u.attack);
        for (const auto &id : u.extra_abilities) {
            if (id.empty())
                continue;
            if (const auto ability = c.abilities.find(id); ability != c.abilities.end()) {
                const auto *program = combat_ability(c, id);
                const double capacity = program ? combat_resource_capacity(u, *program) : 0.;
                const bool compatible = u.has(Capability::Move) && program &&
                    combat_equipment_compatible(u, attack, *program);
                if (!compatible || ability->second.cost > capacity || c.attacks.contains(id) ||
                    std::count(u.extra_abilities.begin(), u.extra_abilities.end(), id) != 1)
                    throw std::runtime_error(origins.at("units/" + key) +
                                             ": incompatible or duplicate class ability or insufficient pool: " + id);
                continue;
            }
            const auto extra = c.attacks.find(id);
            if (extra == c.attacks.end() || extra->second.mode != AttackMode::Projectile ||
                extra->second.mana_cost > u.mana || !u.has(Capability::Move))
                throw std::runtime_error(origins.at("units/" + key) +
                                         ": extra ability requires a projectile attack and sufficient mana on a mobile unit");
        }
        const auto mode = attack.mode;
        if (u.animal && (mode != AttackMode::None || u.mechanical || u.rigged || u.menu || u.reinforce ||
                         !c.sounds.contains(u.animal->death_sound)))
            throw std::runtime_error(origins.at("units/" + key) +
                                     ": an animal needs a passive unit and a resolved death sound");
        if (!u.offhand_visual.empty() && (mode != AttackMode::Melee || !u.rigged || u.pose_art.empty() ||
                                          u.has(Capability::Shield) || !c.visuals.contains(u.offhand_visual) ||
                                          posed_visuals.contains(u.offhand_visual)))
            throw std::runtime_error(origins.at("units/" + key) + ": offhand visual requires an unshielded articulated melee unit");
        if (!u.footstep_sound.empty() && !c.sounds.contains(u.footstep_sound))
            throw std::runtime_error(origins.at("units/" + key) + ": unresolved footstep sound");
        if (u.staff_cast && (!u.rigged || u.pose_art.empty() || u.has(Capability::Siege) ||
                             (mode != AttackMode::Heal && !attack.magical)))
            throw std::runtime_error(origins.at("units/" + key) + ": staff casting requires an articulated caster");
        const auto cap = mode == AttackMode::Melee  ? Capability::Melee
                         : mode == AttackMode::Heal ? Capability::Heal
                                                    : Capability::Projectile;
        const bool compatible_attack = mode == AttackMode::None
            ? !u.has(Capability::Melee) && !u.has(Capability::Projectile) && !u.has(Capability::Heal)
            : u.has(cap);
        const bool stationary_target = mode == AttackMode::None && u.speed == 0 && !u.menu && !u.reinforce &&
                                       u.capabilities == 0;
        if (!compatible_attack || (!u.has(Capability::Move) && !stationary_target) ||
            (u.has(Capability::Siege) && mode != AttackMode::Projectile))
            throw std::runtime_error(origins.at("units/" + key) + ": incompatible capability composition");
        if (u.has(Capability::Rune) && (mode != AttackMode::Projectile || !attack.magical ||
                                      u.has(Capability::Siege) || u.has(Capability::Shield) || u.mana < combat_number(c, "rune.mana", 24.)))
            throw std::runtime_error(origins.at("units/" + key) + ": rune requires an unshielded magical caster with enough mana");
        if ((u.has(Capability::Aegis) && (mode != AttackMode::Melee || !u.has(Capability::Shield))) ||
            (u.has(Capability::Sneak) && (mode != AttackMode::Melee || u.has(Capability::Shield))))
            throw std::runtime_error(origins.at("units/" + key) + ": incompatible Aegis or Sneak capabilities");
        if (u.has(Capability::Judgment) && (mode != AttackMode::Melee || u.has(Capability::Shield) ||
                                          u.has(Capability::Sneak) || u.mana < combat_number(c, "judgment.mana", 18.)))
            throw std::runtime_error(origins.at("units/" + key) + ": Judgment requires unshielded melee and enough mana");
    }
    for (auto &[key, a] : c.attacks) {
        if (a.mode == AttackMode::None)
            continue;
        if (!c.sounds.contains(a.sound) || !c.sounds.contains(a.impact_sound))
            throw std::runtime_error(origins.at("attacks/" + key) + ": unresolved sound recipe");
        if (!c.visuals.contains(a.projectile_visual))
            throw std::runtime_error(origins.at("attacks/" + key) + ": unresolved projectile visual recipe");
        if (!a.melee_visual.empty() && !c.visuals.contains(a.melee_visual))
            throw std::runtime_error(origins.at("attacks/" + key) + ": unresolved melee visual recipe");
    }
    for (const char *required :
         {"core:castle", "core:tree", "core:house", "core:bridge", "core:projectile", "core:effect"})
        if (!c.visuals.contains(required))
            throw std::runtime_error(std::string("Missing scene recipe: ") + required);
    for (const char *required : {"core:impact", "core:heal", "core:collapse", "core:hoof", "core:magic"})
        if (!c.sounds.contains(required))
            throw std::runtime_error(std::string("Missing event sound: ") + required);
    std::uint64_t hash = 14695981039346656037ULL;
    const auto hash_field = [&](std::string_view field) {
        auto count = static_cast<std::uint64_t>(field.size());
        for (unsigned i = 0; i < 8; ++i) {
            hash ^= static_cast<unsigned char>(count);
            hash *= 1099511628211ULL;
            count >>= 8;
        }
        for (const unsigned char ch : field) {
            hash ^= ch;
            hash *= 1099511628211ULL;
        }
    };
    hash_field(inputs.fingerprint());
    hash_field(scenario);
    hash_field(map);
    std::ostringstream fingerprint;
    fingerprint << std::hex << std::setfill('0') << std::setw(16) << hash;
    c.fingerprint = fingerprint.str();
    return c;
}
} // namespace curved
