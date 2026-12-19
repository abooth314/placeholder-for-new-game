#include "ui/console.hpp"
#include "ui/ref_id.hpp"
#include "ai/combat_learner.hpp"
#include "sim/combat_drill.hpp"
#include "view/actor_spectator.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <numbers>
#include <sstream>
#include <string_view>
#include <utility>

namespace curved {
namespace {
struct Command {
    std::string_view name, aliases, syntax, detail;
    bool targeted = false;
};
constexpr Command commands[] = {
    {"help", "?|commands", "help [command]", "List native commands or explain one command."},
    {"clear", "cls", "clear", "Clear output, retaining history."},
    {"close", "", "close", "Close the console and return input to play."},
    {"coc", "", "coc [destination]", "List destinations or enter one from the menu or a running battlefield."},
    {"restart", "", "restart", "Start a fresh match on the current battlefield."},
    {"arena", "", "arena alternate [on|off]",
     "Alternate whole Learn vs Learn and Scripted vs Learn rounds, or read the current status."},
    {"qqq", "quit|exit", "qqq", "Request a normal application shutdown."},
    {"stats", "status|state", "stats", "Read native ticks, actor/projectile budgets, AI and combat state."},
    {"sgtm", "", "sgtm <speed>", "Set simulation speed from 0.5x to 4x, or up to 20x in the AI Test Cell."},
    {"var", "vars|getvar|setvar", "var [name [value]]", "List, read or write exposed runtime settings."},
    {"av", "actorvalues", "av [value]", "List native values, units and write policies."},
    {"catalog", "defs|units", "catalog [units|factions|maps|attacks] [text]",
     "Inspect loaded definitions; units also accepts BaseId or quoted display name."},
    {"lookup", "findbase", "lookup <text>",
     "Search discoverable unit BaseIds and names, at most 60 results."},
    {"refs", "list", "refs [actors|fortresses|props|all] [1..160]",
     "List lifetime-valid references, default all / 32."},
    {"search", "find", "search <text>",
     "Find world names, BaseIds or decimal/0x RefIds; quote multiword text."},
    {"ref", "prid|select", "ref [RefId|player|selected|none]",
     "Show, select or clear selection. RefIds are decimal or 0x hexadecimal; zero is invalid."},
    {"inspect", "i|dump", "inspect [target]", "Read native identity, health, position and actor values.",
     true},
    {"player", "pilot", "player", "Inspect the actor currently possessed, ignoring selection."},
    {"getbase", "baseid", "getbase [target]", "Read instance RefId and definition BaseId.", true},
    {"getfaction", "", "getfaction [target]", "Read the native faction when the object has one.", true},
    {"getarmor", "", "getarmor [target]", "Read the armor class used in combat.", true},
    {"setarmor", "", "setarmor <unarmored|light|medium|heavy|fortified> [target]",
     "Change the armor class of a live actor or fortress.", true},
    {"setstealth", "", "setstealth <factor> [target]",
     "Set how easily a sneaking actor is detected. 1 is normal and lower is harder to detect.", true},
    {"getav", "getactorvalue", "getav <value> [target]",
     "Read an effective value from a native value owner.", true},
    {"getbaseav", "getbaseactorvalue", "getbaseav <value> [target]",
     "Read writable base beneath source modifiers. Current pools have no separate base.", true},
    {"getavinfo", "", "getavinfo <value> [target]", "Read base/effective values and each source modifier.",
     true},
    {"setav", "setactorvalue|forceav|forceactorvalue", "setav <value> <number> [target]",
     "Set a native base, current morale or resource pool. forceav uses the same validation.", true},
    {"modav", "modactorvalue", "modav <value> <offset> [target]",
     "Offset a native base, current morale or resource pool, preserving source modifiers.", true},
    {"damageav", "damageactorvalue", "damageav <pool> <amount> [target]",
     "Apply native pool damage. Lethal health damage kills the actor or ruins the fortress.", true},
    {"restoreav", "restoreactorvalue", "restoreav <pool> <amount> [target]",
     "Restore an existing pool up to its maximum on a living actor.", true},
    {"kill", "", "kill [target]",
     "Administrative native death/ruin bypasses god/immortal. Decorative props are not mortal.", true},
    {"punish", "", "punish [magnitude]",
     "Kill the selected RefId and penalize its learning decision. Default: twice the ordinary death penalty.", true},
    {"killall", "", "killall [anchor]",
     "Kill units hostile to player or explicit anchor faction. Without either, kill all live units. "
     "Keeps/props remain."},
    {"tai", "toggleai", "tai [on|off] [target|all]",
     "Enable/disable selected actor AI. Without selection/possession, or with all, change global AI.", true},
    {"tcai", "togglecombatai", "tcai [on|off]",
     "Enable/disable native combat globally for all factions; movement continues."},
    {"tmisspenalty", "", "tmisspenalty [on|off]",
     "Toggle learning penalties for empty melee swings, missed arrows, non-siege spell projectiles and Judgment misses."},
    {"tgm", "godmode", "tgm [on|off] [target]",
     "Toggle damage and hazardous-landing protection on the possessed actor by default.", true},
    {"tcl", "noclip", "tcl [on|off]", "Toggle collision and gravity for the possessed actor. Look up or down and move forward to change height."},
    {"tim", "immortal", "tim [on|off] [target]",
     "Toggle native survival at one health on the possessed actor by default.", true},
    {"spawn", "placeatme", "spawn <BaseId|quoted name> [faction]",
     "Spawn one unit through native definition/placement/budget checks. Default faction: player's, else 0.",
     true},
    {"possess", "", "possess [target]", "Transfer the live actor through the native controller owner.", true},
    {"release", "", "release", "Return the possessed actor to its native squad controller."},
    {"spectate", "", "spectate [target|off]", "Watch a live character from their perspective. Enter Watch mode first if playing.", true},
    {"unspectate", "", "unspectate", "Return to the battle camera."},
    {"getpos", "position", "getpos [x|y|z] [target]",
     "Read Fermi chart metres: X/Y ground parameters, Z normal height. getpos t reads raw t.", true},
    {"getposraw", "", "getposraw [t|x|y|z] [target]",
     "Read dimensionless native point components for diagnostics.", true},
    {"setpos", "", "setpos <x|y|z> <metres> [target]",
     "Write one Fermi coordinate exactly. Ignores terrain, floors and collision.", true},
    {"modpos", "", "modpos <x|y|z> <offset> [target]",
     "Add metres to one Fermi coordinate. Uses the same direct edit as setpos.", true},
    {"getangle", "", "getangle [target]", "Read native local-frame yaw in degrees.", true},
    {"getdistance", "distance", "getdistance <destination> [origin]",
     "Read ambient geodesic metres. Origin defaults to player.", true},
    {"moveto", "", "moveto <destination> [target]",
     "Request native actor teleport; terrain and body clearance still apply.", true},
    {"set", "", "set <RefId> <value> <base>",
     "Legacy base-only write. Current health/mana remain rejected; use setav for lifecycle writes."},
    {"damage", "", "damage <RefId> <amount>", "Legacy native health damage."},
    {"mod", "", "mod <RefId> <source> <value> <add> <multiply> <seconds>",
     "Add/replace one source modifier. Seconds 0 means permanent, maximum 3600."},
    {"unmod", "", "unmod <RefId> <source>", "Remove only the named modifier source."},
    {"relation", "", "relation <from> <to> <-1|0|1>",
     "Set one outgoing faction relation and invalidate incompatible plans."},
};
std::string lower(std::string_view value) {
    std::string result(value);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}
bool contains(std::string_view text, std::string_view query) {
    return lower(text).find(lower(query)) != std::string::npos;
}
const Command *definition(std::string_view name) {
    for (const auto &c : commands) {
        if (c.name == name)
            return &c;
        std::size_t begin = 0;
        while (begin < c.aliases.size()) {
            const auto end = c.aliases.find('|', begin);
            if (c.aliases.substr(begin, end == std::string_view::npos ? end : end - begin) == name)
                return &c;
            if (end == std::string_view::npos)
                break;
            begin = end + 1;
        }
    }
    return nullptr;
}
bool available(const Command &command, const ConsolePolicy &policy) {
    if (command.name == "arena")
        return static_cast<bool>(policy.arena_alternate);
    return !policy.fixed_roster || (command.name != "spawn" && command.name != "relation");
}
bool global_command(const Command &command) {
    return command.name == "help" || command.name == "clear" || command.name == "close" || command.name == "qqq" ||
           command.name == "coc";
}
// Quoted fragments concatenate, so "0x123".getav has the ordinary prefix syntax.
bool tokenize(std::string_view command, std::vector<std::string> &tokens, bool partial = false) {
    if (command.size() > 1024)
        return false;
    std::string token;
    char quote = 0;
    bool started = false;
    for (std::size_t i = 0; i < command.size(); ++i) {
        const char c = command[i];
        if (static_cast<unsigned char>(c) < 32 && !std::isspace(static_cast<unsigned char>(c)))
            return false;
        if (quote) {
            if (c == quote)
                quote = 0;
            else if (c == '\\' && i + 1 < command.size() &&
                     (command[i + 1] == quote || command[i + 1] == '\\'))
                token += command[++i];
            else
                token += c;
        } else if (c == '"' || c == '\'') {
            quote = c;
            started = true;
        } else if (std::isspace(static_cast<unsigned char>(c))) {
            if (started) {
                tokens.push_back(std::move(token));
                token.clear();
                started = false;
            }
        } else {
            token += c;
            started = true;
        }
        if (tokens.size() > 16)
            return false;
    }
    if (quote && !partial)
        return false;
    if (started)
        tokens.push_back(std::move(token));
    return tokens.size() <= 16;
}
bool number(std::string_view token, double &result) {
    if (!token.empty() && token.front() == '+') {
        token.remove_prefix(1);
        if (!token.empty() && (token.front() == '+' || token.front() == '-'))
            return false;
    }
    if (token.empty())
        return false;
    const auto p = std::from_chars(token.data(), token.data() + token.size(), result);
    return p.ec == std::errc{} && p.ptr == token.data() + token.size() && std::isfinite(result);
}
bool integer(std::string_view token, int &result) {
    const auto p = std::from_chars(token.data(), token.data() + token.size(), result);
    return !token.empty() && p.ec == std::errc{} && p.ptr == token.data() + token.size();
}
std::optional<bool> on_off(std::string_view token) {
    const auto option = lower(token);
    if (option == "on" || option == "1")
        return true;
    if (option == "off" || option == "0")
        return false;
    return {};
}
ConsoleVariable world_switch(std::string_view name, std::string_view help, bool World::*member) {
    return {name, help,
            [member](const World &world) { return std::string(world.*member ? "on" : "off"); },
            [member](World &world, std::string_view text) {
                if (const auto value = on_off(text)) {
                    world.*member = *value;
                    return true;
                }
                return false;
            }};
}
const std::array world_variables{
    world_switch("simulation.ai", "Global native AI, on or off", &World::ai),
    world_switch("simulation.combat", "Global native combat, on or off", &World::combat),
    world_switch("combat_ai.miss_penalty", "Adaptive combat miss penalty, on or off", &World::combat_miss_penalty)};
bool target_word(std::string_view word) {
    RefId ref;
    return lower(word) == "player" || lower(word) == "selected" || parse_ref_id(word, ref);
}
std::string decimal(double n) {
    std::ostringstream out;
    out << std::setprecision(8) << n;
    return out.str();
}
std::string coordinate(double n) {
    std::ostringstream out;
    out << std::setprecision(12) << n;
    return out.str();
}
ConsoleResult ok(std::string text, Handle selection = {}, bool changed = false) {
    ConsoleResult result{true, std::move(text), selection};
    result.selection_changed = changed;
    return result;
}
ConsoleResult error(std::string text) {
    return {false, std::move(text), {}};
}
Handle target(const World &w, std::string_view token, Handle selected) {
    Handle h;
    if (lower(token) == "player")
        h = w.possessed();
    else if (lower(token) == "selected")
        h = selected;
    else {
        RefId ref;
        if (parse_ref_id(token, ref))
            h = w.resolve_object(ref);
    }
    return h && w.object(h) ? h : Handle{};
}
std::optional<Value> value_id(std::string_view token) {
    auto n = lower(token);
    if (auto v = ActorValues::resolve(n))
        return v;
    if (n == "health" || n == "hp")
        return Value::HealthCurrent;
    if (n == "maxhealth" || n == "maxhp")
        return Value::MaxHealth;
    if (n == "mana" || n == "magicka")
        return Value::ManaCurrent;
    if (n == "maxmana" || n == "maxmagicka")
        return Value::MaxMana;
    if (n == "manarate" || n == "manaregen" || n == "magickarate")
        return Value::ManaRegen;
    if (n == "stamina")
        return Value::StaminaCurrent;
    if (n == "maxstamina")
        return Value::MaxStamina;
    if (n == "staminarate" || n == "staminaregen")
        return Value::StaminaRegen;
    for (const auto resource : class_resource_pools) {
        const auto &pool = pool_values[static_cast<unsigned>(resource)];
        if (ActorValues::name(pool.current).starts_with(n + "."))
            return pool.current;
    }
    if (n == "speed" || n == "speedmult" || n == "maxspeed")
        return Value::MoveSpeed;
    if (n == "damagemult" || n == "damagemultiplier")
        return Value::DamageMultiplier;
    if (n == "cooldownmult")
        return Value::CooldownMultiplier;
    if (n == "healmult")
        return Value::HealMultiplier;
    if (n == "morale")
        return Value::Morale;
    if (n == "velocity")
        return Value::CurrentVelocity;
    if (n == "stealth")
        return Value::StealthDetectability;
    return {};
}
std::string value_policy(Value v) {
    if (v == Value::HealthCurrent)
        return "hit points; 0..maxhealth; setav/damageav/restoreav use native death/healing";
    if (v == Value::ManaCurrent)
        return "mana points; 0..maxmana; optional pool; native spending/restoration";
    if (v == Value::StaminaCurrent)
        return "stamina points; 0..stamina.max; used by sprint; setav/damageav/restoreav";
    if (ActorValues::current_pool(v))
        return "points; 0..effective pool maximum; setav/damageav/restoreav";
    if (v == Value::CurrentVelocity)
        return "read only; actual movement measured in metres/s";
    const auto [low, high] = ActorValues::range(v);
    const auto range = decimal(low) + ".." + decimal(high);
    switch (v) {
    case Value::MaxHealth: return "hit points; base " + range + "; raising maximum preserves current health";
    case Value::MaxMana: return "mana points; base " + range + "; requires an authored mana pool";
    case Value::ManaRegen: return "mana points/s; base " + range + "; requires an authored mana pool";
    case Value::MaxStamina: return "stamina points; base " + range + "; zero disables sprinting";
    case Value::StaminaRegen:
    case Value::SprintDrain: return "stamina points/s; base " + range;
    case Value::MaxRage:
    case Value::MaxFocus:
    case Value::MaxEnergy: return "points; base " + range + "; requires an authored pool";
    case Value::RageRegen:
    case Value::FocusRegen:
    case Value::EnergyRegen: return "points/s; base " + range + "; negative rates drain the pool";
    case Value::RagePerMeleeHit: return "Rage points per damaging primary melee hit on a hostile; base " + range;
    case Value::MoveSpeed: return "metres/s; base " + range + "; speedmult aliases this absolute native speed";
    case Value::JumpSpeed: return "metres/s upward; base " + range + "; requires jump capability";
    case Value::Morale: return "current morale " + range + "; tactical plans update it over time";
    case Value::MoraleBias: return "persistent morale adjustment; base " + range;
    case Value::HealthRegen: return "fraction of maximum health per second; base " + range;
    case Value::StealthDetectability: return "factor " + range + "; scales noise, visual suspicion or battleground detection range";
    default: return "factor; base " + range + "; native base plus source-owned modifiers";
    }
}
const char *kind_name(ObjectKind kind) {
    return kind == ObjectKind::Actor ? "actor" : kind == ObjectKind::Fortress ? "fortress" : "prop";
}
std::string summary(const ObjectInfo &o) {
    return format_ref_id(o.handle.ref) + " | " + kind_name(o.kind) + " | " + o.name + " | " + o.base;
}
std::vector<ObjectInfo> live_objects(const World &w) {
    std::vector<ObjectInfo> result;
    auto add = [&](Handle h) {
        if (auto o = w.object(h))
            result.push_back(*o);
    };
    for (auto h : w.actors())
        add(h);
    for (const auto &f : w.fortresses())
        add(f.handle);
    for (const auto &o : w.objects())
        add(o.handle);
    return result;
}
std::string inspect(const World &w, Handle h) {
    const auto o = *w.object(h);
    auto text =
        summary(o) + "\ngeneration " + std::to_string(h.generation) + " epoch " + std::to_string(h.epoch);
    if (o.kind != ObjectKind::Prop)
        text += " | faction " + std::to_string(o.faction) + " | health " + decimal(o.health) + "/" +
                decimal(o.max_health);
    else
        text += "\nDecorative positioned prop; no health, mana, AI or actor controller.";
    if (auto a = w.inspect(h)) {
        text += "\ncontroller " + std::string(a->controller == Controller::Player ? "player" : "squad AI") +
                " | AI " + (w.ai_enabled(h) ? "on" : "off") + " | god " + (w.god(h) ? "on" : "off") +
                " | immortal " + (w.immortal(h) ? "on" : "off") + "\nspeed " +
                decimal(a->values.effective(Value::MoveSpeed)) + " m/s";
        if (a->values.has_mana())
            text += " | mana " + decimal(a->values.effective(Value::ManaCurrent)) + "/" +
                    decimal(a->values.effective(Value::MaxMana)) + " | regeneration " +
                    decimal(a->values.effective(Value::ManaRegen)) + "/s";
        else
            text += " | mana: no pool";
        for (const auto resource : class_resource_pools) {
            const auto &pool = pool_values[static_cast<unsigned>(resource)];
            if (const double maximum = a->values.effective(pool.capacity); maximum > 0) {
                const auto name = ActorValues::name(pool.current);
                text += " | " + std::string(name.substr(0, name.find('.'))) + " " +
                        decimal(a->values.effective(pool.current)) + "/" + decimal(maximum) + " | regeneration " +
                        decimal(a->values.effective(pool.regen)) + "/s";
            }
        }
    }
    const auto coordinates = w.terrain().space().fermi(o.position);
    text += "\nPosition X=" + coordinate(coordinates[0]) + " Y=" + coordinate(coordinates[1]) +
            " Z=" + coordinate(coordinates[2]) + " m (Fermi ground X/Y, normal Z)";
    const auto &space = w.terrain().space();
    const auto label = space.flat() ? "\nE3 P=(" : space.spherical() ? "\nS3 P=(" : "\nH3 P=(";
    return text + label + decimal(o.position.t) + ", " + decimal(o.position.x) + ", " +
           decimal(o.position.y) + ", " + decimal(o.position.z) + ")";
}
std::string unit_base(const World &w, std::string_view name) {
    std::string result;
    for (const auto &[id, def] : w.catalog().units) {
        if (lower(id) == lower(name))
            return id;
        if (lower(def.name) == lower(name)) {
            if (!result.empty())
                return {};
            result = id;
        }
    }
    return result;
}
} // namespace

Handle resolve_positioned(const World &world, RefId ref) {
    return world.resolve_object(ref);
}
static ConsoleResult execute_world_console(World &w, std::vector<std::string> args, Handle selected,
                                           const ConsolePolicy &policy) {
    auto word = lower(args.front());
    bool prefixed = false;
    Handle explicit_target;
    const auto dot = word.find('.');
    if (dot != std::string::npos && target_word(word.substr(0, dot))) {
        prefixed = true;
        explicit_target = target(w, word.substr(0, dot), selected);
        if (!explicit_target)
            return error(
                "Prefix has no live target. player follows current possession; refs lists current RefIds.");
        word.erase(0, dot + 1);
    }
    const auto *cmd = definition(word);
    if (!cmd)
        return error("Unknown command. Type help or use Tab for native suggestions.");
    if (!available(*cmd, policy))
        return error(cmd->name == "arena" ? "Open an Arena to alternate matchups."
                                          : "This match uses fixed team rosters and faction relations.");
    if (prefixed && !cmd->targeted)
        return error("Shared command does not accept a player/RefId prefix. " + std::string(cmd->syntax));
    const std::string verb(cmd->name);
    args.erase(args.begin());
    auto syntax = [&]() { return error("Expected: " + std::string(cmd->syntax)); };
    if (verb == "arena") {
        if (args.empty() || args.size() > 2 || lower(args.front()) != "alternate")
            return syntax();
        if (args.size() == 1)
            return policy.arena_alternate(ArenaAlternateAction::Status);
        const auto choice = lower(args[1]);
        if (choice == "on" || choice == "off")
            return policy.arena_alternate(choice == "on" ? ArenaAlternateAction::On : ArenaAlternateAction::Off);
        return syntax();
    }
    if (verb == "restart") {
        if (!args.empty())
            return syntax();
        auto result = ok("Match restart requested.");
        result.close = true;
        result.restart = true;
        return result;
    }
    // Optional positional target goes last; target-first AV syntax also works.
    auto with_target = [&](std::size_t required, bool player_default = false) -> Handle {
        if (prefixed)
            return args.size() == required ? explicit_target : Handle{};
        if (args.size() == required + 1) {
            const auto index = required > 0 && target_word(args.front()) ? 0 : required;
            auto h = target(w, args[index], selected);
            args.erase(args.begin() + static_cast<std::ptrdiff_t>(index));
            return h;
        }
        if (args.size() != required)
            return {};
        return target(w, player_default ? "player" : selected ? "selected" : "player", selected);
    };
    auto no_target = [&]() {
        return error("No live target or malformed target syntax. Click/select an object, use ref <decimal or "
                     "0x RefId>, or possess an actor. " +
                     std::string(cmd->syntax));
    };
    if (verb == "stats") {
        if (!args.empty())
            return syntax();
        return ok(
            "Tick " + std::to_string(w.stats().ticks) + " | population " + std::to_string(w.population()) +
            "/" + std::to_string(w.population_limit) + " | projectiles " +
            std::to_string(w.projectiles().size()) + " | props " + std::to_string(w.objects().size()) +
            " | Lua errors " + std::to_string(w.stats().lua_errors) + "\nAI " + (w.ai ? "on" : "off") +
            " | combat " + (w.combat ? "on" : "off") + " | actor/projectile drops " +
            std::to_string(w.stats().actor_overflow) + "/" + std::to_string(w.stats().projectile_overflow));
    }
    if (verb == "sgtm") {
        double n;
        if (args.size() != 1 || !number(args[0], n) || n < .5 ||
            n > (w.combat_drill() ? ai_test_max_speed : 4.))
            return syntax();
        auto r = ok("Simulation speed requested: " + decimal(n) + "x");
        r.speed = n;
        return r;
    }
    if (verb == "var") {
        if (args.size() > 2)
            return syntax();
        const auto name = args.empty() ? std::string{} : lower(args[0]);
        std::string list;
        for (const auto variables : {std::span<const ConsoleVariable>{world_variables}, policy.variables})
            for (const auto &variable : variables) {
                if (args.empty()) {
                    list += std::string(variable.name) + " = " + variable.read(w) + " | " +
                            std::string(variable.help) + '\n';
                } else if (variable.name == name) {
                    if (args.size() == 2 && (!variable.write || !variable.write(w, args[1])))
                        return error("Value rejected. " + std::string(variable.help));
                    return ok(name + " = " + variable.read(w));
                }
            }
        return args.empty() ? ok(std::move(list)) : error("Unknown runtime variable. Type var to list variables.");
    }
    if (verb == "setstealth") {
        double factor;
        if (args.empty() || args.size() > (prefixed ? 1U : 2U) || !number(args[0], factor))
            return syntax();
        const auto h = prefixed ? explicit_target
                      : args.size() == 2 ? target(w, args[1], selected)
                                         : target(w, selected ? "selected" : "player", selected);
        if (!h)
            return no_target();
        if (!w.set_actor_value(h, Value::StealthDetectability, factor))
            return error(value_policy(Value::StealthDetectability));
        return ok("stealth.detectability = " + decimal(w.object_values(h)->effective(Value::StealthDetectability)));
    }
    if (verb == "av") {
        if (args.size() > 1)
            return syntax();
        if (args.size() == 1) {
            auto v = value_id(args[0]);
            return v ? ok(std::string(ActorValues::name(*v)) + " | " + value_policy(*v))
                     : error("Unknown native value. Use av.");
        }
        std::string text;
        for (unsigned i = 0; i < static_cast<unsigned>(Value::Count); ++i) {
            const auto v = static_cast<Value>(i);
            text += std::string(ActorValues::name(v)) + " | " + value_policy(v) + '\n';
        }
        return ok(text + "Aliases: health/hp, maxhealth/maxhp, mana/magicka, maxmana, manarate, "
                         "stamina, maxstamina, staminarate, speed/speedmult (metres/s), damagemult, cooldownmult, healmult.");
    }
    if (verb == "catalog" || verb == "lookup") {
        if (args.size() > 2 || (verb == "lookup" && args.size() != 1))
            return syntax();
        std::string category = "units", query;
        if (verb == "lookup")
            query = args[0];
        else if (!args.empty()) {
            const auto first = lower(args[0]);
            if (first == "units" || first == "actors" || first == "factions" || first == "maps" ||
                first == "attacks") {
                category = first == "actors" ? "units" : first;
                if (args.size() == 2)
                    query = args[1];
            } else if (args.size() == 1)
                query = args[0];
            else
                return syntax();
        }
        std::string text;
        unsigned count = 0;
        auto add = [&](const std::string &id, const std::string &name, const std::string &detail = "") {
            if (count < 60 && (contains(id, query) || contains(name, query))) {
                text += id + " : " + name + detail + '\n';
                ++count;
            }
        };
        if (category == "units")
            for (const auto &[id, u] : w.catalog().units)
                if (u.discover)
                    add(id, u.name,
                        " | health " + decimal(u.health) + " | speed " + decimal(u.speed) + " m/s | " +
                            (u.spawn ? "spawnable" : "spawn restricted"));
        if (category == "factions")
            for (std::size_t i = 0; i < w.catalog().factions.size(); ++i) {
                const auto &f = w.catalog().factions[i];
                add(f.id, f.name, " | faction " + std::to_string(i));
            }
        if (category == "maps")
            for (const auto &m : w.catalog().maps)
                add(m.id, m.name);
        if (category == "attacks")
            for (const auto &[id, a] : w.catalog().attacks)
                add(id, (a.mode == AttackMode::None ? std::string("unarmed")
                           : a.mode == AttackMode::Heal ? std::string("heal")
                                                    : std::string(damage_types[static_cast<std::size_t>(a.damage_type)])) +
                            " " + decimal(a.damage) + " | range " + decimal(a.range) + " m");
        return ok(text.empty() ? "No matching loaded definitions."
                               : text + "Shown " + std::to_string(count) + " (limit 60).");
    }
    if (verb == "refs" || verb == "search") {
        int limit = verb == "search" ? 60 : 32;
        std::string kind = "all", query;
        if (verb == "search") {
            if (args.size() != 1 || args[0].empty())
                return syntax();
            query = args[0];
        } else {
            if (args.size() > 2)
                return syntax();
            if (!args.empty() && !integer(args[0], limit)) {
                kind = lower(args[0]);
                if (kind != "actors" && kind != "fortresses" && kind != "props" && kind != "all")
                    return syntax();
                if (args.size() == 2 && !integer(args[1], limit))
                    return syntax();
            } else if (args.size() == 2)
                return syntax();
            if (limit < 1 || limit > 160)
                return syntax();
        }
        std::string text;
        unsigned count = 0, matches = 0;
        for (const auto &o : live_objects(w)) {
            const auto k = o.kind == ObjectKind::Actor      ? "actors"
                           : o.kind == ObjectKind::Fortress ? "fortresses"
                                                            : "props";
            const auto row = summary(o);
            if ((kind == "all" || kind == k) &&
                (contains(row, query) || contains(std::to_string(o.handle.ref), query))) {
                ++matches;
                if (count++ < static_cast<unsigned>(limit))
                    text += row + '\n';
            }
        }
        return ok(text + "Shown " + std::to_string(std::min(matches, static_cast<unsigned>(limit))) + " / " +
                  std::to_string(matches) + " matching native objects.");
    }
    if (verb == "ref") {
        if (args.size() > 1)
            return syntax();
        if (args.empty())
            return selected && w.object(selected) ? ok("Selected " + summary(*w.object(selected)), selected)
                                                  : ok("No live selection. Click an object or ref <RefId>.");
        if (lower(args[0]) == "none")
            return ok("Selection cleared", {}, true);
        auto h = target(w, args[0], selected);
        return h ? ok("Selected " + summary(*w.object(h)), h, true)
                 : error("Unknown/stale RefId or unavailable player/selection. Zero is not a RefId.");
    }
    if (verb == "player" || verb == "inspect" || verb == "getbase" || verb == "getfaction" ||
        verb == "getangle") {
        if (verb == "player" && !args.empty())
            return syntax();
        auto h = with_target(0, verb == "player");
        if (!h)
            return no_target();
        const auto o = *w.object(h);
        if (verb == "getbase")
            return ok(summary(o));
        if (verb == "getfaction") {
            if (o.faction < 0)
                return ok("Unaffiliated");
            return ok("Faction " + std::to_string(o.faction) + " | " + w.catalog().factions.at(o.faction).id);
        }
        if (verb == "getangle")
            return ok("Local-frame yaw " + decimal(o.yaw * 180 / std::numbers::pi) + " degrees");
        return ok(inspect(w, h));
    }
    if (verb == "release") {
        if (!args.empty())
            return syntax();
        if (policy.release)
            policy.release();
        else
            w.release();
        return ok("Returned possessed actor to squad AI");
    }
    if (verb == "unspectate" || (verb == "spectate" && !prefixed && args.size() == 1 && lower(args[0]) == "off")) {
        if (verb == "unspectate" && !args.empty())
            return syntax();
        auto result = ok("Returned to the battle camera");
        result.spectate = Handle{};
        result.close = true;
        return result;
    }
    if (verb == "spectate") {
        if (w.possessed() || w.player_respawning() || (policy.can_spectate && !policy.can_spectate()))
            return error("Enter Watch mode before spectating a character.");
        const auto h = with_target(0);
        if (!spectatable_actor(w, h))
            return error("Select a live character or enter spectate <RefId>.");
        auto result = ok("Spectating " + summary(*w.object(h)), h, true);
        result.spectate = h;
        result.close = true;
        return result;
    }
    if (verb == "punish") {
        if (args.size() > 1)
            return syntax();
        double amount = 2. * combat_ai::death_penalty;
        if (!args.empty() && (!number(args[0], amount) || std::abs(amount) > combat_ai::max_combat_reward ||
                              static_cast<float>(std::abs(amount)) <= 0))
            return error("Enter a nonzero reward magnitude up to " + decimal(combat_ai::max_combat_reward) + ".");
        const auto h = prefixed ? explicit_target : selected;
        const auto magnitude = static_cast<float>(std::abs(amount));
        if (!h)
            return error("Select a mortal RefId or use <RefId>.punish.");
        const auto result = w.punish(h, magnitude);
        if (result == World::PunishResult::Invalid)
            return error("Punish requires a live actor or intact fortress.");
        const auto killed = "Killed " + format_ref_id(h.ref);
        return result == World::PunishResult::Penalized
            ? ok(killed + " | learning reward " + decimal(-magnitude))
            : ok(killed + " | no active learning decision");
    }
    if (verb == "possess" || verb == "kill") {
        auto h = with_target(0);
        if (!h)
            return no_target();
        if (verb == "possess") {
            if (policy.possess ? policy.possess(h) : w.possess(h))
                return ok("Possessed " + summary(*w.object(h)), h, true);
            return error(policy.possess ? "Choose a live field soldier in a running match."
                                        : "Object has no supported actor controller.");
        }
        if (!w.object_values(h))
            return error(
                "Decorative props have no health/death lifecycle. kill supports actors and fortresses.");
        return w.kill(h) ? ok("Native death/ruin applied to " + format_ref_id(h.ref))
                         : error("Kill rejected by native lifecycle/protection; ruined fortresses cannot be "
                                 "killed again.");
    }
    if (verb == "killall") {
        if (args.size() > 1)
            return syntax();
        Handle anchor;
        if (!args.empty()) {
            anchor = target(w, args[0], selected);
            if (!anchor || w.object(anchor)->faction < 0)
                return error("killall anchor must be a live positioned object with a native faction.");
        }
        return ok("Native killall applied to " + std::to_string(w.kill_all(anchor)) +
                  " units; faction/lifecycle protections apply.");
    }
    if (verb == "getarmor" || verb == "setarmor") {
        const auto h = with_target(verb == "getarmor" ? 0 : 1);
        if (!h)
            return no_target();
        if (verb == "setarmor") {
            const auto type = combat_type<ArmorType>(lower(args[0]), armor_types);
            if (!type || !w.set_armor(h, *type))
                return error("setarmor requires a live combat target and a listed armor class. See help setarmor.");
        }
        if (const auto armor = w.armor(h))
            return ok("Armor: " + std::string(armor_types[static_cast<std::size_t>(*armor)]));
        return error("This object has no combat armor.");
    }
    if (verb == "getav" || verb == "getbaseav" || verb == "getavinfo" || verb == "setav" || verb == "modav" ||
        verb == "damageav" || verb == "restoreav") {
        const bool read = verb == "getav" || verb == "getbaseav" || verb == "getavinfo";
        auto h = with_target(read ? 1 : 2);
        if (!h)
            return no_target();
        auto v = value_id(args[0]);
        if (!v)
            return error("Unknown native actor value. Type av for names and aliases.");
        const auto *values = w.object_values(h);
        if (!values)
            return error("Choose an object with native values, such as an actor or fortress.");
        const auto name = std::string(ActorValues::name(*v));
        if (!values->supports(*v))
            return error("This target has no " + name.substr(0, name.find('.')) + " pool.");
        if (read) {
            if (verb == "getbaseav" && !ActorValues::writable(*v))
                return error(
                    "Current/read-only value has no separate writable base. Use getav or getavinfo.");
            auto text =
                name + " = " + decimal(verb == "getbaseav" ? values->base(*v) : values->effective(*v));
            if (verb == "getavinfo") {
                text += "\n" + value_policy(*v);
                if (ActorValues::writable(*v))
                    text += "\nbase = " + decimal(values->base(*v));
                for (const auto &m : values->modifiers())
                    if (m.value == *v)
                        text += "\n" + m.source + " | add " + decimal(m.additive) + " | multiply " +
                                decimal(m.multiplier) + " | expiry tick " + std::to_string(m.expires);
            }
            if (*v == Value::MoveSpeed)
                text += " m/s (speedmult is an absolute-speed alias)";
            return ok(text);
        }
        double n;
        if (!number(args[1], n))
            return error("Expected one finite number with no trailing characters.");
        bool accepted;
        if (verb == "damageav" || verb == "restoreav") {
            if (!ActorValues::current_pool(*v) || n < 0 || n > ActorValues::max_pool_change)
                return error("damageav/restoreav require a pool and an amount from 0 to " +
                             decimal(ActorValues::max_pool_change) + ".");
            accepted = verb == "damageav" ? w.damage_value(h, *v, n) : w.restore_value(h, *v, n);
        } else {
            if (verb == "modav")
                n += ActorValues::writable(*v) ? values->base(*v) : values->effective(*v);
            accepted = std::isfinite(n) && w.set_actor_value(h, *v, n);
        }
        if (!accepted)
            return error("Native value/lifecycle rejected write: read-only value, range, protection or stale "
                         "target. av <value> explains policy.");
        const auto *after = w.object_values(h);
        return ok(after
                      ? name + " = " + decimal(after->effective(*v)) + " | native " + verb + " applied"
                      : "Native health lifecycle applied; actor is dead and its RefId is stale.");
    }
    if (verb == "tgm" || verb == "tim" || verb == "tai" || verb == "tcai" || verb == "tcl" ||
        verb == "tmisspenalty") {
        std::optional<bool> requested;
        if (!args.empty()) {
            requested = on_off(args[0]);
            if (requested) {
                args.erase(args.begin());
            }
        }
        if (verb == "tcai" || verb == "tmisspenalty") {
            if (!args.empty())
                return syntax();
            auto &enabled = verb == "tcai" ? w.combat : w.combat_miss_penalty;
            enabled = requested.value_or(!enabled);
            const auto label = verb == "tcai" ? "Global native combat " : "Adaptive combat miss penalty ";
            return ok(std::string(label) + (enabled ? "on" : "off"));
        }
        if (verb == "tcl") {
            if (!args.empty())
                return syntax();
            const bool enabled = requested.value_or(!w.player_noclip());
            if (!w.set_player_noclip(enabled))
                return error("Possess a character to use tcl.");
            return ok(enabled ? "Noclip on. Look up or down and move forward to change height."
                              : "Noclip off.");
        }
        if (verb == "tai" && !prefixed &&
            ((args.empty() && !selected && !w.possessed()) ||
             (args.size() == 1 && lower(args[0]) == "all"))) {
            w.ai = requested.value_or(!w.ai);
            return ok(std::string("Global native AI ") + (w.ai ? "on" : "off"));
        }
        auto h = with_target(0, verb != "tai");
        if (!h)
            return no_target();
        const bool state = requested.value_or(!(verb == "tai"   ? w.ai_enabled(h)
                                                : verb == "tgm" ? w.god(h)
                                                                : w.immortal(h)));
        const bool accepted = verb == "tai"   ? w.set_ai(h, state)
                              : verb == "tgm" ? w.set_god(h, state)
                                              : w.set_immortal(h, state);
        return accepted ? ok(verb + " " + (state ? "on" : "off") + " for " + format_ref_id(h.ref))
                        : error(verb == "tai" ? "Choose a live actor with AI to use tai."
                                             : "Choose a live actor or fortress for damage protection.");
    }
    if (verb == "spawn") {
        if (args.empty() || args.size() > 2)
            return syntax();
        const auto base = unit_base(w, args[0]);
        if (base.empty())
            return error(
                "Unknown/ambiguous unit definition. Use catalog/lookup and an exact BaseId or quoted name.");
        auto anchor = prefixed ? explicit_target : target(w, selected ? "selected" : "player", selected);
        int faction = 0;
        if (auto player = w.inspect(w.possessed()))
            faction = player->faction;
        if (prefixed && w.object(anchor)->faction >= 0)
            faction = w.object(anchor)->faction;
        if (args.size() == 2 &&
            (!integer(args[1], faction) || !w.valid_faction(faction)))
            return syntax();
        auto h = w.spawn(base, faction,
                         anchor ? std::optional<h3::Vec>{w.object(anchor)->position} : std::nullopt);
        return h ? ok("Spawned " + base + " RefId " + format_ref_id(h.ref), h, true)
                 : error("Spawn rejected by native definition, faction, placement or population budget.");
    }
    if (verb == "getpos" || verb == "getposraw") {
        std::string axis;
        if (!args.empty() && (lower(args[0]) == "t" || lower(args[0]) == "x" || lower(args[0]) == "y" ||
                              lower(args[0]) == "z")) {
            axis = lower(args[0]);
            args.erase(args.begin());
        }
        auto h = with_target(0);
        if (!h)
            return no_target();
        const auto p = w.object(h)->position;
        const auto &space = w.terrain().space();
        if (verb == "getposraw" || axis == "t") {
            if (!axis.empty())
                return ok((space.flat() ? "Cartesian " : space.spherical() ? "Sphere " : "Hyperboloid ") + axis + " = " +
                          coordinate(axis == "t"   ? p.t
                                     : axis == "x" ? p.x
                                     : axis == "y" ? p.y
                                                   : p.z) +
                          " (dimensionless)");
            return ok(std::string(space.flat() ? "E3 P=(t " : space.spherical() ? "S3 P=(t " : "H3 P=(t ") +
                      coordinate(p.t) + ", x " + coordinate(p.x) + ", y " + coordinate(p.y) +
                      ", z " + coordinate(p.z) + ") dimensionless");
        }
        const auto coordinates = space.fermi(p);
        if (!axis.empty()) {
            const auto index = axis == "x" ? 0 : axis == "y" ? 1 : 2;
            return ok("Position " + axis + " = " + coordinate(coordinates[index]) +
                      (index == 2 ? " m (normal height)" : " m (Fermi ground parameter)"));
        }
        return ok("Position X=" + coordinate(coordinates[0]) + " Y=" + coordinate(coordinates[1]) +
                  " Z=" + coordinate(coordinates[2]) +
                  " m\nFermi ground X/Y and normal height Z. Use getdistance for ambient geodesic metres.");
    }
    if (verb == "setpos" || verb == "modpos") {
        auto h = with_target(2);
        if (!h)
            return no_target();
        const auto axis = lower(args[0]);
        if (axis != "x" && axis != "y" && axis != "z")
            return syntax();
        double value;
        if (!number(args[1], value))
            return error("Expected one finite coordinate in metres with no trailing characters.");
        const auto actor = w.inspect(h);
        if (!actor || !w.catalog().units.at(actor->base).has(Capability::Move))
            return error("Position edits require a live actor with Move capability.");
        const auto &space = w.terrain().space();
        auto coordinates = space.fermi(actor->position);
        auto &coordinate_to_edit = coordinates[axis == "x" ? 0 : axis == "y" ? 1 : 2];
        coordinate_to_edit = verb == "modpos" ? coordinate_to_edit + value : value;
        try {
            if (!w.relocate_actor(h, space.from_fermi(coordinates[0], coordinates[1], coordinates[2])))
                return error("Coordinate exceeds the map's native numerical domain.");
        } catch (const std::exception &) {
            return error("Coordinate exceeds the map's native numerical domain.");
        }
        const auto final = space.fermi(w.inspect(h)->position);
        return ok("Native " + verb + " accepted: X=" + coordinate(final[0]) + " Y=" + coordinate(final[1]) +
                  " Z=" + coordinate(final[2]) + " m");
    }
    if (verb == "getdistance" || verb == "moveto") {
        if (args.empty() || args.size() > (prefixed ? 1U : 2U))
            return syntax();
        auto destination = target(w, args[0], selected);
        auto origin = prefixed           ? explicit_target
                      : args.size() == 2 ? target(w, args[1], selected)
                                         : target(w,
                                                  verb == "getdistance" ? "player"
                                                  : selected            ? "selected"
                                                                        : "player",
                                                  selected);
        if (!origin || !destination)
            return no_target();
        const auto a = w.object(origin)->position, b = w.object(destination)->position;
        if (verb == "getdistance") {
            const auto &space = w.terrain().space();
            return ok(std::string(space.flat() ? "Ambient E3 distance " : space.spherical() ?
                                  "Ambient S3 geodesic distance " : "Ambient H3 geodesic distance ") +
                      decimal(space.dist(a, b)) + " m");
        }
        return w.teleport(origin, b)
                   ? ok("Native teleport accepted for " + format_ref_id(origin.ref))
                   : error("Native teleport rejected: actor required, illegal terrain or body clearance.");
    }
    if (verb == "relation") {
        int from, to, value;
        if (args.size() != 3 || !integer(args[0], from) || !integer(args[1], to) ||
            !integer(args[2], value) || !w.set_relation(from, to, value))
            return syntax();
        return ok("Outgoing native faction relation updated immediately");
    }
    // Preserved source-modifier and base-only commands.
    if (args.empty())
        return syntax();
    auto h = target(w, args[0], selected);
    if (!h || !w.object_values(h))
        return error("Legacy value commands require an actor or fortress RefId.");
    if (verb == "set") {
        double n;
        auto v = args.size() == 3 ? value_id(args[1]) : std::nullopt;
        if (!v || !ActorValues::writable(*v))
            return error("Legacy set accepts native base values only; current pools require setav or "
                         "damageav/restoreav.");
        if (!number(args[2], n) || !w.set_value(h, *v, n))
            return error("Base write rejected: finite native range, optional resource policy or lifetime.");
        return ok("Native base value updated");
    }
    if (verb == "damage") {
        double n;
        if (args.size() != 2 || !number(args[1], n) || !w.damage_value(h, Value::HealthCurrent, n))
            return syntax();
        return ok("Native damage lifecycle applied");
    }
    if (verb == "mod") {
        double add, multiply, seconds;
        if (args.size() != 6 || !number(args[3], add) || !number(args[4], multiply) ||
            !number(args[5], seconds) || seconds < 0 || seconds > 3600)
            return syntax();
        auto v = value_id(args[2]);
        if (!v || !w.add_modifier(h, {args[1], *v, add, multiply,
                                      seconds == 0 ? 0
                                                   : w.stats().ticks + static_cast<std::uint64_t>(std::ceil(
                                                                           seconds / limits::step))}))
            return error(
                "Modifier rejected by native value, source, terms, optional resource or capacity policy.");
        return ok("Source-owned native modifier applied");
    }
    if (verb == "unmod") {
        if (args.size() != 2 || !w.remove_modifier(h, args[1]))
            return syntax();
        return ok("Only the named native modifier source removed");
    }
    return syntax();
}

ConsoleResult execute_console(World *world, const std::string &command, Handle selected, const ConsolePolicy &policy) {
    std::vector<std::string> args;
    if (!tokenize(command, args))
        return error("Malformed quotes/control characters, or input exceeds 1024 characters / 16 arguments.");
    if (args.empty())
        return ok({});
    const auto *cmd = definition(lower(args[0]));
    if (!cmd || !global_command(*cmd)) {
        if (world)
            return execute_world_console(*world, std::move(args), selected, policy);
        return error(cmd || args[0].find('.') != std::string::npos
                         ? "Open a battlefield to use world commands."
                         : "Unknown command. Type help or use Tab for native suggestions.");
    }
    const auto verb = cmd->name;
    if (verb == "coc") {
        if (args.size() > 2)
            return error("Expected: " + std::string(cmd->syntax));
        if (args.size() == 1) {
            std::string result = "Destinations";
            for (const auto &location : policy.destinations)
                result += "\n" + location;
            return ok(std::move(result));
        }
        const auto name = lower(args[1]);
        const auto found = std::find(policy.destinations.begin(), policy.destinations.end(), name);
        if (found == policy.destinations.end())
            return error("Unknown destination. Type coc to list the available locations.");
        auto result = ok("Entering " + *found);
        result.destination = *found;
        result.close = true;
        return result;
    }
    if (verb == "help") {
        if (args.size() > 2)
            return error("Expected: " + std::string(cmd->syntax));
        if (args.size() == 2) {
            const auto *c = definition(lower(args[1]));
            if (!c || !(world ? available(*c, policy) : global_command(*c)))
                return error("No native help for that command in this mode.");
            return ok(std::string(c->syntax) + "\n" + std::string(c->detail) +
                      (c->aliases.empty() ? "" : "\nAliases: " + std::string(c->aliases)) +
                      (c->name == "punish" ? "\nTarget: selected RefId, or <RefId>.punish." :
                       c->targeted ? "\nTarget: selection, then player, unless stated. player.command / "
                                     "RefId.command override selection."
                                   : ""));
        }
        std::string text = world
            ? "Click a world object to select it. RefIds: decimal or 0x hexadecimal. player follows possession.\n"
              "Actor commands use selection, then player; player.setav health 100 overrides selection.\n"
            : "Open a battlefield to use world commands.\n";
        for (const auto &c : commands)
            if (world ? available(c, policy) : global_command(c))
                text += std::string(c.syntax) + '\n';
        return ok(text + "help <command> explains limits. Tab completes; Up/Down history.");
    }
    if (args.size() != 1)
        return error("Expected: " + std::string(cmd->syntax));
    auto result = ok(verb == "clear" ? "Console cleared" : verb == "close" ? "Console closed" : "Normal shutdown requested");
    result.close = verb == "close";
    result.quit = verb == "qqq";
    return result;
}

ConsoleResult execute_console(World &world, const std::string &command, Handle selected, const ConsolePolicy &policy) {
    return execute_console(&world, command, selected, policy);
}

std::vector<std::string> console_suggestions(const World *world, const std::string &command, Handle selected,
                                             const ConsolePolicy &policy) {
    std::vector<std::string> words;
    if (!tokenize(command, words, true))
        return {};
    if (!command.empty() && std::isspace(static_cast<unsigned char>(command.back())))
        words.emplace_back();
    if (words.empty())
        words.emplace_back();
    std::vector<std::string> result;
    auto add = [&](const std::string &replacement) {
        if (result.size() >= 24)
            return;
        auto completed = words;
        completed.back() = replacement;
        std::string line;
        for (const auto &part : completed) {
            if (!line.empty())
                line += ' ';
            line += part.find_first_of(" \t") == std::string::npos ? part : '"' + part + '"';
        }
        if (std::find(result.begin(), result.end(), line) == result.end())
            result.push_back(std::move(line));
    };
    const auto partial = lower(words.back());
    auto offer = [&](const std::string &candidate) {
        if (lower(candidate).starts_with(partial))
            add(candidate);
    };
    auto offer_ref = [&](RefId ref) {
        const auto hex = format_ref_id(ref);
        if (lower(hex).starts_with(partial) || std::to_string(ref).starts_with(partial))
            add(hex);
    };
    if (words.size() == 1) {
        std::string prefix;
        auto name = lower(words[0]);
        const auto dot = name.find('.');
        if (dot != std::string::npos && target_word(name.substr(0, dot))) {
            prefix = words[0].substr(0, dot + 1);
            name.erase(0, dot + 1);
        }
        for (const auto &c : commands)
            if ((world ? available(c, policy) : global_command(c)) && (prefix.empty() || c.targeted) &&
                c.name.starts_with(name))
                add(prefix + std::string(c.name));
        return result;
    }
    auto verb = lower(words[0]);
    if (const auto dot = verb.find('.'); dot != std::string::npos)
        verb.erase(0, dot + 1);
    const auto *cmd = definition(verb);
    if (!cmd || !(world ? available(*cmd, policy) : global_command(*cmd)))
        return result;
    if (cmd->name == "help") {
        for (const auto &c : commands)
            if (world ? available(c, policy) : global_command(c))
                offer(std::string(c.name));
        return result;
    }
    if (cmd->name == "coc" && words.size() == 2) {
        for (const auto &location : policy.destinations)
            offer(location);
        return result;
    }
    if (!world)
        return result;
    const auto &w = *world;
    if (cmd->name == "arena" && words.size() == 2) {
        offer("alternate");
    } else if (cmd->name == "arena" && words.size() == 3 && lower(words[1]) == "alternate") {
        offer("on");
        offer("off");
    } else if (cmd->name == "var" && words.size() == 2) {
        for (const auto variables : {std::span<const ConsoleVariable>{world_variables}, policy.variables})
            for (const auto &variable : variables)
                offer(std::string(variable.name));
    } else if (cmd->name == "refs" && words.size() == 2) {
        for (const char *kind : {"all", "actors", "fortresses", "props"})
            offer(kind);
    } else if ((cmd->name == "tcai" || cmd->name == "tcl" || cmd->name == "tmisspenalty") && words.size() == 2) {
        offer("on");
        offer("off");
    } else if (cmd->name == "sgtm" && words.size() == 2) {
        for (const char *speed : {"0.5", "1", "1.5", "2", "3", "4"})
            offer(speed);
        if (world && world->combat_drill())
            for (const char *speed : {"8", "12", "16", "20"})
                offer(speed);
    } else if (cmd->name == "spawn" || cmd->name == "lookup" || cmd->name == "catalog") {
        if (cmd->name == "spawn" && words.size() == 3) {
            for (std::size_t faction = 0; faction < w.faction_count(); ++faction)
                offer(std::to_string(faction));
            return result;
        }
        if (words.size() == 2 && cmd->name == "catalog")
            for (const char *c : {"units", "factions", "maps", "attacks"})
                offer(c);
        for (const auto &[id, def] : w.catalog().units)
            if (def.discover)
                offer(id);
    } else if (words.size() == 2 &&
               (cmd->name == "av" || cmd->name == "getav" || cmd->name == "getbaseav" ||
                cmd->name == "getavinfo" || cmd->name == "setav" || cmd->name == "modav" ||
                cmd->name == "damageav" || cmd->name == "restoreav")) {
        for (const char *v : {"health", "maxhealth", "mana", "maxmana", "manarate", "stamina", "maxstamina",
                              "rage", "focus", "energy", "speedmult"})
            offer(v);
        for (unsigned i = 0; i < static_cast<unsigned>(Value::Count); ++i)
            offer(std::string(ActorValues::name(static_cast<Value>(i))));
    } else if (words.size() == 2 && cmd->name == "setarmor") {
        for (auto name : armor_types)
            offer(std::string(name));
    } else if (words.size() == 2 &&
               (cmd->name == "getpos" || cmd->name == "getposraw" || cmd->name == "setpos" || cmd->name == "modpos")) {
        for (const char *axis : {"x", "y", "z"})
            offer(axis);
        if (cmd->name == "getpos" || cmd->name == "getposraw") {
            offer("t");
            if (w.possessed())
                offer("player");
            if (selected && w.object(selected))
                offer("selected");
            for (const auto &o : live_objects(w))
                offer_ref(o.handle.ref);
        }
    } else if ((cmd->targeted && cmd->name != "punish") || cmd->name == "ref" || cmd->name == "killall") {
        const bool write_value = cmd->name == "setav" || cmd->name == "modav" || cmd->name == "damageav" ||
                                 cmd->name == "restoreav" || cmd->name == "setpos" || cmd->name == "modpos";
        if (write_value && words.size() == 3)
            return result; // A number is required here; references would be misleading.
        if (w.possessed())
            offer("player");
        if (selected && w.object(selected))
            offer("selected");
        if (cmd->name == "ref")
            offer("none");
        if (cmd->name == "spectate")
            offer("off");
        if (cmd->name == "tai" || cmd->name == "tgm" || cmd->name == "tim") {
            offer("on");
            offer("off");
            if (cmd->name == "tai")
                offer("all");
        }
        for (const auto &o : live_objects(w))
            if (cmd->name != "spectate" || o.kind == ObjectKind::Actor)
                offer_ref(o.handle.ref);
    }
    return result;
}
std::vector<std::string> console_suggestions(const World &world, const std::string &command, Handle selected,
                                             const ConsolePolicy &policy) {
    return console_suggestions(&world, command, selected, policy);
}

ConsoleResult ConsoleBuffer::submit(World *world, const std::string &command, Handle selected,
                                    const ConsolePolicy &policy) {
    if (command.find_first_not_of(" \t\r\n") == std::string::npos)
        return ok({});
    const auto recorded = command.substr(0, 1024);
    if (history.empty() || history.back() != recorded)
        history.push_back(recorded);
    if (history.size() > 64)
        history.erase(history.begin());
    cursor = -1;
    auto result = execute_console(world, command, selected, policy);
    std::vector<std::string> tokens;
    if (result.success && tokenize(command, tokens) && tokens.size() == 1 && definition(lower(tokens[0])) &&
        definition(lower(tokens[0]))->name == "clear") {
        lines.clear();
        return result;
    }
    lines.push_back("> " + recorded);
    lines.push_back((result.success ? "" : "ERROR: ") + result.text);
    if (lines.size() > 128)
        lines.erase(lines.begin(), lines.begin() + static_cast<std::ptrdiff_t>(lines.size() - 128));
    return result;
}
std::string ConsoleBuffer::recall(int direction) {
    if (history.empty())
        return {};
    if (direction < 0)
        cursor = cursor < 0 ? static_cast<int>(history.size()) - 1 : std::max(0, cursor - 1);
    else if (cursor >= 0 && ++cursor >= static_cast<int>(history.size()))
        cursor = -1;
    return cursor < 0 ? "" : history[static_cast<std::size_t>(cursor)];
}
} // namespace curved
