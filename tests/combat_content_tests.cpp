#include "content/combat_content.hpp"
#include "content/pack_inputs.hpp"
#include "sim/world.hpp"
#include <nlohmann/json.hpp>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace curved;
namespace fs=std::filesystem;
using Json=nlohmann::json;
namespace {
unsigned assertions=0;
void require(bool ok,const char *why) {++assertions;if(!ok) throw std::runtime_error(why);}
void near(double actual,double expected,const char *why) {require(std::abs(actual-expected)<1e-7,why);}
void write(const fs::path &path,std::string_view value) {
    fs::create_directories(path.parent_path());std::ofstream out(path,std::ios::binary);out<<value;
    if(!out) throw std::runtime_error("Cannot write combat fixture");
}
Json read(const fs::path &path) {std::ifstream in(path);return Json::parse(in);}
bool inside(const fs::path &path,const fs::path &root) {
    const auto relative=fs::weakly_canonical(path).lexically_relative(fs::weakly_canonical(root));
    return !relative.empty() && relative!="." && !relative.has_root_path() && *relative.begin()!="..";
}
struct Arena {
    std::unique_ptr<World> storage;
    World &world;
    const Terrain &terrain;
    Arena(const Catalog &c,const Terrain &t):storage(std::make_unique<World>(c,t,false,8,std::span<const PropPlacement>{},false)),world(*storage),terrain(t) {
        world.ai=false;world.reinforce_rate=0;world.set_relation(0,1,-1,true);
    }
    Handle spawn(const std::string &unit,int team,double x,double z) {
        const auto at=terrain.surface(terrain.space().from_fermi(x,z));const auto handle=world.spawn(unit,team,at);
        require(handle && world.teleport(handle,at),"supported actor spawned by normal native deployment");
        world.set_actor_value(handle,Value::HealthRegen,0);world.set_actor_value(handle,Value::ManaRegen,0);
        return handle;
    }
    const Actor &actor(Handle h) const {const auto *a=world.inspect(h);if(!a) throw std::runtime_error("Missing actor");return *a;}
    void steps(unsigned count) {for(unsigned i=0;i<count;++i) world.step();}
    const CombatEffect *effect(Handle h,CombatEffectId id) const {
        for(const auto *list:{&actor(h).buffs,&actor(h).debuffs})
            for(const auto &e:*list) if(e.id==id && e.active(world.stats().ticks)) return &e;
        return nullptr;
    }
};
void renew(const Catalog &c,const Terrain &t) {
    Arena a(c,t);auto &w=a.world;
    const auto caster=a.spawn("core:cleric",0,0,0), patient=a.spawn("core:swordsman",0,0,4),enemy=a.spawn("core:swordsman",1,0,8);
    require(w.possess(caster) && w.set_actor_value(patient,Value::HealthCurrent,20) &&
            w.set_actor_value(caster,Value::HealMultiplier,2),"Renew stages a wounded ally and cast-time multiplier");
    const auto rejected=w.digest();const auto sounds=w.sounds().size(),effects=w.effects().size();
    require(!w.use_ability(caster,AbilitySlot::RightBumper,enemy) && w.digest()==rejected &&
            w.sounds().size()==sounds && w.effects().size()==effects,"invalid target has zero effects, cost and cooldown");
    const double mana=a.actor(caster).values.mana();
    require(w.use_ability(caster,AbilitySlot::RightBumper,patient),"player Renew executes a real slot command");
    near(a.actor(caster).values.mana(),mana-12,"Renew spends the authored mana once");
    const auto *e=a.effect(patient,renew_effect);
    require(e && e->source==caster.ref && e->definition_id=="core:renew" && e->expires==151 && e->next_pulse==30 &&
            e->data[0]==8,"Renew retains its numeric observation identity, source and exact boundary");
    require(a.actor(caster).ability_gesture.presentation_id=="core:renew" &&
            std::ranges::any_of(w.effects(),[](const auto &v){return v.presentation_id=="core:renew";}),"Renew emits immutable presentation identity");
    a.steps(29);near(a.actor(patient).values.health(),20,"Renew has no immediate pulse");
    a.steps(1);near(a.actor(patient).values.health(),28,"Renew first pulse occurs one second later");
    w.set_actor_value(caster,Value::HealMultiplier,4);
    a.steps(119);near(a.actor(patient).values.health(),52,"Renew keeps its cast-time healing snapshot");
    a.steps(1);near(a.actor(patient).values.health(),60,"Renew includes the final pulse at five seconds");
    a.steps(1);require(!a.effect(patient,renew_effect),"Renew expires on the next tick after its final pulse");
    require(w.apply_content_status(patient,"core:renew",caster),"content-status entry uses the same Renew scheduler");
    a.steps(8);require(w.apply_content_status(patient,"core:renew",caster),"same source can refresh Renew");
    require(a.actor(patient).buffs.size()==1 && a.effect(patient,renew_effect)->next_pulse==w.stats().ticks+30,
            "same-source replacement resets one pulse schedule");
    const auto other=a.spawn("core:cleric",0,3,0);
    require(w.apply_content_status(patient,"core:renew",other) && a.actor(patient).buffs.size()==1 &&
            a.effect(patient,renew_effect)->source==other.ref,"a competing caster replaces the actor-scoped Renew instance");
    require(w.kill(other),"Renew source can die independently");
    a.steps(30);near(a.actor(patient).values.health(),64,"the snapshotted Renew continues after source death");
}
void independent_player_and_bot(const Catalog &c,const Terrain &t) {
    const auto *status=combat_status(c,"combatprobe:resolve");require(status,"independent status prepared");
    require(c.abilities.at("combatprobe:second_wind").kind==AbilityKind::None,"independent ID adds no ability enum case");
    for(bool bot:{false,true}) {
        Arena a(c,t);auto &w=a.world;
        const auto caster=a.spawn("combatprobe:healer",0,0,0),patient=a.spawn("core:swordsman",0,0,4);
        w.set_actor_value(patient,Value::HealthCurrent,20);
        w.set_actor_value(caster,Value::HealMultiplier,2);
        const double mana=a.actor(caster).values.mana();
        if(bot) {
            w.set_ai(patient,false);w.ai=true;
            for(unsigned i=0;i<20 && !a.effect(patient,status->observation_id);++i) a.steps(1);
            require(a.effect(patient,status->observation_id),"bot planner casts the independent definition through its equipped slot");
            w.ai=false;
        } else {
            require(w.possess(caster) && w.use_ability(caster,AbilitySlot::RightBumper,patient),"player casts independent definition through equipped slot");
            near(a.actor(caster).values.mana(),mana-5,"independent definition uses its explicit mana resource");
            require(a.actor(caster).ability_gesture.presentation_id=="combatprobe:second_wind","new ID publishes its own gesture identity");
        }
        const auto effect=*a.effect(patient,status->observation_id);
        require(effect.source==caster.ref && effect.data[0]==6 && effect.ability_id=="combatprobe:second_wind",
                "independent status stores cast snapshot and source under its own stable identity");
        const double health=a.actor(patient).values.health();
        a.steps(static_cast<unsigned>(effect.next_pulse-w.stats().ticks));
        near(a.actor(patient).values.health(),health+6,"independent status uses the shared periodic operation");
    }
}
void rejection(const Catalog &c,const Terrain &t) {
    Arena a(c,t);auto &w=a.world;
    const auto caster=a.spawn("combatprobe:healer",0,0,0),patient=a.spawn("core:swordsman",0,0,4);
    w.set_actor_value(patient,Value::HealthCurrent,20);w.possess(caster);
    auto before=w.digest();auto sounds=w.sounds().size(),effects=w.effects().size();
    require(!w.use_ability(caster,AbilitySlot::LeftBumper,patient) && w.digest()==before &&
            w.sounds().size()==sounds && w.effects().size()==effects,"Lua failure after staging an operation is atomic");
    require(w.combat_content_error().find("combatprobe:script_failure")!=std::string_view::npos,
            "runtime script failure retains its authored source identity for diagnostics");
    for(unsigned i=0;i<16;++i) require(w.add_modifier(patient,{"combat-test:"+std::to_string(i),Value::MoraleBias,0,1,0}),"fill real modifier capacity");
    before=w.digest();
    require(!w.use_ability(caster,AbilitySlot::BothBumpers,patient) && w.digest()==before &&
            a.actor(patient).values.health()==20 && a.actor(patient).buffs.empty(),"a later modifier-capacity rejection rolls back an earlier staged heal and cost");
    for(unsigned i=0;i<16;++i) w.remove_modifier(patient,"combat-test:"+std::to_string(i));
    require(w.use_ability(caster,AbilitySlot::BothBumpers,patient),"the same composed plan commits when all operations fit");
    near(a.actor(patient).values.health(),25,"admitted composition heals once");
    require(a.actor(patient).values.modifiers().size()==2,"admitted composition installs both modifiers");
}
void source_stacks_and_pickups(const Catalog &c,const Terrain &t) {
    Arena a(c,t);auto &w=a.world;
    const auto target=a.spawn("core:swordsman",0,0,0),first=a.spawn("core:cleric",0,3,0),second=a.spawn("core:cleric",0,-3,0);
    const double speed=a.actor(target).values.effective(Value::MoveSpeed);
    require(w.apply_content_status(target,"combatprobe:source_stack",first) &&
            w.apply_content_status(target,"combatprobe:source_stack",first) &&
            w.apply_content_status(target,"combatprobe:source_stack",second),"source-scoped effects accept two sources and a stack refresh");
    const auto *s=combat_status(c,"combatprobe:source_stack");
    require(a.actor(target).buffs.size()==2 && a.actor(target).buffs[0].stacks==2,"same source caps stacks; different sources retain separate records");
    near(a.actor(target).values.effective(Value::MoveSpeed),speed*1.1*1.1*1.1,"source-owned modifiers compose with explicit stacks");
    require(w.clear_combat_effect(target,s->observation_id,first.ref),"one source can be cleared");
    near(a.actor(target).values.effective(Value::MoveSpeed),speed*1.1,"clearing removes only that source's modifiers");
    a.steps(30);near(a.actor(target).values.effective(Value::MoveSpeed),speed,"expiry removes the remaining status-owned modifier");
    require(w.apply_content_status(target,"core:swiftness"),"pickup can apply an unsourced authored status");
    near(a.actor(target).values.effective(Value::MoveSpeed),speed*1.6,"pickup applies the native movement modifier");
    require(!w.apply_content_status(target,"missing:status"),"unknown pickup status is rejected");
    const auto enemy=a.spawn("core:swordsman",1,0,8);
    require(w.apply_content_status(target,"combatprobe:burn",enemy),"typed damaging periodic status admitted");
    const auto hp=a.actor(target).values.health();a.steps(15);
    require(a.actor(target).values.health()<hp,"damage pulse uses native typed damage");
    w.set_actor_value(target,Value::StaminaRegen,0);w.damage_value(target,Value::StaminaCurrent,20);
    const auto stamina=a.actor(target).values.stamina();
    require(w.apply_content_status(target,"combatprobe:rested"),"typed periodic resource restoration admitted");
    a.steps(15);near(a.actor(target).values.stamina(),stamina+3,"resource pulse uses the existing validated pool");
}
void bad_content(const fs::path &root,const fs::path &user,const fs::path &pack,const Catalog &loaded) {
    const auto original=read(pack/"combat.json");
    auto bad=original;bad["abilities"][0]["operations"][0]["status"]="missing:status";
    write(pack/"combat.json",bad.dump());
    bool rejected=false;try{(void)load_catalog(root/"assets",user);}catch(const std::exception &){rejected=true;}
    require(rejected && loaded.abilities.contains("combatprobe:second_wind"),"invalid reference rejects the candidate without changing live content");
    write(pack/"combat.json",original.dump());
    write(pack/"second_wind.lua","return function(context, actions) actions.action(1); actions.action(1) end\n");
    const auto changed=load_catalog(root/"assets",user);
    require(changed.fingerprint!=loaded.fingerprint,"changed Lua bytes replace the prepared program and fingerprint");
    auto recipe=changed.maps.front();recipe.relief=0;recipe.rolling_hills=false;
    Terrain terrain(recipe,8147);Arena a(changed,terrain);
    auto caster=a.spawn("combatprobe:healer",0,0,0),patient=a.spawn("core:swordsman",0,0,4);
    a.world.set_actor_value(patient,Value::HealthCurrent,20);a.world.possess(caster);const auto before=a.world.digest();
    require(!a.world.use_ability(caster,AbilitySlot::RightBumper,patient) && a.world.digest()==before,"duplicate Lua operation is bounded and atomic");
    write(pack/"second_wind.lua","return function(context, actions) while true do end end\n");
    const auto budget=load_catalog(root/"assets",user);Arena b(budget,terrain);
    caster=b.spawn("combatprobe:healer",0,0,0);patient=b.spawn("core:swordsman",0,0,4);
    b.world.set_actor_value(patient,Value::HealthCurrent,20);b.world.possess(caster);const auto budget_before=b.world.digest();
    require(!b.world.use_ability(caster,AbilitySlot::RightBumper,patient) && b.world.digest()==budget_before,"instruction budget rejects before any world mutation");
    write(pack/"second_wind.lua","this is invalid Lua");rejected=false;
    try{(void)load_catalog(root/"assets",user);}catch(const std::exception &){rejected=true;}
    require(rejected,"invalid Lua text is rejected during content preparation");
}
}
int main(int argc,char **argv) {
    fs::path root,fixture;
    try {
        if(argc!=2) throw std::runtime_error("Expected repository root");
        root=fs::weakly_canonical(fs::absolute(argv[1]));
        const auto stamp=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        fixture=root/"out/content-migration-20261118/combat/native-fixtures"/stamp;
        require(inside(fixture,root),"test fixture stays inside the repository");
        const auto user=fixture/"user",pack=user/"mods/combatprobe";
        fs::create_directories(pack);
        fs::copy(root/"tests/fixtures/combat-pack",pack,fs::copy_options::recursive);
        write(user/"enabled-mods.json",R"({"schema":1,"enabled":["combatprobe"]})");
        const auto catalog=load_catalog(root/"assets",user);
        require(catalog.combat_content && catalog.combat_content->abilities.size()>=21,"18 shipped programs and independent programs prepared");
        auto recipe=catalog.maps.front();recipe.relief=0;recipe.rolling_hills=false;recipe.generate_scenery=false;
        Terrain terrain(recipe,8147);
        renew(catalog,terrain);independent_player_and_bot(catalog,terrain);rejection(catalog,terrain);
        source_stacks_and_pickups(catalog,terrain);bad_content(root,user,pack,catalog);
        const auto holding=root/"out/manual-delete/content-migration-combat-20261118/native-fixtures"/stamp;
        require(inside(fixture,root) && inside(holding,root),"test-owned cleanup paths verified before move");
        fs::create_directories(holding.parent_path());fs::rename(fixture,holding);
        write(root/"out/content-migration-20261118/combat/native-result.json",
              Json{{"state","passed"},{"assertions",assertions},{"holding_folder",holding.generic_string()}}.dump(2));
        std::cout<<"PASS combat_content ("<<assertions<<" assertions)\n";return 0;
    } catch(const std::exception &e) {
        std::cerr<<"FAIL combat_content: "<<e.what()<<"\nfixture: "<<fixture<<'\n';return 1;
    }
}
