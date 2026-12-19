#include "sim/values.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curved {
namespace {
struct Spec {
    std::string_view name;
    double low, high;
    bool base = true;
    Pool pool = Pool::Count;
};
constexpr std::array specs{
    Spec{"health.max", 1, ActorValues::max_pool, true, Pool::Health},
    Spec{"movement.max_speed", 0, ActorValues::max_move_speed},
    Spec{"combat.damage_multiplier", 0, 100}, Spec{"combat.cooldown_multiplier", .01, 100},
    Spec{"support.heal_multiplier", 0, 100}, Spec{"health.current", 0, ActorValues::max_pool, false, Pool::Health},
    Spec{"morale.current", 0, 10, false}, Spec{"movement.velocity", 0, ActorValues::max_move_speed, false},
    Spec{"mana.max", 1, ActorValues::max_pool, true, Pool::Mana}, Spec{"mana.regen", 0, 10000, true, Pool::Mana},
    Spec{"mana.current", 0, ActorValues::max_pool, false, Pool::Mana},
    Spec{"stamina.max", 0, ActorValues::max_pool, true, Pool::Stamina},
    Spec{"stamina.regen", 0, 10000, true, Pool::Stamina},
    Spec{"stamina.current", 0, ActorValues::max_pool, false, Pool::Stamina},
    Spec{"movement.sprint_multiplier", 1, 12}, Spec{"movement.sprint_drain", 0, 10000},
    Spec{"movement.jump_speed", 0, 36}, Spec{"morale.bias", -5, 5},
    Spec{"combat.range_multiplier", .01, 30}, Spec{"combat.damage_taken_multiplier", 0, 100},
    Spec{"stealth.detectability", 0, 40}, Spec{"health.regen", -10, 10, true, Pool::Health},
    Spec{"rage.max", 1, ActorValues::max_pool, true, Pool::Rage}, Spec{"rage.regen", -10000, 10000, true, Pool::Rage},
    Spec{"rage.current", 0, ActorValues::max_pool, false, Pool::Rage},
    Spec{"rage.per_melee_hit", 0, ActorValues::max_pool, true, Pool::Rage},
    Spec{"focus.max", 1, ActorValues::max_pool, true, Pool::Focus}, Spec{"focus.regen", -10000, 10000, true, Pool::Focus},
    Spec{"focus.current", 0, ActorValues::max_pool, false, Pool::Focus},
    Spec{"energy.max", 1, ActorValues::max_pool, true, Pool::Energy}, Spec{"energy.regen", -10000, 10000, true, Pool::Energy},
    Spec{"energy.current", 0, ActorValues::max_pool, false, Pool::Energy}};
static_assert(specs.size() == static_cast<unsigned>(Value::Count));
bool in_range(Value id, double n) {
    const auto &spec = specs[static_cast<unsigned>(id)];
    return std::isfinite(n) && n >= spec.low && n <= spec.high;
}
} // namespace
ActorValues::ActorValues(double hp, double speed, double mana, double regen, double stamina,
                         double stamina_regen, double jump_speed, const ActorValueSetup &setup)
    : base_{hp, speed, 1, 1, 1} {
    if (!in_range(Value::MaxHealth, hp) || !in_range(Value::MoveSpeed, speed) ||
        !std::isfinite(mana) || mana < 0 || mana > max_pool ||
        (mana > 0 ? !in_range(Value::ManaRegen, regen) : regen != 0) ||
        !in_range(Value::MaxStamina, stamina) || !in_range(Value::StaminaRegen, stamina_regen) ||
        !in_range(Value::JumpSpeed, jump_speed) || !in_range(Value::Morale, setup.initial_morale))
        throw std::invalid_argument("Invalid actor base values");
    base_[static_cast<unsigned>(Value::MaxMana)] = mana;
    base_[static_cast<unsigned>(Value::ManaRegen)] = regen;
    base_[static_cast<unsigned>(Value::MaxStamina)] = stamina;
    base_[static_cast<unsigned>(Value::StaminaRegen)] = stamina_regen;
    base_[static_cast<unsigned>(Value::JumpSpeed)] = jump_speed;
    base_[static_cast<unsigned>(Value::SprintMultiplier)] = 1.65;
    base_[static_cast<unsigned>(Value::SprintDrain)] = 18;
    base_[static_cast<unsigned>(Value::RangeMultiplier)] = 1;
    base_[static_cast<unsigned>(Value::DamageTakenMultiplier)] = 1;
    base_[static_cast<unsigned>(Value::StealthDetectability)] = 1;
    for (unsigned i = 0; i < class_resource_pools.size(); ++i) {
        const auto &pool = pool_values[static_cast<unsigned>(class_resource_pools[i])];
        const auto [capacity, rate] = setup.class_resources[i];
        if ((capacity != 0 && !in_range(pool.capacity, capacity)) ||
            (capacity > 0 ? !in_range(pool.regen, rate) : rate != 0))
            throw std::invalid_argument("Invalid actor resource capacity or regeneration");
        base_[static_cast<unsigned>(pool.capacity)] = capacity;
        base_[static_cast<unsigned>(pool.regen)] = rate;
    }
    if (!in_range(Value::RagePerMeleeHit, setup.rage_per_melee_hit) ||
        (setup.rage_per_melee_hit > 0 && !supports(Value::RagePerMeleeHit)))
        throw std::invalid_argument("Rage gain requires a Rage pool");
    base_[static_cast<unsigned>(Value::RagePerMeleeHit)] = setup.rage_per_melee_hit;
    for (unsigned i = 0; i < pool_values.size(); ++i) {
        const double capacity = base(pool_values[i].capacity);
        const double initial = setup.initial_pools[i].value_or(capacity);
        if (!std::isfinite(initial) || initial < 0 || initial > capacity ||
            (i == static_cast<unsigned>(Pool::Health) && initial < 1))
            throw std::invalid_argument("Invalid initial actor value: " + std::string(name(pool_values[i].current)));
        current_[i] = initial;
    }
    morale = setup.initial_morale;
}
double ActorValues::base(Value id) const {
    return base_.at(static_cast<std::size_t>(id));
}
double ActorValues::effective(Value id) const {
    if (static_cast<unsigned>(id) >= static_cast<unsigned>(Value::Count))
        throw std::invalid_argument("Unknown actor value");
    const auto i = static_cast<std::size_t>(id);
    const auto &spec = specs[i];
    if (id == Value::Morale)
        return morale;
    if (id == Value::CurrentVelocity)
        return velocity;
    if (spec.pool != Pool::Count) {
        if (!spec.base)
            return current_[static_cast<unsigned>(spec.pool)];
        if (!supports(id))
            return 0;
    }
    return modified_base(id);
}
double ActorValues::movement_speed(double base_factor, double factor) const {
    return modified_base(Value::MoveSpeed, base_factor, factor);
}
double ActorValues::modified_base(Value id, double base_factor, double factor) const {
    const auto i = static_cast<std::size_t>(id);
    const auto &spec = specs[i];
    double add = 0, mul = 1;
    for (auto &m : modifiers_)
        if (m.value == id) {
            add += m.additive;
            mul *= m.multiplier;
        }
    return std::clamp((base_[i] * base_factor + add) * mul * factor, spec.low, spec.high);
}
void ActorValues::clamp_pools() {
    for (unsigned i = 0; i < pool_values.size(); ++i)
        if (current_[i] > 0)
            current_[i] = std::min(current_[i], effective(pool_values[i].capacity));
}
bool ActorValues::add(Modifier m) {
    if (m.source.empty() || m.source.size() > 96 || !std::isfinite(m.additive) ||
        !std::isfinite(m.multiplier) || std::abs(m.additive) > max_pool || m.multiplier < 0 ||
        m.multiplier > 100 || !writable(m.value) || !supports(m.value))
        return false;
    for (auto &old : modifiers_)
        if (old.source == m.source && old.value == m.value) {
            old = std::move(m);
            clamp_pools();
            return true;
        }
    if (modifiers_.size() >= 16)
        return false;
    modifiers_.push_back(std::move(m));
    clamp_pools();
    return true;
}
void ActorValues::remove(std::string_view source) {
    if (std::erase_if(modifiers_, [&](auto &m) { return m.source == source; }))
        clamp_pools();
}
void ActorValues::expire(std::uint64_t tick) {
    if (std::erase_if(modifiers_, [&](auto &m) { return m.expires != 0 && m.expires <= tick; }))
        clamp_pools();
}
bool ActorValues::set_base(Value id, double n) {
    const auto i = static_cast<std::size_t>(id);
    if (!writable(id) || !in_range(id, n) || !supports(id))
        return false;
    base_[i] = n;
    const auto pool = specs[i].pool;
    if (pool != Pool::Count && pool_values[static_cast<unsigned>(pool)].capacity == id) {
        auto &current = current_[static_cast<unsigned>(pool)];
        current = std::min(current, effective(id));
    }
    return true;
}
double ActorValues::damage(double n) {
    if (!std::isfinite(n) || n < 0)
        return 0;
    auto &hp = current_[static_cast<unsigned>(Pool::Health)];
    const double applied = std::min(hp, n);
    hp -= applied;
    return applied;
}
double ActorValues::heal(double n) {
    if (!alive() || !std::isfinite(n) || n < 0)
        return 0;
    auto &hp = current_[static_cast<unsigned>(Pool::Health)];
    const double applied = std::min(n, effective(Value::MaxHealth) - hp);
    hp += applied;
    return applied;
}
std::optional<Pool> ActorValues::current_pool(Value value) {
    const auto i = static_cast<unsigned>(value);
    if (i < specs.size() && !specs[i].base && specs[i].pool != Pool::Count)
        return specs[i].pool;
    return {};
}
bool ActorValues::supports(Value value) const {
    const auto i = static_cast<unsigned>(value);
    if (i >= specs.size())
        return false;
    const auto pool = specs[i].pool;
    return pool == Pool::Count || pool == Pool::Health || pool == Pool::Stamina ||
           base_[static_cast<unsigned>(pool_values[static_cast<unsigned>(pool)].capacity)] > 0;
}
bool ActorValues::has_pool(Value value) const {
    const auto pool = current_pool(value);
    return pool && effective(pool_values[static_cast<unsigned>(*pool)].capacity) > 0;
}
std::optional<Pool> ActorValues::ability_pool() const {
    for (const auto pool : ability_pools)
        if (base(pool_values[static_cast<unsigned>(pool)].capacity) > 0)
            return pool;
    return {};
}
bool ActorValues::set_pool(Value value, double amount) {
    if (!alive() || !std::isfinite(amount) || amount < 0 || amount > max_pool)
        return false;
    const auto pool = current_pool(value);
    if (!pool || *pool == Pool::Health)
        return false;
    const auto i = static_cast<unsigned>(*pool);
    const double capacity = effective(pool_values[i].capacity);
    if (capacity <= 0)
        return false;
    current_[i] = std::min(amount, capacity);
    return true;
}
double ActorValues::restore(Value value, double amount) {
    if (value == Value::HealthCurrent)
        return heal(amount);
    if (!alive() || !std::isfinite(amount) || amount < 0)
        return 0;
    const auto pool = current_pool(value);
    if (!pool)
        return 0;
    const auto i = static_cast<unsigned>(*pool);
    const double restored = std::min(amount, effective(pool_values[i].capacity) - current_[i]);
    current_[i] += restored;
    return restored;
}
double ActorValues::drain(Value value, double amount) {
    if (!alive() || !std::isfinite(amount) || amount < 0)
        return 0;
    const auto pool = current_pool(value);
    if (!pool || *pool == Pool::Health)
        return 0;
    auto &current = current_[static_cast<unsigned>(*pool)];
    const double drained = std::min(amount, current);
    current -= drained;
    return drained;
}
double ActorValues::drain_mana(double amount) {
    return drain(Value::ManaCurrent, amount);
}
bool ActorValues::spend_mana(double amount) {
    if (!std::isfinite(amount) || amount < 0 || !alive() ||
        (amount > 0 && (!has_mana() || mana() + 1e-9 < amount)))
        return false;
    drain_mana(amount);
    return true;
}
void ActorValues::regenerate(double seconds, double rate) {
    if (has_mana() && std::isfinite(seconds) && seconds > 0 && std::isfinite(rate) && rate >= 0)
        restore(Value::ManaCurrent, effective(Value::ManaRegen) * seconds * rate);
}
void ActorValues::regenerate_class_resources(double seconds) {
    if (!alive() || !std::isfinite(seconds) || seconds <= 0)
        return;
    for (const auto resource : class_resource_pools) {
        const auto &pool = pool_values[static_cast<unsigned>(resource)];
        const double delta = effective(pool.regen) * seconds;
        if (delta > 0)
            restore(pool.current, delta);
        else if (delta < 0)
            drain(pool.current, -delta);
    }
}
std::optional<Value> ActorValues::resolve(std::string_view n) {
    for (unsigned i = 0; i < specs.size(); ++i)
        if (specs[i].name == n)
            return static_cast<Value>(i);
    return {};
}
std::string_view ActorValues::name(Value id) {
    return specs.at(static_cast<unsigned>(id)).name;
}
std::pair<double, double> ActorValues::range(Value id) {
    const auto &spec = specs.at(static_cast<unsigned>(id));
    return {spec.low, spec.high};
}
bool ActorValues::writable(Value id) {
    const auto index = static_cast<unsigned>(id);
    return index < specs.size() && specs[index].base;
}
} // namespace curved
