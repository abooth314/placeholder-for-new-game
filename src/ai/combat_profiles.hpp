#pragma once
#include "ai/combat_network.hpp"
#include "ai/combat_types.hpp"
#include "core/ability_slot.hpp"
#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>

namespace curved::combat_ai {
inline constexpr std::array<std::string_view, static_cast<unsigned>(Intent::Count)> intent_names{
    "route", "wait", "primary", "close", "left", "right", "backstep", "jump", "sprint", "guard",
    "quick", "heal", "ward", "rune", "sneak", "vanish", "bombard", "thrust",
    "aim_left", "aim_right", "aim_up", "aim_down", "fine_left", "fine_right", "fine_up", "fine_down",
    "release", "secondary", "rotate", ability_slot_names[0], ability_slot_names[1], ability_slot_names[2], "mount"};

// The last three output rows are shared slot assignments across all profiles.
inline constexpr unsigned first_ability_action = actions - extra_ability_slots;
// Use an unassigned row without widening the checkpoint or 32-bit action mask.
inline constexpr unsigned mount_action = first_ability_action - 1;
static_assert(static_cast<unsigned>(Intent::RightBumper) == first_ability_action &&
              static_cast<unsigned>(Intent::Count) == actions + 1);
static_assert(static_cast<unsigned>(Intent::FineDown) - static_cast<unsigned>(Intent::AimLeft) + 2 == aim_choices);

constexpr unsigned aim_score(Intent intent) {
    return is_aim_intent(intent) ? hold_aim + 1 + static_cast<unsigned>(intent) - static_cast<unsigned>(Intent::AimLeft)
                                : hold_aim;
}

constexpr Intent aim_intent(unsigned score) {
    return score > hold_aim && score < score_count
        ? static_cast<Intent>(static_cast<unsigned>(Intent::AimLeft) + score - hold_aim - 1) : Intent::Route;
}

struct Profile {
    std::string base;
    std::array<Intent, actions> intents{};
    unsigned count = 0;
};
using Profiles = std::array<Profile, classes>;

constexpr unsigned ability_action(unsigned slot) { return first_ability_action + slot; }

inline unsigned profile_action_count(const Profile &profile) { return std::min(profile.count, mount_action); }

inline Intent action_intent(const Profile &profile, unsigned action) {
    if (action == mount_action)
        return Intent::Mount;
    if (action >= first_ability_action && action < actions)
        return static_cast<Intent>(action);
    return action < profile_action_count(profile) ? profile.intents[action] : Intent::Route;
}

Profiles load_profiles(const std::filesystem::path &file);
bool sandbox_map(std::string_view id);
} // namespace curved::combat_ai
