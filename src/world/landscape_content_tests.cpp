#include "content/catalog.hpp"
#include "content/pack_inputs.hpp"
#include "sim/world.hpp"
#include "world/landscape_data.hpp"
#include <bit>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>
#include <thread>
#include <atomic>
#ifdef CURVED_LANDSCAPE_STORMGLASS
#include "modes/stormglass/battlefield.hpp"
#endif
#ifdef CURVED_LANDSCAPE_SALTWAKE
#include "modes/saltwake/battlefield.hpp"
#include "modes/saltwake/recipe_export.hpp"
#include "modes/saltwake/ship_art.hpp"
#endif
#include "modes/gulch/battlefield.hpp"
#include "modes/valley/battlefield.hpp"
#ifdef CURVED_LANDSCAPE_CINDERLOCK
#include "modes/cinderlock/battlefield.hpp"
#endif
#ifdef CURVED_LANDSCAPE_COPPERMERE
#include "modes/coppermere/battlefield.hpp"
#endif
#ifdef CURVED_LANDSCAPE_KILNWATER
#include "modes/kilnwater/battlefield.hpp"
#endif
#ifdef CURVED_LANDSCAPE_TIDEGLASS
#include "modes/tideglass/battlefield.hpp"
#endif
namespace fs = std::filesystem;
using namespace curved;
using Json = nlohmann::json;
namespace {
void check(bool ok, const char *message) { if (!ok) throw std::runtime_error(message); }
void write(const fs::path &path, std::string_view data) {
    fs::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary); stream.write(data.data(), std::streamsize(data.size()));
    check(bool(stream), "Failed writing landscape fixture");
}
void integer(std::string &bytes, std::uint64_t value, unsigned width) {
    for (unsigned i = 0; i < width; ++i) bytes.push_back(char((value >> (8 * i)) & 255));
}
std::string grid(double lift, unsigned side=3) {
    std::string result = "CWL1"; integer(result, 1, 4);
    const std::string id = "landtest/height";
    integer(result, id.size(), 2); result += id;
    integer(result, 6, 1); integer(result, 0, 1); integer(result, side*side, 4); integer(result, side*side*8, 4);
    for (unsigned i = 0; i < side*side; ++i) integer(result, std::bit_cast<std::uint64_t>(lift + i * .125), 8);
    return result;
}
template<class Call> void rejects(Call &&call, const char *message) {
    bool rejected = false; try { call(); } catch (const std::exception &) { rejected = true; }
    check(rejected, message);
}
#ifdef CURVED_LANDSCAPE_SALTWAKE
void ship_cache_isolation(const fs::path &root) {
    const auto catalog=load_catalog(root/"assets",{},root/"src/modes/saltwake/content",saltwake::session);
    const auto first=catalog.landscape_content;
    std::string original;
    {LandscapeEvaluation scope(first);original=saltwake::ship_art_parts(0).front().asset;}
    auto replacement=std::make_shared<LandscapeContent>();
    replacement->tables=first->tables;
    auto &asset=replacement->tables.at("saltwake/controls-ship_art-hpp/alliance_ship_parts").records.at(0).array.at(0);
    check(asset.kind==LandscapeValue::Kind::String,"Ship fitting asset is not a record string");
    asset.string=original=="cutter"?"horde_gunship":"cutter";
    check(catalog.visuals.contains("saltwake:"+asset.string),"Replacement ship fitting visual is unavailable");
    {LandscapeEvaluation scope(replacement);
        check(std::string_view(saltwake::ship_art_parts(0).front().asset)==asset.string,
              "Ship fitting cache retained another catalog's borrowed strings");}
    {LandscapeEvaluation scope(first);
        check(std::string_view(saltwake::ship_art_parts(0).front().asset)==original,
              "Replacement ship fitting changed the first content set");}
}
#endif
void custom_layout(const fs::path &root) {
    const auto output = root / "out/content-migration-20261118/landscape/native";
    const auto user = output / "profile";
    const auto pack = user / "mods/landtest";
    write(user / "enabled-mods.json", R"({"schema":1,"enabled":["landtest"]})");
    write(pack / "pack.json", R"({"schema":1,"api":1,"id":"landtest","dependencies":["core"],"replace":false,"files":["maps.json"]})");
    write(pack / "maps.json", R"({"schema":1,"maps":[{"id":"landtest:grid","name":"Independent layout","description":"Native pack grid fixture","grass":[0.3,0.5,0.2],"water":[0.1,0.3,0.5],"radius":40,"relief":0,"rivers":0,"generate_scenery":false,"home_sites":[[-6,-6],[-6,6],[0,0],[6,-6],[6,6]]}]})");
    Json module = {{"schema",1},{"attachments",{"height.lnd"}}, {"layouts", Json::array({{
        {"map","landtest:grid"}, {"grid",{{"columns",3},{"rows",3},{"east",-8},{"north",-8},{"east_step",8},{"north_step",8}}},
        {"height","landtest/height"}, {"placements",Json::array({{{"visual","core:watchtower"},{"name","Independent tower"},
            {"site",{6.,6.,.0}},{"yaw",.37},{"scale",.5},{"snap_to_ground",true}}})}
    }})}};
    write(pack / "modules/landscape.json", module.dump()); write(pack / "height.lnd", grid(3));
    const auto load = [&] { return load_catalog(root / "assets", user, {}, {}, "landtest:grid"); };
    const auto first = load(); const Terrain a(first.maps.front(), 1);
    check(std::abs(a.height(a.space().from_fermi(0,0)) - 3.5) < 1e-12, "Pack grid did not reach native height evaluator");
    const World world(first,a,false,5);
    const auto placed = std::ranges::find(world.objects(), std::string("Independent tower"), &WorldObject::name);
    check(placed != world.objects().end(), "Pack placement did not reach native object construction");
    check(std::abs(placed->yaw-.37)<1e-12 && placed->scale==.5, "Native placement frame changed");
    std::optional<Terrain> detached;
    { const auto transient=load(); detached.emplace(transient.maps.front(),1); }
    check(std::abs(detached->height(detached->space().from_fermi(0,0))-3.5)<1e-12,
          "Terrain did not retain attachment storage after its catalog was released");
    write(pack / "height.lnd", grid(4));
    const auto second = load(); const Terrain b(second.maps.front(),1);
    check(first.fingerprint != second.fingerprint, "Changed landscape attachment did not change fingerprint");
    check(std::abs(a.height(a.space().from_fermi(0,0))-3.5)<1e-12, "Replacement changed the old world's retained data");
    check(std::abs(b.height(b.space().from_fermi(0,0))-4.5)<1e-12, "Replacement grid was not evaluated");
    std::atomic<bool> isolated = true;
    const auto sample = [&](const Terrain &t, double expected) {
        for (unsigned i=0;i<128;++i)
            if (std::abs(t.height(t.space().from_fermi(0,0))-expected)>1e-12) isolated = false;
    };
    std::thread old_world([&] { sample(a,3.5); });
    std::thread new_world([&] { sample(b,4.5); });
    old_world.join();new_world.join();check(isolated,"Concurrent native evaluators shared a content input");
    auto truncated=grid(3); truncated.pop_back(); write(pack / "height.lnd",truncated);
    rejects(load,"Truncated landscape attachment accepted");
    auto bad=grid(3); bad[0]='X'; write(pack/"height.lnd",bad);
    rejects(load,"Unknown landscape attachment version accepted");
    write(pack/"height.lnd",grid(3));module["attachments"]={"../escape.lnd"};write(pack/"modules/landscape.json",module.dump());
    rejects(load,"Escaping landscape attachment accepted");
    module["attachments"]={"height.lnd","height.lnd"};write(pack/"modules/landscape.json",module.dump());
    rejects(load,"Duplicate landscape table accepted without replacement permission");
    module["attachments"]={"height.lnd"};module["layouts"][0]["height"]="landtest:missing";write(pack/"modules/landscape.json",module.dump());
    rejects(load,"Unknown layout table accepted");
    module["layouts"][0]["height"]="landtest/height";write(pack/"modules/landscape.json",module.dump());
    write(pack/"height.lnd",grid(std::numeric_limits<double>::quiet_NaN()));
    rejects(load,"Nonfinite layout sample accepted");
    write(pack/"height.lnd",grid(3));
    const auto original_module=module;
    module["layouts"][0]["grid"]["columns"]=2;module["layouts"][0]["grid"]["rows"]=2;
    module["layouts"][0]["grid"]["east_step"]=16;module["layouts"][0]["grid"]["north_step"]=16;
    write(pack/"modules/landscape.json",module.dump());write(pack/"height.lnd",grid(3,2));
    const auto minimal=load();const Terrain minimal_terrain(minimal.maps.front(),1);
    check(std::abs(minimal_terrain.height(minimal_terrain.space().from_fermi(0,0))-3.1875)<1e-12,
          "Minimal data grid changed its bilinear samples");
    const World minimal_world(minimal,minimal_terrain,false,5);
    module=original_module;write(pack/"modules/landscape.json",module.dump());write(pack/"height.lnd",grid(3));
#ifdef CURVED_LANDSCAPE_SALTWAKE
    ship_cache_isolation(root);
#endif
    write(output/"result.json",Json({{"state","passed"},{"checks",{"independent_pack_native_grid","native_placement_frame","changed_bytes_fingerprint", "world_lifetime_isolation", "truncation", "version", "containment", "duplicate", "invalid_reference"}}}).dump(2));
}
Json visual(const VisualRecipe &r) {
    constexpr std::array primitives{"box","cone","roof","beam","ellipsoid","canopy","leaf","flame","beacon","triangle","gourd"};
    constexpr std::array finishes{"plain","masonry","boards","shingles","weave","mineral","bark","birch","foliage","plain","plain","slate","setts","plain","candle","waterfall","filaments"};
    constexpr std::array materials{"grass","road","mud","water","bridge","rubble","leaves","stone","paving","stairs","wood","furniture","barrel","rail","grave","crypt"};
    constexpr std::array emitters{"","torch","candle","lantern"};
    Json result={{"id",r.id},{"parts",Json::array()}};
    for(const auto &p:r.parts) {
        Json q={{"primitive",primitives.at(unsigned(p.primitive))},{"center",p.center},{"size",p.size},{"color",p.color},
            {"end",p.end},{"tint",p.tint},{"motion",p.motion},{"sides",p.sides},{"solid",p.solid},{"walkable",p.walkable},
            {"material",materials.at(unsigned(p.material))},{"finish",finishes.at(unsigned(p.finish))},{"opacity",p.opacity},
            {"collision_only",p.collision_only}};
        if(p.primitive!=Primitive::Beam&&p.primitive!=Primitive::Leaf&&p.primitive!=Primitive::Triangle)q.erase("end");
        if(p.primitive==Primitive::Triangle)q["tip"]=p.tip;
        if(p.latitude_bands!=4)q["latitude_bands"]=p.latitude_bands;
        if(p.square_profile)q["square_profile"]=true;
        if(p.rise_x!=std::array<float,2>{})q["rise_x"]=p.rise_x;
        if(p.rise_z!=std::array<float,2>{})q["rise_z"]=p.rise_z;
        if(p.gable_color)q["gable_color"]=*p.gable_color;
        if(p.gable_finish)q["gable_finish"]=finishes.at(unsigned(*p.gable_finish));
        if(p.lining_color)q["lining_color"]=*p.lining_color;
        if(!p.carvings.empty())q["carvings"]=p.carvings;
        result["parts"].push_back(std::move(q));
    }
    if(!r.surfaces.empty()) {result["surfaces"]=Json::array();for(const auto &s:r.surfaces)result["surfaces"].push_back({{"center",s.center},{"size",s.size},{"rise_x",s.rise_x},{"rise_z",s.rise_z},{"material",materials.at(unsigned(s.material))}});}
    if(!r.interiors.empty()){result["interiors"]=Json::array();for(const auto &s:r.interiors)result["interiors"].push_back({{"center",s.center},{"size",s.size}});}
    if(!r.route_points.empty())result["route_points"]=r.route_points;
    if(!r.lights.empty()){result["lights"]=Json::array();for(const auto &s:r.lights)result["lights"].push_back({{"center",s.center},{"color",s.color},{"radius",s.radius},{"intensity",s.intensity},{"flicker",s.flicker},{"emitter",emitters.at(unsigned(s.emitter))}});}
    return result;
}
void export_art(const fs::path &root, const char *mode, const char *scenario, const std::function<void(Catalog&)> &build,
                const fs::path &receipt = {}) {
    const auto pack=root/"src/modes"/mode/"content";
    Json module;{std::ifstream stream(pack/"modules/landscape.json");stream>>module;}
    auto catalog=load_catalog(root/"assets",{},pack,scenario);
    std::set<std::string> regenerate;
    for(const auto &file:module.value("definitions",std::vector<std::string>{})) {
        if(!file.starts_with("landscape/generated-art-"))continue;
        if(!fs::exists(pack/file))continue;
        Json document;{std::ifstream stream(pack/file);stream>>document;}
        for(const auto &value:document.at("visuals"))regenerate.insert(value.at("id"));
    }
    for(const auto &id:regenerate)catalog.visuals.erase(id);
    std::set<std::string> before;for(const auto &[id,r]:catalog.visuals){(void)r;before.insert(id);}
    {LandscapeAuthoring author;build(catalog);}
    std::vector<std::string> definitions=module.value("definitions",std::vector<std::string>{});
    std::erase_if(definitions,[](const auto &name){return name.starts_with("landscape/generated-art-");});
    Json required=Json::array();Json receipts=Json::array();Json chunk={{"schema",1},{"visuals",Json::array()}};
    const auto flush=[&] {
        if(chunk["visuals"].empty())return;
        const auto name="landscape/generated-art-"+std::to_string(receipts.size())+".json";
        const auto bytes=chunk.dump();check(bytes.size()<2*1024*1024,"Generated recipe file exceeds catalog bound");
        write(pack/name,bytes+'\n');definitions.push_back(name);receipts.push_back({{"file",name},{"visuals",chunk["visuals"].size()},{"bytes",bytes.size()}});
        chunk["visuals"]=Json::array();
    };
    std::size_t max_routes=0,max_parts=0;
    for(const auto &[id,r]:catalog.visuals)if(id.starts_with(std::string(mode)+":")) {
        required.push_back(id);max_routes=std::max(max_routes,r.route_points.size());max_parts=std::max(max_parts,r.parts.size());
        if(before.contains(id))continue;
        const auto value=visual(r);
        if(chunk["visuals"].size()>=64 || chunk.dump().size()+value.dump().size()>1500000)flush();
        chunk["visuals"].push_back(value);
    }
    flush();module["definitions"]=definitions;module["required_visuals"]=required;
    write(pack/"modules/landscape.json",module.dump(2)+'\n');
    write(receipt.empty() ? root/"out/content-migration-20261118/landscape"/(std::string(mode)+"-art-export.json") : receipt,
          Json({{"state","exported"},{"recipes",required.size()},{"max_parts",max_parts},{"max_route_points",max_routes},{"files",receipts}}).dump(2)+'\n');
    std::cout<<mode<<": "<<required.size()<<" prepared recipes, "<<receipts.size()<<" new JSON files, max routes "<<max_routes<<'\n';
}
void export_controls(const fs::path &root) { export_landscape_control_files(root); }
void warm_controls(const fs::path &root, std::string_view selected={}) {
    LandscapeEvaluation scope(default_landscape_content());
    const auto warm=[&](const char *mode,const char *scenario,const auto &build) {
        if(!selected.empty()&&selected!=mode)return;
        const auto pack=(std::string_view(mode)=="gulch"||std::string_view(mode)=="valley")?root/"assets"/mode:root/"src/modes"/mode/"content";
        std::cout<<"Loading landscape "<<mode<<std::endl;
        {auto catalog=load_catalog(root/"assets",{},pack,scenario);build(catalog);}
        std::cout<<"Loaded landscape "<<mode<<std::endl;
    };
    warm("gulch","gulch:timberline",[](Catalog &c){
        const gulch::Battlefield field(c);
        // This later navigation query was formerly absent from the export warmup.
        (void)field.approach_point(0,gulch::Lane::Tunnel,0);
    });
    warm("valley","valley:rimegate",[](Catalog &c){const valley::Battlefield field(c);});
#ifdef CURVED_LANDSCAPE_CINDERLOCK
    warm("cinderlock",cinderlock::session_id,[](Catalog &c){const cinderlock::Battlefield field(c);});
#endif
#ifdef CURVED_LANDSCAPE_COPPERMERE
    warm("coppermere","coppermere:field",[](Catalog &c){
        const coppermere::Battlefield field(c);
        const auto &layout=field.terrain.recipe().layout;
        check(layout&&bool(layout->ground_cover),"Coppermere cover evaluator missing");
        const auto cover=layout->ground_cover(0,0,0);
        check(std::isfinite(cover[0])&&std::isfinite(cover[1]),"Coppermere cover evaluator returned nonfinite data");
    });
#endif
#ifdef CURVED_LANDSCAPE_KILNWATER
    warm("kilnwater",kilnwater::id,[](Catalog &c){const kilnwater::Battlefield field(c);});
#endif
#ifdef CURVED_LANDSCAPE_TIDEGLASS
    warm("tideglass",tideglass::scenario_id,[](Catalog &c){const tideglass::Battlefield field(c);});
#endif
}
void verify_exported_content(const fs::path &root, std::string_view selected={}, unsigned passes=1,
                             const fs::path &receipt={}) {
    const std::set<std::string_view> modes{"gulch","valley","cinderlock","coppermere","kilnwater","tideglass","stormglass","saltwake"};
    check(selected.empty()||modes.contains(selected),"Unknown landscape verification mode");
    for(unsigned pass=0;pass<passes;++pass) {
    warm_controls(root,selected);
    const auto verify=[&](const char *mode,const char *scenario,const auto &build) {
        if(!selected.empty()&&selected!=mode)return;
        std::cout<<"Verifying prepared landscape "<<mode<<std::endl;
        const auto pack=root/"src/modes"/mode/"content";
        {
        auto catalog=load_catalog(root/"assets",{},pack,scenario);
        const auto visuals=catalog.visuals.size(), units=catalog.units.size(), attacks=catalog.attacks.size();
        const auto fingerprint=catalog.fingerprint;build(catalog);
        check(visuals==catalog.visuals.size()&&units==catalog.units.size()&&attacks==catalog.attacks.size()&&fingerprint==catalog.fingerprint,
              "Battlefield construction generated unprepared content");
        }
        std::cout<<"Verified prepared landscape "<<mode<<std::endl;
    };
#ifdef CURVED_LANDSCAPE_STORMGLASS
    verify("stormglass",stormglass::session_id,[](Catalog &c){const stormglass::Battlefield field(c);});
#endif
#ifdef CURVED_LANDSCAPE_SALTWAKE
    verify("saltwake",saltwake::session,[](Catalog &c){const saltwake::Battlefield field(c);});
#endif
    }
    const auto name=selected.empty()?std::string("native-export-consumers.json"):"native-"+std::string(selected)+"-consumers.json";
    write(receipt.empty() ? root/"out/content-migration-20261118/landscape"/name : receipt,
          Json({{"state","passed"},{"authoring_scope",false},{"passes",passes},{"mode",selected.empty()?"all":std::string(selected)},
                {"checks",{"native_maps_reloaded_from_pack_controls","no_catalog_mutation_during_battlefield_construction"}}}).dump(2));
}
} // namespace
int main(int argc,char **argv) {
    try {
        const auto root=argc>1?fs::path(argv[1]):fs::current_path();
        if(argc>2&&std::string_view(argv[2])=="--verify-recipes") {
            verify_exported_content(root);return 0;
        }
        if(argc>3&&std::string_view(argv[2])=="--verify-mode") {
            verify_exported_content(root,argv[3],2);return 0;
        }
#ifdef CURVED_LANDSCAPE_STORMGLASS
        if(argc>3&&std::string_view(argv[2])=="--export-stormglass") {
            {
            LandscapeAuthoring author;
            warm_controls(root,"stormglass");
            export_art(root,"stormglass",stormglass::session_id,[](Catalog &c){
                stormglass::author_catalog_art(c);
                const stormglass::Battlefield field(c);
            },fs::path(argv[3]));
            }
            verify_exported_content(root,"stormglass",2,fs::path(argv[3]).parent_path()/"prepared-consumers.json");
            return 0;
        }
#endif
        if(argc>2&&std::string_view(argv[2])=="--export-recipes") {
            {
            LandscapeAuthoring author;
            warm_controls(root);
#ifdef CURVED_LANDSCAPE_STORMGLASS
            export_art(root,"stormglass",stormglass::session_id,[](Catalog &c){
                stormglass::author_catalog_art(c);
                const stormglass::Battlefield field(c);
            });
#endif
#ifdef CURVED_LANDSCAPE_SALTWAKE
            export_art(root,"saltwake",saltwake::session,[](Catalog &c){
                saltwake::author_catalog_art(c);
                const saltwake::Battlefield field(c);
            });
#endif
            export_controls(root);
            }
            verify_exported_content(root);
            return 0;
        }
        custom_layout(root);std::cout<<"PASS landscape native pack consumers and rejection cases\n";return 0;
    }catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}
}
