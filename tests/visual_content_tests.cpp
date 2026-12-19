#include "app/runtime.hpp"
#include "content/catalog.hpp"
#include "content/pack_inputs.hpp"
#include "content/visuals_content.hpp"
#include "ui/character_hud.hpp"
#include "ui/icons.hpp"
#include "view/actor_gesture.hpp"
#include "view/actor_motion.hpp"
#include "view/renderer.hpp"
#include "view/rune_art.hpp"
#include "view/spell_art.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace curved;
namespace fs = std::filesystem;
namespace {
unsigned assertions = 0;
void require(bool condition, const char *message) {
    ++assertions;
    if (!condition) throw std::runtime_error(message);
}
template<class F> void rejects(F operation, const char *message) {
    bool failed = false;
    try { operation(); } catch (const std::exception &) { failed = true; }
    require(failed,message);
}
double flat(double,double) { return 0; }
Terrain test_terrain(const Catalog &catalog) {
    auto recipe = catalog.maps.front();
    recipe.id="visual-proof:ground"; recipe.radius=68; recipe.area_scale=1;
    recipe.relief=recipe.rivers=0; recipe.rolling_hills=recipe.crypt=false;
    recipe.keep_cellar.reset(); recipe.buildings.clear();
    TerrainLayout layout; layout.height=[](double,double){return 3.;}; layout.trail=flat;
    for (unsigned i=0;i<catalog.factions.size();++i) {
        const double a=i*6.283185307179586/catalog.factions.size();
        layout.homes.push_back({48*std::cos(a),48*std::sin(a)});
    }
    recipe.layout=layout; return Terrain(recipe,9281);
}
std::unique_ptr<World> quiet(const Catalog &catalog,const Terrain &terrain) {
    auto world=std::make_unique<World>(catalog,terrain,false,160,std::span<const PropPlacement>{},false);
    world->ai=false; world->reinforce_rate=0; return world;
}
bool emitted(const World &world,Handle source,AbilityStage stage) {
    return std::ranges::any_of(world.effects(),[&](const auto &e) {
        return e.source==source && e.presentation_id=="visual-proof:aurora" && e.ability_stage==stage;
    });
}
void recipe_checks(const Catalog &catalog) {
    require(static_cast<bool>(catalog.visuals_content),"visual module prepared with catalog");
    const auto &v=*catalog.visuals_content;
    for (unsigned i=1;i<=24;++i) {
        const auto kind=static_cast<AbilityKind>(i);
        const auto *binding=v.binding({},kind);
        require(binding && binding->legacy_kind==i,"all stock observation aliases retain their authored bindings");
        require(i>18 || v.fallback(binding->id,false),"each previous ability fallback glyph has a content recipe");
        for (auto stage : {AbilityStage::Cast,AbilityStage::Impact}) {
            const auto *recipe=v.effect(binding->id,AbilityKind::None,stage);
            require(recipe!=nullptr,"each stock cast/impact selects a recipe");
            for (double t : {.05,.42,.88}) for (double low : {0.,1.}) {
                auto commands=sample_spell_art(*recipe,{t,t*.62,3.7,0,stage==AbilityStage::Impact?1.:0.,low},.75);
                require(!commands.empty() && commands.size()<=1024,"stock effect samples are nonempty and bounded at both detail levels");
                for (const auto &draw : commands) {
                    require(std::isfinite(draw.width) && draw.width>=0 && std::isfinite(draw.size),"visual sizes remain finite");
                    for (double p : draw.a) require(std::isfinite(p),"visual positions remain finite");
                }
            }
        }
        const AbilityGesture gesture{kind,0,1,binding->id};
        const auto pose=sample_gesture(gesture,.52,&v);
        double moved=std::abs(pose.twist)+std::abs(pose.pitch)+std::abs(pose.bank);
        for (double p : pose.right.offset) moved+=std::abs(p);
        for (double p : pose.left.offset) moved+=std::abs(p);
        require(moved>.01,"every stock gesture retains a distinct non-neutral pose");
        const auto expired=sample_gesture(gesture,1,&v);
        require(expired.twist==0 && expired.left.offset==GestureHand{}.offset,"gesture expires to the native idle pose");
    }
    require(v.icons.size()>=30,"current class, ability and mount vector icons are retained");
    require(v.projection("core:judgment") && v.projection("core:ward") && v.projection("core:radiance"),
            "current aim projections resolve through content");
    const auto *cast=v.effect("visual-proof:aurora",AbilityKind::None,AbilityStage::Cast);
    const auto *impact=v.effect("visual-proof:aurora",AbilityKind::None,AbilityStage::Impact);
    require(cast && impact && cast!=impact && v.gesture("visual-proof:aurora",AbilityKind::None),
            "independent ID selects its own contrasting cast, impact and gesture without an enum");
    require(v.icon("visual-proof:aurora")=="visual-proof:icon" && v.icons.contains("visual-proof:icon") && v.rune("visual-proof:aurora"),
            "independent ID selects its own icon and glyph");
    require(!v.effect("visual-proof:missing",AbilityKind::Renew,AbilityStage::Cast),"an explicit missing ID cannot silently borrow a legacy ability's art");
    require(std::abs(evaluate_visual_scalar(prepare_visual_scalar("if(impact,2+sin(pi/2),radius*.5)"),{0,0,4,0,1})-3)<1e-12,
            "prepared scalar reads bounded presentation clocks");
    for (const auto source : {"system()","t[0]","if(t,1)","nan","1e999","t;age","sin("})
        rejects([&]{prepare_visual_scalar(source);},"invalid visual expression is rejected during preparation");
}
void invalid_content_checks(const Catalog &catalog,const fs::path &root) {
    const auto directory=root/"out/content-migration-20261118/visuals/check-fixtures";
    fs::create_directories(directory/"modules");
    std::ofstream(directory/"modules/visuals.json")<<R"({"schema":1,"files":["bad.json"]})";
    const auto check=[&](std::string_view source) {
        std::ofstream(directory/"bad.json")<<source;
        auto candidate=catalog;
        candidate.pack_sources.push_back({"visual-errors",directory,false});
        PackInputs inputs(candidate.pack_sources);
        rejects([&]{prepare_visuals_content(candidate,inputs);},"bad visual pack is rejected transactionally");
        require(candidate.visuals_content==catalog.visuals_content,"failed preparation does not publish partial visual content");
    };
    check(R"({"schema":1,"bindings":[{"id":"visual-errors:missing","cast":"visual-errors:absent"}]})");
    check(R"({"schema":1,"schema":1})");
    check(R"({"schema":1,"effects":[{"id":"core:vfx_renew","operations":[{"op":"ring"}]}]})");
    check(R"({"schema":1,"effects":[{"id":"visual-errors:budget","operations":[{"op":"ring","repeat":129}]}]})");
    check(R"({"schema":1,"effects":[{"id":"visual-errors:unknown","operations":[{"op":"import-model"}]}]})");
    check(R"({"schema":1,"effects":[{"id":"visual-errors:field","operations":[{"op":"ring","damage":10}]}]})");
}
void committed_events(const Catalog &catalog,const Terrain &terrain) {
    const auto &h=terrain.space();
    auto world=quiet(catalog,terrain);
    const auto player=world->spawn("visual-proof:weaver",0,terrain.surface(h.from_fermi(0,0)));
    require(player && world->possess(player) && world->set_actor_value(player,Value::HealthCurrent,30),"independent caster deploys and is possessed");
    const double mana=world->inspect(player)->values.mana();
    require(world->queue_player_ability(player,AbilitySlot::RightBumper),"real semantic player slot command queues");
    world->step();
    require(world->inspect(player)->values.mana()<mana && emitted(*world,player,AbilityStage::Cast) && emitted(*world,player,AbilityStage::Impact),
            "committed player plan carries the independent presentation ID on both stages");
    const auto &gesture=world->inspect(player)->ability_gesture;
    require(gesture.kind==AbilityKind::None && gesture.presentation_id=="visual-proof:aurora", "gesture identity does not require a new native enum");
    auto action=actor_motion_now(*world,*world->inspect(player),WeaponStyle::Staff).action;
    require(action.visuals==catalog.visuals_content.get(),"the ordinary motion observer retains the installed visual definitions");
    const auto pose=sample_gesture(gesture,gesture.start+.28,catalog.visuals_content.get());
    require(pose.left.offset[1]>.2,"committed gesture selects the independent pose keys");
    auto bots=quiet(catalog,terrain); bots->ai=true;
    const auto bot=bots->spawn("visual-proof:weaver",0,terrain.surface(h.from_fermi(0,0)));
    require(bot && bots->set_actor_value(bot,Value::HealthCurrent,20),"independent bot deploys injured");
    bool seen=false;
    for (unsigned tick=0;tick<30 && !seen;++tick) { bots->step(); seen=emitted(*bots,bot,AbilityStage::Cast); }
    require(seen,"normal bot planning casts the same independent ability and presentation");
    // A bounded triangular approximation exercises native terrain draping.
    std::vector<h3::Vec> points;
    std::vector<std::array<double,2>> charts;
    for (const auto &p : std::array<std::array<double,2>,4>{{{-8,-8},{8,-8},{8,8},{-8,8}}}) {
        const auto point=terrain.surface(h.from_fermi(p[0],p[1])); points.push_back(point); charts.push_back(h.chart(point));
    }
    const std::array<std::uint32_t,6> indices{0,1,2,0,2,3};
    const RuneGroundMesh mesh{points,charts,indices};
    const RuneSite site{terrain.surface(h3::origin())};
    for (const auto id : {"core:rune_place","visual-proof:aurora"}) {
        const auto strokes=rune_art(*world,site,mesh,id);
        require(!strokes.empty() && strokes.size()<=8192,"stock and independent rune glyphs use native triangle draping");
        for (const auto &s : strokes) require(h.valid(s.from) && h.valid(s.to),"projected rune endpoints remain in native space");
    }
}
void render(const Catalog &catalog,const Terrain &terrain,const fs::path &root,const fs::path &output) {
    fs::create_directories(output);
    AppRuntime runtime; RuntimeOptions options;
    options.width=1280; options.height=800; options.hidden=options.silent_audio=true; options.fullscreen=false;
    runtime.initialize(options,root/"assets"); runtime.set_presentation({},true,true);
    runtime.icons.prepare(catalog);
    Renderer renderer(catalog,terrain,false,{}); Input input;
    const auto &h=terrain.space();
    auto world=quiet(catalog,terrain);
    const auto caster=world->spawn("visual-proof:weaver",0,terrain.surface(h.from_fermi(0,0)));
    require(caster && world->possess(caster) && world->set_actor_value(caster,Value::HealthCurrent,30),"render fixture deploys independent player");
    require(world->queue_player_ability(caster,AbilitySlot::RightBumper),"render fixture uses player slot"); world->step();
    for (unsigned tick=0;tick<6;++tick) world->step();
    const auto committed=world->effects();
    require(emitted(*world,caster,AbilityStage::Cast) && emitted(*world,caster,AbilityStage::Impact),"render stages originate in real committed effects");
    CameraRig rig; rig.target=world->inspect(caster)->position; rig.yaw=.25; rig.pitch=.43; rig.distance=7;
    std::ofstream receipt(output/"render-receipt.txt");
    const std::array<const char *,4> scenes{"independent-cast","independent-impact","stock-projected-rune","current-icons"};
    for (unsigned scene=0;scene<scenes.size();++scene) {
        auto &effects=const_cast<std::vector<VisualEffect>&>(world->effects()); effects=committed;
        if (scene<2) std::erase_if(effects,[&](const auto &e) {return e.ability_stage!=(scene?AbilityStage::Impact:AbilityStage::Cast);});
        if (scene==2) {
            const auto mage=world->spawn("core:arcanist",0,terrain.surface(h.from_fermi(-2,0)));
            const auto enemy=world->spawn("core:archer",1,terrain.surface(h.from_fermi(2,5)));
            require(mage && enemy && world->set_relation(0,1,-1,true) && world->use_secondary(mage,enemy) && !world->runes().empty(),
                    "projected rune is placed through the stock native secondary command");
            rig.target=world->runes().front().site.position; rig.pitch=.8; rig.distance=11;
        }
        const auto camera=rig.view(h,1280./800);
        for (unsigned frame=0;frame<2;++frame) {
            SDL_Event event; while(runtime.poll(event)) {}
            runtime.new_frame(); ImGui::NewFrame(); renderer.draw(*world,camera,1280,800);
            draw_character_hud(*world,caster,input,runtime.icons,false,false);
            auto &draw=*ImGui::GetForegroundDrawList();
            draw.AddText({18,18},IM_COL32_WHITE,scenes[scene]);
            if (scene==3) {
                unsigned index=0;
                for (const auto &[key,svg] : catalog.visuals_content->icons) {
                    (void)svg;
                    const ImVec2 at{18.f+(index%10)*120.f,70.f+(index/10)*120.f};
                    require(runtime.icons.draw(draw,key,at,86,&catalog),"prepared stock and independent HUD icons rasterize through the ordinary atlas");
                    draw.AddText({at.x,at.y+88},IM_COL32_WHITE,key.c_str()); ++index;
                }
                unsigned projection_index=0;
                for (const auto id : {"core:judgment","core:ward","core:radiance","visual-proof:aurora"}) {
                    require(draw_content_projection(draw,catalog,id,{820.f+projection_index*100.f,35.f},1.8f),"authored HUD projection binds through the native drawer");
                    ++projection_index;
                }
                for (unsigned kind=1;kind<=18;++kind) {
                    const auto *binding=catalog.visuals_content->binding({},static_cast<AbilityKind>(kind));
                    draw_content_icon_fallback(draw,catalog,binding->id,{18.f+(kind-1)*64.f,704.f},42.f);
                }
            }
            ImGui::Render(); ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            if(frame==1) Renderer::screenshot(output/(std::string(scenes[scene])+".bmp"),1280,800);
            runtime.swap();
        }
        receipt<<scenes[scene]<<": effects="<<world->effects().size()<<" runes="<<world->runes().size()<<" models="<<renderer.stats().models<<'\n';
    }
}
}
int main(int argc,char **argv) {
    try {
        if(argc!=2 && argc!=4) throw std::runtime_error("Expected repository root [--render evidence-directory]");
        const fs::path root=argv[1];
        const auto profile=root/"out/content-migration-20261118/visuals/native-profile";
        fs::create_directories(profile/"mods/visual-proof");
        fs::copy(root/"tests/fixtures/visual-proof",profile/"mods/visual-proof",fs::copy_options::recursive|fs::copy_options::overwrite_existing);
        std::ofstream(profile/"enabled-mods.json")<<R"({"schema":1,"enabled":["visual-proof"]})";
        const auto catalog=load_catalog(root/"assets",profile);
        recipe_checks(catalog); invalid_content_checks(catalog,root);
        const auto terrain=test_terrain(catalog); committed_events(catalog,terrain);
        if(argc==4) { require(std::string_view(argv[2])=="--render","expected render option"); render(catalog,terrain,root,argv[3]); }
        std::cout<<"PASS visual content: "<<assertions<<" assertions\n"; return 0;
    } catch(const std::exception &e) { std::cerr<<"FAIL visual content: "<<e.what()<<'\n'; return 1; }
}
