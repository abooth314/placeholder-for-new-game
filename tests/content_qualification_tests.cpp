#include "content/catalog.hpp"
#include "content/combat_content.hpp"
#include "content/pack_inputs.hpp"
#include "content/prepared_lua.hpp"
#include "content/matches_content.hpp"
#include "modes/match_program.hpp"
#include "modes/match_rules.hpp"
#include "modes/pack_match.hpp"
#include "sim/world.hpp"
#include "world/landscape_data.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>

namespace {
using namespace curved;
namespace fs = std::filesystem;
using Json = nlohmann::json;
unsigned assertions = 0;
void check(bool value, std::string_view message) {
    ++assertions;
    if (!value) throw std::runtime_error(std::string(message));
}
void near(double actual, double expected, std::string_view message) {
    check(std::abs(actual - expected) < 1e-7, message);
}
template<class F> void rejects(F &&fn, std::string_view message) {
    bool rejected = false;
    try { fn(); } catch (const std::exception &) { rejected = true; }
    check(rejected, message);
}
std::string read(const fs::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read qualification fixture: " + path.string());
    return {std::istreambuf_iterator<char>(input), {}};
}
void write(const fs::path &path, std::string_view bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!output) throw std::runtime_error("Cannot write qualification fixture: " + path.string());
}
Catalog load(const fs::path &root, const fs::path &user) {
    return load_catalog(root / "assets", user, {}, "qualification:duel", "qualification:field");
}
const MapRecipe &field_recipe(const Catalog &catalog) {
    const auto found = std::ranges::find(catalog.maps, "qualification:field", &MapRecipe::id);
    check(found != catalog.maps.end(), "Independent map is resolved by ID");
    return *found;
}
Json preparation(const fs::path &root, const fs::path &user) {
    const auto pack = user / "mods/qualification";
    const auto catalog = load(root, user);
    const auto sessions=discover_sessions(root/"assets",user,{});
    const auto session=std::ranges::find(sessions,"qualification:field",&SessionDef::id);
    check(session!=sessions.end() && session->rules_id=="qualification:rules",
          "Manifest-only discovery exposes the independent objective session");
    check(catalog.packs.back() == "qualification" && catalog.pack_sources.back().id == "qualification",
          "The normal enabled-pack consumer retains the actual ordered pack source");
    check(catalog.combat_content && catalog.abilities.at("qualification:regrowth").kind == AbilityKind::None,
          "Independent ability requires no new native behavior or observation enum");
    const auto *regrowth = combat_ability(catalog, "qualification:regrowth");
    check(regrowth && regrowth->script && regrowth->script->bytecode_size() > 0,
          "The independent callable is prepared before world construction");
    const auto original_script = read(pack / "regrowth.lua");
    write(pack / "regrowth.lua", original_script + "\n-- selected source bytes changed\n");
    const auto edited = load(root, user);
    check(edited.fingerprint != catalog.fingerprint &&
              combat_ability(edited, "qualification:regrowth")->script->source_fingerprint() !=
                  regrowth->script->source_fingerprint(),
          "Changed script bytes change both catalog and prepared-source identities");
    write(pack / "regrowth.lua", "return function( syntax failure");
    rejects([&] { load(root, user); }, "Bad script rejects the candidate before publication");
    check(catalog.fingerprint != edited.fingerprint && catalog.abilities.contains("qualification:regrowth"),
          "A failed candidate leaves both previously published catalogs usable");
    write(pack / "regrowth.lua", original_script);
    const auto original_combat = read(pack / "combat.json");
    auto invalid = Json::parse(original_combat);
    invalid["abilities"][0]["operations"][0]["status"] = "qualification:missing_status";
    write(pack / "combat.json", invalid.dump());
    rejects([&] { load(root, user); }, "An invalid status reference rejects preparation");
    write(pack / "combat.json", original_combat);
    const auto original_visuals=read(pack/"visuals.json");
    auto invalid_visuals=Json::parse(original_visuals);
    invalid_visuals["bindings"][0]["cast"]="qualification:missing_effect";
    write(pack/"visuals.json",invalid_visuals.dump());
    rejects([&]{load(root,user);},"A missing presentation reference rejects the cross-domain candidate");
    write(pack/"visuals.json",original_visuals);
    const auto original_audio=read(pack/"audio.json");
    auto invalid_audio=Json::parse(original_audio);
    invalid_audio["abilities"][0]["cast"]="qualification:missing_cue";
    write(pack/"audio.json",invalid_audio.dump());
    rejects([&]{load(root,user);},"A missing spatial cue rejects the cross-domain candidate");
    write(pack/"audio.json",original_audio);
    const auto original_route=read(pack/"route.lnd");
    auto changed_route=original_route;
    changed_route.back()=char(0x3f);
    write(pack/"route.lnd",changed_route);
    check(load(root,user).fingerprint!=catalog.fingerprint,"Selected numeric attachment bytes participate in catalog identity");
    changed_route[0]='X';
    write(pack/"route.lnd",changed_route);
    rejects([&]{load(root,user);},"An invalid numeric attachment rejects the candidate");
    write(pack/"route.lnd",original_route);
    check(load(root, user).fingerprint == catalog.fingerprint, "Restoring selected bytes restores identity");
    for(const auto domain:{"combat","matches","landscape","visuals","audio"}) {
        const auto module=pack/"modules"/(std::string(domain)+".json");
        const auto original=read(module);
        auto duplicate=original;
        duplicate.insert(duplicate.find('{')+1,"\"schema\":1,");
        write(module,duplicate);
        rejects([&]{load(root,user);},std::string("Duplicate JSON keys reject the ")+domain+" module");
        write(module,original);
    }
    PackSource source{"qualification", pack, false};
    PackInputs selected(std::span<const PackSource>(&source, 1));
    check(!selected.read_optional(source, "absent.json", 256), "Missing optional domains are admitted");
    rejects([&] { selected.read_required(source, "../enabled-mods.json", 256); }, "Parent path escape is rejected");
    rejects([&] { selected.read_required(source, "regrowth.lua", 3); }, "The read bound is enforced");
    const auto bytecode = prepare_lua("return function() return 1 end", "qualification:stable");
    check(bytecode.source_fingerprint() == prepare_lua("return function() return 1 end", "qualification:other-origin").source_fingerprint(),
          "Bytecode reuse identity follows source/API rather than the display origin");
    return {{"fingerprint",catalog.fingerprint},{"prepared_bytes",regrowth->script->bytecode_size()},
            {"source_hash",regrowth->script->source_fingerprint()},{"candidate_rejection",true}};
}

