#include "runtime.hpp"
#include "preview.hpp"
#include "sim/world.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace curved;
using namespace curved::bots;
namespace fs=std::filesystem;
namespace {
std::string read(const fs::path &path) {
    std::ifstream input(path,std::ios::binary);if(!input)throw std::runtime_error("Cannot read scenario");
    return {std::istreambuf_iterator<char>(input),{}};
}
}
int main(int argc,char **argv) {
    try {
        if(argc!=6) throw std::runtime_error("Usage: bot_workshop REPOSITORY PACK MANIFEST SCENARIO OUTPUT");
        const fs::path root=argv[1],pack=argv[2],scenarioPath=argv[4],output=argv[5];fs::create_directories(output);
        const auto setup=parse_document(read(scenarioPath),scenarioPath.string());
        fields(setup,{"schema","geometry","radius","ticks","actors","objectives"},"scenario");
        if(setup.at("schema")!=1)throw std::runtime_error("Unsupported scenario");
        const auto ticks=setup.at("ticks").get<unsigned>();if(ticks>900)throw std::runtime_error("Preview tick allowance exceeded");
        auto catalog=load_catalog(root/"assets",{});
        MapRecipe recipe{.id="workshop:physical-preview",.radius=setup.value("radius",68.),.relief=0};
        const auto geometry=setup.value("geometry",std::string("flat"));
        recipe.geometry=geometry=="hyperbolic"?h3::Geometry::Hyperbolic:geometry=="spherical"?h3::Geometry::Spherical:h3::Geometry::Flat;
        recipe.curvature_radius=96;recipe.generate_scenery=false;
        recipe.layout=TerrainLayout{.height=+[](double,double){return 2.;},.trail=+[](double,double){return 0.;}};
        Terrain terrain(recipe,92217);World world(catalog,terrain,false,96,std::span<const PropPlacement>{},false);
        world.reinforce_rate=0;world.set_relation(0,1,-1,true);
        const PackSource source{"workshop:selected",pack,false};const auto policies=load_package(std::span(&source,1),argv[3]);
        const auto extras=setup.value("objectives",Json::array());
        auto runtime=std::make_shared<Runtime>(catalog,terrain,policies,[&](const World &,Handle){return Json{{"objectives",extras}};});
        world.set_actor_control_source(runtime);
        if(!setup.at("actors").is_array()||setup.at("actors").size()>32)throw std::runtime_error("Invalid preview actor inventory");
        for(const auto &record:setup.at("actors")) {
            fields(record,{"unit","faction","east","north","yaw","enabled","health"},"actor fixture");
            const auto handle=world.spawn(record.at("unit").get<std::string>(),record.at("faction").get<int>(),
                terrain.surface(terrain.space().from_fermi(record.at("east").get<double>(),record.at("north").get<double>())),record.value("yaw",0.));
            if(!handle)throw std::runtime_error("Scenario actor could not be deployed");
            world.set_ai(handle,record.value("enabled",true));
            if(record.contains("health"))world.set_actor_value(handle,Value::HealthCurrent,record.at("health").get<double>());
        }
        Json frames=Json::array();
        const auto capture=[&](unsigned tick){
            const auto name="frame-"+std::to_string(tick)+".bmp";render_preview(world,*runtime,output/name);
            Json actors=Json::array();
            for(const auto handle:world.actors()) {
                const auto *a=world.inspect(handle);const auto at=terrain.space().fermi(a->position);
                Json entry{{"ref",handle.ref},{"unit",a->base},{"faction",a->faction},{"health",a->values.health()},
                    {"fermi",at},{"target",a->target.ref},{"moving",a->moving}};
                if(const auto *d=runtime->diagnostics(handle)) {
                    entry["policy"]=d->policy;entry["reason"]=d->reason;entry["plans"]=d->plans;entry["errors"]=d->failures;
                    entry["last_error"]=d->error;entry["memory"]=d->memory;
                }
                actors.push_back(std::move(entry));
            }
            frames.push_back({{"tick",tick},{"file",name},{"actors",actors},{"hits",world.stats().hits},{"melee",world.stats().melee}});
        };
        capture(0);
        for(unsigned tick=1;tick<=ticks;++tick){world.step();if(tick==ticks/2||tick==ticks)capture(tick);}
        std::ofstream receipt(output/"receipt.json");receipt<<Json{{"package_fingerprint",policies->fingerprint},{"frames",frames},
            {"scope","isolated native physics and procedural chart renderer; active game unchanged"}}.dump(2);
        std::cout<<"Captured "<<frames.size()<<" isolated native frames; package "<<policies->fingerprint<<"\n";return 0;
    } catch(const std::exception &e){std::cerr<<e.what()<<"\n";return 1;}
}
