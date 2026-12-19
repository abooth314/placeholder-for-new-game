#include "ai/field_policy.hpp"
#include "app/combat_session.hpp"
#include "app/field_showcase.hpp"
#include "sim/world.hpp"
#include "ui/interface_models.hpp"
#include "ui/interface_teams.hpp"
#include <fstream>
#include <iostream>

using namespace curved;
namespace ai=curved::combat_ai;
namespace fs=std::filesystem;
using Json=nlohmann::json;

namespace {
void require(bool v,const char *message) {
    if(!v)throw std::runtime_error(message);
}
template<typename F> void rejected(F fn) {
    try {fn();} catch(const std::exception &) {return;}
    throw std::runtime_error("Accepted a write to the frozen roster");
}
}

int main(int argc,char **argv) try {
    require(argc==2 || argc==3,"Expected game root and optional new private settings fixture");
    const auto assets=fs::absolute(argv[1])/"assets";
    fs::path profile;
    if(argc==3) {
        profile=fs::absolute(argv[2]);
        require(!fs::exists(profile) && fs::create_directory(profile),"Expected new fixture directory");
    }
    CombatModelLibrary library;
    library.use_profile(assets,profile);
    const auto id=field_model_id();
    const auto key=interface_model_key(id);
    const auto other=CombatModelId{id.weights,{}};
    require(id!=other && key!=interface_model_key(other),"Conflated Field with the trainable typed network");
    require(library.find(id) && library.find(other) && library.checkpoints(id).empty(),"Roster missing or writable");
    for(unsigned i=0;i<ai::weight_set_names.size();++i)
        require(library.find({static_cast<ai::WeightSet>(i),{}}),"Old model missing");
    auto settings=Settings{};
    apply_interface_model({{"type","model.select"},{"model",key}},library,settings.combat_ai_model);
    const auto view=observe_interface_models(library,settings.combat_ai_model,false);
    require(settings.combat_ai_model==id && view["selected_model"]==key && std::ranges::any_of(view["models"],
        [&](const auto &m){return m["id"]==key && m["read_only"]==true && m["visible"]==true;}),
        "Roster not selectable through the ordinary menu");
    rejected([&]{apply_interface_model({{"type","model.edit"},{"model",key},{"name","renamed"}},library,settings.combat_ai_model);});
    rejected([&]{library.edit(id,"unsaved","",false);});
    rejected([&]{(void)combat_checkpoint(profile,id);});
    rejected([&]{(void)combat_test_directory(profile,id);});
    auto catalog=load_catalog(assets,{},assets/"testingroom");
    author_combat_drill(catalog);
    auto drill=CombatDrillOptions{};
    field_drill(FieldShowcase::Range,drill);
    require(!drill.shaped && !drill.supervised_demonstration && drill.copies==1 &&
            drill.classes.size()==1 && drill.targets==DrillTargets::Moving,"Invalid range configuration");
    auto recipe=combat_drill_recipe(catalog.factions.size(),drill);
    const auto radius=recipe.curvature_radius;
    const Terrain terrain(std::move(recipe),drill.seed,radius);
    const auto props=combat_drill_props(terrain,drill);
    CombatSession session;
    World world(catalog,terrain,false,64,std::span<const PropPlacement>{props},false);
    const auto &first=catalog.factions.at(0);
    const auto &second=catalog.factions.at(1);
    {
        Settings original;
        original.combat_ai_faction=1;
        original.combat_ai_mode=ai::Mode::Learn;
        original.teams[second.id].model=other;
        original.teams[second.id].classes={"core:cleric"};
        CombatAiOptions requested;
        requested.mode=ai::Mode::Learn;
        requested.checkpoint="saved-checkpoint";
        requested.ai_test_fresh=true;
        requested.field_policy="private-roster";
        const auto options=field_battle_options(requested);
        require(!options.mode && options.checkpoint.empty() && !options.ai_test_fresh &&
                options.field_policy==requested.field_policy && field_battle_options({}).field_policy.empty(),
                "Exhibition lost the external roster or applied unrelated training overrides");
        auto show=original;
        field_teams(show,catalog);
        require(show.team_combat_model(first)==id && show.team_combat_mode(first,0,2)==ai::Mode::Frozen &&
                show.team_combat_mode(second,1,2)==ai::Mode::Off,"Exhibition team override failed");
        show.show_fps=!original.show_fps;
        restore_field_teams(show,original);
        require(show.combat_ai_model==original.combat_ai_model && show.combat_ai_faction==1 &&
                show.combat_ai_mode==ai::Mode::Learn && show.teams.size()==1 &&
                show.teams.at(second.id).model==other && show.teams.at(second.id).classes==original.teams.at(second.id).classes &&
                show.show_fps!=original.show_fps,"Exhibition leaked teams or lost a display preference");
    }
    const auto assign=[&](const std::string &team,const char *mode){
        return apply_interface_teams({{"team",team},{"model",key},{"mode",mode}},settings,world,library,2,{},false).combat;
    };
    require(assign(first.id,"Learn") && assign(second.id,"Off"),"Team model control did not dispatch");
    require(settings.team_combat_mode(first,0,2)==ai::Mode::Frozen &&
            settings.team_combat_mode(second,1,2)==ai::Mode::Off,"Training or scripting request changed incorrectly");
    if(!profile.empty()) {
        const auto file=profile/"test.json";
        Input input;
        settings.save(file,input);
        Settings loaded;
        require(loaded.load(file,input)==SettingsLoad::Loaded && loaded.combat_ai_model==id &&
                loaded.teams.at(first.id).model==id && loaded.teams.at(second.id).mode==ai::Mode::Off,
                "Lost Field selection across settings reload");
        settings=loaded;
        std::ifstream source(file);
        auto saved=Json::parse(source);
        saved["combat_ai_model_copy"]="123456789abcdef0";
        const auto invalid=profile/"invalid.json";
        std::ofstream(invalid)<<saved;
        Settings before;
        require(before.load(invalid,input)==SettingsLoad::Rejected && !before.combat_ai_model.field,
                "A writable copy impersonated Field");
    }
    session.configure(world,assets,profile,settings,{},2);
    require(session.error().empty(),session.error().c_str());
    const auto *learner=world.combat_ai_controller(0);
    require(learner && learner->field_policy() && world.combat_mode(0)==ai::Mode::Frozen &&
            world.combat_mode(1)==ai::Mode::Off && !world.combat_ai_controller(1),"Changed the scripted team");
    const auto initial=learner->digest();
    std::ifstream manifest(field_model_folder(assets)/"roster.json");
    require(Json::parse(manifest).at("roster")==std::to_string(initial),"Loaded roster identity mismatch");
    world.start_combat_drill(drill);
    for(unsigned i=0;i<660;++i)world.step();
    const auto row=session.report(world);
    require(learner->stats().cpu_inferences>50 && !learner->stats().missed && !learner->training_updates() &&
            learner->digest()==initial && row.at("field_banks").size()==6 &&
            row.at("team_models").at(first.id).at("weight_set")=="Field","Invalid Test Cell inference or identity");
    std::cout<<"Field "<<initial<<"   inferences "<<learner->stats().cpu_inferences<<"   updates 0\n";
    require(assign(second.id,"Frozen"),"Could not select second team");
    session.configure(world,assets,profile,settings,{},2);
    require(world.combat_ai_controller(1)==learner,"Same roster was loaded twice");
    const auto wrong=assets/"does-not-exist";
    session.configure(world,wrong,profile,settings,{},2);
    require(!session.error().empty() && world.combat_ai_controller(0)==learner,
            "A missing roster was silently replaced");
    require(assign(first.id,"Off") && assign(second.id,"Off"),"Could not restore scripting");
    session.configure(world,assets,profile,settings,{},2);
    require(session.error().empty() && !world.combat_ai_controller(0) && !world.combat_ai_controller(1),
            "A disabled roster still controls a team");
    session.finish();
    {
        auto fixture=std::make_unique<World>(catalog,terrain,false,64,std::span<const PropPlacement>{props},false);
        Settings exhibit;
        field_teams(exhibit,catalog);
        CombatSession watch;
        watch.configure(*fixture,assets,profile,exhibit,{},2);
        require(watch.error().empty(),"Could not bind the firing line");
        field_drill(FieldShowcase::Longbow,drill);
        require(drill.firing_line && drill.distractions==DrillDistractions::Off,"Longbow lane setup");
        fixture->start_combat_drill(drill);
        const auto &lane=fixture->combat_drill()->lanes().front();
        const auto &h=terrain.space();
        const auto origin=fixture->inspect(lane.trainee)->position;
        auto prev=fixture->inspect(lane.target)->position;
        const auto range=h.dist(origin,prev);
        require(range>31.5 && range<37.5,"Longbow range not physically distant");
        double distance=0;
        for(unsigned i=0;i<219;++i) {
            fixture->step();
            const auto here=fixture->inspect(lane.target)->position;
            distance+=h.dist(prev,here);
            prev=here;
            require(h.dist(origin,fixture->inspect(lane.trainee)->position)<.05,"Shooter left the firing line");
        }
        const auto *controller=fixture->combat_ai_controller(0);
        require(distance>10 && controller && controller->digest()==initial &&
                !controller->stats().missed && !controller->training_updates() &&
                fixture->errors().empty(),"Firing line target, identity or continuity");
        const auto &score=lane.score();
        std::cout<<"Longbow range "<<range<<" target travel "<<distance
                 <<" shots "<<fixture->stats().shots<<" resolved "<<score.resolved_projectiles
                 <<" projectile hits "<<score.projectile_hits<<" moving hits "<<score.moving_hits<<"\n";
        require(fixture->stats().shots && score.resolved_projectiles && score.projectile_hits &&
                score.moving_hits, "The shipped archer must hit a moving longbow target");
        watch.finish();
    }
    if(!profile.empty())require(!fs::exists(profile/"combat-ai"),"A frozen run created a checkpoint tree");
    std::cout<<"Field picker, teams, settings, inference and rollback passed\n";
    return 0;
} catch(const std::exception &e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