struct Field {
    Terrain terrain;
    std::unique_ptr<World> storage;
    World &world;
    explicit Field(const Catalog &catalog)
        : terrain(field_recipe(catalog), 18011), storage(std::make_unique<World>(catalog, terrain, false)), world(*storage) {
        world.ai = false;
        world.reinforce_rate = 0;
    }
    h3::Vec at(double x, double z) const { return terrain.surface(terrain.space().from_fermi(x,z)); }
    Handle spawn(const char *id, int faction, double x, double z) {
        auto actor = world.spawn(id, faction, at(x,z));
        check(actor && world.teleport(actor,at(x,z)), "Fixture admits a real supported actor");
        check(world.set_actor_value(actor, Value::HealthRegen, 0), "Fixture disables unrelated passive healing");
        return actor;
    }
    const Actor &actor(Handle handle) const { return *world.inspect(handle); }
    void steps(unsigned ticks) { for(unsigned i=0;i<ticks;++i) world.step(); }
    void aim(Handle from, Handle to) {
        const auto &space = terrain.space();
        const auto foot = actor(from).position;
        const auto eye = space.offset(foot,0,1.55,0);
        const auto ray = space.log(eye,space.offset(actor(to).position,0,1.12,0));
        const auto axes = space.frame(eye);
        const double x=space.dot(ray,axes.east), z=space.dot(ray,axes.north);
        PlayerIntent intent;
        intent.facing = true;
        intent.facing_yaw = space.transport_yaw(eye,foot,std::atan2(x,z));
        intent.facing_pitch = std::atan2(space.dot(ray,axes.up),std::hypot(x,z));
        world.player_intent(intent);
    }
};
const CombatEffect *effect(const Actor &actor, CombatEffectId id) {
    const auto found = std::ranges::find(actor.buffs,id,&CombatEffect::id);
    return found == actor.buffs.end() ? nullptr : &*found;
}
Json player_and_periodic(const Catalog &catalog) {
    Field field(catalog);
    auto &world = field.world;
    const auto caster = field.spawn("qualification:medic",0,0,0);
    const auto patient = field.spawn("core:swordsman",0,0,4);
    const auto enemy = field.spawn("core:swordsman",1,7,4);
    check(world.set_actor_value(patient,Value::HealthCurrent,20) && world.set_relation(0,1,-1,true), "Stage injured ally and hostile target");
    check(world.set_actor_value(caster,Value::HealMultiplier,2), "Authored heal scaling uses native actor values");
    const auto ready = field.actor(caster).ability_ready_at;
    const auto mana = field.actor(caster).values.mana();
    check(!world.use_ability(caster,AbilitySlot::RightBumper,enemy), "An invalid hostile target is rejected");
    check(!world.use_ability(caster,AbilitySlot::LeftBumper,patient), "A script failure rejects its staged heal");
    near(field.actor(caster).values.mana(),mana,"Rejected plans spend no mana");
    near(field.actor(patient).values.health(),20,"Rejected plans commit no healing");
    check(field.actor(caster).ability_ready_at == ready && field.actor(patient).buffs.empty(),
          "Rejected plans start no cooldown or status");
    check(world.possess(caster), "The player owns the independent role");
    field.aim(caster,patient);
    field.steps(18);
    check(world.queue_player_ability(caster,AbilitySlot::RightBumper), "The ordinary player slot request is queued");
    field.steps(1);
    const auto cast_tick = world.stats().ticks;
    const auto *applied = effect(field.actor(patient),4097);
    check(applied && applied->source == caster.ref && applied->definition_id == "qualification:regrowth",
          "Player input commits the independent source-attributed status");
    near(field.actor(caster).values.mana(),mana-12,"One admitted player cast pays the authored cost");
    check(world.set_actor_value(caster,Value::HealMultiplier,.5), "Change the caster after activation");
    field.steps(29);
    near(field.actor(patient).values.health(),20,"There is no early periodic pulse");
    field.steps(1);
    near(field.actor(patient).values.health(),28,"First pulse uses the cast-time multiplier after one second");
    field.steps(120);
    near(field.actor(patient).values.health(),60,"The fifth and final pulse is included at the original boundary");
    field.steps(1);
    check(!effect(field.actor(patient),4097), "The status expires after its inclusive final pulse");
    return {{"cast_tick",cast_tick},{"last_pulse_tick",cast_tick+150},{"health_after_five_pulses",field.actor(patient).values.health()},
            {"source",caster.ref},{"invalid_plan_zero_cost",true}};
}
Json sources_and_expiry(const Catalog &catalog) {
    Field field(catalog);
    auto &world=field.world;
    const auto first=field.spawn("qualification:medic",0,-3,0);
    const auto second=field.spawn("qualification:medic",0,3,0);
    const auto patient=field.spawn("core:swordsman",0,0,4);
    const double speed=field.actor(patient).values.effective(Value::MoveSpeed);
    check(world.apply_content_status(patient,"qualification:pace",first), "The public content-status path accepts a pack definition");
    near(field.actor(patient).values.effective(Value::MoveSpeed),speed*1.25,"First source applies one modifier");
    check(world.apply_content_status(patient,"qualification:pace",first), "Same-source refresh is admitted");
    near(field.actor(patient).values.effective(Value::MoveSpeed),speed*1.25,"Same-source refresh does not multiply twice");
    field.steps(15);
    check(world.apply_content_status(patient,"qualification:pace",second), "A different source applies independently");
    near(field.actor(patient).values.effective(Value::MoveSpeed),speed*1.25*1.25,"Authored source-scoped modifiers stack independently");
    field.steps(45);
    near(field.actor(patient).values.effective(Value::MoveSpeed),speed*1.25,"Only the first source expires at its deadline");
    field.steps(15);
    near(field.actor(patient).values.effective(Value::MoveSpeed),speed,"Final expiry restores the exact baseline");
    check(world.set_actor_value(patient,Value::HealthCurrent,20) && world.apply_content_status(patient,"qualification:regrowth",first),
          "Stage actor-scoped competing status sources");
    check(world.apply_content_status(patient,"qualification:regrowth",second), "The second actor-scoped source replaces the first");
    check(std::ranges::count(field.actor(patient).buffs,4097,&CombatEffect::id)==1 && effect(field.actor(patient),4097)->source==second.ref,
          "Actor scope retains exactly the replacement source");
    return {{"source_scope_expiry",true},{"actor_scope_replacement",true},{"baseline_speed",speed}};
}
Json autonomous(const Catalog &catalog) {
    Field field(catalog);
    auto &world=field.world;
    const auto medic=field.spawn("qualification:medic",0,0,0);
    const auto patient=field.spawn("core:swordsman",0,0,4);
    check(world.set_actor_value(patient,Value::HealthCurrent,20) && world.set_ai(patient,false),"Bot fixture fixes an injured patient");
    world.ai=true;
    bool cast=false;
    std::uint64_t tick=0;
    for(unsigned i=0;i<120 && !cast;++i) {
        world.step();
        const auto *status=effect(field.actor(patient),4097);
        cast=status && status->source==medic.ref;
        tick=world.stats().ticks;
    }
    check(cast,"An autonomous native bot casts the independent slot ability");
    return {{"cast",cast},{"tick",tick},{"source",medic.ref}};
}
Json layout(const Catalog &catalog) {
    Field field(catalog);
    auto &world=field.world;
    LandscapeEvaluation selected(catalog.landscape_content);
    const LandscapeTable<std::array<double,2>> route("qualification/route");
    check(route.size()==2 && route[0]==std::array{-6.,0.} && route[1]==std::array{6.,0.},
          "The independent bounded attachment is evaluated by its typed native consumer");
    const auto actor=field.spawn("qualification:medic",0,route[0][0],route[0][1]);
    const auto start=field.actor(actor).position,goal=field.at(route[1][0],route[1][1]);
    check(world.move_to(actor,goal),"A loaded route endpoint is admitted by native walking");
    world.ai=true;
    for(unsigned tick=0;tick<240 && field.terrain.space().dist(field.actor(actor).position,goal)>.7;++tick)
        world.step();
    const double remaining=field.terrain.space().dist(field.actor(actor).position,goal);
    check(remaining<.7 && field.terrain.space().dist(start,field.actor(actor).position)>10,
          "The actor traverses the authored field using real supported movement");
    check(std::ranges::any_of(world.objects(),[](const auto &object){return object.base=="qualification:platform";}),
          "The independent procedural placement reaches native world objects");
    return {{"attachment_rows",route.size()},{"native_remaining_m",remaining},{"traversed",true}};
}
Json matches(const fs::path &root,const Catalog &catalog) {
    const auto *definition=match_definition(catalog,"qualification:rules");
    check(definition&&definition->program&&definition->control.cap==12,"The independent match is prepared with its callable");
    MatchProgram program(definition->program);
    MatchProgramState state;
    state.scores={0,0}; state.owners={-1}; state.tick=17;
    check(program.dispatch({"qualification_award",0,0,0},state),"The prepared match composes a native transaction");
    check(state.scores[0]==4&&state.owners[0]==0&&state.timers.at("qualification")==47,
          "Score, owner and timer operations commit together");
    const auto bad=prepare_lua("return function(event,state) native.score(0,7); native.owner(99,0) end","qualification:invalid_match");
    MatchProgram rejected(bad);
    check(!rejected.dispatch({"test",0,0,0},state)&&state.scores[0]==4&&state.owners[0]==0,
          "Invalid native match operation rolls back an earlier staged score");
    check(program.dispatch({"qualification_finish",0,0,0},state)&&state.complete&&state.winner==0,
          "The script publishes one native match result");
    check(!program.dispatch({"qualification_award",0,0,0},state)&&state.scores[0]==4,
          "A completed match refuses a second result or award");
    Field field(catalog);
    const auto player=field.spawn("qualification:medic",0,0,4);
    check(field.world.possess(player),"Independent match deployment possesses a real fighter");
    PackMatchSession session(field.world,*definition);
    session.advance();
    check(session.request_channel(player,0),"The shared validated objective action starts a player channel");
    field.steps(2); session.advance();
    check(field.world.damage_actor(player,1,1),"Native hostile damage interrupts the claim");
    field.steps(1); session.advance();
    check(session.view().objectives[0].attacker==-1&&session.view().scores[0]==0,
          "An interrupted channel grants no ownership or score");
    check(session.request_channel(player,0),"The player may start a fresh uninterrupted claim");
    for(unsigned tick=0;tick<180&&!session.complete();++tick) { field.world.step(); session.advance(); }
    const auto result=session.view();
    check(result.complete&&result.winner==0&&result.scores[0]==12&&result.objectives[0].owner==0&&session.script_error().empty(),
          "Native channels, capture, timed income and the authored cap finish the independent match");
    const auto sequence=session.event_sequence();
    session.advance(); session.advance();
    check(session.event_sequence()==sequence&&session.view().scores[0]==12,
          "Repeated observation of the completed tick publishes no extra score or result");
    const auto copper=load_catalog(root/"assets",{},root/"src/modes/coppermere/content","coppermere:field");
    const auto tide=load_catalog(root/"assets",{},root/"src/modes/tideglass/content","tideglass:reach");
    const auto *copper_def=match_definition(copper,"coppermere:field");
    const auto *tide_def=match_definition(tide,"tideglass:reach");
    check(copper_def&&tide_def,"Both shipped scoring definitions are selected from their actual packs");
    ControlMatch before(copper_def->control),after(tide_def->control);
    check(before.finish_channel(0,0,0)==ControlChange::Claimed&&after.finish_channel(0,0,0)==ControlChange::Claimed,
          "Both scoring fixtures start a neutral claim");
    unsigned copper_award=0,tide_award=0;
    for(MatchTick tick=1;tick<=copper_def->control.claim;++tick) {
        const auto result=before.advance(tick);
        if(tick==copper_def->control.claim) copper_award=result.awards[0];
    }
    for(MatchTick tick=1;tick<=tide_def->control.claim;++tick) {
        const auto result=after.advance(tick);
        if(tick==tide_def->control.claim) tide_award=result.awards[0];
    }
    check(copper_award==0&&before.scores()[0].resources==0&&before.scores()[0].bases==1,
          "Coppermere's due first capture earns no same-tick income");
    check(tide_award==2&&after.scores()[0].resources==2&&after.scores()[0].bases==1,
          "Tideglass's due first capture contributes to that tick's income");
    ControlMatch copper_final(copper_def->control),tide_final(tide_def->control);
    for(std::size_t site=0;site<4;++site) check(copper_final.set_owner(site,0),"Stage four previously held Coppermere sites");
    for(std::size_t site=0;site<2;++site) check(tide_final.set_owner(site,0),"Stage two previously held Tideglass sites");
    check(copper_final.finish_channel(4,0,0)==ControlChange::Claimed&&tide_final.finish_channel(2,0,0)==ControlChange::Claimed,
          "Stage each final capture on a coincident income deadline");
    unsigned copper_final_award=0,tide_final_award=0;
    for(MatchTick tick=1;tick<=copper_def->control.claim;++tick) {
        const auto value=copper_final.advance(tick);
        if(tick==copper_def->control.claim) copper_final_award=value.awards[0];
    }
    for(MatchTick tick=1;tick<=tide_def->control.claim;++tick) {
        const auto value=tide_final.advance(tick);
        if(tick==tide_def->control.claim) tide_final_award=value.awards[0];
    }
    check(copper_final_award==10&&copper_final.scores()[0].resources==200&&copper_final.scores()[0].bases==5,
          "Coppermere's final capture retains the old four-base award on that tick");
    check(tide_final_award==30&&tide_final.scores()[0].resources==175&&tide_final.scores()[0].bases==3,
          "Tideglass's final capture earns the new three-base award on that tick");
    return {{"independent_transaction",true},{"invalid_operation_rollback",true},
            {"native_match_winner",result.winner},{"native_match_score",result.scores[0]},
            {"native_channel_interruption",true},{"match_events",sequence},
            {"coppermere_capture_tick_award",copper_award},{"tideglass_capture_tick_award",tide_award},
            {"coppermere_final_capture_award",copper_final_award},{"tideglass_final_capture_award",tide_final_award}};
}
} // namespace

