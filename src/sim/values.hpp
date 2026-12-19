#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace curved {
enum class Value : std::uint8_t {
    MaxHealth,
    MoveSpeed,
    DamageMultiplier,
    CooldownMultiplier,
    HealMultiplier,
    HealthCurrent,
    Morale,
    CurrentVelocity,
    MaxMana,
    ManaRegen,
    ManaCurrent,
    MaxStamina,
    StaminaRegen,
    StaminaCurrent,
    SprintMultiplier,
    SprintDrain,
    JumpSpeed,
    MoraleBias,
    RangeMultiplier,
    DamageTakenMultiplier,
    StealthDetectability,
    HealthRegen,
    MaxRage,
    RageRegen,
    RageCurrent,
    RagePerMeleeHit,
    MaxFocus,
    FocusRegen,
    FocusCurrent,
    MaxEnergy,
    EnergyRegen,
    EnergyCurrent,
    Count
};

enum class Pool : std::uint8_t { Health, Mana, Stamina, Rage, Focus, Energy, Count };
struct PoolValues {
    Value current, capacity, regen;
};
inline constexpr std::array pool_values{
    PoolValues{Value::HealthCurrent, Value::MaxHealth, Value::HealthRegen},
    PoolValues{Value::ManaCurrent, Value::MaxMana, Value::ManaRegen},
    PoolValues{Value::StaminaCurrent, Value::MaxStamina, Value::StaminaRegen},
    PoolValues{Value::RageCurrent, Value::MaxRage, Value::RageRegen},
    PoolValues{Value::FocusCurrent, Value::MaxFocus, Value::FocusRegen},
    PoolValues{Value::EnergyCurrent, Value::MaxEnergy, Value::EnergyRegen}};
inline constexpr std::array class_resource_pools{Pool::Rage, Pool::Focus, Pool::Energy};
inline constexpr std::array ability_pools{Pool::Mana, Pool::Rage, Pool::Focus, Pool::Energy};
static_assert(pool_values.size() == static_cast<unsigned>(Pool::Count));

struct ClassResourceDef {
    double capacity = 0, regen = 0;
};
struct ActorValueSetup {
    std::array<ClassResourceDef, class_resource_pools.size()> class_resources{};
    std::array<std::optional<double>, pool_values.size()> initial_pools{};
    double initial_morale = 1, rage_per_melee_hit = 0;
};

struct Modifier {
    std::string source;
    Value value;
    double additive = 0, multiplier = 1;
    std::uint64_t expires = 0;
};
class ActorValues {
  public:
    static constexpr double max_pool = 1'000'000;
    static constexpr double max_pool_change = 100'000'000;
    static constexpr double max_move_speed = 60;
    ActorValues(double max_health = 100, double speed = 3, double mana = 0, double mana_regen = 0,
                double stamina = 100, double stamina_regen = 19, double jump_speed = 6.3,
                const ActorValueSetup &setup = {});
    double effective(Value id) const;
    double movement_speed(double base_factor, double factor) const;
    double base(Value id) const;
    double health() const {
        return current_[static_cast<unsigned>(Pool::Health)];
    }
    bool alive() const {
        return health() > 0;
    }
    double morale = 1, velocity = 0;
    bool has_mana() const {
        return base_[static_cast<unsigned>(Value::MaxMana)] > 0;
    }
    double mana() const {
        return current_[static_cast<unsigned>(Pool::Mana)];
    }
    double stamina() const {
        return current_[static_cast<unsigned>(Pool::Stamina)];
    }
    bool add(Modifier m);
    void remove(std::string_view source);
    void expire(std::uint64_t tick);
    bool set_base(Value value, double number);
    double damage(double amount);
    double heal(double amount);
    void refill_health_for_rebuild() { current_[static_cast<unsigned>(Pool::Health)] = effective(Value::MaxHealth); }
    static std::optional<Pool> current_pool(Value value);
    bool supports(Value value) const;
    bool has_pool(Value value) const;
    std::optional<Pool> ability_pool() const;
    bool set_pool(Value value, double amount);
    double restore(Value value, double amount);
    double drain(Value value, double amount);
    double drain_mana(double amount);
    bool spend_mana(double amount);
    void regenerate(double seconds, double rate = 1);
    void regenerate_class_resources(double seconds);
    const std::vector<Modifier> &modifiers() const {
        return modifiers_;
    }
    static std::optional<Value> resolve(std::string_view name);
    static std::string_view name(Value id);
    static std::pair<double, double> range(Value id);
    static bool writable(Value id); // Base/source writes; pools use their native operations.

  private:
    double modified_base(Value id, double base_factor = 1, double factor = 1) const;
    void clamp_pools();
    std::array<double, static_cast<unsigned>(Value::Count)> base_{};
    std::array<double, pool_values.size()> current_{};
    std::vector<Modifier> modifiers_;
};
} // namespace curved
