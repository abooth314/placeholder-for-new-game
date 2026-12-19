#pragma once
#include "audio/recipes.hpp"
#include "audio/score.hpp"
#include "core/class_ability.hpp"
#include <array>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace curved {
struct Catalog;
class PackInputs;
enum class AcousticMaterial;
enum class ArmorType;
enum class AudioAudience { Automatic, World, Listener };
struct AudioCuePolicy {
    float range = 52, priority = 6, minimum_distance = 0, delay = 0;
    AudioAudience audience = AudioAudience::Automatic;
};
struct AudioPolicyRule {
    std::string id, selector;
    bool prefix = false;
    AudioCuePolicy policy;
};
struct AudioBinding {
    std::string id, cue, alternate, phase;
    float gain = 1, delay = 0, offset = 0, duration = 0, range = 0, priority = 0, rate = 1;
    AudioAudience audience = AudioAudience::Automatic;
    bool ambience = false, own_team_only = false;
    unsigned period_ticks = 0;
    double cooldown = 0;
    std::array<double, 3> position{};
};
struct AudioPropRule {
    enum class Anchor { Object, Torch, Candle, Lantern, Fortress };
    std::string id, visual, cue, below_cue, role, below_portal_role;
    std::map<std::string, std::string, std::less<>> cue_overrides;
    Anchor anchor = Anchor::Object;
    bool prefix = false, above_only = false, phase_jitter = true, spot_budget = true, propagate = false;
    unsigned index_stride = 1, interval_variants = 0;
    std::array<double, 3> offset{};
    double height_fraction = 0, minimum_height = 0;
    double interval = 0, phase_seconds = 0, window = .15, grove_radius = 0;
    bool window_seconds = false;
    float gain = 1, range = 18, priority = 2;
};
struct AudioAreaRule {
    std::string id, binding;
    unsigned source_offset = 0;
    std::optional<bool> underground, crypt, grove;
    std::optional<AcousticMaterial> material;
    bool surface = false;
};
struct AudioRiverRules {
    std::string current, bridge, bank, eddy;
    double reach = 32, crossing_reach = 6.5, height = .16, bank_height = .18;
    double bank_offset = 2.25, raised_bank_offset = 4, eddy_offset = 3.8;
};
struct AudioFootReaction {
    std::string id, visual, binding;
    AcousticMaterial material{};
    double minimum_height = 0, cooldown = 0;
};
struct AudioAnimalRule {
    std::string id, binding, unit;
    unsigned motion = 0;
    double minimum_speed = -1, maximum_speed = 100;
};
struct AudioContent {
    AudioBankRecipes bank;
    // Cross-format winners after ordered pack resolution. Same-pack dual
    // recipes keep the historical layered waveform + legacy tuning behavior.
    std::set<std::string, std::less<>> legacy_overrides, layered_overrides;
    MusicLibrary score;
    std::map<std::string, std::array<std::string, 2>, std::less<>> abilities;
    std::vector<AudioPolicyRule> policies;
    std::map<std::string, AudioBinding, std::less<>> bindings;
    std::map<std::string, std::string, std::less<>> materials, armor_gear;
    std::map<std::string, std::map<std::string, std::string, std::less<>>, std::less<>> material_bindings;
    std::vector<AudioPropRule> props;
    std::vector<AudioAreaRule> areas;
    std::optional<AudioRiverRules> rivers;
    std::vector<AudioFootReaction> foot_reactions;
    std::vector<AudioAnimalRule> animals;
    std::map<std::string, std::string, std::less<>> music_routes;
    std::map<int, std::vector<std::string>> feedback;
    std::string wisp_binding;
};
void prepare_audio_content(Catalog &, PackInputs &);
std::string_view ability_cue(const Catalog &, std::string_view ability_id, AbilityStage);
AudioCuePolicy audio_policy(const AudioContent *, std::string_view cue);
const AudioBinding *audio_binding(const AudioContent *, std::string_view id);
std::string_view material_cue(const Catalog &, AcousticMaterial);
std::string_view armor_gear_cue(const Catalog &, ArmorType);
std::string_view material_binding(const Catalog &, std::string_view channel, AcousticMaterial);
std::string_view music_playlist(const AudioContent *, std::string_view map, std::string_view phase);
} // namespace curved
