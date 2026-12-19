#include "runtime.hpp"
#include "lua_vm.hpp"
#include "sim/world.hpp"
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
int main(int argc,char **argv) {
    fs::path output;
    try {
        if(argc!=4) throw std::runtime_error("Expected repository, workshop and owned fixture roots");
        const fs::path root=argv[1], workshop=argv[2]; output=argv[3]; fs::create_directories(output);
        const auto catalog=load_catalog(root/"assets",{});
        auto ground=terrain();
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
                "return function() return {command={movement='route',destination={1,9,8,7}},memory={changed=1}} end",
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
        test("live source replacement cancels uncommitted policy controls",[&]{
            auto w=world(catalog,ground);const auto bot=spawn(*w,"core:swordsman",0,0,0);
            auto active=std::make_shared<Runtime>(catalog,ground,courier);w->set_actor_control_source(active);
            for(unsigned tick=0;tick<30;++tick)w->step();
            auto inert=std::make_shared<Runtime>(catalog,ground,empty);w->set_actor_control_source(inert);const auto at=w->inspect(bot)->position;
            for(unsigned tick=0;tick<15;++tick)w->step();
            require(!w->inspect(bot)->moving && !w->inspect(bot)->target,"Empty replacement issues no old controls");
            require(ground.space().dist(at,w->inspect(bot)->position)<0.01,"Old route does not continue after explicit source replacement");
        });
        write(output/"results.json",Json{{"passed",true},{"checks",checks},{"cases",outcomes}}.dump(2));
        std::cout<<checks<<" checks passed\n";return 0;
    } catch(const std::exception &e) {
        std::cerr<<e.what()<<"\n";
        if(!output.empty())write(output/"results.json",Json{{"passed",false},{"checks",checks},{"cases",outcomes},{"error",e.what()}}.dump(2));
        return 1;
    }
}
