#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace curved {
enum class AbilityKind : std::uint8_t {
    None, ShieldBash, Intervene, RallyingCry, Camouflage, ConcussiveShot, Disengage,
    Sap, WoundPoison, Shadowstep, Consecration, BlessingOfSacrifice, WordOfGlory,
    Renew, PrayerOfMending, Purify, Blink, FrostNova, DetonateRune,
    Sneak, Vanish, Ward, Judgment, RunePlace, Radiance
};
enum class AbilityStage : std::uint8_t { Cast, Impact };
inline constexpr std::array<std::string_view, 19> ability_kind_names{
    "", "shield-bash", "intervene", "rallying-cry", "camouflage", "concussive-shot", "disengage",
    "sap", "wound-poison", "shadowstep", "consecration", "blessing-of-sacrifice", "word-of-glory",
    "renew", "prayer-of-mending", "purify", "blink", "frost-nova", "detonate-rune"};
static_assert(ability_kind_names.size() == static_cast<unsigned>(AbilityKind::DetonateRune) + 1);
// Compatibility aliases for observations and existing native physical producers.
// New pack IDs carry identity in the event, without extending this enum.
inline constexpr std::string_view ability_identity(AbilityKind kind) {
    constexpr std::array<std::string_view, 25> ids{
        "", "core:shield_bash", "core:intervene", "core:rallying_cry", "core:camouflage", "core:concussive_shot", "core:disengage",
        "core:sap", "core:wound_poison", "core:shadowstep", "core:consecration", "core:blessing_of_sacrifice", "core:word_of_glory",
        "core:renew", "core:prayer_of_mending", "core:purify", "core:blink", "core:frost_nova", "core:detonate_rune",
        "core:sneak", "core:vanish", "core:ward", "core:judgment", "core:rune_place", "core:radiance"};
    const auto index = static_cast<unsigned>(kind);
    return index < ids.size() ? ids[index] : std::string_view{};
}
struct AbilityGesture {
    AbilityKind kind = AbilityKind::None;
    double start = 0, until = 0;
    std::string_view presentation_id{};
};
} // namespace curved
