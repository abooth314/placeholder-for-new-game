#pragma once
#include "content/mounts.hpp"
#include "content/pack_inputs.hpp"
#include "content/prepared_lua.hpp"
#include "core/class_ability.hpp"
#include "core/config.hpp"
#include "sim/damage.hpp"
#include "sim/garrison.hpp"
#include "sim/values.hpp"
#include "world/terrain.hpp"
#include <array>
#include "core/ability_slot.hpp"
#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace curved {
namespace bots { struct Package; }
enum class Capability : unsigned {
    Move = 1,
    Melee = 2,
    Projectile = 4,
    Heal = 8,
    Siege = 16,
    Guard = 32,
    Jump = 64,
    Shield = 128,
    Rune = 256,
    Aegis = 512,
    Sneak = 1024,
    Judgment = 2048
};
enum class AttackMode { Melee, Projectile, Heal, None };
enum class MeleeAction { Slash, Thrust, Overhead };
enum class Trajectory { Arc, Geodesic };
struct AttackDef {
    std::string id, sound;
    AttackMode mode;
    double damage, range, cooldown, flight_speed, arc, splash, building_multiplier;
    double mana_cost = 0;
    std::string projectile_visual = "core:projectile";
    double projectile_radius = .045;
    bool magical = false;
    DamageType damage_type = DamageType::Normal;
    Trajectory trajectory = Trajectory::Arc;
    std::string impact_sound = "core:impact";
    double minimum_range = 0;
    MeleeAction melee_action = MeleeAction::Slash;
    std::string melee_visual;
    double hostile_damage = 0;
    double minimum_charge = 0;
    double reach(const ActorValues &values) const {
        return std::min(60., range * values.effective(Value::RangeMultiplier));
    }
};
enum class AnimalMotion { Graze, Crawl, Fly };
struct AnimalDef {
    AnimalMotion motion;
    std::array<float, 3> body_center, body_radii;
    double respawn_seconds;
    std::string death_sound;
};
struct AbilityDef {
    std::string id, name;
    AbilityKind kind;
    double cost, cooldown, range, duration, amount, radius, factor;
    unsigned charges = 1;
    std::string description;
};
struct UnitDef {
    std::string id, name, attack, appearance, behavior, equipment, footstep_sound;
    unsigned capabilities = 0;
    double health = 100, speed = 3, formation_depth = 0, radius = .6, weight = 1;
    double health_regen = .02;
    double mana = 0, mana_regen = 0;
    double jump_speed = 6.3;
    double stamina = 100, stamina_regen = 19;
    ActorValueSetup value_setup;
    ArmorType armor = ArmorType::Unarmored;
    bool mechanical = false;
    bool rigged = false, staff_cast = false;
    std::string pose_art, shield_visual, offhand_visual;
    bool discover = true, menu = true, spawn = true, reinforce = true, ignore_injured = false;
    std::array<std::string, extra_ability_slots> extra_abilities;
    std::optional<AnimalDef> animal;
    std::string mount;
    bool has(Capability c) const {
        return (capabilities & static_cast<unsigned>(c)) != 0;
    }
};
struct FactionDef {
    std::string id, name, short_name;
    std::array<float, 3> color;
};
enum class Primitive { Box, Cone, Roof, Beam, Ellipsoid, Canopy, Leaf, Flame, Beacon, Triangle, Gourd };
enum class Finish {
    Plain, Masonry, Boards, Shingles, Weave, Mineral, Bark, Birch, Foliage, Flame, Slate = 11, Setts, Beacon, Candle, Waterfall, Filaments
};
enum class ArtJoint { Root, Pelvis, Torso, Head, Thigh, Shin, Boot, UpperArm, Forearm, Hand, Wheel, Count };
enum class AcousticMaterial {
    Grass, Road, Mud, Water, Bridge, Rubble, Leaves, Stone, Paving, Stairs, Wood, Furniture, Barrel, Rail, Grave, Crypt
};
struct PartRecipe {
    Primitive primitive;
    std::array<float, 3> center, size, color;
    std::array<float, 3> end{};
    float tint = 0, motion = 0;
    int sides = 8;
    bool solid = false;
    bool walkable = false;
    AcousticMaterial material = AcousticMaterial::Stone;
    Finish finish = Finish::Plain;
    float opacity = 1;
    ArtJoint joint = ArtJoint::Root;
    std::optional<std::array<float, 3>> gable_color{}, lining_color{};
    std::optional<Finish> gable_finish{};
    int latitude_bands = 4;
    bool square_profile = false;
    std::array<float, 2> rise_x{}, rise_z{}; // Slopes of a visual box's lower and upper faces.
    std::array<float, 3> tip{};
    std::vector<std::vector<std::array<float, 2>>> carvings{};
    bool collision_only = false;
};
struct SurfaceRecipe {
    // A plane in the recipe's physical local frame. X/Z are the full footprint;
    // center.y is its height and slopes are metres risen per local metre.
    std::array<float, 3> center{}, size{};
    double rise_x = 0, rise_z = 0;
    AcousticMaterial material = AcousticMaterial::Stone;
};
struct GarrisonPostRecipe {
    std::array<float, 3> approach, pose;
    double yaw;
    PostActivity activity;
};
struct OutpostRecipe {
    std::array<float, 3> entrance;
    double radius;
    unsigned strength;
    std::vector<GarrisonPostRecipe> posts;
};
struct VisualRecipe {
    struct Light {
        enum class Emitter { None, Torch, Candle, Lantern };
        std::array<float, 3> center, color;
        float radius, intensity, flicker;
        Emitter emitter = Emitter::None;
        // Optional outward-facing local normal for an exterior daylight opening.
        std::optional<std::array<float, 3>> daylight_normal{};
    };
    std::string id;
    std::vector<PartRecipe> parts;
    std::vector<SurfaceRecipe> surfaces;
    std::vector<Light> lights{};
    std::optional<OutpostRecipe> outpost{};
    std::vector<GarrisonPostRecipe> amenities{};
    std::vector<std::array<double, 3>> route_points{};
    struct Interior {
        std::array<float, 3> center, size; // Local metres, full dimensions.
    };
    std::vector<Interior> interiors{};
};
struct SoundRecipe {
    std::string id;
    double duration, frequency, end_frequency, noise, tone, gain;
    int priority;
    double brightness = 0, damping = 18;
    std::string source_pack{}; // Prepared provenance, not an authored JSON field.
};
struct BehaviorDef {
    std::string id, source, location;
    PreparedLua prepared{};
};
struct EquipmentDef {
    std::string id;
    std::vector<Modifier> modifiers;
};
using DiplomacyMatrix = std::vector<std::vector<int>>;
struct ScenarioDef {
    int starting_per_faction = 16;
    double reinforce_seconds = 2.5;
    DiplomacyMatrix relations;
    std::vector<std::string> factions;
    std::vector<std::optional<unsigned>> deployment;
};
struct DiplomacyPreset {
    std::string id, name;
    DiplomacyMatrix relations;
    std::vector<std::string> factions;
};
struct SessionDef {
    std::string id, name, description, map, scenario, native_rules;
    int order = 0;
    std::filesystem::path bundled_pack{};
    std::string rules_id{};
};
struct Catalog {
    std::map<std::string, UnitDef> units;
    std::map<std::string, AttackDef> attacks;
    std::map<std::string, AbilityDef> abilities;
    std::map<std::string, VisualRecipe> visuals;
    std::map<std::string, SoundRecipe> sounds;
    std::map<std::string, BehaviorDef> behaviors;
    std::map<std::string, EquipmentDef> equipment;
    std::vector<FactionDef> factions;
    std::vector<MapRecipe> maps;
    std::vector<DiplomacyPreset> presets;
    ScenarioDef scenario;
    std::vector<std::string> packs;
    std::string fingerprint;
    std::map<std::string, MountDef> mounts;
    RidingMotion riding_motion;
    std::vector<PackSource> pack_sources;
    std::shared_ptr<const bots::Package> bot_content;
    std::shared_ptr<const CombatContent> combat_content;
    std::shared_ptr<const MatchesContent> matches_content;
    std::shared_ptr<const LandscapeContent> landscape_content;
    std::shared_ptr<const VisualsContent> visuals_content;
    std::shared_ptr<const AudioContent> audio_content;
};
// Transactional: caller's catalog is untouched when any candidate fails.
Catalog load_catalog(const std::filesystem::path &assets, const std::filesystem::path &user,
                     const std::filesystem::path &bundled_pack = {}, const std::string &scenario = {},
                     const std::string &map = {});
std::vector<SessionDef> discover_sessions(const std::filesystem::path &assets, const std::filesystem::path &user,
                                          std::span<const std::filesystem::path> bundled_packs);
unsigned capability_from_name(const std::string &name);
} // namespace curved
