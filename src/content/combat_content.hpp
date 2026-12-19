#pragma once
#include "content/prepared_lua.hpp"
#include "core/class_ability.hpp"
#include "core/combat_effect.hpp"
#include "sim/damage.hpp"
#include "sim/values.hpp"
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace curved {
struct Catalog;
class PackInputs;
struct AbilityDef;
struct UnitDef;
struct AttackDef;
enum class CombatSelection { Self, Target, Allies, Hostiles };
enum class CombatAction {
    Damage, Heal, Restore, Status, ClearStatus, Interrupt, Dispel,
    MoveSupported, Leap, RaiseGuard, Conceal, PrimeArrow, PrimeMelee, Field, Detonate
};
enum class CombatMotion { Forward, AllyFront, TargetFlank };
enum class CombatScale { None, Damage, Healing };
enum class CombatReaction { None, Redirect, HealAndPass, AbsorbHealing };
enum class CombatStackScope { Actor, Source };
enum class CombatRefresh { Replace, Refresh, Add };
enum class CombatGate { GuardIntact, Quiet, ArrowUnprimed, MeleeUnprimed, Sneaking, Revealed, Mobile, Charge };
enum class CombatBotRule { Support, Windup, Ranged, Retreat, Conceal, Close, Wounded, Area, Rune, Stamina };
enum class CombatWeaponRequirement { Any, Melee, Projectile, PhysicalProjectile, Heal };

// Parameters are resolved against the immutable ability metadata at preparation.
// Lua can choose/reorder these bounded, typed operations; it cannot write the world.
struct CombatOperation {
    CombatAction action = CombatAction::Status;
    CombatSelection selection = CombatSelection::Target;
    CombatMotion motion = CombatMotion::Forward;
    CombatScale scale = CombatScale::None;
    DamageType damage_type = DamageType::Normal;
    Value value = Value::StaminaCurrent;
    std::string status;
    double amount = 0, duration = 0, radius = 0, range = 0, factor = 1;
    double period = 1, first_pulse = .5, vertical_speed = 4.3;
    unsigned charges = 1;
    bool link = false, only_preparing = false;
    bool impact = true, impact_at_source = false, impact_once = false;
};
struct CombatTargetRule {
    enum class Relation { None, Ally, Hostile } relation = Relation::None;
    bool self = true, healable = false, injured = false, unaware = false, dispellable = false;
    double bot_health = 1.;
};
struct CombatAbility {
    std::string id, presentation_id, charge_status;
    std::optional<Pool> resource; // Empty selects the actor's existing ordered ability pool.
    CombatWeaponRequirement weapon = CombatWeaponRequirement::Any;
    CombatTargetRule target;
    std::vector<CombatGate> gates;
    unsigned required_capabilities = 0;
    bool while_guarding = false, subtle = false, subtle_when_sneaking = false, cooldown_after_conceal = false;
    bool charge_on_judged_contact = false;
    CombatBotRule bot = CombatBotRule::Support;
    double bot_min = 0, bot_max = 60;
    std::vector<CombatOperation> operations, contact;
    std::optional<PreparedLua> script;
};
struct CombatStatus {
    std::string id, presentation_id, modifier_source;
    CombatEffectId observation_id = 0;
    AbilityKind legacy_kind = AbilityKind::None;
    bool beneficial = true, dispellable = false, healable = false, inclusive_end = false;
    bool disable_actions = false, break_on_damage = false;
    CombatStackScope scope = CombatStackScope::Actor;
    CombatRefresh refresh = CombatRefresh::Replace;
    CombatReaction reaction = CombatReaction::None;
    unsigned max_stacks = 1, charges = 1;
    double duration = 0, amount = 0, factor = 1, radius = 0, range = 0;
    double period = 0, first_pulse = 0;
    CombatScale scale = CombatScale::None;
    CombatAction periodic_action = CombatAction::Heal;
    Value periodic_value = Value::HealthCurrent;
    DamageType periodic_damage_type = DamageType::Normal;
    std::vector<Modifier> modifiers;
};
struct CombatContent {
    std::map<std::string, CombatAbility, std::less<>> abilities;
    std::map<std::string, CombatStatus, std::less<>> statuses;
    std::map<CombatEffectId, std::string> observations;
    std::map<std::string, double, std::less<>> tuning;
    std::array<std::array<double, 5>, 5> armor_factors{};
    std::array<std::string, 5> armor_sounds{};
};
void prepare_combat_content(Catalog &, PackInputs &);
const CombatAbility *combat_ability(const Catalog &, std::string_view);
const CombatStatus *combat_status(const Catalog &, std::string_view);
const CombatStatus *combat_status(const Catalog &, CombatEffectId);
double combat_number(const Catalog &, std::string_view, double fallback);
double combat_damage_factor(const Catalog &, DamageType, ArmorType);
std::string_view combat_armor_sound(const Catalog &, ArmorType);
std::uint64_t combat_ticks(double seconds);
std::string status_modifier_source(const CombatStatus &, std::uint64_t source);
bool combat_equipment_compatible(const UnitDef &, const AttackDef &, const CombatAbility &);
double combat_resource_capacity(const UnitDef &, const CombatAbility &);
} // namespace curved
