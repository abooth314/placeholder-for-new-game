#include "content/matches_content.hpp"
#include "content/catalog.hpp"
#include "content/combat_content.hpp"
#include "content/pack_inputs.hpp"
#include "core/path.hpp"
#include "modes/arena/rules.hpp"
#include "modes/match_program.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <nlohmann/json.hpp>
#include <set>
#include <sstream>
#include <stdexcept>

namespace curved {
namespace {
using Json = nlohmann::json;
constexpr std::size_t json_limit = 2 * 1024 * 1024;
void keys(const Json &value, std::initializer_list<std::string_view> allowed) {
    if (!value.is_object())
        throw std::runtime_error("Expected an object");
    for (const auto &[key, unused] : value.items()) {
        (void)unused;
        if (std::find(allowed.begin(), allowed.end(), key) == allowed.end())
            throw std::runtime_error("Unknown match field: " + key);
    }
}
bool token(std::string_view value) {
    return !value.empty() && value.size() <= 64 &&
           value.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_:-") == value.npos;
}
bool identifier(std::string_view value) {
    const auto colon = value.find(':');
    return token(value) && colon != value.npos && colon && colon + 1 < value.size() &&
           value.find(':', colon + 1) == value.npos;
}
double number(const Json &doc, std::string_view key, double low, double high, double fallback) {
    if (!doc.contains(key))
        return fallback;
    const auto &value = doc.at(key);
    if (!value.is_number())
        throw std::runtime_error("Expected numeric match field: " + std::string(key));
    const double result = value.get<double>();
    if (!std::isfinite(result) || result < low || result > high)
        throw std::runtime_error("Match field out of range: " + std::string(key));
    return result;
}
std::uint64_t integer(const Json &doc, std::string_view key, std::uint64_t low, std::uint64_t high,
                      std::uint64_t fallback) {
    const double result = number(doc, key, double(low), double(high), double(fallback));
    if (result != std::floor(result))
        throw std::runtime_error("Expected integer match field: " + std::string(key));
    return static_cast<std::uint64_t>(result);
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
std::array<double, 2> point(const Json &value) {
    if (!value.is_array() || value.size() != 2)
        throw std::runtime_error("Expected Fermi [east,north] point");
    std::array<double, 2> result{};
    for (std::size_t i = 0; i < 2; ++i) {
        if (!value[i].is_number())
            throw std::runtime_error("Expected finite Fermi coordinate");
        result[i] = value[i].get<double>();
        if (!std::isfinite(result[i]) || std::abs(result[i]) > 10000)
            throw std::runtime_error("Fermi coordinate out of range");
    }
    return result;
}
ControlRules control(const Json &doc) {
    keys(doc, {"teams", "sites", "cap", "warning", "channel_ticks", "claim_ticks", "banner_ticks",
               "income_period_ticks", "limit_ticks", "award_order", "income_clock", "lock_due_capture",
               "intervals", "income", "rewards"});
    ControlRules rule;
    rule.teams = static_cast<unsigned>(integer(doc, "teams", 2, 12, 2));
    rule.sites = static_cast<unsigned>(integer(doc, "sites", 0, 32, 0));
    rule.cap = static_cast<unsigned>(integer(doc, "cap", 1, 1000000, 1500));
    rule.warning = static_cast<unsigned>(integer(doc, "warning", 0, rule.cap, 0));
    rule.channel = integer(doc, "channel_ticks", 1, 108000, 120);
    rule.claim = integer(doc, "claim_ticks", 0, 108000, 900);
    rule.banner = integer(doc, "banner_ticks", 0, 108000, 0);
    rule.income_period = integer(doc, "income_period_ticks", 1, 108000, 30);
    rule.limit = integer(doc, "limit_ticks", 0, 1080000, 0);
    rule.lock_due_capture = doc.value("lock_due_capture", true);
    const auto order = doc.value("award_order", "capture_then_income");
    if (order == "income_then_capture")
        rule.order = AwardOrder::IncomeThenCapture;
    else if (order != "capture_then_income")
        throw std::runtime_error("Unknown resource award order");
    const auto clock = doc.value("income_clock", "periodic");
    if (clock == "held_ticks")
        rule.clock = IncomeClock::HeldTicks;
    else if (clock != "periodic")
        throw std::runtime_error("Unknown income clock");
    rule.income.resize(rule.sites + 1);
    rule.intervals.resize(rule.sites + 1);
    for (const auto key : {"income", "intervals"}) {
        if (!doc.contains(key))
            continue;
        const auto &values = doc.at(key);
        if (!values.is_array() || values.size() != rule.sites + 1)
            throw std::runtime_error("Income table must include zero through every site");
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (!values[i].is_number_unsigned() && !values[i].is_number_integer())
                throw std::runtime_error("Income tables require integers");
            const auto value = values[i].get<std::int64_t>();
            if (value < 0 || value > 1000000)
                throw std::runtime_error("Income table out of range");
            if (std::string_view(key) == "income")
                rule.income[i] = static_cast<unsigned>(value);
            else
                rule.intervals[i] = static_cast<MatchTick>(value);
        }
    }
    if (rule.income[0] || rule.intervals[0])
        throw std::runtime_error("Zero sites cannot grant resource income");
    for (std::size_t i = 1; i < rule.income.size(); ++i)
        if (rule.income[i] && rule.clock == IncomeClock::HeldTicks && !rule.intervals[i])
            throw std::runtime_error("Held-site income requires a nonzero interval");
    if (doc.contains("rewards")) {
        const auto &rewards = doc.at("rewards");
        keys(rewards,
             {"honor_divisor", "holiday_honor_divisor", "reputation_divisor", "holiday_reputation_divisor",
              "reputation_amount", "win_marks", "loss_marks", "win_honor"});
        rule.honor_divisor = unsigned(integer(rewards, "honor_divisor", 1, 1000000, 260));
        rule.holiday_honor_divisor = unsigned(integer(rewards, "holiday_honor_divisor", 1, 1000000, 160));
        rule.reputation_divisor = unsigned(integer(rewards, "reputation_divisor", 1, 1000000, 160));
        rule.holiday_reputation_divisor =
            unsigned(integer(rewards, "holiday_reputation_divisor", 1, 1000000, 120));
        rule.reputation_amount = unsigned(integer(rewards, "reputation_amount", 0, 1000, 10));
        rule.win_marks = unsigned(integer(rewards, "win_marks", 0, 1000, 3));
        rule.loss_marks = unsigned(integer(rewards, "loss_marks", 0, 1000, 1));
        rule.win_honor = unsigned(integer(rewards, "win_honor", 0, 1000, 1));
    }
    return rule;
}
MatchDefinition decode(const Json &doc, const PackSource &pack, PackInputs &inputs) {
    keys(doc, {"id", "name", "capabilities", "control", "preparation_ticks", "wave_ticks", "order_ticks",
               "script", "numbers", "labels", "tables", "objectives", "pickups"});
    MatchDefinition result;
    result.id = doc.at("id").get<std::string>();
    result.name = doc.at("name").get<std::string>();
    if (!identifier(result.id) || result.name.empty() || result.name.size() > 96)
        throw std::runtime_error("Invalid match identity/name");
    const auto &capabilities = doc.at("capabilities");
    if (!capabilities.is_array() || capabilities.empty() || capabilities.size() > 8)
        throw std::runtime_error("Invalid match capabilities");
    const std::set<std::string> supported{"control",     "flags",   "kills", "carts",
                                          "destruction", "respawn", "arena"};
    for (const auto &entry : capabilities) {
        const auto name = entry.get<std::string>();
        if (!supported.contains(name) || result.has(name))
            throw std::runtime_error("Unknown/duplicate match capability");
        result.capabilities.push_back(name);
    }
    if (doc.contains("control"))
        result.control = control(doc.at("control"));
    result.preparation = integer(doc, "preparation_ticks", 0, 108000, 0);
    result.wave = integer(doc, "wave_ticks", 1, 108000, 900);
    result.order_period = integer(doc, "order_ticks", 1, 108000, 30);
    for (const auto key : {"numbers", "labels", "tables"}) {
        if (!doc.contains(key))
            continue;
        const auto &values = doc.at(key);
        if (!values.is_object() || values.size() > 128)
            throw std::runtime_error("Match tuning budget exceeded");
        for (const auto &[name, value] : values.items()) {
            if (!token(name))
                throw std::runtime_error("Invalid match tuning key");
            if (std::string_view(key) == "numbers") {
                const double n = number(values, name, -1000000000, 1000000000, 0);
                result.numbers.emplace(name, n);
            } else if (std::string_view(key) == "labels") {
                const auto text = value.get<std::string>();
                if (text.size() > 512 || text.find('\0') != text.npos)
                    throw std::runtime_error("Invalid match label");
                result.labels.emplace(name, text);
            } else {
                if (!value.is_array() || value.size() > 512)
                    throw std::runtime_error("Match table budget exceeded");
                auto &table = result.tables[name];
                for (const auto &element : value) {
                    if (!element.is_number())
                        throw std::runtime_error("Match table requires numeric entries");
                    const auto n = element.get<double>();
                    if (!std::isfinite(n) || std::abs(n) > 1000000000)
                        throw std::runtime_error("Invalid match table entry");
                    table.push_back(n);
                }
            }
        }
    }
    if (doc.contains("pickups")) {
        const auto &pickups = doc.at("pickups");
        if (!pickups.is_array() || pickups.size() > 16)
            throw std::runtime_error("Pickup definition budget exceeded");
        for (const auto &entry : pickups) {
            keys(entry, {"id", "status", "duration_ticks", "period_ticks", "first_ticks",
                         "interrupt_on_damage", "restore_fraction", "modifiers"});
            MatchPickupDef pickup;
            pickup.id = entry.at("id").get<std::string>();
            if (!token(pickup.id) || result.pickups.contains(pickup.id))
                throw std::runtime_error("Invalid/duplicate pickup identity");
            pickup.status = entry.value("status", "");
            if (!pickup.status.empty() && !identifier(pickup.status))
                throw std::runtime_error("Invalid pickup content status");
            pickup.duration = integer(entry, "duration_ticks", 0, 108000, 0);
            pickup.period = integer(entry, "period_ticks", 0, 108000, 0);
            pickup.first = integer(entry, "first_ticks", pickup.period ? 1 : 0, 108000, pickup.period);
            pickup.interrupt_on_damage = entry.value("interrupt_on_damage", false);
            if (pickup.period && (!pickup.duration || pickup.first > pickup.duration))
                throw std::runtime_error("Invalid pickup pulse timing");
            if (entry.contains("restore_fraction")) {
                const auto &restore = entry.at("restore_fraction");
                if (!restore.is_array() || restore.size() != 3)
                    throw std::runtime_error("Pickup restoration needs health, mana, stamina fractions");
                for (std::size_t i = 0; i < 3; ++i) {
                    if (!restore[i].is_number())
                        throw std::runtime_error("Pickup restoration requires finite fractions");
                    pickup.restore_fraction[i] = restore[i].get<double>();
                    if (!std::isfinite(pickup.restore_fraction[i]) || pickup.restore_fraction[i] < 0 ||
                        pickup.restore_fraction[i] > 1)
                        throw std::runtime_error("Pickup restoration fraction outside 0..1");
                }
            }
            const auto modifiers = entry.value("modifiers", Json::array());
            if (!modifiers.is_array())
                throw std::runtime_error("Pickup modifiers must be an array");
            for (const auto &modifier : modifiers) {
                keys(modifier, {"source", "value", "additive", "multiplier"});
                if (pickup.modifiers.size() >= 8)
                    throw std::runtime_error("Pickup modifier budget exceeded");
                const auto value = ActorValues::resolve(modifier.at("value").get<std::string>());
                if (!value || !ActorValues::writable(*value))
                    throw std::runtime_error("Pickup modifier requires a writable actor value");
                const auto source = modifier.value("source", result.id + ":" + pickup.id);
                if (source.empty() || source.size() > 70)
                    throw std::runtime_error("Invalid pickup modifier source");
                pickup.modifiers.push_back({source, *value,
                                            number(modifier, "additive", -1000000, 1000000, 0),
                                            number(modifier, "multiplier", 0, 10, 1), 0});
            }
            const bool restores =
                std::ranges::any_of(pickup.restore_fraction, [](double n) { return n > 0; });
            if ((!pickup.modifiers.empty() && !pickup.duration) ||
                (!pickup.status.empty() && (restores || !pickup.modifiers.empty() || pickup.period)) ||
                (pickup.status.empty() && !restores && pickup.modifiers.empty()))
                throw std::runtime_error("Invalid composed pickup actions");
            result.pickups.emplace(pickup.id, std::move(pickup));
        }
    }
    if (doc.contains("objectives")) {
        const auto &objectives = doc.at("objectives");
        if (!objectives.is_array() || objectives.size() > 32)
            throw std::runtime_error("Objective budget exceeded");
        std::set<std::string> ids;
        unsigned controls = 0;
        for (const auto &entry : objectives) {
            keys(entry, {"id", "label", "kind", "point", "radius", "height", "owner", "award", "return_ticks",
                         "reset_ticks", "speed", "health", "route", "visual", "object", "yaw", "scale"});
            MatchObjectiveDef objective;
            objective.id = entry.at("id").get<std::string>();
            objective.label = entry.at("label").get<std::string>();
            if (!token(objective.id) || !ids.insert(objective.id).second || objective.label.empty() ||
                objective.label.size() > 96)
                throw std::runtime_error("Invalid/duplicate objective identity");
            const auto kind = entry.value("kind", "control");
            if (kind == "control") {
                objective.kind = MatchObjectiveKind::Control;
                ++controls;
            } else if (kind == "flag")
                objective.kind = MatchObjectiveKind::Flag;
            else if (kind == "cart")
                objective.kind = MatchObjectiveKind::Cart;
            else if (kind == "destructible")
                objective.kind = MatchObjectiveKind::Destructible;
            else
                throw std::runtime_error("Unknown objective kind");
            objective.point = point(entry.at("point"));
            objective.radius = number(entry, "radius", .25, 100, 4);
            objective.height = number(entry, "height", .1, 20, 3);
            objective.speed = number(entry, "speed", .01, 30, 2);
            objective.health = number(entry, "health", 1, 1000000, 1000);
            objective.visual = entry.value("visual", "");
            objective.object = entry.value("object", "");
            objective.yaw = number(entry, "yaw", -1000, 1000, 0);
            objective.scale = number(entry, "scale", .01, 4, 1);
            if ((!objective.visual.empty() && !identifier(objective.visual)) || objective.object.size() > 128)
                throw std::runtime_error("Invalid objective visual/object binding");
            objective.owner = static_cast<int>(number(entry, "owner", -1, result.control.teams - 1, -1));
            if (entry.contains("owner") && !entry.at("owner").is_number_integer())
                throw std::runtime_error("Owner requires an integer");
            objective.award = unsigned(integer(entry, "award", 0, 1000000, 1));
            objective.return_ticks = integer(entry, "return_ticks", 1, 108000, 450);
            objective.reset_ticks = integer(entry, "reset_ticks", 1, 108000, 240);
            if (entry.contains("route")) {
                if (!entry.at("route").is_array() || entry.at("route").size() < 2 ||
                    entry.at("route").size() > 256)
                    throw std::runtime_error("Invalid bounded cart route");
                for (const auto &at : entry.at("route"))
                    objective.route.push_back(point(at));
            }
            if (objective.kind == MatchObjectiveKind::Cart && objective.route.empty())
                throw std::runtime_error("Cart needs a route");
            const auto capability = objective.kind == MatchObjectiveKind::Control ? "control"
                                    : objective.kind == MatchObjectiveKind::Flag  ? "flags"
                                    : objective.kind == MatchObjectiveKind::Cart  ? "carts"
                                                                                  : "destruction";
            if (!result.has(capability))
                throw std::runtime_error("Objective requires its native capability");
            result.objectives.push_back(std::move(objective));
        }
        if (controls != result.control.sites)
            throw std::runtime_error("Control objective count does not match its rules");
    }
    if (doc.contains("script")) {
        const auto script = doc.at("script").get<std::string>();
        const auto source = inputs.read_required(pack, script, 64 * 1024);
        result.program = prepare_lua(source, utf8_path(pack.root / script));
        MatchProgram validate(result.program);
    }
    const std::set<std::string_view> integer_positive{"target",
                                                      "cap",
                                                      "population_cap",
                                                      "kills_per_rank",
                                                      "max_rank",
                                                      "meter",
                                                      "ownership",
                                                      "contested_step",
                                                      "clear_step",
                                                      "resource_period",
                                                      "resurrection_wave",
                                                      "pickup",
                                                      "retry",
                                                      "auto_return",
                                                      "delivery_reset",
                                                      "preparation",
                                                      "opening",
                                                      "capture",
                                                      "assembly",
                                                      "vehicle_respawn",
                                                      "bomb_fuse",
                                                      "disarm",
                                                      "supply_respawn",
                                                      "staging",
                                                      "clock",
                                                      "wave",
                                                      "residual",
                                                      "replacement",
                                                      "prepare",
                                                      "release_delay",
                                                      "berth_open",
                                                      "points_cast",
                                                      "points_cooldown",
                                                      "points_stagger",
                                                      "fury_respawn",
                                                      "restoration_respawn",
                                                      "fury_duration",
                                                      "restoration_duration",
                                                      "guard_wait",
                                                      "credit_window",
                                                      "supply_wait"};
    const std::set<std::string_view> positive{
        "capture_radius",   "capture_height",  "seconds_to_capture", "abandoned_decay_seconds",
        "interact_radius",  "delivery_radius", "supply_radius",      "flag_reach",
        "capture_reach",    "control_radius",  "control_height",     "points_reach",
        "approach_speed",   "gate_health",     "commander_health",   "run_speed",
        "sprint_multiplier"};
    for (const auto &[name, value] : result.numbers) {
        if ((integer_positive.contains(name) || name.ends_with("_ticks")) &&
            (value < 1 || value > 1000000 || value != std::floor(value)))
            throw std::runtime_error(result.id + ": invalid positive tick/count tuning: " + name);
        if (positive.contains(name) && value <= 0)
            throw std::runtime_error(result.id + ": invalid positive tuning: " + name);
    }
    for (const auto &[name, values] : result.tables) {
        for (const auto value : values) {
            if ((name == "starting_roles" || name == "runners" || name == "recoverers" || name == "guards" ||
                 name == "escorts" || name == "resources" || name == "delivery" ||
                 name == "pickup_cooldowns" || name.starts_with("opening")) &&
                (value < 0 || value > 1000000 || value != std::floor(value)))
                throw std::runtime_error(result.id + ": invalid discrete tuning table: " + name);
            if (name == "starting_roles" && value > 5)
                throw std::runtime_error(result.id + ": invalid core role index");
            if (name.starts_with("opening_") && result.control.sites && value >= result.control.sites)
                throw std::runtime_error(result.id + ": opening goal exceeds the physical site count");
            if (name == "route_seconds" && value <= 0)
                throw std::runtime_error(result.id + ": invalid cart route cadence");
        }
    }
    if (result.has("arena")) {
        ArenaRules rules;
        const std::pair<std::string_view, int ArenaRules::*> numeric[]{
            {"fighters_per_team", &ArenaRules::fighters_per_team},
            {"round_seconds", &ArenaRules::round_seconds},
            {"lives_per_fighter", &ArenaRules::lives_per_fighter},
            {"round_limit", &ArenaRules::round_limit},
            {"respawn_seconds", &ArenaRules::respawn_seconds},
            {"score_limit", &ArenaRules::score_limit},
            {"kill_points", &ArenaRules::kill_points},
            {"death_points", &ArenaRules::death_points},
            {"control_points", &ArenaRules::control_points}};
        for (const auto &[key, member] : numeric) {
            const auto value = result.number(key, rules.*member);
            if (value != std::floor(value))
                throw std::runtime_error(result.id + ": Arena rule requires an integer");
            rules.*member = static_cast<int>(value);
        }
        for (const auto key : {"survival_wins", "randomize_team_spawns"})
            if (result.number(key, 0) != 0 && result.number(key, 0) != 1)
                throw std::runtime_error(result.id + ": invalid Arena boolean rule");
        if (!rules.in_range() || !rules.launch_issue().empty() || result.name.size() > 48 ||
            (result.labels.contains("description") && result.labels.at("description").size() > 400))
            throw std::runtime_error(result.id + ": invalid Arena preset");
    }
    return result;
}
} // namespace

bool MatchDefinition::has(std::string_view capability) const {
    return std::find(capabilities.begin(), capabilities.end(), capability) != capabilities.end();
}
double MatchDefinition::number(std::string_view key, double fallback) const {
    const auto found = numbers.find(key);
    return found == numbers.end() ? fallback : found->second;
}
const std::string &MatchDefinition::label(std::string_view key, const std::string &fallback) const {
    const auto found = labels.find(key);
    return found == labels.end() ? fallback : found->second;
}
void prepare_matches_content(Catalog &catalog, PackInputs &inputs) {
    auto candidate = std::make_shared<MatchesContent>();
    for (const auto &pack : catalog.pack_sources) {
        const auto bytes = inputs.read_optional(pack, "modules/matches.json", json_limit);
        if (!bytes)
            continue;
        try {
            const auto module = parse(*bytes);
            keys(module, {"schema", "definitions", "files"});
            if (module.at("schema") != 1)
                throw std::runtime_error("Unsupported matches schema");
            const auto append = [&](const Json &records) {
                if (!records.is_array() || records.size() > 32)
                    throw std::runtime_error("Match collection budget exceeded");
                for (const auto &record : records) {
                    auto definition = decode(record, pack, inputs);
                    const auto existing = candidate->definitions.find(definition.id);
                    if (existing != candidate->definitions.end() && !pack.replace)
                        throw std::runtime_error("Duplicate match without replace: " + definition.id);
                    if (existing == candidate->definitions.end() && candidate->definitions.size() >= 64)
                        throw std::runtime_error("Match definition budget exceeded");
                    candidate->definitions.insert_or_assign(definition.id, std::move(definition));
                }
            };
            if (module.contains("definitions"))
                append(module.at("definitions"));
            if (module.contains("files")) {
                const auto &files = module.at("files");
                if (!files.is_array() || files.size() > 16)
                    throw std::runtime_error("Match file budget exceeded");
                for (const auto &file : files) {
                    const auto relative = file.get<std::string>();
                    const auto records = parse(inputs.read_required(pack, relative, json_limit));
                    keys(records, {"schema", "definitions"});
                    if (records.at("schema") != 1)
                        throw std::runtime_error("Unsupported match definition schema");
                    append(records.at("definitions"));
                }
            }
        } catch (const std::exception &error) {
            throw std::runtime_error(utf8_path(pack.root / "modules/matches.json") + ": " + error.what());
        }
    }
    for (const auto &[id, definition] : candidate->definitions)
        for (const auto &objective : definition.objectives)
            if (!objective.visual.empty() && !catalog.visuals.contains(objective.visual))
                throw std::runtime_error(id + "/" + objective.id +
                                         ": missing objective visual: " + objective.visual);
    for (const auto &[id, definition] : candidate->definitions)
        for (const auto &[key, pickup] : definition.pickups)
            if (!pickup.status.empty() && !combat_status(catalog, pickup.status))
                throw std::runtime_error(id + "/" + key + ": missing content status: " + pickup.status);
    for (const auto &pack : catalog.pack_sources) {
        const auto manifest = parse(inputs.read_required(pack, "pack.json", json_limit));
        for (const auto &session : manifest.value("sessions", Json::array())) {
            const auto rules = session.value("rules", "");
            if (!rules.empty() && !candidate->definitions.contains(rules))
                throw std::runtime_error(utf8_path(pack.root / "pack.json") +
                                         ": missing match rules: " + rules);
            if (!rules.empty() && session.value("native_rules", "").empty()) {
                const auto map = session.value("map", "");
                if (std::ranges::find(catalog.maps, map, &MapRecipe::id) == catalog.maps.end())
                    throw std::runtime_error(utf8_path(pack.root / "pack.json") +
                                             ": missing objective map: " + map);
            }
        }
    }
    catalog.matches_content = std::move(candidate);
}
const MatchDefinition *match_definition(const Catalog &catalog, std::string_view id) {
    if (!catalog.matches_content)
        return nullptr;
    const auto found = catalog.matches_content->definitions.find(id);
    return found == catalog.matches_content->definitions.end() ? nullptr : &found->second;
}
std::string_view bound_match_id(const Catalog &catalog, std::string_view adapter) {
    return catalog.matches_content && catalog.matches_content->adapter_id == adapter &&
                   !catalog.matches_content->selected_id.empty()
               ? std::string_view(catalog.matches_content->selected_id)
               : adapter;
}
const MatchDefinition *bound_match_definition(const Catalog &catalog, std::string_view adapter) {
    return match_definition(catalog, bound_match_id(catalog, adapter));
}
void select_match_rules(Catalog &catalog, std::string_view rules, std::string_view adapter) {
    const auto selected = rules.empty() ? adapter : rules;
    const auto *definition = match_definition(catalog, selected);
    const auto *physical = match_definition(catalog, adapter);
    if (!definition) {
        if (rules.empty() && !physical)
            return;
        throw std::runtime_error("Selected match rules are unavailable: " + std::string(selected));
    }
    if (!physical || definition->control.teams != physical->control.teams ||
        definition->control.sites != physical->control.sites ||
        definition->capabilities.size() != physical->capabilities.size() ||
        std::ranges::any_of(physical->capabilities,
                            [&](const auto &capability) { return !definition->has(capability); }))
        throw std::runtime_error("Selected rules do not match the physical adapter capabilities: " +
                                 std::string(selected));
    auto bound = std::make_shared<MatchesContent>(*catalog.matches_content);
    if (bound->selected_id.empty())
        bound->unbound_fingerprint = catalog.fingerprint;
    bound->adapter_id = adapter;
    bound->selected_id = selected;
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto &field : {std::string_view(bound->unbound_fingerprint), adapter, selected}) {
        for (const unsigned char byte : field) {
            hash ^= byte;
            hash *= 1099511628211ULL;
        }
        hash ^= 0;
        hash *= 1099511628211ULL;
    }
    std::ostringstream fingerprint;
    fingerprint << std::hex << std::setfill('0') << std::setw(16) << hash;
    catalog.fingerprint = fingerprint.str();
    catalog.matches_content = std::move(bound);
}
double match_number(const Catalog &catalog, std::string_view id, std::string_view key, double fallback) {
    const auto *definition = bound_match_definition(catalog, id);
    return definition ? definition->number(key, fallback) : fallback;
}
MatchTick match_ticks(const Catalog &catalog, std::string_view id, std::string_view key, MatchTick fallback) {
    const double value = match_number(catalog, id, key, double(fallback));
    if (value < 0 || value != std::floor(value))
        throw std::runtime_error("Match tick tuning must be a nonnegative integer");
    return static_cast<MatchTick>(value);
}
std::string_view match_label(const Catalog &catalog, std::string_view id, std::string_view key,
                             std::string_view fallback) {
    const auto *definition = bound_match_definition(catalog, id);
    if (!definition)
        return fallback;
    const auto found = definition->labels.find(key);
    return found == definition->labels.end() ? fallback : std::string_view(found->second);
}
double match_table(const Catalog &catalog, std::string_view id, std::string_view key, std::size_t index,
                   double fallback) {
    const auto *definition = bound_match_definition(catalog, id);
    if (!definition)
        return fallback;
    const auto found = definition->tables.find(key);
    return found == definition->tables.end() || index >= found->second.size() ? fallback
                                                                              : found->second[index];
}
bool match_slot(const Catalog &catalog, std::string_view id, std::string_view key, std::size_t slot,
                bool fallback) {
    const auto *definition = bound_match_definition(catalog, id);
    if (!definition)
        return fallback;
    const auto found = definition->tables.find(key);
    return found == definition->tables.end()
               ? fallback
               : std::ranges::find(found->second, double(slot)) != found->second.end();
}
} // namespace curved
