#include "bots/runtime.hpp"
#include "bots/lua_vm.hpp"
#include "content/bot_profiles.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <chrono>
#ifdef CURVED_BOT_GULCH
#include "modes/gulch/match.hpp"
#endif
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace curved;
using namespace curved::bots;
namespace fs = std::filesystem;
namespace {
unsigned checks = 0;
Json outcomes = Json::array();
void require(bool value, const char *message) { ++checks; if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F run, const char *message) {
    bool failed = false; try { run(); } catch (const std::exception &) { failed = true; } require(failed, message);
}
void write(const fs::path &path, std::string_view bytes) {
    fs::create_directories(path.parent_path()); std::ofstream file(path, std::ios::binary); file << bytes;
    if (!file) throw std::runtime_error("Cannot write owned fixture");
}
std::shared_ptr<const Package> load(const fs::path &root) {
    const PackSource source{"test:fixture", root, false};
    return load_package(std::span(&source, 1), "bots.json");
}
Json definition() {
    return {{"schema", 1}, {"policies", Json::array({{{"id", "test:chosen"}, {"label", "Chosen"}, {"source", "policy.lua"}}})},
        {"bindings", {{"default", "test:chosen"}}}};
}
std::shared_ptr<const Package> program(const fs::path &root, const std::string &script) {
    write(root/"bots.json", definition().dump()); write(root/"policy.lua", script); return load(root);
}
Terrain terrain(h3::Geometry geometry = h3::Geometry::Flat) {
    MapRecipe recipe{.id="test:bot-workshop", .radius=68, .relief=0};
    recipe.geometry=geometry; recipe.curvature_radius=96; recipe.generate_scenery=false;
    recipe.layout=TerrainLayout{.height=+[](double,double){return 2.;}, .trail=+[](double,double){return 0.;}};
    return Terrain(recipe, 92217);
}
std::unique_ptr<World> world(const Catalog &catalog, const Terrain &ground) {
    auto result=std::make_unique<World>(catalog,ground,false,96,std::span<const PropPlacement>{},false);
    result->reinforce_rate=0; result->set_relation(0,1,-1,true); return result;
}
Handle spawn(World &world, const char *base, int team, double x, double z) {
    const auto &ground=world.terrain();
    const auto handle=world.spawn(base,team,ground.surface(ground.space().from_fermi(x,z)),0.);
    require(bool(handle), "Physical fixture must deploy a native actor"); return handle;
}
template<class F> void test(const char *name, F run) {
    const auto before=checks; run(); outcomes.push_back({{"case",name},{"checks",checks-before},{"passed",true}});
    std::cout<<name<<": passed ("<<checks-before<<")\n";
}
}
#include "scripted_strategy_checks.hpp"
int main(int argc,char **argv) {
    fs::path output;
    try {
        if(argc!=4) throw std::runtime_error("Expected repository, workshop and owned fixture roots");
        const fs::path root=argv[1], workshop=argv[2]; output=argv[3]; fs::create_directories(output);
        const auto catalog=load_catalog(root/"assets",{});
        auto ground=terrain();
        scripted_strategy_checks(catalog,ground,output);
        const auto field=load(workshop/"packs/field"), courier=load(workshop/"packs/courier"), empty=load(workshop/"packs/empty");
        test("external inventory and nullable selection",[&]{
            require(field->policies.size()==1 && field->modules.size()==6,"Authored inventory loads");
            require(field->select("anything:uncompiled","any:faction")!=nullptr,"Selection has no compiled class list");
            require(empty->select("anything:uncompiled","any:faction")==nullptr,"Empty inventory selects nothing");
            fs::create_directories(output/"absent"); require(load(output/"absent")->policies.empty(),"Absent optional manifest disables policy");
            auto j=definition(); j["bindings"]["units"]={{"core:swordsman",nullptr}};
            write(output/"binding/bots.json",j.dump()); write(output/"binding/policy.lua","return function() return {command={}} end");
            const auto selected=load(output/"binding");
            require(!selected->select("core:swordsman","any:faction"),"Unit can explicitly opt out");
            require(selected->select("core:archer","any:faction")!=nullptr,"Other unit retains external default");
        });
        test("content boundary rejection",[&]{
            rejects([&]{parse_document("{\"schema\":1,\"schema\":1}","duplicate");},"Duplicate keys must fail");
            auto j=definition(); j["native_policy"]="fallback"; write(output/"unknown/bots.json",j.dump());
            rejects([&]{load(output/"unknown");},"Unknown manifest field must fail");
            j=definition(); j["policies"][0]["source"]="../outside.lua";write(output/"escape/bots.json",j.dump());
            write(output/"outside.lua","return function() return {} end");
            rejects([&]{load(output/"escape");},"Parent traversal must fail");
            j=definition();j["bindings"]["default"]="test:missing";write(output/"missing/bots.json",j.dump());
            write(output/"missing/policy.lua","return function() return {} end");
            rejects([&]{load(output/"missing");},"Dangling selected policy must fail");
            rejects([&]{program(output/"syntax","return function(");},"Invalid syntax must fail preparation");
            rejects([&]{program(output/"large",std::string(70*1024,' '));},"Oversized script must fail preparation");
            const PackSource packs[]={{"test:one",workshop/"packs/field",false},{"test:two",workshop/"packs/field",false}};
            rejects([&]{load_package(packs,"bots.json");},"Unapproved pack replacement must fail");
            auto overrides=std::array{packs[0],PackSource{"test:override",workshop/"packs/field",true}};
            require(load_package(overrides,"bots.json")->policies.size()==1,"Explicit whole-record replacement succeeds");
            auto duplicate=definition();duplicate["policies"].push_back(duplicate["policies"][0]);
            write(output/"duplicate/bots.json",duplicate.dump());write(output/"duplicate/policy.lua","return function() return {command={}} end");
            const PackSource duplicated{"test:duplicate",output/"duplicate",true};
            rejects([&]{load_package(std::span(&duplicated,1),"bots.json");},"Replacement permission cannot hide duplicates within a manifest");
            rejects([&]{parse_document(std::string(20,'[')+"0"+std::string(20,']'),"deep");},"Excessive JSON nesting fails within preparation");
        });
        test("Lua sees the complete public contact observation",[&]{
            const auto p=program(output/"copied-contacts",R"(return function(ctx)
                assert(#ctx.contacts == 3)
                return {command={focus=ctx.contacts[1].ref},memory={rows=ctx.contacts}}
            end)");
            auto w=world(catalog,ground);
            const auto observer=spawn(*w,"core:swordsman",0,0,0);
            const auto closest=spawn(*w,"core:archer",1,-2,3);
            spawn(*w,"core:cleric",0,4,6);
            spawn(*w,"core:infiltrator",1,7,-4);
            auto runtime=std::make_shared<Runtime>(catalog,ground,p);
            w->set_actor_control_source(runtime);
            const auto full=runtime->observe(*w,observer);
            const auto choice=runtime->sample(*w,observer);
            const auto *receipt=runtime->diagnostics(observer);
            require(receipt && receipt->plans==1 && !receipt->failures,"Copied observation admitted by the sandbox");
            require(choice.focus==closest,"Target identity still admitted from the same contact list");
            require(receipt->memory.at("rows")==full.at("contacts"),"Every Lua field and nested contact value matches JSON");
        });
        test("compact Lua observation preserves personal abilities, fields and deployments",[&]{
            const auto p=program(output/"copied-self",R"(return function(ctx)
                assert(#ctx.self.abilities == 3 and #ctx.deployments >= 2)
                assert(#ctx.contacts == 0 and #ctx.projectiles == 0 and #ctx.evidence == 0)
                assert(#ctx.self.fields == 0)
                -- Empty Lua tables round trip through the memory API as objects.
                ctx.self.fields=nil
                return {command={},memory={self=ctx.self,deployments=ctx.deployments}}
            end)");
            for(const auto *unit:{"core:archer","core:swordsman","core:cleric","core:arcanist","core:infiltrator","core:oathkeeper"}) {
                auto w=world(catalog,ground);
                const auto observer=spawn(*w,unit,0,0,0);
                auto runtime=std::make_shared<Runtime>(catalog,ground,p);
                w->set_actor_control_source(runtime);
                auto full=runtime->observe(*w,observer);
                require(full["self"]["fields"].empty(),"Unexpected owned field");
                full["self"].erase("fields");
                runtime->sample(*w,observer);
                const auto *receipt=runtime->diagnostics(observer);
                require(receipt && receipt->plans==1 && !receipt->failures,"Personal snapshot admissible");
                require(receipt->memory.at("self")==full.at("self") &&
                    receipt->memory.at("deployments")==full.at("deployments"),"Personal Lua values differ from public observations");
                require(runtime->observe(*w,observer).at("self").contains("fields"),"Lua changed the native observation");
            }
        });
        test("actor-backed duties vary by spawn and keep exact use tokens",[&]{
            auto w=world(catalog,ground);
            const auto bot=spawn(*w,"core:swordsman",0,0,0);
            const auto pos=w->inspect(bot)->position;
            std::uint64_t serial=12,epoch=1;
            const auto token=[&]{return autonomous_object_id(AutonomousKind::Carrier,(epoch<<32)|serial);};
            w->set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &rows){
                rows.push_back({.id=token(),.kind=AutonomousKind::Carrier,.point=pos,.team=0,
                    .knowledge=AutonomousKnowledge::Public,.interactable=true});
            });
            const auto script=program(output/"variation",R"(return function(ctx)
                local object=ctx.objects[1]
                return {command={use=object.id},memory={id=object.id,variation=object.variation_id}}
            end)");
            auto runtime=std::make_shared<Runtime>(catalog,ground,script);
            w->set_actor_control_source(runtime);
            const auto sample=[&]{
                const auto full=runtime->observe(*w,bot).at("objects").at(0);
                w->step();
                const auto &memory=runtime->diagnostics(bot)->memory;
                require(memory.at("variation")==full.at("variation_id") && memory.at("id")==std::to_string(token()) &&
                        w->actor_controls(bot)->interact==token(),"Use admission lost epoch or copied an unstable variation");
                return memory.at("variation");
            };
            const auto first=sample();
            epoch=9;
            require(first==sample(),"World identity changed the same objective's variation");
            ++serial;
            require(first!=sample(),"Two different carriers received the same variation");
        });
        test("compact Lua objectives preserve match facts and independent admission",[&]{
            auto w=world(catalog,ground);
            const auto bot=spawn(*w,"core:swordsman",0,0,0);
            const auto id=autonomous_object_id(AutonomousKind::Site,101);
            const auto pos=w->inspect(bot)->position;
            w->set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &rows){
                rows.push_back({.id=id,.kind=AutonomousKind::Site,.point=pos,.team=1,
                    .knowledge=AutonomousKnowledge::Public,.contested=true,.interactable=true,
                    .progress=.625f,.variant=5,.parent=autonomous_object_id(AutonomousKind::Vehicle,3),
                    .approach=pos,.move_speed=2.5f,.weapon_range=13.25f,.mobile=true});
            },{},[](Handle){return AutonomousMatchContext{4,7,45,100,true};});
            const auto copy=program(output/"copied-objects",R"(return function(ctx)
                assert(#ctx.objects==1 and type(ctx.objects[1].id)=="string")
                return {command={use=ctx.objects[1].id},memory={objects=ctx.objects,match=ctx.match}}
            end)");
            auto runtime=std::make_shared<Runtime>(catalog,ground,copy);
            w->set_actor_control_source(runtime);
            const auto full=runtime->observe(*w,bot);
            const auto chosen=runtime->sample(*w,bot);
            const auto *receipt=runtime->diagnostics(bot);
            require(receipt && !receipt->failures && chosen.interact==id,"Exact copied object token is admitted");
            require(receipt->memory.at("objects")==full.at("objects") && receipt->memory.at("match")==full.at("match"),
                    "Compact object and match values differ from public JSON");
            const auto edited=program(output/"edited-object",R"(return function(ctx)
                ctx.objects[1].id = "0" .. ctx.objects[1].id
                return {command={use=ctx.objects[1].id}}
            end)");
            runtime=std::make_shared<Runtime>(catalog,ground,edited);
            w->set_actor_control_source(runtime);
            const auto rejected=runtime->sample(*w,bot);
            receipt=runtime->diagnostics(bot);
            require(!rejected.interact && receipt && receipt->failures==1 &&
                receipt->error.find("outside the observed usable")!=std::string::npos,
                "Lua cannot add an alternative spelling of an observed token to the native admission list");
        });
        test("crowded observations retain the nearest visible contacts",[&]{
            auto crowded = std::make_unique<World>(catalog, ground, false, 128, std::span<const PropPlacement>{}, false);
            const auto observer = spawn(*crowded, "core:swordsman", 0, 0, 0);
            for (int z = -5; z <= 5; ++z)
                for (int x = -5; x <= 5; ++x)
                    if (x || z) spawn(*crowded, "core:swordsman", (x + z) % 2 != 0, 2. * x, 2. * z);
            const auto &eye = *crowded->inspect(observer);
            std::vector<std::pair<double, RefId>> expected;
            for (const auto handle : crowded->actors()) {
                const auto &actor = *crowded->inspect(handle);
                const double distance = ground.space().dist(eye.position, actor.position);
                if (handle != observer && distance <= 60 && crowded->sees_actor(eye, actor))
                    expected.emplace_back(distance, handle.ref);
            }
            std::sort(expected.begin(), expected.end());
            Runtime runtime(catalog, ground, field);
            const auto observation = runtime.observe(*crowded, observer);
            const auto &contacts = observation.at("contacts");
            require(expected.size() > 96 && contacts.size() == 96, "Native view exercises the contact limit");
            for (std::size_t i = 0; i < contacts.size(); ++i)
                require(contacts[i].at("distance") == expected[i].first && contacts[i].at("ref") == expected[i].second,
                        "Contact order preserves distance and exact identity tie breaks");
        });
        test("scripted melee produces native contacts",[&]{
            auto w=world(catalog,ground); const auto bot=spawn(*w,"core:swordsman",0,0,0), enemy=spawn(*w,"core:swordsman",1,0,3);
            w->set_ai(enemy,false); const auto initial=w->inspect(enemy)->values.health();
            auto runtime=std::make_shared<Runtime>(catalog,ground,field); w->set_actor_control_source(runtime);
            for(unsigned tick=0;tick<240 && w->inspect(enemy);++tick) w->step();
            const auto *d=runtime->diagnostics(bot);
            require(d && d->plans>0 && d->failures==0,"Tactical Lua must run without policy errors");
            if(w->stats().melee==0) {
                write(output/"melee-debug.json",Json{{"snapshot",runtime->observe(*w,bot)},{"reason",d->reason},{"memory",d->memory},
                    {"primary",w->actor_controls(bot) && w->actor_controls(bot)->primary},
                    {"facing",w->inspect(bot)->facing_requested},{"moving",w->inspect(bot)->moving}}.dump(2));
            }
            require(w->stats().melee>0,"Lua primary request enters native weapon action");
            require(!w->inspect(enemy) || w->inspect(enemy)->values.health()<initial,"Native blade contacts apply damage");
            require(d->memory.value("decisions",0)>0,"Explicit pilot memory commits");
        });
        test("replacement courier moves without combat policy",[&]{
            auto w=world(catalog,ground); const auto bot=spawn(*w,"core:swordsman",0,0,0), enemy=spawn(*w,"core:swordsman",1,0,3);
            w->set_ai(enemy,false); const auto start=w->inspect(bot)->position;
            auto runtime=std::make_shared<Runtime>(catalog,ground,courier); w->set_actor_control_source(runtime);
            for(unsigned tick=0;tick<180;++tick) {w->step();require(!w->inspect(bot)->target,"Courier must never inherit a native target");}
            const auto *d=runtime->diagnostics(bot);
            require(d && d->failures==0 && d->policy=="courier:circles","Independent policy executes");
            require(ground.space().dist(start,w->inspect(bot)->position)>1,"Courier requests normal native travel");
            require(w->stats().melee==0 && w->stats().hits==0,"Courier never inherits native combat");
        });
        test("deletion leaves inert bots with no fallback",[&]{
            auto w=world(catalog,ground);const auto bot=spawn(*w,"core:swordsman",0,0,0), enemy=spawn(*w,"core:swordsman",1,0,2);
            auto runtime=std::make_shared<Runtime>(catalog,ground,empty);w->set_actor_control_source(runtime);
            const auto start=w->inspect(bot)->position;
            for(unsigned tick=0;tick<120;++tick) w->step();
            require(!w->inspect(bot)->target && !w->inspect(enemy)->target,"Absent scripts acquire no native targets");
            require(w->stats().melee==0 && w->stats().hits==0,"Absent scripts trigger no native attacks");
            require(ground.space().dist(start,w->inspect(bot)->position)<0.01,"Absent scripts issue no movement");
            require(w->inspect(bot)->guard_raise==0,"Absent scripts trigger no automatic guard");
        });
        test("instruction failure and memory rollback",[&]{
            const auto p=program(output/"loop","return function(ctx,memory) memory.changed=1; while true do end end");
            auto w=world(catalog,ground);const auto bot=spawn(*w,"core:swordsman",0,0,0);
            auto r=std::make_shared<Runtime>(catalog,ground,p);w->set_actor_control_source(r);w->step();
            const auto *d=r->diagnostics(bot);
            require(d && d->failures==1 && !d->error.empty(),"Instruction exhaustion is diagnosed");
            require(d->memory.empty(),"Failed call cannot commit mutated memory");
            require(!w->inspect(bot)->moving && !w->inspect(bot)->target,"Failed call is inert");
        });
        test("result validation is transactional",[&]{
            const char *bad[]={
                "return function() return {command={primary=true,cheat=true},memory={changed=1}} end",
                "return function() return {command={focus=999999999},memory={changed=1}} end",
                "return function() return {command={look={yaw=0/0,pitch=0}},memory={changed=1}} end",
                "return function() local t={};t.loop=t;return {command={},memory=t} end",
                "return function() return {command={movement='route',destination={0,9,8,7}},memory={changed=1}} end",
                "return function() return {command={abilities={{slot=1},{slot=1}}},memory={changed=1}} end"
            };
            unsigned n=0;
            for(const auto *source:bad) {
                const auto p=program(output/("invalid-"+std::to_string(n++)),source);
                auto w=world(catalog,ground); const auto bot=spawn(*w,"core:swordsman",0,0,0);
                auto r=std::make_shared<Runtime>(catalog,ground,p);w->set_actor_control_source(r);w->step();
                const auto *d=r->diagnostics(bot);
                require(d && d->failures==1,"Invalid result must reject whole decision");
                require(d->memory.empty() && w->stats().melee==0,"Invalid result has no partial state or attack");
            }
        });
        test("bounded table storage and independent calls",[&]{
            const auto p=program(output/"table-lifetime",R"(
                local retained
                return function(ctx)
                    if ctx.large then return {value=string.rep("a", 3*1024*1024)} end
                    if retained then
                        assert(ctx.snapshot ~= retained and retained[1] == ctx.index-1 and retained.mark == ctx.index-1)
                    end
                    assert(ctx.snapshot.mark == nil)
                    ctx.snapshot.mark=ctx.index
                    retained=ctx.snapshot
                    local temp={}
                    for i=1,240 do temp[i]={a=i,b=i+1,c={i,i+2,i+3,i+4}} end
                    return {index=retained.mark,last=temp[240].c[4]}
                end
            )");
            const auto *selected=p->select("core:archer","test:team");
            require(selected!=nullptr,"No table lifetime test policy");
            PolicyVm vm(*p,*selected);
            for(unsigned i=1;i<=96;++i) {
                const auto result=vm.invoke({{"index",i},{"snapshot",Json::array({i})}},Json::object(),ground.space());
                require(result.at("index")==i && result.at("last")==244,"A reused block exposed a prior table");
                require(vm.memory_bytes()>0 && vm.memory_bytes()<=2*1024*1024,"Lua memory budget drifted");
            }
            rejects([&]{vm.invoke({{"large",true}},Json::object(),ground.space());},
                    "Heap reuse bypassed the Lua allocation limit");
            require(vm.memory_bytes()<=2*1024*1024,"Failed allocation was charged as live memory");
        });
        test("sandbox and per-pilot memory",[&]{
            const auto p=program(output/"memory",R"(return function(ctx,memory)
                assert(os==nil and io==nil and package==nil and debug==nil and load==nil and pcall==nil)
                return {command={},memory={owner=ctx.self.ref,count=(memory.count or 0)+1},next_ticks=1}
            end)");
            auto w=world(catalog,ground); const auto a=spawn(*w,"core:swordsman",0,0,0), b=spawn(*w,"core:archer",0,3,0);
            auto r=std::make_shared<Runtime>(catalog,ground,p);w->set_actor_control_source(r);
            for(unsigned tick=0;tick<5;++tick) w->step();
            require(r->diagnostics(a)->failures==0 && r->diagnostics(b)->failures==0,"Sandbox assertions pass");
            require(r->diagnostics(a)->memory.at("owner")==a.ref && r->diagnostics(b)->memory.at("owner")==b.ref,"Pilot identity does not leak between VMs");
            require(r->diagnostics(a)->memory.at("count")==5 && r->diagnostics(b)->memory.at("count")==5,"Memory clocks advance independently");
            w->kill(a);w->step();r->prune(*w);require(r->live_pilots()==1,"Retired pilot releases VM and memory");
        });
        test("bounded planning does not starve later actors",[&]{
            const auto p=program(output/"fairness","return function(ctx,memory) return {command={},memory={count=(memory.count or 0)+1}} end");
            auto w=world(catalog,ground);std::vector<Handle> actors;
            for(unsigned i=0;i<36;++i) actors.push_back(spawn(*w,"core:swordsman",0,(i%6)*2.4-6,(i/6)*2.4-6));
            auto r=std::make_shared<Runtime>(catalog,ground,p);w->set_actor_control_source(r);
            for(unsigned tick=0;tick<6;++tick) {
                std::uint64_t before=0;for(auto a:actors)if(const auto *d=r->diagnostics(a))before+=d->plans;
                w->step();std::uint64_t after=0;for(auto a:actors)if(const auto *d=r->diagnostics(a))after+=d->plans;
                require(after-before<=16,"One tick respects native planning allowance");
            }
            for(auto a:actors) { const auto *d=r->diagnostics(a);require(d && d->plans>0 && d->failures==0,"Every later actor receives a successful planning turn"); }
        });
        test("metric helpers use native curved geometry",[&]{
            const auto p=program(output/"metric",R"(return function(ctx,memory)
                local q=geometry.offset(ctx.self.position,3,0,4)
                local d=geometry.distance(ctx.self.position,q)
                local back=geometry.step(ctx.self.position,q,2)
                return {command={},memory={distance=d,step=geometry.distance(ctx.self.position,back)}}
            end)");
            for(auto geometry:{h3::Geometry::Flat,h3::Geometry::Hyperbolic,h3::Geometry::Spherical}) {
                auto t=terrain(geometry);auto w=world(catalog,t);const auto a=spawn(*w,"core:swordsman",0,0,0);
                auto r=std::make_shared<Runtime>(catalog,t,p);w->set_actor_control_source(r);w->step();
                const auto *d=r->diagnostics(a);require(d && d->failures==0,"Native metric call succeeds");
                require(std::abs(d->memory.at("distance").get<double>()-5)<0.1,"Physical offset has native metric length");
                require(std::abs(d->memory.at("step").get<double>()-2)<1e-7,"Physical step retains exact requested length");
            }
        });
        test("content-only replacement changes identity",[&]{
            const auto folder=output/"replacement";
            const auto before=program(folder,"return function() return {command={},reason='first'} end");
            const auto after=program(folder,"return function() return {command={},reason='second'} end");
            require(before->fingerprint!=after->fingerprint,"Editable source bytes participate in identity");
            auto j=definition();j["policies"]=Json::array();j["bindings"]["default"]=nullptr;write(folder/"bots.json",j.dump());
            require(load(folder)->policies.empty(),"Scripts and their references can all be removed");
        });
        test("generic observed interaction preserves exact identity",[&]{
            auto w=world(catalog,ground);const auto bot=spawn(*w,"core:swordsman",0,0,0);
            require(w->set_actor_value(bot,Value::HealthCurrent,40),"Interaction fixture begins injured");
            const auto token=autonomous_object_id(AutonomousKind::Pickup,901);
            const auto site=ground.surface(ground.space().from_fermi(0,1));
            bool available=true;unsigned used=0;
            w->set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &out){
                out.push_back({.id=token,.kind=AutonomousKind::Pickup,.point=site,.team=-1,
                    .knowledge=AutonomousKnowledge::Local,.available=available,.interactable=true,.use_radius=2.});
            },[&](Handle pilot,Handle body,std::uint64_t selected,combat_ai::Credit){
                if(!available || pilot!=bot || body!=bot || selected!=token)return false;
                available=false;++used;return w->restore_value(body,Value::HealthCurrent,20);
            });
            auto r=std::make_shared<Runtime>(catalog,ground,field);w->set_actor_control_source(r);
            const auto observed=r->observe(*w,bot);
            require(observed.at("objects").at(0).at("id")==std::to_string(token),"High-bit object IDs retain exact string identity");
            w->step();require(used==1 && w->inspect(bot)->values.health()==60,"Lua interaction enters ordinary native restoration");
            require(r->diagnostics(bot)->failures==0,"Observed interaction policy succeeds");
            require(!w->use_controller_object(bot,token) && used==1,"Consumed object is revalidated at use time");
            available=true;require(w->teleport(bot,ground.surface(ground.space().from_fermi(0,10))),"Range fixture relocates through native admission");
            require(!w->use_controller_object(bot,token) && used==1,"Out-of-range use cannot reach the owner");
        });
        test("landmarks do not reveal unobserved dynamic state",[&]{
            auto w=world(catalog,ground);const auto bot=spawn(*w,"core:swordsman",0,0,0);
            const auto remote=ground.surface(ground.space().from_fermi(0,40));
            w->set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &out){
                out.push_back({.id=autonomous_object_id(AutonomousKind::Gate,1),.kind=AutonomousKind::Gate,.point=remote,.team=1,
                    .knowledge=AutonomousKnowledge::Landmark,.available=true,.occupied=true,.contested=true,.interactable=true,.sight_range=1.});
                out.push_back({.id=autonomous_object_id(AutonomousKind::Pickup,2),.kind=AutonomousKind::Pickup,.point=remote,
                    .knowledge=AutonomousKnowledge::Local,.sight_range=1.});
            });
            Runtime r(catalog,ground,field);const auto observed=r.observe(*w,bot);
            require(observed.at("objects").size()==1,"Hidden local object is omitted");
            const auto &object=observed.at("objects").at(0);
            require(!object.at("state_known").get<bool>() && !object.at("visible").get<bool>(),"Unseen landmark is marked unknown");
            require(!object.contains("owner") && !object.contains("health") && !object.contains("occupied"),"Unseen landmark exposes no current state");
        });
        test("all normal combat roles execute external policy",[&]{
            const char *roles[]={"core:swordsman","core:archer","core:arcanist","core:infiltrator","core:oathkeeper"};
            for(const auto *role:roles) {
                auto w=world(catalog,ground);const auto bot=spawn(*w,role,0,0,0), enemy=spawn(*w,"core:swordsman",1,0,5);
                w->set_ai(enemy,false);const auto initial=w->inspect(enemy)->values.health();
                auto r=std::make_shared<Runtime>(catalog,ground,field);w->set_actor_control_source(r);
                bool projectile=false;
                for(unsigned tick=0;tick<270 && w->inspect(enemy);++tick){w->step();projectile|=!w->projectiles().empty();}
                const auto *d=r->diagnostics(bot);
                require(d && d->failures==0,"Every role runs without policy errors");
                const bool damage=!w->inspect(enemy) || w->inspect(enemy)->values.health()<initial;
                if(!damage)write(output/(std::string(role).substr(5)+"-debug.json"),Json{{"snapshot",r->observe(*w,bot)},
                    {"reason",d->reason},{"memory",d->memory},{"projectiles_observed",projectile}}.dump(2));
                require(damage,"External policy must produce native damage for every hostile role");
            }
            auto w=world(catalog,ground);const auto healer=spawn(*w,"core:cleric",0,0,0), patient=spawn(*w,"core:swordsman",0,0,4);
            w->set_ai(patient,false);w->set_actor_value(patient,Value::HealthCurrent,30);
            auto r=std::make_shared<Runtime>(catalog,ground,field);w->set_actor_control_source(r);
            for(unsigned tick=0;tick<150;++tick)w->step();
            require(r->diagnostics(healer)->failures==0,"Cleric policy runs");
            require(w->stats().heals>0 && w->inspect(patient)->values.health()>45,"Lua support choice produces native healing");
        });
        test("disabled actors cannot consume every planning turn",[&]{
            const auto p=program(output/"disabled-budget","return function() return {command={}} end");
            auto w=world(catalog,ground);
            for(unsigned i=0;i<20;++i) {const auto h=spawn(*w,"core:swordsman",0,(i%5)*2.4-5,(i/5)*2.4-5);w->set_ai(h,false);}
            const auto active=spawn(*w,"core:swordsman",0,8,8);auto r=std::make_shared<Runtime>(catalog,ground,p);w->set_actor_control_source(r);
            w->step();require(r->diagnostics(active) && r->diagnostics(active)->plans==1,"Enabled later actor receives a planning turn");
        });
        test("Lua chooses a response from native team report facts",[&]{
            auto w=world(catalog,ground);const auto bot=spawn(*w,"core:swordsman",0,0,0), speaker=spawn(*w,"core:cleric",0,-3,0);
            const auto site=ground.surface(ground.space().from_fermi(0,12));
            w->set_team_chat_map("test:reports",{{"post",site,"Post"}});w->enable_chat_model(true);
            require(w->possess(speaker) && w->send_team_chat(speaker,"Move to the post"),"Human report enters native message stream");
            const auto message=w->team_chat(0).back();
            const ChatProposal proposal{.kind=ChatKind::Move,.site="post"};
            require(w->accept_chat_proposal(0,message,0,proposal)=="published","Typed report enters native validation");
            auto r=std::make_shared<Runtime>(catalog,ground,field);w->set_actor_control_source(r);w->step();
            const auto *d=r->diagnostics(bot);
            require(d && d->failures==0 && d->reason=="Responding to move","Lua selects report response");
            require(d->memory.contains("report") && !r->observe(*w,bot).at("reports").empty(),"Report identity and revision are inspectable");
            auto essential=std::make_shared<Runtime>(catalog,ground,field,[](const World &,Handle){return Json{{"essential_duty",true}};});
            w->set_actor_control_source(essential);w->step();
            require(essential->diagnostics(bot)->reason!="Responding to move","Script respects authored essential-duty observation");
        });
        test("temporary local steering releases the old route request",[&]{
            struct Exercise final : ActorControlSource {
                ActorControls command;
                bool owns(const World &,Handle) const noexcept override {return true;}
                ActorControls sample(const World &,Handle) override {return command;}
            };
            auto w=world(catalog,ground);
            const auto bot=spawn(*w,"core:swordsman",0,0,0);
            const auto target=ground.surface(ground.space().from_fermi(0,24));
            const auto dodge=ground.surface(ground.space().from_fermi(6,1));
            auto source=std::make_shared<Exercise>();
            w->set_actor_control_source(source);
            auto request=[&](ActorControls::Movement motion,h3::Vec point){
                source->command.movement=motion;
                source->command.destination=point;
                for(int i=0;i<5;++i)w->step();
            };
            const auto &space=ground.space();
            request(ActorControls::Movement::Route,target);
            require(w->inspect(bot)->moving && space.dist(w->inspect(bot)->move_goal,target)<.001,
                    "Initial route admitted");
            request(ActorControls::Movement::Local,dodge);
            require(w->inspect(bot)->moving && space.dist(w->inspect(bot)->move_goal,dodge)<.001,
                    "Short dodge is in progress");
            request(ActorControls::Movement::Route,target);
            require(w->inspect(bot)->moving && space.dist(w->inspect(bot)->move_goal,target)<.001,
                    "Reissued route replaced the uncompleted dodge");
        });
        test("live source replacement cancels uncommitted policy controls",[&]{
            auto w=world(catalog,ground);const auto bot=spawn(*w,"core:swordsman",0,0,0);
            auto active=std::make_shared<Runtime>(catalog,ground,courier);w->set_actor_control_source(active);
            for(unsigned tick=0;tick<30;++tick)w->step();
            auto inert=std::make_shared<Runtime>(catalog,ground,empty);w->set_actor_control_source(inert);const auto at=w->inspect(bot)->position;
            for(unsigned tick=0;tick<15;++tick)w->step();
            require(!w->inspect(bot)->moving && !w->inspect(bot)->target,"Empty replacement issues no old controls");
            require(ground.space().dist(at,w->inspect(bot)->position)<0.01,"Old route does not continue after explicit source replacement");
        });
        test("ordinary catalog and world attach the installed policy",[&]{
            require(catalog.bot_content && catalog.bot_content->select("core:swordsman","core:verdant"),
                "Ordinary content preparation discovers the external policy inventory");
            require(bot_learning_profiles(catalog).size()==combat_ai::classes,"Learned setup resolves through the prepared manifest");
            auto w=world(catalog,ground);const auto bot=spawn(*w,"core:swordsman",0,0,0);
            const auto enemy=spawn(*w,"core:swordsman",1,1.2,0);w->set_ai(enemy,false);
            const double hp=w->inspect(enemy)->values.health();
            for(unsigned tick=0;tick<100 && w->inspect(enemy);++tick)w->step();
            const auto report=w->actor_control_report(bot);
            require(w->externally_controlled(bot) && report && report->plans>0 && report->failures==0,
                "World installs the real provider without a test override");
            require(!w->inspect(enemy) || w->inspect(enemy)->values.health()<hp,"Installed script produces native contacts");
        });
        test("installed Lua prefers a supported scoring lane to an abstract deployment",[&]{
            auto w=world(catalog,ground);const auto bot=spawn(*w,"core:swordsman",0,0,0);
            const auto &space=ground.space();
            const auto entrance=ground.surface(space.from_fermi(-8.,0.));
            w->set_relation(0,1,-1,true);
            w->set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &objects){
                AutonomousObject stand{.id=autonomous_object_id(AutonomousKind::Stand,2),
                    .kind=AutonomousKind::Stand,.point=space.offset(entrance,0.,.2,0.),.team=1,
                    .knowledge=AutonomousKnowledge::Public,.use_radius=2.};
                stand.approach=entrance;
                objects.push_back(stand);
            },{},[](Handle){return AutonomousMatchContext{};});
            w->combat=true;
            const auto distance=space.dist(w->inspect(bot)->position,entrance);
            for(unsigned tick=0;tick<20;++tick)w->step();
            const auto report=w->actor_control_report(bot);
            require(report && !report->failures && report->reason=="Seeking opposing stand" &&
                    space.dist(w->inspect(bot)->position,entrance)<distance-.3,
                    "An opposing stand must be reached through its observed approach");
        });
        test("escorts vacate the carrier's lane at the opposing stand",[&]{
            auto w=world(catalog,ground);const auto bot=spawn(*w,"core:swordsman",0,0,0);
            const auto &space=ground.space();
            const auto home=ground.surface(space.from_fermi(25.,0.));
            const auto stand=ground.surface(space.from_fermi(-1.4,0.));
            w->set_relation(0,1,-1,true);
            w->set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &objects){
                for(int team=0;team<2;++team) {
                    const auto p=team?stand:home;
                    AutonomousObject post{.id=autonomous_object_id(AutonomousKind::Stand,team+1),
                        .kind=AutonomousKind::Stand,.point=p,.team=team,
                        .knowledge=AutonomousKnowledge::Public,.use_radius=2.};
                    post.approach=p;
                    objects.push_back(post);
                }
                AutonomousObject moving{.id=autonomous_object_id(AutonomousKind::Carrier,786),
                    .kind=AutonomousKind::Carrier,.point=stand,.team=0,
                    .knowledge=AutonomousKnowledge::Public};
                moving.carried=true;
                objects.push_back(moving);
            },{},[](Handle){return AutonomousMatchContext{};});
            w->combat=true;
            bool cleared=false;
            for(unsigned tick=0;tick<28;++tick) {
                w->step();
                if(auto info=w->actor_control_report(bot)) {
                    require(!info->failures,"Scripted handoff must use an admitted command");
                    cleared|=info->reason=="Clearing carrier lane";
                }
            }
            const auto now=w->inspect(bot)->position;
            const auto direction=space.log(stand,home);
            const auto forward=direction*(1./space.norm(direction));
            const auto to=space.log(stand,now);
            require(cleared && space.norm(to-forward*space.dot(to,forward))>2.,
                    "An escort in front of a flag carrier must physically vacate the lane");
        });
        test("installed Lua uses match facts and explicit object commands",[&]{
            auto w=world(catalog,ground);const auto bot=spawn(*w,"core:swordsman",0,0,0);
            bool carrying=true;unsigned uses=0;
            const auto home=ground.surface(ground.space().from_fermi(-7,0));
            const auto token=autonomous_object_id(AutonomousKind::Site,9);
            w->set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &objects){
                if(carrying) objects.push_back({.id=autonomous_object_id(AutonomousKind::Stand,1),
                    .kind=AutonomousKind::Stand,.point=home,.team=0,.knowledge=AutonomousKnowledge::Public,.use_radius=2.});
                else objects.push_back({.id=token,.kind=AutonomousKind::Site,.point=w->inspect(bot)->position,.team=1,
                    .knowledge=AutonomousKnowledge::Public,.interactable=true,.use_radius=2.});
            },[&](Handle pilot,Handle body,std::uint64_t id,combat_ai::Credit){
                require(pilot==bot && body==bot && id==token,"Interaction preserves the admitted actor and exact object identity");
                ++uses;return true;
            },[&](Handle){return AutonomousMatchContext{.carrying=carrying};});
            w->combat=false;w->step();
            require(!w->inspect(bot)->moving && w->actor_control_report(bot)->reason=="Waiting for match",
                "A factual inactive match makes the installed policy hold");
            w->combat=true;
            const auto distance=ground.space().dist(w->inspect(bot)->position,home);
            for(unsigned tick=0;tick<30;++tick)w->step();
            require(ground.space().dist(w->inspect(bot)->position,home)<distance-.3 && uses==0,
                "Lua returns a carried flag toward its own stand without dropping it");
            carrying=false;w->step();
            require(uses==1 && w->actor_control_report(bot)->failures==0,"Lua requests the nearby site through native use admission");
        });
        test("normal catalogs replace rename and remove policies in one executable",[&]{
            const auto run_id=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
            const auto assets=output/("normal-"+run_id)/"assets";
            fs::create_directories(assets);
            fs::copy(root/"assets/core",assets/"core",fs::copy_options::recursive);
            fs::copy(root/"assets/mounts",assets/"mounts",fs::copy_options::recursive);
            const auto manifest=assets/"core/modules/bots.json";
            auto custom=definition();custom["policies"][0]["source"]="entirely-different.lua";
            custom["learning"]={{"source","another-learning-setup.lua"}};
            fs::copy_file(root/"assets/core/combat_ai.lua",assets/"core/another-learning-setup.lua");
            write(assets/"core/combat_ai.lua","error('The old unselected filename must not run')");
            write(manifest,custom.dump());
            write(assets/"core/entirely-different.lua",
                "return function(c,m) return {command={movement='local',destination=geometry.offset(c.self.position,2,0,0)},memory=m,reason='Replacement'} end");
            auto replacement=load_catalog(assets,{});
            require(bot_learning_profiles(replacement).size()==combat_ai::classes,"Renamed learned setup resolves only through the manifest");
            require(replacement.fingerprint!=catalog.fingerprint,"Changed manifest and Lua bytes change the catalog identity");
            auto moving=world(replacement,ground);const auto pilot=spawn(*moving,"core:swordsman",0,0,0);
            const auto at=moving->inspect(pilot)->position;
            // The loaded catalog is immutable even if a file is edited underneath it.
            write(assets/"core/entirely-different.lua","return function() error('Unprepared edit') end");
            for(unsigned tick=0;tick<20;++tick)moving->step();
            require(ground.space().dist(at,moving->inspect(pilot)->position)>.3,"Renamed replacement drives a normal World");
            require(moving->actor_control_report(pilot)->failures==0,"World executes prepared source without reopening files");
            fs::rename(manifest,manifest.string()+".disabled");
            auto removed=load_catalog(assets,{});
            require(removed.bot_content && removed.bot_content->policies.empty(),"Deleted optional manifest publishes an empty package");
            require(removed.fingerprint!=replacement.fingerprint,"Missing manifest changes content identity");
            auto idle=world(removed,ground);const auto inactive=spawn(*idle,"core:swordsman",0,0,0);
            const auto target=spawn(*idle,"core:swordsman",1,1.2,0);idle->set_ai(target,false);
            const auto health=idle->inspect(target)->values.health();
            const auto position=idle->inspect(inactive)->position;
            for(unsigned tick=0;tick<30;++tick)idle->step();
            require(idle->externally_controlled(inactive) && !idle->inspect(inactive)->moving && !idle->inspect(inactive)->target,
                "Missing package stays claimed and inert with no native tactical fallback");
            require(idle->inspect(target)->values.health()==health && ground.space().dist(position,idle->inspect(inactive)->position)<.01,
                "Missing policy neither attacks nor follows an old native route");
            rejects([&]{bot_learning_profiles(removed);},"No hardcoded learned setup file is opened after inventory deletion");
            const auto goal=ground.surface(ground.space().offset(position,4,0,0));
            require(idle->move_to(inactive,goal),"An explicit movement command remains admitted");
            for(unsigned tick=0;tick<30;++tick)idle->step();
            require(ground.space().dist(position,idle->inspect(inactive)->position)>.3,"Explicit commands retain ownership of their route");
        });
