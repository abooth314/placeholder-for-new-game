#pragma once
#include "content/prepared_lua.hpp"
#include "sim/values.hpp"
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace curved {
struct Catalog;
class PackInputs;
using MatchTick = std::uint64_t;
enum class AwardOrder { IncomeThenCapture, CaptureThenIncome };
enum class IncomeClock { HeldTicks, Periodic };

struct ControlRules {
    unsigned teams = 2, sites = 0, cap = 1500, warning = 0;
    MatchTick channel = 120, claim = 900, banner = 0, income_period = 30, limit = 0;
    AwardOrder order = AwardOrder::CaptureThenIncome;
    IncomeClock clock = IncomeClock::Periodic;
    bool lock_due_capture = true;
    std::vector<MatchTick> intervals;
    std::vector<unsigned> income;
    unsigned honor_divisor = 260, holiday_honor_divisor = 160;
    unsigned reputation_divisor = 160, holiday_reputation_divisor = 120;
    unsigned reputation_amount = 10, win_marks = 3, loss_marks = 1, win_honor = 1;
};
enum class MatchObjectiveKind { Control, Flag, Cart, Destructible };
struct MatchObjectiveDef {
    std::string id, label, visual, object;
    MatchObjectiveKind kind = MatchObjectiveKind::Control;
    std::array<double, 2> point{};
    double radius = 4, height = 3, speed = 2, health = 1000, yaw = 0, scale = 1;
    int owner = -1;
    unsigned award = 1;
    MatchTick return_ticks = 450, reset_ticks = 240;
    std::vector<std::array<double, 2>> route;
};
struct MatchPickupDef {
    std::string id, status;
    MatchTick duration = 0, period = 0, first = 0;
    bool interrupt_on_damage = false;
    std::array<double, 3> restore_fraction{}; // Native maximum health, mana, stamina.
    std::vector<Modifier> modifiers;
};
struct MatchDefinition {
    std::string id, name;
    std::vector<std::string> capabilities;
    ControlRules control;
    MatchTick preparation = 0, wave = 900, order_period = 30;
    PreparedLua program;
    std::map<std::string, double, std::less<>> numbers;
    std::map<std::string, std::string, std::less<>> labels;
    std::map<std::string, std::vector<double>, std::less<>> tables;
    std::vector<MatchObjectiveDef> objectives;
    std::map<std::string, MatchPickupDef, std::less<>> pickups;
    bool has(std::string_view capability) const;
    double number(std::string_view key, double fallback) const;
    const std::string &label(std::string_view key, const std::string &fallback) const;
};
struct MatchesContent {
    std::map<std::string, MatchDefinition, std::less<>> definitions;
    std::string adapter_id, selected_id, unbound_fingerprint;
};
void prepare_matches_content(Catalog &, PackInputs &);
const MatchDefinition *match_definition(const Catalog &, std::string_view id);
const MatchDefinition *bound_match_definition(const Catalog &, std::string_view adapter);
std::string_view bound_match_id(const Catalog &, std::string_view adapter);
void select_match_rules(Catalog &, std::string_view rules, std::string_view adapter);
double match_number(const Catalog &, std::string_view id, std::string_view key, double fallback);
std::string_view match_label(const Catalog &, std::string_view id, std::string_view key,
                             std::string_view fallback);
MatchTick match_ticks(const Catalog &, std::string_view id, std::string_view key, MatchTick fallback);
double match_table(const Catalog &, std::string_view id, std::string_view key, std::size_t index,
                   double fallback);
bool match_slot(const Catalog &, std::string_view id, std::string_view key, std::size_t slot, bool fallback);
} // namespace curved
