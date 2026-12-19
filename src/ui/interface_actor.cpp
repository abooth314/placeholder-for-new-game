#include "ui/interface_actor.hpp"
#include "sim/world.hpp"
#include "sim/weapon.hpp"
#include "sim/class_abilities.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
namespace curved {
nlohmann::json observe_actor_cast(const World &world,const Actor &actor) {
    using Json=nlohmann::json;
    Json cast={{"active",false},{"mount_complete",actor.mount.riding()},
        {"weapon_complete",actor.weapon.phase==WeaponPhase::Recover}};
    const auto &unit=world.catalog().units.at(actor.base);
    const auto &attack=world.catalog().attacks.at(unit.attack);
    std::string subject=unit.id,name,kind;
    double elapsed=actor.weapon.elapsed,duration=0;
    bool held=false;
    if(actor.mount.casting()) {
        subject=actor.mount.design->id;name=actor.mount.design->name;kind="mount";
        duration=limits::mount_cast_ticks*limits::step;
        elapsed=(world.stats().ticks-actor.mount.since)*limits::step;
    } else if(actor.weapon.phase==WeaponPhase::Draw) {
        kind="draw";duration=bow_draw_time;
        held=actor.weapon.manual_release || actor.weapon.policy_aimed;
    } else if(actor.weapon.phase==WeaponPhase::Load) {
        kind="load";duration=siege_load_time;
        held=actor.weapon.manual_release || actor.weapon.policy_aimed;
    } else if(actor.weapon.phase==WeaponPhase::Charge) {
        kind="charge";
        duration=actor.weapon.quick_cast?attack.minimum_charge:magic_charge_time;
        held=actor.weapon.manual_release || (actor.weapon.policy_aimed && !actor.weapon.quick_cast);
    }
    if(duration<=0)return cast;
    cast.update({{"active",true},{"kind",kind},{"name",name},{"subject",subject},
        {"elapsed",std::clamp(elapsed,0.,duration)},{"duration",duration},{"held",held}});
    return cast;
}
nlohmann::json observe_actor_pool_rows(const Actor &actor) {
    auto rows=nlohmann::json::array();
    for(const auto pool:std::array<std::optional<Pool>,3>{Pool::Health,actor.values.ability_pool(),Pool::Stamina}) {
        if(!pool){rows.push_back({{"empty",true}});continue;}
        const auto &values=pool_values[static_cast<unsigned>(*pool)];
        rows.push_back({{"kind",static_cast<unsigned>(*pool)},{"current",actor.values.effective(values.current)},
            {"maximum",actor.values.effective(values.capacity)},{"sprinting",*pool==Pool::Stamina && actor.sprinting}});
    }
    return rows;
}
nlohmann::json observe_actor_presentation(const World &world,const Actor &actor) {
    const auto &attack=world.catalog().attacks.at(world.catalog().units.at(actor.base).attack);
    const auto &weapon=actor.weapon;const auto now=world.time();
    return {{"name",world.chat_speaker(actor)},{"phase",static_cast<int>(weapon.phase)},
        {"draw",charge_fraction(weapon.elapsed,bow_draw_time)},{"quick_draw",bow_min_draw/bow_draw_time},
        {"load",charge_fraction(weapon.elapsed,siege_load_time)},{"charge",weapon.phase==WeaponPhase::Charge?magic_power(actor,attack,weapon.elapsed):0},
        {"minimum_charge_met",weapon.elapsed+1e-9>=attack.minimum_charge},{"blade_recovering",weapon.elapsed>=blade_follow(weapon)},
        {"thrust",weapon.thrust},{"overhead",weapon.overhead},{"guard_broken",actor.guard_broken_until>now},
        {"aegis_active",actor.aegis && actor.aegis->until>now},{"aegis_health",actor.aegis?actor.aegis->health:0},
        {"aegis_max",aegis_health},{"aegis_mana",aegis_mana},{"aegis_missing_mana",actor.guard_raise>.35 && actor.aegis && !actor.god && actor.values.mana()<aegis_mana},
        {"guard_raised",actor.guard_raise>.35},{"ward_active",actor.ward_active(now) && world.relation(actor.ward_faction,actor.faction)==1},
        {"ward_health",actor.ward_health},{"ward_remaining",actor.ward_until-now},{"primary_cooldown",actor.cooldown},
        {"secondary_cooldown",std::max({actor.secondary_ready_at,actor.sneak_ready_at,actor.aegis?actor.aegis->ready_at:0.})-now},
        {"mana_cost",attack.mana_cost},{"missing_mana",attack.mana_cost>0 && !actor.god && actor.values.mana()+1e-9<attack.mana_cost},
        {"ward_aim",world.ward_aim()?world.ward_aim()==actor.handle?1:2:0}};
}
}