int main(int argc,char **argv) {
    fs::path output;
    Json receipt={{"success",false}};
    try {
        check(argc==3,"Expected project root and task-owned evidence directory");
        const fs::path root=fs::absolute(argv[1]);
        const auto run=std::chrono::system_clock::now().time_since_epoch().count();
        output=fs::absolute(argv[2])/std::to_string(run);
        check(output.generic_string().starts_with((root/"out").generic_string()+"/"),"Native evidence stays under repository out");
        fs::create_directories(output);
        const auto user=output/"user";
        fs::copy(root/"tests/fixtures/content-qualification/user",user,fs::copy_options::recursive);
        receipt["preparation"]=preparation(root,user);
        const auto catalog=load(root,user);
        receipt["player_periodic"]=player_and_periodic(catalog);
        receipt["sources_expiry"]=sources_and_expiry(catalog);
        receipt["autonomous"]=autonomous(catalog);
        receipt["layout"]=layout(catalog);
        receipt["matches"]=matches(root,catalog);
        receipt["success"]=true;
        receipt["assertions"]=assertions;
        write(output/"receipt.json",receipt.dump(2));
        std::cout<<"PASS integrated content qualification: "<<assertions<<" assertions; "<<output.string()<<'\n';
        return 0;
    } catch(const std::exception &error) {
        receipt["error"]=error.what();
        receipt["assertions"]=assertions;
        if(!output.empty()) write(output/"receipt.json",receipt.dump(2));
        std::cerr<<"FAIL integrated content qualification: "<<error.what()<<'\n';
        return 1;
    }
}
