#include "content/bot_profiles.hpp"
#include "app/training_episode.hpp"
#include "ai/combat_learner.hpp"
#include "sim/autonomous_demonstration.hpp"
#include "sim/combat_drill.hpp"
#include "sim/weapon.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>
#include <numbers>
#include <random>
#include <stdexcept>

namespace curved {
namespace {
namespace ai=combat_ai;
using Json=nlohmann::json;
constexpr auto marker_id="core:ai_lesson_destination";
Catalog lesson_catalog(const std::filesystem::path &assets) {
    auto catalog=load_catalog(assets,{},assets/"testingroom");author_combat_drill(catalog);
    VisualRecipe marker{marker_id,{{.primitive=Primitive::Box,.center={0,.4f,0},.size={.55f,.8f,.55f},
        .color={.95f,.65f,.15f},.solid=false}}};
    catalog.visuals.emplace(marker.id,std::move(marker));return catalog;
}
CombatDrillOptions options(const TrainingEpisodeSpec &spec,const ai::Profiles &profiles,const Catalog &catalog) {
    CombatDrillOptions result;result.classes.clear();result.copies=1;result.seed=spec.seed;
    result.targets=DrillTargets::Stationary;result.setup=DrillSetup::Level;result.shaped=false;
    result.supervised_demonstration=spec.demonstrations && spec.phase==TrainingPhase::Demonstration;
    for(unsigned model=0;model<profiles.size();++model) {
        const auto &kit=catalog.units.at(profiles[model].base);
        if(kit.mechanical || kit.has(Capability::Siege)) continue;
        result.classes.push_back(profiles[model].base);result.lesson_levels.push_back(spec.class_levels[model]);
        if(spec.class_levels[model]>=3) result.distractions=DrillDistractions::Contacts;
    }
    return result;
}
MapRecipe recipe(const TrainingEpisodeSpec &spec,const Catalog &catalog,const CombatDrillOptions &drills) {
    if(spec.lesson==TrainingLesson::SkillCombat) {
        auto result=combat_drill_recipe(catalog.factions.size(),drills);result.generate_scenery=false;return result;
    }
    MapRecipe result{.id="training:skills",.name="Skill practice",.description="Native travel and water lessons",.radius=80,.relief=0};
    result.curvature_radius=128;result.generate_scenery=false;
    result.layout=TerrainLayout{.height=+[](double,double){return 2.;},.trail=+[](double,double){return 0.;}};
    result.layout->grass_blades=false;
    if(spec.lesson==TrainingLesson::SkillWater) {
        result.water_level=0.;
        result.layout->height=+[](double,double north){return -4.+6.*std::clamp((std::abs(north)-7.)/9.,0.,1.);};
        result.layout->water_elevation=+[](double,double){return 0.;};
        result.layout->water_region=+[](double,double north){return std::abs(north)<16.?1.:0.;};
        // Native deployment requires the body's dry navigation component to
        // match its faction home. All starts are on this bank; crossing remains
        // the water owner's physical task, not a fabricated ground route.
        for(unsigned team=0;team<catalog.factions.size();++team)
            result.layout->homes.push_back({(double(team)-2)*12.,-35.});
    }
    return result;
}
AutonomousExercise exercise(TrainingLesson lesson) {
    return lesson==TrainingLesson::SkillCombat?AutonomousExercise::Combat:
        lesson==TrainingLesson::SkillNavigation?AutonomousExercise::Navigation:
        lesson==TrainingLesson::SkillRiding?AutonomousExercise::Riding:AutonomousExercise::Swimming;
}
struct Lane {
    unsigned model=0,level=0;std::string base;Handle actor{},gate{};h3::Vec start{},goal{},dive{};
    bool success=false,dived=false,used=false;double first_success=-1,mounted_metres=0,swimming_metres=0;
    double initial_breath=180,min_breath=180;unsigned failed_route_ticks=0,cancelled_mounts=0;bool casting=false;
};
class SkillTrainingEpisode final:public TrainingEpisode {
  public:
    SkillTrainingEpisode(const std::filesystem::path &assets,const TrainingEpisodeSpec &spec,ai::Learner &learner)
        : spec_(spec),learner_(learner),catalog_(lesson_catalog(assets)),profiles_(bot_learning_profiles(catalog_)),
          drills_(options(spec,profiles_,catalog_)),terrain_(recipe(spec,catalog_,drills_),spec.seed,128,49) { start(); }
    ~SkillTrainingEpisode() override { if(world_) world_->attach_combat_ai(nullptr); }
    World &world() override { return *world_; }
    bool reset(const TrainingEpisodeSpec &spec) override {
        if(spec.lesson!=spec_.lesson) return false;
        world_->attach_combat_ai(nullptr);world_.reset();
        spec_=spec;drills_=options(spec,profiles_,catalog_);start();++reuses_;return true;
    }
    void step() override {
        if(finished()) return;world_->step();
        if(spec_.lesson==TrainingLesson::SkillCombat) return;
        const auto &space=terrain_.space();
        for(auto &lane:lanes_) {
            if(lane.gate && world_->time()>=3) {
                world_->set_prop_enabled(lane.gate,false);lane.gate={};
            }
            const auto *actor=world_->inspect(lane.actor);if(!actor || !actor->values.alive()) continue;
            const double metres=space.norm(actor->velocity_tangent)*limits::step;
            if(actor->mount.riding()) lane.mounted_metres+=metres;
            if(actor->water.swimming()) lane.swimming_metres+=metres;
            lane.min_breath=std::min(lane.min_breath,actor->water.breath.remaining);
            lane.failed_route_ticks+=actor->path_failed;
            if(lane.casting && !actor->mount.casting() && !actor->mount.riding()) ++lane.cancelled_mounts;
            lane.casting=actor->mount.casting();
            if(spec_.lesson==TrainingLesson::SkillWater && lane.level>=2 && actor->water.mouth_wet &&
                terrain_.water_level_at(actor->position)-space.height(actor->position)>2.3 &&
                space.dist(space.ground(actor->position),space.ground(lane.dive))<2.8) lane.dived=true;
            const bool arrived=space.dist(actor->position,lane.goal)<1.6 && !actor->mount.traveling();
            const bool water_ok=spec_.lesson!=TrainingLesson::SkillWater ||
                (!actor->water.mouth_wet && !actor->water.swimming() && actor->water.breath.remaining>=90 &&
                 (lane.level<2 || lane.dived) && lane.swimming_metres>1);
            if(!lane.success && arrived && water_ok && lane.used) {
                lane.success=true;lane.first_success=world_->time();
                // A finite native arrival event, never metres/toggles/exposure.
                learner_.reward_objective(world_->autonomous_goal_credit(lane.actor),.7f);
                if(const auto *choice=learner_.last_choice(lane.actor.ref)) learner_.reward(choice->credit,.15f);
            }
        }
    }
    bool finished() const override {
        const unsigned seconds=spec_.lesson==TrainingLesson::SkillCombat?(frozen()?8:24):
            spec_.lesson==TrainingLesson::SkillNavigation?32:40;
        return world_->time()>=seconds || (spec_.lesson!=TrainingLesson::SkillCombat && world_->time()>1 &&
            std::ranges::all_of(lanes_,[](const auto &lane){return lane.success;}));
    }
    Json metrics() const override {
        Json result{{"lesson",training_lesson_name(spec_.lesson)},{"phase",training_phase_name(spec_.phase)},
            {"seed",spec_.seed},{"simulation_seconds",world_->time()},{"finished",finished()},{"learner_sides",{0}},
            {"frozen",frozen()},{"per_class",Json::object()},{"training_updates",learner_.training_updates()-initial_updates_},
            {"world_reuses",reuses_},{"active_actors",world_->actors().size()},{"active_props",world_->objects().size()},
            {"map",terrain_.recipe().id},{"native_outcomes_only",true}};
        if(const auto *compute=learner_.compute()) result["compute"]={{"allocated_buffer_bytes",compute->autonomous_allocated_bytes()},
            {"inference_capacity",compute->autonomous_inference_capacity()},{"resident_banks",compute->autonomous_resident_banks()}};
        if(const auto *drill=world_->combat_drill()) {
            std::uint64_t hits=0,attempts=0;
            for(const auto &lane:drill->lanes()) {
                unsigned model=0;learner_.profile(lane.base,model);const auto score=lane.totals();
                hits+=score.hits;attempts+=score.attempts;
                const double first=score.rounds_with_hit?double(score.first_hit_ticks)*limits::step/score.rounds_with_hit:0;
                const double first_heal=score.rounds_with_heal?double(score.first_heal_ticks)*limits::step/score.rounds_with_heal:0;
                result["per_class"][lane.base]={{"model",model},{"level",spec_.class_levels[model]},
                    {"rounds",score.rounds},{"rounds_with_hit",score.rounds_with_hit},{"hits",score.hits},{"attempts",score.attempts},
                    {"resolved_projectiles",score.resolved_projectiles},{"projectile_hits",score.projectile_hits},
                    {"moving_hits",score.moving_hits},{"first_hit_seconds",score.rounds_with_hit?Json(first):Json(nullptr)},
                    {"effective_healing",score.effective_healing},{"heals",score.heals},{"rounds_with_heal",score.rounds_with_heal},
                    {"first_heal_seconds",score.rounds_with_heal?Json(first_heal):Json(nullptr)},
                    {"success",(score.rounds_with_hit>0 && first<=6.5) || (score.rounds_with_heal>0 && first_heal<=6.5)}};
            }
            result["hits"]=hits;result["attempts"]=attempts;
            result["effective_ally_healing"]=world_->factions()[0].healing;
        } else for(const auto &lane:lanes_) {
            const auto *actor=world_->inspect(lane.actor);
            result["per_class"][lane.base]={{"model",lane.model},{"level",lane.level},{"success",lane.success},
                {"arrival_seconds",lane.success?Json(lane.first_success):Json(nullptr)},
                {"distance_remaining",actor?Json(terrain_.space().dist(actor->position,lane.goal)):Json(nullptr)},
                {"mounted_metres",lane.mounted_metres},{"swimming_metres",lane.swimming_metres},{"dived",lane.dived},
                {"interaction_accepted",lane.used},
                {"minimum_breath",lane.min_breath},{"route_failed_ticks",lane.failed_route_ticks},{"cancelled_mounts",lane.cancelled_mounts}};
        }
        return result;
    }
  private:
    bool frozen() const { return spec_.phase==TrainingPhase::Validation || spec_.phase==TrainingPhase::Evaluation; }
    void start() {
        lanes_.clear();initial_updates_=learner_.training_updates();
        std::vector<PropPlacement> props;
        const auto &space=terrain_.space();std::mt19937 random(spec_.seed);
        const auto noise=[&](double amount){return (std::generate_canonical<double,32>(random)*2-1)*amount;};
        if(spec_.lesson!=TrainingLesson::SkillCombat) {
            for(unsigned model=0;model<profiles_.size();++model) {
                const auto &kit=catalog_.units.at(profiles_[model].base);
                if(kit.mechanical || kit.has(Capability::Siege)) continue;
                const double east=(static_cast<double>(lanes_.size())-2.5)*12+noise(1.);
                Lane lane;lane.model=model;lane.level=spec_.class_levels[model];lane.base=profiles_[model].base;
                const bool short_trip=spec_.lesson==TrainingLesson::SkillRiding && lane.level>=1 && model%2==spec_.cycle%2;
                const double north=short_trip?-3.:-22.;
                lane.start=terrain_.surface(space.from_fermi(east,north+noise(.5)));
                lane.goal=terrain_.surface(space.from_fermi(east+noise(2.),short_trip?4.:22.));
                lane.dive=space.from_fermi(east,noise(.5),-2.6);
                props.push_back({marker_id,"Lesson destination",lane.goal,0,1,-1,true});
                if(spec_.lesson==TrainingLesson::SkillNavigation && lane.level==1)
                    props.push_back({"core:ai_test_cover","Route obstacle",terrain_.surface(space.from_fermi(east,0)),0,1.5,-1,true});
                if(spec_.lesson==TrainingLesson::SkillNavigation && lane.level>=2) {
                    const auto gate_name="Route gate "+std::to_string(model);
                    for(unsigned side=0;side<4;++side) {
                        const auto point=space.offset(lane.goal,side<2?(side?3.:-3.):0,0,side>=2?(side==2?-3.:3.):0);
                        props.push_back({"core:ai_test_cover",side==2?gate_name:"Route enclosure",terrain_.surface(point),
                            side<2?std::numbers::pi/2:0,2,-1,true});
                    }
                }
                lanes_.push_back(std::move(lane));
            }
        }
        world_=std::make_unique<World>(catalog_,terrain_,false,48,std::span<const PropPlacement>{props},false);
        world_->reinforce_rate=0;world_->ai=world_->combat=true;world_->set_relation(0,1,-1,true);
        ai::FactionModes modes{};modes[0]=frozen()?ai::Mode::Frozen:ai::Mode::Learn;
        world_->attach_combat_ai(&learner_,modes);
        for(unsigned model=0;model<profiles_.size();++model) {
            const bool foundation=learner_.weight_set()==ai::WeightSet::AutonomousTypedClocked &&
                spec_.demonstrations && spec_.class_levels[model]==0;
            learner_.demonstration_replay_period(model,foundation?1:spec_.class_levels[model]>=2?10:4);
        }
        if(spec_.lesson==TrainingLesson::SkillCombat) world_->start_combat_drill(drills_);
        else {
            for(auto &lane:lanes_) {
                if(spec_.lesson==TrainingLesson::SkillNavigation && lane.level>=2)
                    for(const auto &object:world_->objects()) if(object.name=="Route gate "+std::to_string(lane.model)) lane.gate=object.handle;
                lane.actor=world_->spawn(lane.base,0,lane.start,noise(lane.level?.8:.15));
                if(!lane.actor) throw std::runtime_error("Could not spawn parallel skill lesson body: "+lane.base);
                if(!world_->set_tactical_order(lane.actor,lane.start,0,0,true,TacticalOrder::Combat::Adaptive))
                    throw std::runtime_error("Could not admit skill lesson controller");
                if(spec_.lesson==TrainingLesson::SkillWater && lane.level==1) {
                    lane.initial_breath=15;
                    if(!world_->prepare_water_lesson(lane.actor,lane.dive,lane.initial_breath))
                        throw std::runtime_error("Native water did not admit submerged lesson start");
                }
            }
            world_->set_autonomous_object_handlers([this](Handle pilot,Handle,std::vector<AutonomousObject> &objects) {
                const auto lane=std::ranges::find(lanes_,pilot,&Lane::actor);if(lane==lanes_.end()) return;
                const bool dive=spec_.lesson==TrainingLesson::SkillWater && lane->level>=2 && !lane->dived;
                objects.push_back({.id=autonomous_object_id(AutonomousKind::Exit,1+lane->model+(dive?16:0)),
                    .kind=AutonomousKind::Exit,.point=dive?lane->dive:lane->goal,.team=0,
                    .knowledge=AutonomousKnowledge::Public,.interactable=!dive,.use_radius=1.5});
            },[this](Handle pilot,Handle body,std::uint64_t id,ai::Credit) {
                const auto lane=std::ranges::find(lanes_,pilot,&Lane::actor);const auto *actor=world_->inspect(body);
                if(lane==lanes_.end() || body!=pilot || !actor || actor->mount.traveling() ||
                    id!=autonomous_object_id(AutonomousKind::Exit,1+lane->model) ||
                    terrain_.space().dist(actor->position,lane->goal)>1.5) return false;
                lane->used=true;return true;
            });
        }
        if(!frozen() && spec_.demonstrations) world_->set_autonomous_teacher([this](const Actor &actor,const ai::Sample &sample) {
            const auto &kit=catalog_.units.at(actor.base);const auto &attack=catalog_.attacks.at(kit.attack);
            return ai::AutonomousTeaching{autonomous_demonstration(sample.autonomous_observation,terrain_.space(),actor.position,
                attack,exercise(spec_.lesson)),spec_.phase==TrainingPhase::Demonstration};
        });
    }
    TrainingEpisodeSpec spec_;ai::Learner &learner_;Catalog catalog_;ai::Profiles profiles_;CombatDrillOptions drills_;
    Terrain terrain_;std::unique_ptr<World> world_;std::vector<Lane> lanes_;
    std::uint64_t initial_updates_=0;unsigned reuses_=0;
};
}
std::unique_ptr<TrainingEpisode> make_skill_training_episode(const std::filesystem::path &assets,
        const TrainingEpisodeSpec &spec,ai::Learner &learner) {
    return std::make_unique<SkillTrainingEpisode>(assets,spec,learner);
}
}