#ifdef CURVED_BOT_GULCH
        test("normal Gulch session runs installed scripts through preparation and battle",[&]{
            const auto loaded=load_catalog(root/"assets",{},root/"assets/gulch","gulch:timberline");
            const gulch::Battlefield field(loaded);
            gulch::Match session(loaded,field);session.watch();
            auto &native=session.world();
            for(unsigned tick=0;tick<3600 && session.phase()==gulch::Phase::Preparation;++tick)session.step();
            require(session.phase()==gulch::Phase::Battle,"Real mode reaches its ordinary battle phase");
            unsigned plans=0;
            for(unsigned tick=0;tick<90;++tick)session.step();
            for(const auto h:native.actors()) if(native.externally_controlled(h) && native.inspect(h)->ai) {
                const auto report=native.actor_control_report(h);
                require(report && report->plans>0 && report->failures==0,"Real mode actors execute installed Lua without errors");
                plans+=unsigned(report->plans);
            }
            require(plans>=90,"Normal mode uses the integrated scheduling provider");
            require(session.policy_error().empty(),"Mode's independent authoritative rule program remains valid");
        });
#endif
        write(output/"results.json",Json{{"passed",true},{"checks",checks},{"cases",outcomes}}.dump(2));
        std::cout<<checks<<" checks passed\n";return 0;
    } catch(const std::exception &e) {
        std::cerr<<e.what()<<"\n";
        if(!output.empty())write(output/"results.json",Json{{"passed",false},{"checks",checks},{"cases",outcomes},{"error",e.what()}}.dump(2));
        return 1;
    }
}
