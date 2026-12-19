#include "content/combat_content.hpp"
#include "content/catalog.hpp"
#include "content/combat_lua.hpp"
#include "content/pack_inputs.hpp"
#include "sim/limits.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace curved {
namespace {
using Json = nlohmann::json;
constexpr std::size_t module_limit = 128 * 1024, file_limit = 1024 * 1024;
Json parse(std::string_view bytes) {
    std::vector<std::set<std::string>> object_keys;
    return Json::parse(bytes, [&](int, Json::parse_event_t event, Json &value) {
        if (event == Json::parse_event_t::object_start) object_keys.emplace_back();
        else if (event == Json::parse_event_t::object_end) object_keys.pop_back();
        else if (event == Json::parse_event_t::key &&
                 !object_keys.back().insert(value.get<std::string>()).second)
            throw std::runtime_error("Duplicate combat JSON key: " + value.get<std::string>());
        return true;
    });
}
void keys(const Json &j, std::initializer_list<std::string_view> allowed) {
    if (!j.is_object()) throw std::runtime_error("Expected an object");
    for (auto it = j.begin(); it != j.end(); ++it)
        if (std::ranges::find(allowed, it.key()) == allowed.end())
            throw std::runtime_error("Unknown combat key: " + it.key());
}
std::string identifier(const Json &j, const char *key = "id") {
    auto id = j.at(key).get<std::string>();
    if (id.size() < 3 || id.size() > 64 || id.find(':') == std::string::npos ||
        id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789:_-.") != std::string::npos)
        throw std::runtime_error("Invalid namespaced combat ID: " + id);
    return id;
}
double number(const Json &j, const char *key, double fallback, double low, double high) {
    const double v = j.value(key, fallback);
    if (!std::isfinite(v) || v < low || v > high)
        throw std::runtime_error(std::string("Combat number out of range: ") + key);
    return v;
}
unsigned integer(const Json &j,const char *key,unsigned fallback,unsigned low,unsigned high) {
    const auto value=number(j,key,fallback,low,high);
    if(std::floor(value)!=value) throw std::runtime_error(std::string("Combat integer required: ")+key);
    return static_cast<unsigned>(value);
}
template <class T> T choice(const Json &j, const char *key, T fallback,
                            std::initializer_list<std::pair<std::string_view, T>> values) {
    if (!j.contains(key)) return fallback;
    const auto name = j.at(key).get<std::string>();
    for (const auto &[text, value] : values) if (name == text) return value;
    throw std::runtime_error(std::string("Invalid combat ") + key + ": " + name);
}
CombatScale scale(const Json &j) {
    return choice<CombatScale>(j, "scale", CombatScale::None,
        {{"none", CombatScale::None}, {"damage", CombatScale::Damage}, {"healing", CombatScale::Healing}});
}
AbilityKind legacy(const Json &j) {
    if (!j.contains("legacy_kind")) return AbilityKind::None;
    const auto name = j.at("legacy_kind").get<std::string>();
    const auto it = std::ranges::find(ability_kind_names, name);
    if (it == ability_kind_names.end() || it == ability_kind_names.begin())
        throw std::runtime_error("Invalid observation ability alias: " + name);
    return static_cast<AbilityKind>(it - ability_kind_names.begin());
}
template <class Map, class T> void put(Map &map, T value, bool replace) {
    const auto it = map.find(value.id);
    if (it != map.end() && !replace) throw std::runtime_error("Duplicate combat ID: " + value.id);
    map.insert_or_assign(value.id, std::move(value));
}
CombatEffectId identity(std::string_view id) {
    std::uint32_t hash = 2166136261U;
    for (unsigned char c : id) hash = (hash ^ c) * 16777619U;
    return first_custom_effect + (hash % (generated_effect_bit - first_custom_effect));
}
const std::map<CombatEffectId, std::string> reserved{
    {ward_effect,"core:ward"}, {aegis_effect,"core:aegis"}, {judgment_effect,"core:judgment"},
    {healing_absorb_effect,"core:healing_absorb"}, {sneak_effect,"core:sneak"}, {vanish_effect,"core:vanish"},
    {summoned_effect,"core:summoned"}, {renew_effect,"core:renew"}, {mending_effect,"core:mending"},
    {sacrifice_effect,"core:sacrifice"}, {sap_effect,"core:sap"}, {frost_nova_effect,"core:frost_nova"},
    {concussive_effect,"core:concussive_shot"}, {glory_effect,"core:glory"}, {dazed_effect,"core:dazed"}};
const std::map<std::string,std::pair<double,double>,std::less<>> tuning_limits{
    {"ward.duration",{limits::step,120}},{"ward.recovery",{limits::step,120}},{"ward.recast",{limits::step,120}},
    {"ward.minimum_cost",{0,10000}},{"ward.cost_factor",{0,100}},{"ward.health_factor",{0,100}},
    {"ward.minimum_health",{0,1000000}},{"ward.maximum_health",{0,1000000}},
    {"aegis.health",{0,1000000}},{"aegis.duration",{limits::step,120}},{"aegis.recovery",{limits::step,120}},
    {"aegis.reach",{0,60}},{"aegis.mana",{0,10000}},
    {"judgment.range",{.1,60}},{"judgment.mana",{0,10000}},{"judgment.cooldown",{limits::step,120}},
    {"judgment.damage",{0,1000000}},{"judgment.slow",{0,1}},{"judgment.slow_duration",{limits::step,120}},
    {"rune.mana",{0,10000}},{"rune.range",{.1,60}},{"rune.arm_time",{limits::step,120}},
    {"rune.lifetime",{limits::step,3600}},{"rune.trigger_radius",{.1,20}},{"rune.blast_radius",{.1,20}},
    {"rune.recovery",{limits::step,120}},{"rune.damage_factor",{0,100}},{"rune.combat_hold",{limits::step,30}},
    {"stealth.speed",{0,1}},{"stealth.opening_multiplier",{0,100}},{"stealth.vision_range",{.1,60}},
    {"stealth.search_time",{limits::step,120}},{"stealth.call_range",{0,60}},{"stealth.sight_multiplier",{0,100}},
    {"stealth.lost_sight_delay",{0,30}},{"stealth.front_range",{0,60}},{"stealth.contact_range",{0,60}},
    {"stealth.warning_margin",{0,60}},{"stealth.front_cosine",{0,1}},{"stealth.finish_time",{limits::step,30}},
    {"stealth.cover_time",{limits::step,30}},{"stealth.reentry_time",{0,30}},{"stealth.quiet_time",{0,120}},
    {"pulse.minimum_cost",{0,10000}},{"pulse.cost_factor",{0,100}},{"pulse.recovery",{limits::step,120}},
    {"pulse.stagger",{0,30}}};
CombatStatus status(const Json &j) {
    keys(j,{"id","presentation_id","observation_id","legacy_kind","beneficial","dispellable","healable",
        "inclusive_end","disable_actions","break_on_damage","scope","refresh","reaction","max_stacks",
        "charges","duration","amount","factor","radius","range","period","first_pulse","scale",
        "modifier_source","modifiers","periodic_action","periodic_value","periodic_damage_type"});
    CombatStatus s;
    s.id = identifier(j);
    s.presentation_id = j.contains("presentation_id") ? identifier(j,"presentation_id") : s.id;
    s.observation_id = j.value("observation_id", identity(s.id));
    if (!s.observation_id || s.observation_id >= generated_effect_bit ||
        (s.observation_id < first_custom_effect && (!reserved.contains(s.observation_id) || reserved.at(s.observation_id) != s.id)))
        throw std::runtime_error("Reserved or invalid effect observation ID: " + s.id);
    s.legacy_kind = legacy(j);
    s.beneficial=j.value("beneficial",true); s.dispellable=j.value("dispellable",false);
    s.healable=j.value("healable",false); s.inclusive_end=j.value("inclusive_end",false);
    s.disable_actions=j.value("disable_actions",false); s.break_on_damage=j.value("break_on_damage",false);
    s.scope=choice<CombatStackScope>(j,"scope",CombatStackScope::Actor,{{"actor",CombatStackScope::Actor},{"source",CombatStackScope::Source}});
    s.refresh=choice<CombatRefresh>(j,"refresh",CombatRefresh::Replace,
        {{"replace",CombatRefresh::Replace},{"refresh",CombatRefresh::Refresh},{"add",CombatRefresh::Add}});
    s.reaction=choice<CombatReaction>(j,"reaction",CombatReaction::None,
        {{"none",CombatReaction::None},{"redirect",CombatReaction::Redirect},{"heal-and-pass",CombatReaction::HealAndPass},
         {"absorb-healing",CombatReaction::AbsorbHealing}});
    s.max_stacks=integer(j,"max_stacks",1,1,64);
    s.charges=integer(j,"charges",1,1,64);
    s.duration=number(j,"duration",0,0,3600); s.amount=number(j,"amount",0,0,1000000);
    s.factor=number(j,"factor",1,0,100); s.radius=number(j,"radius",0,0,60); s.range=number(j,"range",0,0,60);
    s.period=number(j,"period",0,0,120); s.first_pulse=number(j,"first_pulse",s.period,0,120); s.scale=scale(j);
    s.periodic_action=choice<CombatAction>(j,"periodic_action",CombatAction::Heal,
        {{"heal",CombatAction::Heal},{"damage",CombatAction::Damage},{"restore",CombatAction::Restore}});
    if(j.contains("periodic_value")) {
        const auto value=ActorValues::resolve(j.at("periodic_value").get<std::string>());
        if(!value || !ActorValues::current_pool(*value)) throw std::runtime_error("Periodic restore requires a pool");
        s.periodic_value=*value;
    }
    if(j.contains("periodic_damage_type")) {
        const auto type=combat_type<DamageType>(j.at("periodic_damage_type").get<std::string>(),damage_types);
        if(!type) throw std::runtime_error("Invalid periodic damage type");
        s.periodic_damage_type=*type;
    }
    if (s.charges>s.max_stacks ||
        (s.period > 0 && (s.period < limits::step || s.first_pulse < limits::step)) ||
        (s.reaction == CombatReaction::Redirect && (s.factor > 1 || s.range <= 0 || s.amount <= 0)) ||
        (s.reaction == CombatReaction::HealAndPass && (s.radius <= 0 || !s.healable)))
        throw std::runtime_error("Invalid status timing or reaction: " + s.id);
    s.modifier_source=j.value("modifier_source",s.id);
    if (s.modifier_source.empty() || s.modifier_source.size()>70) throw std::runtime_error("Invalid modifier source");
    for (const auto &m : j.value("modifiers",Json::array())) {
        keys(m,{"value","additive","multiplier"});
        const auto value=ActorValues::resolve(m.at("value").get<std::string>());
        if (!value || !ActorValues::writable(*value)) throw std::runtime_error("Invalid status actor value");
        s.modifiers.push_back({s.modifier_source,*value,number(m,"additive",0,-1000000,1000000),
            number(m,"multiplier",1,0,100),0});
    }
    if (s.modifiers.size()>8) throw std::runtime_error("Status modifier budget exceeded");
    return s;
}
double parameter(const Json &j, const char *key, double fallback, const AbilityDef &a, double max=1000000) {
    if (!j.contains(key)) return fallback;
    const auto &v=j.at(key);
    if (v.is_string()) {
        const auto name=v.get<std::string>();
        for (const auto &[text, value] : {std::pair{"$amount",a.amount},{"$duration",a.duration},{"$radius",a.radius},
             {"$range",a.range},{"$factor",a.factor},{"$cooldown",a.cooldown},{"$charges",double(a.charges)}})
            if (name==text) return value;
        throw std::runtime_error("Unknown ability parameter: "+name);
    }
    return number(j,key,fallback,0,max);
}
std::vector<CombatOperation> operations(const Json &rows, const AbilityDef &a) {
    if (!rows.is_array() || rows.size()>16) throw std::runtime_error("Combat operation budget exceeded");
    std::vector<CombatOperation> result;
    for (const auto &j : rows) {
        keys(j,{"op","select","motion","scale","damage_type","value","status","amount","duration","radius",
            "range","factor","period","first_pulse","vertical_speed","charges","link","only_preparing",
            "impact","impact_at_source","impact_once"});
        CombatOperation o;
        o.action=choice<CombatAction>(j,"op",CombatAction::Status,{
            {"damage",CombatAction::Damage},{"heal",CombatAction::Heal},{"restore",CombatAction::Restore},
            {"status",CombatAction::Status},{"clear-status",CombatAction::ClearStatus},{"interrupt",CombatAction::Interrupt},
            {"dispel",CombatAction::Dispel},{"move-supported",CombatAction::MoveSupported},{"leap",CombatAction::Leap},
            {"raise-guard",CombatAction::RaiseGuard},{"conceal",CombatAction::Conceal},{"prime-arrow",CombatAction::PrimeArrow},
            {"prime-melee",CombatAction::PrimeMelee},{"field",CombatAction::Field},{"detonate",CombatAction::Detonate}});
        o.selection=choice<CombatSelection>(j,"select",CombatSelection::Target,{
            {"self",CombatSelection::Self},{"target",CombatSelection::Target},{"allies",CombatSelection::Allies},{"hostiles",CombatSelection::Hostiles}});
        o.motion=choice<CombatMotion>(j,"motion",CombatMotion::Forward,{
            {"forward",CombatMotion::Forward},{"ally-front",CombatMotion::AllyFront},{"target-flank",CombatMotion::TargetFlank}});
        o.scale=scale(j); o.status=j.contains("status")?identifier(j,"status"):std::string{};
        o.amount=parameter(j,"amount",0,a); o.duration=parameter(j,"duration",0,a,3600);
        o.radius=parameter(j,"radius",0,a,60); o.range=parameter(j,"range",0,a,60);
        o.factor=parameter(j,"factor",1,a,100);
        const auto charges=parameter(j,"charges",1,a,64);
        if(std::floor(charges)!=charges) throw std::runtime_error("Operation charges require an integer");
        o.charges=static_cast<unsigned>(charges);
        o.period=parameter(j,"period",1,a,120); o.first_pulse=parameter(j,"first_pulse",.5,a,120);
        o.vertical_speed=parameter(j,"vertical_speed",4.3,a,36);
        o.link=j.value("link",false); o.only_preparing=j.value("only_preparing",false);
        o.impact=j.value("impact",true);o.impact_at_source=j.value("impact_at_source",false);o.impact_once=j.value("impact_once",false);
        if (j.contains("damage_type")) {
            const auto type=combat_type<DamageType>(j.at("damage_type").get<std::string>(),damage_types);
            if (!type) throw std::runtime_error("Invalid operation damage type");
            o.damage_type=*type;
        }
        if (j.contains("value")) {
            const auto value=ActorValues::resolve(j.at("value").get<std::string>());
            if (!value || !ActorValues::current_pool(*value)) throw std::runtime_error("Restore requires a pool");
            o.value=*value;
        }
        if (o.charges<1 || o.charges>64 || o.radius>60 || o.range>60 ||
            (o.action==CombatAction::Field && (o.period<limits::step || o.first_pulse<limits::step || o.duration<=0)) ||
            (o.action==CombatAction::Leap && (o.vertical_speed<=0 || o.range<=0)))
            throw std::runtime_error("Invalid operation parameters");
        result.push_back(std::move(o));
    }
    return result;
}
CombatAbility ability(const Json &j, Catalog &c, PackInputs &inputs, const PackSource &pack) {
    keys(j,{"id","definition","presentation_id","target","gates","requires","while_guarding","subtle",
        "subtle_when_sneaking","cooldown_after_conceal","charge_status","charge_on_judged_contact",
        "bot","operations","contact","script","resource","weapon"});
    CombatAbility p; p.id=identifier(j);
    if (j.contains("definition")) {
        const auto &d=j.at("definition");
        keys(d,{"name","description","legacy_kind","cost","cooldown","range","duration","amount","radius","factor","charges"});
        AbilityDef a{p.id,d.at("name"),legacy(d),number(d,"cost",0,0,10000),number(d,"cooldown",8,.1,120),
            number(d,"range",0,0,60),number(d,"duration",0,0,120),number(d,"amount",0,0,500),
            number(d,"radius",0,0,20),number(d,"factor",1,0,1),integer(d,"charges",1,1,8),
            d.value("description",std::string{})};
        if (a.name.empty() || a.name.size()>64 || a.description.size()>320) throw std::runtime_error("Invalid ability label");
        put(c.abilities,std::move(a),pack.replace);
    }
    const auto it=c.abilities.find(p.id);
    if (it==c.abilities.end()) throw std::runtime_error("Missing ability metadata: "+p.id);
    p.presentation_id=j.contains("presentation_id")?identifier(j,"presentation_id"):p.id;
    if(j.contains("resource") && j.at("resource")!="ability")
        p.resource=choice<Pool>(j,"resource",Pool::Mana,{{"mana",Pool::Mana},{"rage",Pool::Rage},{"focus",Pool::Focus},{"energy",Pool::Energy}});
    p.weapon=choice<CombatWeaponRequirement>(j,"weapon",CombatWeaponRequirement::Any,
        {{"any",CombatWeaponRequirement::Any},{"melee",CombatWeaponRequirement::Melee},{"projectile",CombatWeaponRequirement::Projectile},
         {"physical-projectile",CombatWeaponRequirement::PhysicalProjectile},{"heal",CombatWeaponRequirement::Heal}});
    if (j.contains("target")) {
        const auto &t=j.at("target"); keys(t,{"relation","self","healable","injured","unaware","dispellable","bot_health"});
        p.target.relation=choice<CombatTargetRule::Relation>(t,"relation",CombatTargetRule::Relation::None,{
            {"none",CombatTargetRule::Relation::None},{"ally",CombatTargetRule::Relation::Ally},{"hostile",CombatTargetRule::Relation::Hostile}});
        p.target.self=t.value("self",true); p.target.healable=t.value("healable",false); p.target.injured=t.value("injured",false);
        p.target.unaware=t.value("unaware",false); p.target.dispellable=t.value("dispellable",false);
        p.target.bot_health=number(t,"bot_health",1,0,1);
    }
    for (const auto &name:j.value("requires",Json::array())) p.required_capabilities|=capability_from_name(name.get<std::string>());
    for (const auto &name:j.value("gates",Json::array())) {
        Json gate={{"gate",name}};
        p.gates.push_back(choice<CombatGate>(gate,"gate",CombatGate::Mobile,{
            {"guard-intact",CombatGate::GuardIntact},{"quiet",CombatGate::Quiet},{"arrow-unprimed",CombatGate::ArrowUnprimed},
            {"melee-unprimed",CombatGate::MeleeUnprimed},{"sneaking",CombatGate::Sneaking},{"revealed",CombatGate::Revealed},
            {"mobile",CombatGate::Mobile},{"charge",CombatGate::Charge}}));
    }
    p.while_guarding=j.value("while_guarding",false); p.subtle=j.value("subtle",false);
    p.subtle_when_sneaking=j.value("subtle_when_sneaking",false); p.cooldown_after_conceal=j.value("cooldown_after_conceal",false);
    p.charge_status=j.contains("charge_status")?identifier(j,"charge_status"):std::string{};
    p.charge_on_judged_contact=j.value("charge_on_judged_contact",false);
    if (j.contains("bot")) {
        const auto &b=j.at("bot"); keys(b,{"rule","min","max"});
        p.bot=choice<CombatBotRule>(b,"rule",CombatBotRule::Support,{
            {"support",CombatBotRule::Support},{"windup",CombatBotRule::Windup},{"ranged",CombatBotRule::Ranged},
            {"retreat",CombatBotRule::Retreat},{"conceal",CombatBotRule::Conceal},{"close",CombatBotRule::Close},
            {"wounded",CombatBotRule::Wounded},{"area",CombatBotRule::Area},{"rune",CombatBotRule::Rune},{"stamina",CombatBotRule::Stamina}});
        p.bot_min=number(b,"min",0,0,60); p.bot_max=number(b,"max",60,0,60);
    }
    p.operations=operations(j.at("operations"),it->second);
    p.contact=operations(j.value("contact",Json::array()),it->second);
    if (p.operations.empty()) throw std::runtime_error("Empty ability plan: "+p.id);
    if (j.contains("script")) {
        const auto path=j.at("script").get<std::string>();
        p.script=prepare_lua(inputs.read_required(pack,path,64*1024),pack.id+":"+path);
        CombatScriptVm validate(p);
    }
    return p;
}
void validate_program(const CombatAbility &p,const CombatContent &content) {
    unsigned physical=0, fields=0;
    for (const auto *ops:{&p.operations,&p.contact}) for (const auto &o:*ops) {
        if (o.action==CombatAction::Status || o.action==CombatAction::ClearStatus) {
            if (!content.statuses.contains(o.status)) throw std::runtime_error("Missing status "+o.status+" in "+p.id);
        }
        if (o.action==CombatAction::MoveSupported || o.action==CombatAction::Leap || o.action==CombatAction::Detonate) ++physical;
        fields += o.action==CombatAction::Field;
        if ((o.action==CombatAction::MoveSupported || o.action==CombatAction::Leap || o.action==CombatAction::Conceal ||
             o.action==CombatAction::RaiseGuard || o.action==CombatAction::PrimeArrow || o.action==CombatAction::PrimeMelee ||
             o.action==CombatAction::Field || o.action==CombatAction::Detonate) && o.selection!=CombatSelection::Self)
            throw std::runtime_error("Physical operation must select self: "+p.id);
        if (o.selection==CombatSelection::Target && p.target.relation==CombatTargetRule::Relation::None && ops==&p.operations)
            throw std::runtime_error("Target operation requires a target rule: "+p.id);
    }
    if (physical>1 || fields>1) throw std::runtime_error("At most one motion/detonation and one field per plan: "+p.id);
    if (!p.charge_status.empty() && !content.statuses.contains(p.charge_status)) throw std::runtime_error("Missing charge status");
    if(p.charge_on_judged_contact && p.charge_status.empty()) throw std::runtime_error("Judged-contact reaction requires a charge status");
    for(const auto &o:p.contact) {
        if(o.action!=CombatAction::Status || o.selection!=CombatSelection::Target || o.scale!=CombatScale::None ||
           content.statuses.at(o.status).scale!=CombatScale::None)
            throw std::runtime_error("Contact plans apply unscaled target statuses; flight damage keeps its native launch snapshot: "+p.id);
    }
}
} // namespace

void prepare_combat_content(Catalog &catalog, PackInputs &inputs) {
    auto content=std::make_shared<CombatContent>();
    std::map<std::string,Json,std::less<>> raw_programs;
    bool armor_factors_owned=false,armor_sounds_owned=false;
    for (unsigned d=0;d<5;++d) for(unsigned a=0;a<5;++a)
        content->armor_factors[d][a]=damage_factor(static_cast<DamageType>(d),static_cast<ArmorType>(a));
    for (unsigned a=0;a<5;++a) content->armor_sounds[a]=armor_impact_sounds[a];
    std::string origin;
    try {
        for (const auto &pack:catalog.pack_sources) {
            origin=pack.id+":modules/combat.json";
            const auto source=inputs.read_optional(pack,"modules/combat.json",module_limit);
            if (!source) continue;
            const auto module=parse(*source);
            keys(module,{"schema","files"});
            if (module.at("schema")!=1 || !module.at("files").is_array() || module.at("files").size()>32)
                throw std::runtime_error("Invalid combat module schema or file budget");
            for(const auto &file:module.at("files")) {
                const auto path=file.get<std::string>(); origin=pack.id+":"+path;
                const auto data=parse(inputs.read_required(pack,path,file_limit));
                keys(data,{"schema","statuses","abilities","tuning","armor_factors","armor_sounds"});
                if(data.at("schema")!=1) throw std::runtime_error("Invalid combat file schema");
                for(const auto &row:data.value("statuses",Json::array())) put(content->statuses,status(row),pack.replace);
                for(const auto &row:data.value("abilities",Json::array())) {
                    auto program=ability(row,catalog,inputs,pack);
                    raw_programs.insert_or_assign(program.id,row);
                    put(content->abilities,std::move(program),pack.replace);
                }
                if(data.contains("tuning")) for(auto it=data.at("tuning").begin();it!=data.at("tuning").end();++it) {
                    const double value=it.value().get<double>();
                    const auto bound=tuning_limits.find(it.key());
                    if(bound==tuning_limits.end() || !std::isfinite(value) || value<bound->second.first || value>bound->second.second)
                        throw std::runtime_error("Invalid combat tuning value: "+it.key());
                    if(content->tuning.contains(it.key()) && !pack.replace) throw std::runtime_error("Duplicate combat tuning: "+it.key());
                    content->tuning.insert_or_assign(it.key(),value);
                }
                if(data.contains("armor_factors")) {
                    if(armor_factors_owned && !pack.replace) throw std::runtime_error("Replacing armor factors requires pack replacement permission");
                    armor_factors_owned=true;
                    const auto &rows=data.at("armor_factors");
                    if(rows.size()!=5) throw std::runtime_error("Armor matrix requires five damage rows");
                    for(unsigned d=0;d<5;++d) {
                        if(rows[d].size()!=5) throw std::runtime_error("Armor matrix requires five armor columns");
                        for(unsigned a=0;a<5;++a) {
                            const double value=rows[d][a];
                            if(!std::isfinite(value)||value<0||value>100) throw std::runtime_error("Invalid armor factor");
                            content->armor_factors[d][a]=value;
                        }
                    }
                }
                if(data.contains("armor_sounds")) {
                    if(armor_sounds_owned && !pack.replace) throw std::runtime_error("Replacing armor sounds requires pack replacement permission");
                    armor_sounds_owned=true;
                    if(data.at("armor_sounds").size()!=5) throw std::runtime_error("Five armor sounds required");
                    for(unsigned a=0;a<5;++a) content->armor_sounds[a]=data.at("armor_sounds")[a].get<std::string>();
                }
                if(content->abilities.size()>256||content->statuses.size()>256||content->tuning.size()>256)
                    throw std::runtime_error("Combat definition budget exceeded");
            }
        }
        for(const auto &[id,s]:content->statuses) {
            const auto [it,inserted]=content->observations.emplace(s.observation_id,id);
            if(!inserted) throw std::runtime_error("Effect observation ID collision: "+it->second+" and "+id);
        }
        // Old packs may still publish metadata with a legacy kind. Resolve that
        // alias through the authored core program, rebinding its numeric fields.
        // New programs have no enum requirement and need no alias or C++ case.
        for(const auto &[id,a]:catalog.abilities) if(!content->abilities.contains(id)) {
            const auto alias=ability_identity(a.kind);
            const auto base=content->abilities.find(alias);
            const auto raw=raw_programs.find(alias);
            if(alias.empty() || base==content->abilities.end() || raw==raw_programs.end())
                throw std::runtime_error("Missing composed ability program: "+id);
            auto p=base->second;p.id=id;p.presentation_id=id;
            p.operations=operations(raw->second.at("operations"),a);
            p.contact=operations(raw->second.value("contact",Json::array()),a);
            content->abilities.emplace(id,std::move(p));
        }
        for(const auto &[id,p]:content->abilities) validate_program(p,*content);
        const auto setting=[&](std::string_view key,double fallback) {
            const auto it=content->tuning.find(key);return it==content->tuning.end()?fallback:it->second;
        };
        if(setting("ward.minimum_health",1)>setting("ward.maximum_health",60)) throw std::runtime_error("Ward health bounds are reversed");
        if(setting("rune.arm_time",.7)>=setting("rune.lifetime",75)) throw std::runtime_error("Rune expires before it can arm");
        for(const auto &sound:content->armor_sounds) if(!catalog.sounds.contains(sound))
            throw std::runtime_error("Unresolved combat armor response: "+sound);
        for(const auto &[id,unit]:catalog.units) for(const auto &slot:unit.extra_abilities)
            if(const auto it=content->abilities.find(slot);it!=content->abilities.end()) {
                if(!combat_equipment_compatible(unit,catalog.attacks.at(unit.attack),it->second))
                    throw std::runtime_error("Missing authored ability capability on "+id+": "+slot);
                if(it->second.resource) {
                    ActorValues values(unit.health,unit.speed,unit.mana,unit.mana_regen,unit.stamina,
                                       unit.stamina_regen,unit.jump_speed,unit.value_setup);
                    const auto pool=pool_values[static_cast<unsigned>(*it->second.resource)];
                    if(!values.has_pool(pool.current) || values.effective(pool.capacity)<catalog.abilities.at(slot).cost)
                        throw std::runtime_error("Insufficient authored ability resource on "+id+": "+slot);
                }
            }
        catalog.combat_content=std::move(content);
    } catch(const std::exception &e) { throw std::runtime_error(origin+": "+e.what()); }
}
const CombatAbility *combat_ability(const Catalog &c,std::string_view id) {
    if(!c.combat_content) return nullptr;
    const auto it=c.combat_content->abilities.find(id); return it==c.combat_content->abilities.end()?nullptr:&it->second;
}
const CombatStatus *combat_status(const Catalog &c,std::string_view id) {
    if(!c.combat_content) return nullptr;
    const auto it=c.combat_content->statuses.find(id); return it==c.combat_content->statuses.end()?nullptr:&it->second;
}
const CombatStatus *combat_status(const Catalog &c,CombatEffectId id) {
    if(!c.combat_content) return nullptr;
    const auto it=c.combat_content->observations.find(id); return it==c.combat_content->observations.end()?nullptr:combat_status(c,it->second);
}
double combat_number(const Catalog &c,std::string_view key,double fallback) {
    if(c.combat_content) { const auto it=c.combat_content->tuning.find(key); if(it!=c.combat_content->tuning.end()) return it->second; }
    return fallback;
}
double combat_damage_factor(const Catalog &c,DamageType d,ArmorType a) {
    return c.combat_content?c.combat_content->armor_factors[static_cast<unsigned>(d)][static_cast<unsigned>(a)]:damage_factor(d,a);
}
std::string_view combat_armor_sound(const Catalog &c,ArmorType a) {
    return c.combat_content?std::string_view(c.combat_content->armor_sounds[static_cast<unsigned>(a)]):armor_impact_sounds[static_cast<unsigned>(a)];
}
std::uint64_t combat_ticks(double seconds) {
    return std::max<std::uint64_t>(1,static_cast<std::uint64_t>(std::ceil(seconds/limits::step)));
}
std::string status_modifier_source(const CombatStatus &s,std::uint64_t source) {
    return s.scope==CombatStackScope::Source?s.modifier_source+":"+std::to_string(source):s.modifier_source;
}
bool combat_equipment_compatible(const UnitDef &unit,const AttackDef &attack,const CombatAbility &p) {
    if((unit.capabilities&p.required_capabilities)!=p.required_capabilities) return false;
    switch(p.weapon) {
    case CombatWeaponRequirement::Any:return true;
    case CombatWeaponRequirement::Melee:return attack.mode==AttackMode::Melee;
    case CombatWeaponRequirement::Projectile:return attack.mode==AttackMode::Projectile;
    case CombatWeaponRequirement::PhysicalProjectile:return attack.mode==AttackMode::Projectile && !attack.magical && !unit.has(Capability::Siege);
    case CombatWeaponRequirement::Heal:return attack.mode==AttackMode::Heal;
    }
    return false;
}
double combat_resource_capacity(const UnitDef &unit,const CombatAbility &p) {
    ActorValues values(unit.health,unit.speed,unit.mana,unit.mana_regen,unit.stamina,unit.stamina_regen,unit.jump_speed,unit.value_setup);
    const auto pool=p.resource?p.resource:values.ability_pool();
    return pool?values.effective(pool_values[static_cast<unsigned>(*pool)].capacity):0.;
}
} // namespace curved
