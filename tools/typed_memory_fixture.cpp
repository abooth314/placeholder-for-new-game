#include "typed_memory_fixture.hpp"
#include "ai/combat_learner.hpp"
#include "ai/typed_io.hpp"
#include "ai/typed_policy.hpp"
#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <numbers>
#include <random>
#include <set>
#include <sstream>
#include <tuple>
#include <type_traits>

namespace curved::typed_memory_fixture {
namespace {
using J=nlohmann::json;
constexpr std::array units{"core:swordsman","core:archer","core:cleric","core:arcanist","core:catapult","core:oathkeeper","core:infiltrator"};
constexpr unsigned scene_state=ai::AutoStateBegin+static_cast<unsigned>(AutonomousKind::Exit)+1;
constexpr unsigned pulse_ticks=9;
void need(bool ok,std::string_view why){if(!ok)throw std::runtime_error(std::string(why));}
std::string hex(std::uint64_t v){std::ostringstream s;s<<std::hex<<v;return s.str();}
template<class T>std::uint64_t digest(std::span<const T> values){std::uint64_t h=14695981039346656037ULL;
    for(auto b:std::as_bytes(values)){h^=std::to_integer<unsigned char>(b);h*=1099511628211ULL;}return h;}
std::uint64_t text_hash(std::string_view s){return digest<char>(std::span(s.data(),s.size()));}
std::uint64_t counter(const Spec &s,std::string_view tag){auto v=text_hash("memory-geometry-v1:"+std::to_string(s.seed)+":"+std::to_string(s.layout)+":"+std::string(tag));
    v+=0x9e3779b97f4a7c15ULL;v=(v^(v>>30))*0xbf58476d1ce4e5b9ULL;v=(v^(v>>27))*0x94d049bb133111ebULL;return v^(v>>31);}
double jitter(const Spec &s,std::string_view tag,double radius){return radius*(2.*double(counter(s,tag)>>11)/9007199254740992.-1.);}
J point(h3::Vec p){return J::array({p.t,p.x,p.y,p.z});}
bool kind(const ai::AutonomousObservation &o,unsigned slot,AutonomousKind wanted){const auto &f=o.typed.objects[slot];
    return o.objects[slot][ai::AutoPresent]>0&&f.valid&&!f.actor&&f.state_known&&f.fine_kind==static_cast<unsigned>(wanted);}
std::array<unsigned,2> exits(const ai::AutonomousObservation &o){std::array<unsigned,2> result{ai::autonomous_none,ai::autonomous_none};unsigned count=0;
    for(unsigned i=ai::autonomous_actor_rows;i<ai::autonomous_objects;++i)if(kind(o,i,AutonomousKind::Exit)){
        need(count<2,"Memory fixture observed more than two Exits");result[count++]=i;}
    need(count==2,"Memory fixture needs both actual observed Public Exits");return result;}
std::uint64_t encoded_hash(const ai::AutonomousObservation &o){ai::TypedPacket p{};ai::encode_typed_observation(o,p);return digest<std::complex<float>>(p);}
std::vector<std::uint64_t> semantic_words(const ai::AutonomousObservation &o){std::vector<std::uint64_t> words;
    const auto add=[&](auto x){using T=decltype(x);if constexpr(std::is_same_v<T,float>)words.push_back(std::bit_cast<std::uint32_t>(x));else words.push_back(static_cast<std::uint64_t>(x));};
    for(float x:o.self)add(x);for(const auto &row:o.objects)for(float x:row)add(x);add(o.weapon_mask);add(o.trigger_mask);
    const auto &s=o.typed.self;
#define FIELD(v) add(s.v)
    FIELD(valid);FIELD(resource);FIELD(water_present);FIELD(water_mode);FIELD(submerged);FIELD(breath_capacity);FIELD(measurement_seconds);
    FIELD(measurement_known);FIELD(requested);FIELD(accepted);FIELD(faction);FIELD(combat_seconds);FIELD(idle_seconds);FIELD(in_combat);FIELD(capabilities);
#undef FIELD
    for(auto x:s.support)add(x);
    for(const auto &t:s.timers){add(t.remaining);add(t.duration);add(t.duration_known);add(t.active);}
    for(const auto &a:s.abilities){add(a.cost);add(a.capacity);add(a.cooldown);add(a.current);add(a.resource);add(a.present);add(a.cost_known);add(a.kind);add(a.identity);}
    for(const auto &f:o.typed.objects){
#define FIELD(v) add(f.v)
        FIELD(identity);FIELD(parent);FIELD(valid);FIELD(actor);FIELD(direction_known);FIELD(velocity_known);FIELD(state_known);FIELD(orientation_known);
        FIELD(fine_kind);FIELD(knowledge);FIELD(current_goal);FIELD(current_focus);FIELD(stamina_capacity);FIELD(windup_duration);FIELD(recovery_duration);
        FIELD(phase_duration);FIELD(windup_known);FIELD(recovery_known);FIELD(phase_known);FIELD(scene_seconds);FIELD(combat_seconds);FIELD(idle_seconds);
        FIELD(in_combat);FIELD(capabilities);FIELD(variant);
#undef FIELD
    }return words;
}
ai::AutonomousOutput teacher_output(const ai::AutonomousBehavior &b,const ai::AutonomousMemory &memory){ai::AutonomousOutput out{};out.typed_clocked=true;out.memory=memory;
    out.heads[0]={b.controls[0],b.controls[1]};out.heads[1]={b.controls[2],b.controls[3]};out.focus_logits.fill(-20);out.focus_logits[b.focus]=20;
    out.goal_logits.fill(-20);out.goal_logits[b.goal]=20;for(unsigned i=0;i<ai::typed_requests;++i)out.request_logits[i]=(b.semantic_requests&(1U<<i))?20.f:-20.f;return out;}
void finite(const ai::AutonomousOutput &o){need(o.typed_clocked,"Memory fixture needs typed output");
    for(auto v:o.heads)need(std::isfinite(v.real())&&std::isfinite(v.imag()),"Nonfinite memory-task control");
    for(const auto &values:{std::span<const float>(o.memory),std::span<const float>(o.focus_logits),std::span<const float>(o.goal_logits),std::span<const float>(o.request_logits)})
        for(float v:values)need(std::isfinite(v),"Nonfinite memory-task output");}
void exclusive(const std::filesystem::path &path,std::span<const std::byte> bytes){
#ifdef _WIN32
    auto *f=_wfopen(path.c_str(),L"wbx");
#else
    auto *f=std::fopen(path.c_str(),"wbx");
#endif
    need(f,"Preserve existing memory-fixture output");const bool ok=std::fwrite(bytes.data(),1,bytes.size(),f)==bytes.size();const auto close=std::fclose(f);
    need(ok&&close==0,"Memory-fixture write failed; retain partial output");}

struct Scene {
    const Spec &spec;Catalog catalog;MapRecipe recipe;std::unique_ptr<Terrain> terrain;std::unique_ptr<World> world;Handle actor{};
    h3::Vec start{},stand{};std::array<h3::Vec,2> exit_points{};std::array<std::uint64_t,2> exit_ids{};
    FirstUseLatch first_use;double gated_max_displacement=0,initial_yaw=0;
    explicit Scene(const std::filesystem::path &assets,const Spec &s):spec(s),catalog(load_catalog(assets,{},assets/"testingroom")){
        author_combat_drill(catalog);const auto g=geometry_recipe(s);
        recipe.id="micro:delayed-public-cue";recipe.name="Synthetic delayed public cue";recipe.radius=terrain_radius;recipe.relief=0;recipe.curvature_radius=terrain_curvature_radius;recipe.generate_scenery=false;
        recipe.layout=TerrainLayout{.height=+[](double,double){return 2.;},.trail=+[](double,double){return 0.;}};recipe.layout->grass_blades=false;
        for(unsigned team=0;team<catalog.factions.size();++team)recipe.layout->homes.push_back(deployment_home(team));
        terrain=std::make_unique<Terrain>(recipe,s.seed,terrain_curvature_radius,33);const auto at=[&](const J &p){return terrain->surface(terrain->space().from_fermi(p[0].get<double>(),p[1].get<double>()));};
        start=at(g.at("start"));stand=at(g.at("stand"));exit_points={at(g.at("left_exit")),at(g.at("right_exit"))};
        exit_ids={autonomous_object_id(AutonomousKind::Exit,s.swap_exit_ids?2:1),autonomous_object_id(AutonomousKind::Exit,s.swap_exit_ids?1:2)};
        world=std::make_unique<World>(catalog,*terrain,false,8,std::span<const PropPlacement>{},false);
        world->reinforce_rate=0;world->ai=world->combat=true;world->set_fast_forward(true);
        initial_yaw=g.at("yaw").get<double>();actor=world->spawn(units[s.role],0,start,initial_yaw);need(bool(actor),"Memory trainee spawn failed");
        need(world->set_tactical_order(actor,start,0,0,true,TacticalOrder::Combat::Adaptive),"Memory native controller admission failed");
        world->set_autonomous_object_handlers([this](Handle pilot,Handle body,std::vector<AutonomousObject> &objects){
            if(pilot!=actor||body!=actor)return;
            objects.push_back({.id=autonomous_object_id(AutonomousKind::Stand,1),.kind=AutonomousKind::Stand,.point=stand,.team=-1,
                .knowledge=AutonomousKnowledge::Public,.available=true,.interactable=false,.progress=0,.seconds=0,
                .variant=world->stats().ticks<=pulse_ticks?int(spec.cue_variant):0,.sight_range=60,.use_radius=0});
            for(unsigned k=0;k<2;++k){const unsigned side=spec.reverse_exit_insertion?1-k:k;
                objects.push_back({.id=exit_ids[side],.kind=AutonomousKind::Exit,.point=exit_points[side],.team=0,
                    .knowledge=AutonomousKnowledge::Public,.available=true,.interactable=true,.variant=0,.sight_range=60,.use_radius=1.5});}
        },[this](Handle pilot,Handle body,std::uint64_t id,ai::Credit){
            const auto *a=world->inspect(body);if(pilot!=actor||body!=actor||!a||a->mount.traveling())return false;
            for(unsigned side=0;side<2;++side)if(id==exit_ids[side]&&terrain->space().dist(a->position,exit_points[side])<=1.5){
                first_use.accepted(id,unsigned(world->stats().ticks),side+1==spec.cue_variant);return true;}
            return false;
        });
        const auto *body=world->inspect(actor);const double radius=catalog.units.at(body->base).radius;
        for(auto p:{start,stand,exit_points[0],exit_points[1]}){const auto support=world->walking_surface(p,p,radius);
            need(support&&terrain->space().dist(*support,p)<.05,"Memory fixture support/clearance admission failed");}
        need(terrain->space().dist(start,exit_points[0])>3&&terrain->space().dist(start,exit_points[1])>3,"Memory exits are already in Use range");
    }
    J external()const {
        const auto *a=world->inspect(actor);need(a,"Memory actor disappeared");const auto *cache=world->autonomous_scene(actor);
        J objects=J::array();if(cache)for(const auto &o:cache->objects)objects.push_back({{"id",o.object.id},{"kind",unsigned(o.object.kind)},
            {"variant",o.object.variant},{"progress",o.object.progress},{"seconds",o.object.seconds},{"point",point(o.object.point)},
            {"seen_tick",o.seen_tick},{"state_known",o.state_known},{"visible",o.visible}});
        const auto route=world->autonomous_route_goal(actor);const auto &stats=world->stats();
        return {{"pilot_identity",actor.ref},{"world_epoch",actor.ref>>32},{"tick",stats.ticks},{"position",point(a->position)},
            {"yaw",a->yaw},{"pitch",a->facing_pitch},{"mount_phase",unsigned(a->mount.phase)},{"native_target",a->target.ref},{"native_goal",world->autonomous_goal(actor)},
            {"route_goal",route?point(*route):J(nullptr)},{"native_paths",stats.paths},{"path_failures",stats.path_failures},
            {"goal_changes",world->autonomous_objective_stats().goal_changes},{"use_requests",world->autonomous_objective_stats().use_requests},
            {"accepted_uses",world->autonomous_objective_stats().uses_accepted},{"cached_objects",objects},
            {"cache_goal",cache?cache->goal:0},{"cache_used",cache?cache->used:false},{"cache_use_accepted",cache?cache->last_use_accepted:false},
            {"cache_refreshed",cache?cache->refreshed:0},{"cache_last_decision",cache?cache->last_decision:0}};
    }
    void assert_gated() {
        const auto *a=world->inspect(actor);need(a,"Memory actor disappeared under gate");
        gated_max_displacement=std::max(gated_max_displacement,terrain->space().dist(start,a->position));
        need(gated_max_displacement<.02&&world->autonomous_goal(actor)==0&&!world->autonomous_route_goal(actor)&&world->stats().paths==0&&
            world->autonomous_objective_stats().use_requests==0&&!a->mount.traveling()&&
            std::abs(std::remainder(a->yaw-initial_yaw,2*std::numbers::pi))<1e-6&&std::abs(a->facing_pitch)<1e-6,
            "Memory retention gate leaked pose/goal/route/mount/use state");
    }
};
class Bridge final:public ai::Compute {
public:
    Scene *scene=nullptr;ai::Learner *learner=nullptr;Mode mode=Mode::Teacher;Policy policy;Control control;
    ai::TypedControlOptions typed_controls{};
    ObservedCueOracle oracle;std::vector<Frame> frames;std::optional<ReleaseSnapshot> release;J raw_rows=J::array();
    ai::AutonomousOutput output{};ai::AutonomousMemory expected{};bool pending=false;unsigned goal_age=ai::autonomous_goal_period;
    double continuity=0;unsigned gated_frames=0;
    void reset(Scene &s,Mode m,Policy p,const Control &c){need(!pending,"Memory bridge has pending inference");scene=&s;mode=m;policy=std::move(p);control=c;
        oracle={};frames.clear();release.reset();raw_rows=J::array();output={};expected={};goal_age=ai::autonomous_goal_period;continuity=0;gated_frames=0;}
    std::string_view device()const override{return "Isolated delayed public cue fixture bridge";}
    bool external_typed_inference_only_supported()const override{return true;}
    bool submit_inference(std::span<const ai::ModelBank>,std::span<const ai::NetworkInput>)override{return false;}
    ai::Poll read_inference(std::span<ai::NetworkOutput>)override{return ai::Poll::Failed;}
    bool submit_training(const ai::Weights &,const ai::Weights &,std::span<const ai::Sequence>)override{throw std::runtime_error("Memory fixture cannot train");}
    ai::Poll read_training(ai::Weights &)override{return ai::Poll::Failed;}
    bool submit_autonomous_training(std::span<const float>,const ai::AutonomousSequence &,unsigned,std::uint64_t)override{throw std::runtime_error("Memory fixture cannot update weights");}
    bool submit_autonomous_training_batch(std::span<const float>,std::span<const ai::AutonomousSequence>,unsigned,std::uint64_t)override{throw std::runtime_error("Memory fixture cannot batch train");}
    bool submit_autonomous_inference(std::span<const ai::ModelBank> banks,std::span<const ai::AutonomousInput> inputs)override {
        need(!banks.empty()&&banks[0].externally_backed&&!banks[0].models&&!banks[0].expanded,
            "Memory bridge requires an explicit external empty bank descriptor");
        need(scene&&learner&&!pending&&inputs.size()==1,"Unexpected memory inference batch");const auto &native=inputs.front();
        need(native.model==scene->spec.role,"Memory class/bank mismatch");const unsigned decision=unsigned(frames.size());const auto &o=native.observation;
        for(unsigned i=0;i<expected.size();++i){need(std::isfinite(native.memory[i]),"Nonfinite incoming memory-task state");
            if(decision==0)need(std::bit_cast<std::uint32_t>(native.memory[i])==0,"New memory World did not start with exact zero recurrent bits");
            continuity=std::max(continuity,double(std::abs(native.memory[i]-expected[i])));}
        need(continuity==0,"Memory fixture recurrence/reset discontinuity");oracle.observe(o,decision);
        const bool gated=decision<scene->spec.release_decision||control.prefix_only;
        std::uint64_t prior=0;if(const auto *last=learner->last_choice(scene->actor.ref);last&&last->autonomous)prior=last->autonomous->goal_id;
        unsigned retained=ai::autonomous_none;for(unsigned i=0;prior&&i<ai::autonomous_objects;++i)
            if(o.objects[i][ai::AutoPresent]>0&&o.objects[i][ai::AutoGoalEligible]>0&&o.typed.objects[i].identity==prior)retained=i;
        const bool choose=goal_age>=ai::autonomous_goal_period||(prior&&retained==ai::autonomous_none);if(choose)goal_age=0;++goal_age;
        if(gated&&prior)throw std::runtime_error("Retention gate leaked a native goal");
        if(decision==scene->spec.release_decision){need(choose&&prior==0,"Memory release missed normal native goal-choice boundary");
            need(oracle.observed_cue()!=0&&oracle.cue_frames()>=2&&oracle.neutral_frames()>=2,"Memory cue/neutral delivery not admitted before release");
            need(oracle.observed_cue()==scene->spec.cue_variant,"Actual perceived cue differs from stimulus; not a policy failure");
            scene->assert_gated();
        }
        auto action=oracle.action(o,!gated);if(!choose)action.goal_index=retained;
        Frame frame{};frame.episode=scene->spec.episode;frame.decision=decision;frame.tick=unsigned(scene->world->stats().ticks);frame.gate_active=gated;frame.observation=o;
        ai::typed_teaching_behavior(o,action,choose,frame.label);frames.push_back(frame);
        auto model_input=native;
        if(decision==scene->spec.release_decision&&control.diagnostic!=Diagnostic::None){
            if(control.diagnostic==Diagnostic::ZeroAtRelease)model_input.memory={};
            else if(control.diagnostic==Diagnostic::OppositeCueAtRelease)model_input.memory=*control.opposite_cue_memory;
            else {std::mt19937 random(control.shuffle_seed);std::shuffle(model_input.memory.begin(),model_input.memory.end(),random);}
        }
        if(decision==scene->spec.release_decision){auto external=scene->external();const auto *last=learner->last_choice(scene->actor.ref);
            need(last&&last->autonomous,"Memory release lacks actual prior gated choice");const auto &a=*last->autonomous;
            need(a.look==std::complex<float>{}&&a.move==std::complex<float>{}&&a.focus_id==0&&a.goal_id==0&&a.use_id==0&&a.triggers==0&&a.semantic_requests==0,
                "Retention gate leaked native action/pointer feedback");
            external["prior_gated_choice"]={{"tick",last->tick},{"focus_id",a.focus_id},{"goal_id",a.goal_id},{"use_id",a.use_id},
                {"triggers",a.triggers},{"semantic_requests",a.semantic_requests},{"look",{a.look.real(),a.look.imag()}},{"move",{a.move.real(),a.move.imag()}}};
            release=ReleaseSnapshot{native,model_input,std::move(external)};}
        if(decision==scene->spec.release_decision&&!control.prefix_only)
            need(control.release_guard&&control.release_guard(*release),"Memory paired current-state pre-release guard rejected; admission fault, not policy zero");
        auto raw=mode==Mode::Teacher?teacher_output(ai::retarget_typed_body_behavior(frame.label,{},typed_controls),native.memory):policy(model_input);finite(raw);
        unsigned stand_slot=ai::autonomous_none;for(unsigned i=ai::autonomous_actor_rows;i<ai::autonomous_objects;++i)if(kind(o,i,AutonomousKind::Stand))stand_slot=i;
        need(stand_slot<ai::autonomous_none,"Observed Stand missing from decision trace");
        const auto both=exits(o);raw_rows.push_back({{"decision",decision},{"tick",frame.tick},{"gated",gated},{"output_origin",mode==Mode::Teacher?"observed-cue-teacher":"frozen-model"},
            {"observed_stand_identity",o.typed.objects[stand_slot].identity},{"observed_stand_variant",o.typed.objects[stand_slot].variant},
            {"observed_stand_visible",o.objects[stand_slot][ai::AutoVisible]},{"observed_stand_state_known",o.typed.objects[stand_slot].state_known},
            {"incoming_memory_fnv1a64",hex(digest<float>(model_input.memory))},{"outgoing_memory_fnv1a64",hex(digest<float>(raw.memory))},
            {"left_right_unsorted_exit_slots",both},{"exit_goal_logits",{raw.goal_logits[both[0]],raw.goal_logits[both[1]]}},
            {"none_goal_logit",raw.goal_logits[ai::autonomous_none]},{"raw_controls",{raw.heads[0].real(),raw.heads[0].imag(),raw.heads[1].real(),raw.heads[1].imag()}},
            {"raw_request_logits",raw.request_logits},{"raw_focus_logits",raw.focus_logits}});
        output=gated?gated_idle(raw):raw;gated_frames+=gated;expected=output.memory;pending=true;return true;
    }
    ai::Poll read_autonomous_inference(std::span<ai::AutonomousOutput> outputs)override{if(!pending||outputs.size()!=1)return ai::Poll::Failed;
        outputs.front()=output;pending=false;return ai::Poll::Ready;}
};
}
void validate(const Spec &s,const Control &c){
    need(s.role<7&&s.role!=4,"Memory fixture requires one of six humanoid roles");
    need(unsigned(s.split)<=2&&s.layout<12&&s.layout/4==unsigned(s.split)&&(s.seed>>30)==unsigned(s.split),"Memory TRAIN/selection/final seed and layout partitions differ");
    need(s.horizon_seconds>=8&&s.horizon_seconds<=60&&(s.cue_variant==1||s.cue_variant==2),"Memory horizon/cue invalid");
    need(s.release_decision==10||s.release_decision==20||s.release_decision==30,"Memory release must use a normal10decision goal boundary");
    need(unsigned(c.diagnostic)<=unsigned(Diagnostic::OppositeCueAtRelease),"Unknown memory control");
    if(c.diagnostic!=Diagnostic::None)need(s.split==Split::Train,"Memory injection controls are declared TRAIN diagnostics only");
    need(!c.prefix_only||c.diagnostic==Diagnostic::None,"Prefix reference capture cannot inject diagnostic memory");
    if(c.diagnostic==Diagnostic::OppositeCueAtRelease){need(c.opposite_cue_memory.has_value(),"Memory swap requires actual opposite-cue recurrent state");
        for(float v:*c.opposite_cue_memory)need(std::isfinite(v),"Nonfinite supplied cue memory");}
    else need(!c.opposite_cue_memory,"Supplied memory requires explicit opposite-cue diagnostic");
}
J geometry_recipe(const Spec &s){validate(s);constexpr std::array yaw{0.,std::numbers::pi/2.,-std::numbers::pi/2.,std::numbers::pi};
    const double lateral=4.+jitter(s,"lateral",.5),range=6.+jitter(s,"range",.5);
    return {{"schema","typed-memory-geometry-v1"},{"start",{0.,0.}},{"stand",{0.,3.}},
        {"terrain_radius",terrain_radius},{"terrain_curvature_radius",terrain_curvature_radius},
        {"deployment_home_rule","((faction-2)*8,-12); unused homes remain inside native supported ground"},
        {"left_exit",{-lateral,range}},{"right_exit",{lateral,range}},{"yaw",yaw[s.layout%4]+jitter(s,"yaw",.2)},
        {"use_radius",1.5},{"reverse_exit_insertion",s.reverse_exit_insertion},{"swap_exit_ids",s.swap_exit_ids},
        {"note","Cue is excluded. Role/episode/World epoch do not influence geometry."}};
}
std::string pair_key(const Spec &s){validate(s);return std::string(task_revision)+":r"+std::to_string(s.role)+":s"+std::to_string(s.seed)+":l"+std::to_string(s.layout)+
    ":release"+std::to_string(s.release_decision)+":pulse9:h"+std::to_string(s.horizon_seconds)+":g"+hex(text_hash(geometry_recipe(s).dump()));}
std::string case_key(const Spec &s){return pair_key(s)+":cue"+std::to_string(s.cue_variant);}
ai::AutonomousOutput gated_idle(const ai::AutonomousOutput &raw){auto out=raw;out.heads={};out.request_logits.fill(-20);out.focus_logits.fill(-20);out.goal_logits.fill(-20);
    out.focus_logits[ai::autonomous_none]=out.goal_logits[ai::autonomous_none]=20;return out;}
void ObservedCueOracle::observe(const ai::AutonomousObservation &o,unsigned decision){
    unsigned count=0;for(unsigned i=ai::autonomous_actor_rows;i<ai::autonomous_objects;++i)if(kind(o,i,AutonomousKind::Stand)){
        ++count;const auto &f=o.typed.objects[i];need(f.knowledge==unsigned(AutonomousKnowledge::Public),"Memory Stand is not Public");
        need(f.identity&&(!stand_||stand_==f.identity),"Memory Stand identity changed/is missing");stand_=f.identity;
        need(f.variant>=0&&f.variant<=2,"Memory Stand variant outside0/1/2");
        if(f.variant){need(o.objects[i][ai::AutoVisible]>0,"Non-neutral memory cue was not physically visible");
            need(!first_neutral_decision,"Cue reappeared after neutral refresh");need(!cue_||cue_==unsigned(f.variant),"Contradictory observed cues");
            cue_=unsigned(f.variant);++cue_frames_;if(!first_cue_decision)first_cue_decision=decision;
        }else if(cue_){++neutral_frames_;if(!first_neutral_decision)first_neutral_decision=decision;}
    }need(count==1,"Memory fixture needs exactly one actually observed Stand");
}
ai::AutonomousAction ObservedCueOracle::action(const ai::AutonomousObservation &o,bool release)const{
    ai::AutonomousAction action;if(!release)return action;need(cue_!=0&&neutral_frames_>=2,"No observed remembered cue/neutralization for delayed label");
    const auto choices=exits(o);const double yaw=o.self[ai::AutoYaw];
    const auto east=[&](unsigned i){return o.objects[i][ai::AutoForward]*std::sin(yaw)+o.objects[i][ai::AutoRight]*std::cos(yaw);};
    const bool first_left=east(choices[0])<east(choices[1]);const auto left=choices[first_left?0:1],right=choices[first_left?1:0];
    const unsigned selected=cue_==1?left:right;action.goal_index=selected;const auto &row=o.objects[selected];
    need(row[ai::AutoGoalEligible]>0,"Remembered Exit is not goal eligible");
    const auto press=[&](ai::AutonomousTrigger t){if(o.trigger_mask&(1U<<t))action.triggers|=1U<<t;};
    const float rate=std::max(0.f,o.self[ai::AutoLookRateLimit])*.8f;
    action.look={std::clamp(3.f*std::atan2(row[ai::AutoRight],row[ai::AutoForward]),-rate,rate),std::clamp(-3.f*o.self[ai::AutoPitch],-rate,rate)};
    if(o.self[ai::AutoMounted]>0&&row[ai::AutoDistance]<3.5f){press(ai::AutoDismount);return action;}
    if(row[ai::AutoDistance]<1.25f){action.look={};action.focus_index=selected;if(row[ai::AutoUseEligible]>0)press(ai::AutoUse);}
    else press(ai::AutoFollowRoute);return action;
}
struct Session::Impl {
    std::filesystem::path assets;ai::TypedControlOptions typed_controls{};Bridge *bridge=nullptr;std::unique_ptr<ai::Learner> learner;bool healthy=true;unsigned ordinal=0;
    explicit Impl(const std::filesystem::path &path,ai::TypedControlOptions controls):assets(path),typed_controls(controls){
        ai::validate_typed_control_options(controls);auto compute=std::make_unique<Bridge>();bridge=compute.get();bridge->typed_controls=controls;
        learner=std::make_unique<ai::Learner>(ai::load_profiles(assets/"core/combat_ai.lua"),std::filesystem::path{},std::move(compute),
            ai::LearnerOptions{.weights=ai::WeightSet::AutonomousTypedClocked,.external_typed_inference_only=true,.typed_controls=controls});bridge->learner=learner.get();
        ai::FactionModes modes{};modes.fill(ai::Mode::Off);modes[0]=ai::Mode::Frozen;learner->configure_factions(modes,false);
        need(learner->local_weight_float_count()==0,"Memory bridge allocated unused local coefficients");}
};
Session::Session(const std::filesystem::path &assets,ai::TypedControlOptions controls):impl_(std::make_unique<Impl>(assets,controls)){}
Session::~Session()=default;
Episode Session::run(const Spec &spec,Mode mode,Policy policy,const Control &control){
    validate(spec,control);need(mode==Mode::Teacher||mode==Mode::Frozen,"Unknown memory fixture mode");
    need(mode==Mode::Teacher||bool(policy),"Frozen memory task requires model inference");
    if(mode==Mode::Frozen)need(control.source_policy_identity.is_object()&&!control.source_policy_identity.empty(),"Frozen memory task requires declared immutable source-policy identity");
    need(mode==Mode::Frozen||control.diagnostic==Diagnostic::None,"Memory injection is a model diagnostic, not Teacher qualification");
    need(control.prefix_only||bool(control.release_guard),"Capture/qualify paired prefix references before running an ungated memory response");
    auto &state=*impl_;auto &learner=*state.learner;auto &bridge=*state.bridge;
    need(state.healthy&&learner.settle()&&!bridge.pending&&!bridge.scene,"Memory Session is not at a healthy drained boundary");learner.end_world();
    Scene scene(state.assets,spec);bridge.reset(scene,mode,std::move(policy),control);
    struct Boundary{ai::Learner &learner;Scene &scene;Bridge &bridge;bool &healthy;bool done=false;
        void finish(){need(learner.settle()&&!bridge.pending,"Memory inference not settled");scene.world->attach_combat_ai(nullptr);learner.end_world();bridge.scene=nullptr;done=true;}
        ~Boundary(){if(done)return;healthy=false;try{learner.settle();scene.world->attach_combat_ai(nullptr);learner.end_world();}catch(...){}bridge.scene=nullptr;}
    }boundary{learner,scene,bridge,state.healthy};scene.world->attach_combat_ai(&learner);
    for(unsigned tick=0;tick<spec.horizon_seconds*30;++tick){scene.world->step();if(control.prefix_only||bridge.frames.size()<=spec.release_decision)scene.assert_gated();
        const auto *body=scene.world->inspect(scene.actor);need(body&&body->values.alive(),"Memory actor died/disappeared; fixture admission failure");
        if(control.prefix_only&&bridge.release)break;}
    need(learner.training_updates()==0&&learner.stats().rejected_updates==0&&learner.stats().missed==0,"Memory fixture trained/rejected/missed");
    boundary.finish();need(bridge.frames.size()==(control.prefix_only?spec.release_decision+1:spec.horizon_seconds*10)&&bridge.release.has_value(),"Memory native cadence/release incomplete");
    Episode e;e.spec=spec;e.frames=std::move(bridge.frames);e.release=std::move(bridge.release);
    const bool diagnostic=control.diagnostic!=Diagnostic::None,success=!control.prefix_only&&scene.first_use.id&&scene.first_use.correct;
    const auto release_words=semantic_words(e.release->native_input.observation);
    e.metrics={{"schema","typed-memory-cue-exit-episode-v1"},{"task_revision",task_revision},{"reserved_scenario",reserved_scenario},
        {"typed_controls",{{"body_idle_radius",state.typed_controls.body_idle_radius}}},
        {"stored_body_label_encoding","legacy-radial-tanh-v0"},{"bridge_local_weight_floats",learner.local_weight_float_count()},
        {"label_provenance","observation-only-public-cue-history-oracle"},{"oracle_revision","typed-memory-observed-public-cue-v1"},
        {"pair_key",pair_key(spec)},{"case_key",case_key(spec)},{"geometry",geometry_recipe(spec)},{"geometry_fnv1a64",hex(text_hash(geometry_recipe(spec).dump()))},
        {"role_index",spec.role},{"seed",spec.seed},{"layout",spec.layout},{"split",unsigned(spec.split)},{"cue_variant",spec.cue_variant},
        {"horizon_seconds",spec.horizon_seconds},{"release_decision",spec.release_decision},{"release_tick",e.frames[spec.release_decision].tick},
        {"release_goal_active",e.frames[spec.release_decision].label.goal_active},{"frames",e.frames.size()},{"ticks",scene.world->stats().ticks},
        {"required_supervised_window",spec.release_decision==10?J{{"start",0},{"rows",16},{"purpose","Cue and first choice within one learning window; not merely burn-in"}}:J(nullptr)},
        {"teacher_actions_executed",!control.prefix_only&&mode==Mode::Teacher},{"model_actions_executed",!control.prefix_only&&mode==Mode::Frozen},{"retention_actions_gated",true},
        {"model_inference_performed",mode==Mode::Frozen},{"prefix_only",control.prefix_only},{"response_executed",!control.prefix_only},
        {"pre_release_guard_passed",!control.prefix_only},
        {"action_boolean_scope","response phase only; prefix is the declared canonical all-action gate"},
        {"behavior_segments",control.prefix_only?J::array({{{"first_decision",0},{"end_decision_exclusive",e.frames.size()},{"controller","canonical-idle-gate"}}}):
            J::array({{{"first_decision",0},{"end_decision_exclusive",spec.release_decision},{"controller","canonical-idle-gate"}},
            {{"first_decision",spec.release_decision},{"end_decision_exclusive",e.frames.size()},{"controller",mode==Mode::Teacher?"observed-cue-teacher":"frozen-model"}}})},
        {"gate_revision","all-action-heads-canonical-idle-preserve-model-memory-v1"},{"gated_frames",bridge.gated_frames},
        {"gated_max_displacement_metres",scene.gated_max_displacement},{"observed_cue",bridge.oracle.observed_cue()},
        {"observed_cue_frames",bridge.oracle.cue_frames()},{"observed_neutral_frames",bridge.oracle.neutral_frames()},
        {"first_cue_decision",bridge.oracle.first_cue_decision?J(*bridge.oracle.first_cue_decision):J(nullptr)},
        {"first_neutral_decision",bridge.oracle.first_neutral_decision?J(*bridge.oracle.first_neutral_decision):J(nullptr)},
        {"actual_neutral_delay_decisions",spec.release_decision-*bridge.oracle.first_neutral_decision},
        {"diagnostic",unsigned(control.diagnostic)},{"memory_injection_declared",diagnostic},{"accepted_training_updates",0},{"missed_native_decisions",0},
        {"diagnostic_shuffle_seed",control.shuffle_seed},
        {"provided_opposite_memory_fnv1a64",control.opposite_cue_memory?J(hex(digest<float>(*control.opposite_cue_memory))):J(nullptr)},
        {"source_policy_identity",control.source_policy_identity},
        {"recurrent_continuity_max_error",bridge.continuity},{"passed",success},
        {"failure_reasons",success?J::array():J::array({control.prefix_only?"prefix_capture_only_no_response":scene.first_use.id?"wrong_first_native_Use":"no_native_Exit_Use"})},
        {"first_use",{{"id",scene.first_use.id},{"tick",scene.first_use.tick},{"correct",scene.first_use.correct},{"later_correct_cannot_erase_wrong",true}}},
        {"native_exit_ids_left_right",scene.exit_ids},{"native_paths",scene.world->stats().paths},{"native_accepted_uses",scene.world->autonomous_objective_stats().uses_accepted},
        {"release_encoded_packet_fnv1a64",hex(encoded_hash(e.release->native_input.observation))},
        {"release_semantic_words_fnv1a64",hex(digest<std::uint64_t>(release_words))},
        {"release_native_memory_fnv1a64",hex(digest<float>(e.release->native_input.memory))},
        {"release_model_memory_fnv1a64",hex(digest<float>(e.release->model_input.memory))},
        {"release_external_state",e.release->external_state},{"raw_inference_or_teacher_output_diagnostics",bridge.raw_rows},
        {"session_episode_ordinal",state.ordinal++},{"pair_current_packet_qualified",false},{"no_model_memory_labels",true},
        {"scope","Physical first-Use under declared retention gate. Recurrent causality requires separately qualified opposite-cue current-packet pair and memory probes."}};
    return e;
}
J compare_release_pair(const Episode &a,const Episode &b){
    need(a.release&&b.release,"Memory comparison requires actual pre-release snapshots");
    need(pair_key(a.spec)==pair_key(b.spec)&&a.spec.cue_variant!=b.spec.cue_variant,"Memory pair must differ only by explicit cue factor");
    for(const auto *e:{&a,&b})need(e->metrics.at("release_goal_active")==1&&e->metrics.at("observed_cue")==e->spec.cue_variant&&
        e->metrics.at("observed_cue_frames").get<unsigned>()>=2&&e->metrics.at("observed_neutral_frames").get<unsigned>()>=2&&
        e->metrics.at("diagnostic")==0&&e->metrics.at("recurrent_continuity_max_error")==0,"Clean memory pair lacks actual cue/neutral/reset/cadence proof");
    need(a.metrics.at("teacher_actions_executed")==b.metrics.at("teacher_actions_executed")&&
        a.metrics.at("source_policy_identity")==b.metrics.at("source_policy_identity"),"Memory pair policy/controller identity differs");
    const auto &x=a.release->native_input,&y=b.release->native_input;need(x.model==y.model,"Memory pair role differs");
    for(const auto *input:{&x,&y})for(unsigned i=ai::autonomous_actor_rows;i<ai::autonomous_objects;++i)
        if(kind(input->observation,i,AutonomousKind::Stand))need(input->observation.typed.objects[i].variant==0,"Release packet still contains the cue variant");
    const auto words_a=semantic_words(x.observation),words_b=semantic_words(y.observation);
    if(words_a!=words_b){std::size_t first=0;while(first<std::min(words_a.size(),words_b.size())&&words_a[first]==words_b[first])++first;
        throw std::runtime_error(J{{"memory_pair_failure","current_observation_semantic_bits_differ"},{"first_flattened_word",first},
            {"left",first<words_a.size()?J(words_a[first]):J(nullptr)},{"right",first<words_b.size()?J(words_b[first]):J(nullptr)}}.dump());}
    ai::TypedPacket pa{},pb{};ai::encode_typed_observation(x.observation,pa);ai::encode_typed_observation(y.observation,pb);
    for(unsigned i=0;i<pa.size();++i)need(std::bit_cast<std::uint32_t>(pa[i].real())==std::bit_cast<std::uint32_t>(pb[i].real())&&
        std::bit_cast<std::uint32_t>(pa[i].imag())==std::bit_cast<std::uint32_t>(pb[i].imag()),"Current encoded TypedPacket bits differ");
    need(a.release->external_state==b.release->external_state,"Memory pair native external state differs; do not normalize identities");
    const auto &external=a.release->external_state;
    const auto &prior=external.at("prior_gated_choice");
    need(external.at("native_target")==0&&external.at("native_goal")==0&&external.at("route_goal").is_null()&&external.at("native_paths")==0&&
        external.at("use_requests")==0&&external.at("cache_goal")==0&&external.at("cache_used")==false&&external.at("cache_use_accepted")==false,
        "Memory pair has an external goal/route/use storage path");
    need(prior.at("focus_id")==0&&prior.at("goal_id")==0&&prior.at("use_id")==0&&prior.at("triggers")==0&&prior.at("semantic_requests")==0&&
        prior.at("look")==J::array({0.,0.})&&prior.at("move")==J::array({0.,0.}),"Memory pair has a prior action/pointer storage path");
    return {{"schema","typed-memory-current-packet-pair-v1"},{"passed",true},{"pair_key",pair_key(a.spec)},
        {"case_keys",{case_key(a.spec),case_key(b.spec)}},{"encoded_packet_fnv1a64",hex(digest<std::complex<float>>(pa))},
        {"semantic_words_fnv1a64",hex(digest<std::uint64_t>(words_a))},{"external_state",external},
        {"native_memory_hashes",{hex(digest<float>(x.memory)),hex(digest<float>(y.memory))}},
        {"claim","Exact current observation/packet/native-state identity; cue histories and neural memory may differ. No NN competence inferred."}};
}
J probe_release_memory(const Episode &a,const Episode &b,Policy policy,const J &source_identity){
    need(a.spec.split==Split::Train&&b.spec.split==Split::Train&&bool(policy),"Memory counterfactual probes are explicit TRAIN diagnostics only");
    need(source_identity.is_object()&&!source_identity.empty()&&a.metrics.at("source_policy_identity")==source_identity&&
        b.metrics.at("source_policy_identity")==source_identity&&a.metrics.at("model_inference_performed")==true&&b.metrics.at("model_inference_performed")==true,
        "Counterfactual forward policy must match the pinned actual learner histories");
    auto pair=compare_release_pair(a,b);const auto &base=a.release->native_input;
    const auto run=[&](std::string_view tag,const ai::AutonomousMemory &memory){auto input=base;input.memory=memory;const auto result=policy(input);finite(result);
        const auto slots=exits(input.observation);return J{{"treatment",tag},{"input_memory_fnv1a64",hex(digest<float>(memory))},
            {"exit_slots",slots},{"exit_identities",{input.observation.typed.objects[slots[0]].identity,input.observation.typed.objects[slots[1]].identity}},
            {"goal_logits",{result.goal_logits[slots[0]],result.goal_logits[slots[1]],result.goal_logits[ai::autonomous_none]}},
            {"focus_logits",result.focus_logits},{"request_logits",result.request_logits},
            {"outgoing_memory_fnv1a64",hex(digest<float>(result.memory))}};};
    const ai::AutonomousMemory zero{};auto shuffled=base.memory;std::mt19937 random(610001);std::shuffle(shuffled.begin(),shuffled.end(),random);
    return {{"schema","typed-memory-counterfactual-inference-v1"},{"pair_proof",pair},{"same_actual_current_packet",true},
        {"rows",{run("cue-a-memory",a.release->native_input.memory),run("cue-b-memory",b.release->native_input.memory),run("zero-memory",zero),run("shuffled-memory",shuffled)}},
        {"native_commands_executed",0},{"training_updates",0},{"competency_qualification",false},
        {"limits","Forward sensitivity only. Counterbalance physical cue pairs and compare native first-Use; a generic zero-memory performance penalty does not prove selective recall."}};
}
namespace {
J spec_json(const Spec &s){return {{"role",s.role},{"seed",s.seed},{"split",unsigned(s.split)},{"layout",s.layout},{"episode",s.episode},
    {"horizon_seconds",s.horizon_seconds},{"cue_variant",s.cue_variant},{"release_decision",s.release_decision},
    {"reverse_exit_insertion",s.reverse_exit_insertion},{"swap_exit_ids",s.swap_exit_ids}};}
Spec spec_json(const J &j){Spec s;s.role=j.at("role");s.seed=j.at("seed");s.split=static_cast<Split>(j.at("split").get<unsigned>());
    s.layout=j.at("layout");s.episode=j.at("episode");s.horizon_seconds=j.at("horizon_seconds");s.cue_variant=j.at("cue_variant");
    s.release_decision=j.at("release_decision");s.reverse_exit_insertion=j.at("reverse_exit_insertion");s.swap_exit_ids=j.at("swap_exit_ids");validate(s);return s;}
void frame_valid(const Frame &f,const Spec &s,unsigned decision){need(f.episode==s.episode&&f.decision==decision&&f.tick<=s.horizon_seconds*30&&
    f.gate_active==unsigned(decision<s.release_decision)&&f.label.goal_active<=1&&f.label.focus<=ai::autonomous_none&&f.label.goal<=ai::autonomous_none&&
    (f.label.semantic_requests&~ai::typed_request_mask(f.observation))==0,"Memory corpus frame identity/label/mask differs");
    for(float x:f.observation.self)need(std::isfinite(x),"Nonfinite memory observation");for(const auto &row:f.observation.objects)for(float x:row)need(std::isfinite(x),"Nonfinite memory object");
    need(ai::valid_typed_native_observation(f.observation,s.role),"Invalid memory observation, pilot class or object identity");
    need(ai::valid_typed_behavior(f.observation,f.label),"Invalid memory label or pointer");
    if(f.gate_active)need(f.label.focus==ai::autonomous_none&&f.label.goal==ai::autonomous_none&&f.label.semantic_requests==0&&
        std::all_of(f.label.controls.begin(),f.label.controls.end(),[](float v){return v==0;}),"Gated memory corpus label has an action storage channel");
}
void episode_valid(const Episode &e,bool training){validate(e.spec);const auto &s=e.spec;const auto &m=e.metrics;
    need(m.at("schema")=="typed-memory-cue-exit-episode-v1"&&m.at("task_revision")==task_revision&&m.at("case_key")==case_key(s)&&m.at("pair_key")==pair_key(s)&&
        m.at("observed_cue")==s.cue_variant&&m.at("observed_cue_frames").get<unsigned>()>=2&&m.at("observed_neutral_frames").get<unsigned>()>=2&&
        m.at("recurrent_continuity_max_error")==0&&m.at("accepted_training_updates")==0&&m.at("missed_native_decisions")==0&&
        m.at("release_goal_active")==1&&m.at("retention_actions_gated")==true&&m.at("no_model_memory_labels")==true,"Memory corpus provenance/admission differs");
    need(e.frames.size()==s.horizon_seconds*10&&m.at("frames")==e.frames.size()&&m.at("ticks")==s.horizon_seconds*30&&
        m.at("release_decision")==s.release_decision&&m.at("release_tick")==e.frames[s.release_decision].tick,"Memory corpus requires full native cadence and exact release");
    if(training)need(s.split==Split::Train&&s.release_decision==10&&m.at("teacher_actions_executed")==true&&m.at("model_actions_executed")==false&&
        m.at("diagnostic")==0&&m.at("passed")==true&&m.at("first_use").at("correct")==true&&m.at("prefix_only")==false&&m.at("pre_release_guard_passed")==true,
        "Memory TRAIN corpus requires successful ordinary Teacher short-delay episodes");
    if(training){need(m.at("pair_current_packet_qualified")==true&&m.contains("pair_current_packet_proof"),"Memory training publication requires completed opposite-cue current-packet proof");
        const auto &proof=m.at("pair_current_packet_proof");const auto &observation=e.frames[s.release_decision].observation;const auto words=semantic_words(observation);
        auto opposite=s;opposite.cue_variant=3-s.cue_variant;const auto &keys=proof.at("case_keys");
        need(proof.at("schema")=="typed-memory-current-packet-pair-v1"&&proof.at("passed")==true&&proof.at("pair_key")==pair_key(s)&&keys.is_array()&&keys.size()==2&&
            ((keys[0]==case_key(s)&&keys[1]==case_key(opposite))||(keys[1]==case_key(s)&&keys[0]==case_key(opposite)))&&
            proof.at("encoded_packet_fnv1a64")==hex(encoded_hash(observation))&&proof.at("semantic_words_fnv1a64")==hex(digest<std::uint64_t>(words))&&
            proof.at("external_state")==m.at("release_external_state"),"Memory training pair proof differs from actual release frame/state");}
    ObservedCueOracle oracle;std::uint64_t retained_id=0;
    for(unsigned i=0;i<e.frames.size();++i){const auto &f=e.frames[i];frame_valid(f,s,i);need(!i||f.tick==e.frames[i-1].tick+3,"Memory corpus native cadence differs");
        oracle.observe(f.observation,i);if(i==s.release_decision)need(f.label.goal_active==1&&oracle.observed_cue()==s.cue_variant&&oracle.neutral_frames()>=2,"Memory release label precedes actual neutralization");
        if(training){const bool choose=i%ai::autonomous_goal_period==0;need(f.label.goal_active==unsigned(choose),"Memory Teacher corpus changed native goal cadence");
            auto action=oracle.action(f.observation,i>=s.release_decision);
            if(!choose){action.goal_index=ai::autonomous_none;for(unsigned k=0;retained_id&&k<ai::autonomous_objects;++k)
                if(f.observation.objects[k][ai::AutoPresent]>0&&f.observation.typed.objects[k].identity==retained_id)action.goal_index=k;}
            ai::AutonomousBehavior expected{};ai::typed_teaching_behavior(f.observation,action,choose,expected);
            need(f.label.controls==expected.controls&&f.label.focus==expected.focus&&f.label.goal==expected.goal&&f.label.goal_active==expected.goal_active&&
                f.label.semantic_requests==expected.semantic_requests&&f.label.weapon==expected.weapon&&f.label.triggers==expected.triggers&&f.label.log_probability==0&&f.label.value==0,
                "Memory Teacher labels differ from actual observation-only cue history");
            retained_id=f.label.goal<ai::autonomous_none?f.observation.typed.objects[f.label.goal].identity:0;
        }}
    need(oracle.observed_cue()==s.cue_variant&&m.at("observed_cue_frames")==oracle.cue_frames()&&m.at("observed_neutral_frames")==oracle.neutral_frames(),
        "Memory sidecar cue/counts differ from actual delivered history");
}
bool sha(std::string_view v){return v.size()==64&&std::all_of(v.begin(),v.end(),[](unsigned char c){return(c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F');});}
void verify(const std::filesystem::path &b,const std::filesystem::path &j,const ReadPins &p){need(bool(p.verify_file)&&sha(p.binary_sha256)&&sha(p.metadata_sha256)&&
    p.verify_file(b,p.binary_sha256)&&p.verify_file(j,p.metadata_sha256),"Memory inputs require real matching SHA256 file pins");}
void sibling_new(const std::filesystem::path &b,const std::filesystem::path &j){namespace fs=std::filesystem;
    need(b.extension()==".bin"&&j.extension()==".json"&&fs::absolute(b).parent_path()==fs::absolute(j).parent_path()&&!fs::exists(b)&&!fs::exists(j),"Preserve memory outputs; require new binary/JSON siblings");
    fs::create_directories(fs::absolute(b).parent_path());}
std::string read_metadata(const std::filesystem::path &p){need(std::filesystem::file_size(p)<=16*1024*1024,"Memory sidecar exceeds bound");std::ifstream f(p,std::ios::binary);
    need(bool(f),"Missing memory sidecar");return std::string(std::istreambuf_iterator<char>(f),{});}
}
void write_corpus(const std::filesystem::path &binary,const std::filesystem::path &metadata,std::span<const Episode> episodes,bool diagnostic_only){
    need(!episodes.empty()&&episodes.size()<=96,"Memory corpus requires1..96episodes");sibling_new(binary,metadata);
    std::vector<Frame> frames;J rows=J::array();std::set<std::string> keys;bool eligible=!diagnostic_only;
    for(const auto &e:episodes){const bool train=e.spec.split==Split::Train;episode_valid(e,train&&!diagnostic_only);eligible&=train;
        need(keys.insert(case_key(e.spec)).second,"Duplicate memory task-case identity");const auto offset=frames.size();frames.insert(frames.end(),e.frames.begin(),e.frames.end());
        rows.push_back({{"offset",offset},{"count",e.frames.size()},{"spec",spec_json(e.spec)},{"metrics",e.metrics}});}
    need(frames.size()<=32768,"Memory corpus frame bound exceeded");Header h;h.frame_count=unsigned(frames.size());h.episode_count=unsigned(episodes.size());h.frames_fnv1a64=digest<Frame>(frames);
    const J manifest={{"schema","typed-memory-cue-exit-corpus-v1"},{"task_revision",task_revision},{"binary_filename",binary.filename().string()},
        {"frame_bytes",sizeof(Frame)},{"frame_count",h.frame_count},{"episode_count",h.episode_count},{"frames_fnv1a64",hex(h.frames_fnv1a64)},
        {"training_eligible",eligible},{"purpose",diagnostic_only?"diagnostic-trajectories":"declared-split-corpus"},
        {"identity_contract","case_key includes cue; pair_key deliberately excludes cue; not standard(seed,scenario,layout)"},
        {"no_model_memory_labels",true},{"episodes",rows}};
    const auto text=manifest.dump(2)+"\n";need(text.size()<=16*1024*1024,"Memory sidecar exceeds bounded reader size; split the corpus");
    h.metadata_fnv1a64=text_hash(text);std::vector<std::byte> bytes(sizeof(h)+frames.size()*sizeof(Frame));
    const auto head=std::as_bytes(std::span(&h,1)),payload=std::as_bytes(std::span(frames));std::copy(head.begin(),head.end(),bytes.begin());std::copy(payload.begin(),payload.end(),bytes.begin()+sizeof(h));
    exclusive(binary,bytes);exclusive(metadata,std::as_bytes(std::span(text.data(),text.size())));
}
Corpus read_corpus(const std::filesystem::path &binary,const std::filesystem::path &metadata,const ReadPins &pins){
    verify(binary,metadata,pins);const auto text=read_metadata(metadata);Corpus result;result.manifest=J::parse(text);const auto &m=result.manifest;
    std::ifstream input(binary,std::ios::binary);Header h{},expected{};need(bool(input.read(reinterpret_cast<char*>(&h),sizeof(h))),"Missing memory header");
    need(h.magic==expected.magic&&h.version==1&&h.typed_schema==ai::typed_schema_version&&h.header_bytes==sizeof(h)&&h.frame_bytes==sizeof(Frame)&&
        h.frame_count>0&&h.frame_count<=32768&&h.episode_count>0&&h.episode_count<=96,"Memory header ABI/bounds differ");
    need(h.metadata_fnv1a64==text_hash(text)&&m.at("schema")=="typed-memory-cue-exit-corpus-v1"&&m.at("task_revision")==task_revision&&
        m.at("binary_filename")==binary.filename().string()&&m.at("frame_count")==h.frame_count&&m.at("frame_bytes")==sizeof(Frame)&&
        m.at("episode_count")==h.episode_count&&m.at("episodes").size()==h.episode_count&&m.at("frames_fnv1a64")==hex(h.frames_fnv1a64)&&m.at("no_model_memory_labels")==true,
        "Memory metadata/header identity differs");
    need(!pins.training||m.at("training_eligible")==true,"Memory diagnostic/evaluation corpus cannot train");
    need(std::filesystem::file_size(binary)==sizeof(h)+std::uint64_t(h.frame_count)*sizeof(Frame),"Memory binary length differs");
    std::vector<Frame> frames(h.frame_count);need(bool(input.read(reinterpret_cast<char*>(frames.data()),frames.size()*sizeof(Frame)))&&digest<Frame>(frames)==h.frames_fnv1a64,"Memory payload FNV differs");
    std::size_t offset=0;std::set<std::string> keys;for(const auto &row:m.at("episodes")){const auto count=row.at("count").get<unsigned>();
        need(row.at("offset")==offset&&count>0&&count<=frames.size()-offset,"Memory case segmentation differs");Episode e;e.spec=spec_json(row.at("spec"));e.metrics=row.at("metrics");
        e.frames.assign(frames.begin()+offset,frames.begin()+offset+count);episode_valid(e,pins.training);need(keys.insert(case_key(e.spec)).second,"Duplicate memory task-case identity");
        offset+=count;result.episodes.push_back(std::move(e));}need(offset==frames.size(),"Memory case coverage differs");verify(binary,metadata,pins);return result;
}
namespace {
struct PairPayload {ai::AutonomousInput native{},model{};};
struct PairHeader {std::array<char,8> magic{'T','M','M','P','R','1','\0','\0'};std::uint32_t version=1,typed_schema=ai::typed_schema_version,payload_bytes=sizeof(PairPayload);
    std::uint64_t payload_fnv1a64=0,metadata_fnv1a64=0;};
static_assert(std::is_trivially_copyable_v<PairPayload> && std::is_trivially_copyable_v<Frame>);
}
void write_pair_reference(const std::filesystem::path &binary,const std::filesystem::path &metadata,const Episode &e){
    need(e.release.has_value(),"Memory pair reference requires actual release snapshot");validate(e.spec);sibling_new(binary,metadata);
    PairPayload p{e.release->native_input,e.release->model_input};PairHeader h;h.payload_fnv1a64=digest<PairPayload>(std::span(&p,1));
    const J m={{"schema","typed-memory-pair-reference-v1"},{"spec",spec_json(e.spec)},{"metrics",e.metrics},{"external_state",e.release->external_state},
        {"payload_fnv1a64",hex(h.payload_fnv1a64)},{"binary_filename",binary.filename().string()},{"model_state_is_diagnostic_not_labels",true}};
    const auto text=m.dump(2)+"\n";need(text.size()<=16*1024*1024,"Memory pair sidecar exceeds bound");
    h.metadata_fnv1a64=text_hash(text);std::vector<std::byte> bytes(sizeof(h)+sizeof(p));
    const auto head=std::as_bytes(std::span(&h,1)),payload=std::as_bytes(std::span(&p,1));std::copy(head.begin(),head.end(),bytes.begin());std::copy(payload.begin(),payload.end(),bytes.begin()+sizeof(h));
    exclusive(binary,bytes);exclusive(metadata,std::as_bytes(std::span(text.data(),text.size())));
}
Episode read_pair_reference(const std::filesystem::path &binary,const std::filesystem::path &metadata,const ReadPins &pins){
    need(!pins.training,"Pair references carry diagnostic recurrent state; never a training corpus");verify(binary,metadata,pins);
    const auto text=read_metadata(metadata);const auto m=J::parse(text);std::ifstream in(binary,std::ios::binary);PairHeader h{},expected{};PairPayload p{};
    need(bool(in.read(reinterpret_cast<char*>(&h),sizeof(h)))&&h.magic==expected.magic&&h.version==1&&h.typed_schema==ai::typed_schema_version&&
        h.payload_bytes==sizeof(p)&&std::filesystem::file_size(binary)==sizeof(h)+sizeof(p),"Memory pair reference ABI/length differs");
    need(bool(in.read(reinterpret_cast<char*>(&p),sizeof(p)))&&digest<PairPayload>(std::span(&p,1))==h.payload_fnv1a64&&h.metadata_fnv1a64==text_hash(text)&&
        m.at("schema")=="typed-memory-pair-reference-v1"&&m.at("binary_filename")==binary.filename().string()&&m.at("payload_fnv1a64")==hex(h.payload_fnv1a64)&&
        m.at("model_state_is_diagnostic_not_labels")==true,"Memory pair reference payload/sidecar differs");
    Episode e;e.spec=spec_json(m.at("spec"));e.metrics=m.at("metrics");e.release=ReleaseSnapshot{p.native,p.model,m.at("external_state")};
    need(e.metrics.at("case_key")==case_key(e.spec)&&e.metrics.at("pair_key")==pair_key(e.spec)&&p.native.model==e.spec.role,"Memory reference case identity differs");
    verify(binary,metadata,pins);return e;
}
}
