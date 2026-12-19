#include "ai/combat_learner.hpp"
#include "ai/typed_io.hpp"
#include "ai/typed_policy.hpp"
#include "sim/world.hpp"
#include <iostream>
#include <memory>

using namespace curved;
using namespace curved::combat_ai;
namespace {
void require(bool v,const char *message) { if(!v) throw std::runtime_error(message); }
class Forced final:public Compute {
  public:
    std::vector<AutonomousInput> input;
    std::uint32_t accepted=0;bool typed_seen=false;
    unsigned initial=0,phantom=0,measured=0,hold=0,false_secondary=0;
    unsigned stealth_model=~0U,airborne=0,air_offers=0,disabled=0,disabled_offers=0,vanish_offers=0;
    float longest=0;
    bool submit_inference(std::span<const ModelBank>,std::span<const NetworkInput>) override { return false; }
    Poll read_inference(std::span<NetworkOutput>) override { return Poll::Failed; }
    bool submit_training(const Weights &,const Weights &,std::span<const Sequence>) override { return false; }
    Poll read_training(Weights &) override { return Poll::Failed; }
    bool submit_autonomous_inference(std::span<const ModelBank>,std::span<const AutonomousInput> batch) override {
        input.assign(batch.begin(),batch.end());
        for(const auto &sample:input) {
            const auto &o=sample.observation;const auto &facts=o.typed.self;
            accepted|=facts.accepted;typed_seen|=facts.valid!=0;
            if(sample.model%classes==stealth_model) {
                const auto mask=typed_request_mask(o);
                const bool stealth=(mask&((1U<<17)|(1U<<18)))!=0;
                if(o.self[AutoDisabled]>0) { ++disabled;disabled_offers+=stealth; }
                else if(!o.self[AutoGrounded]) { ++airborne;air_offers+=stealth; }
                else vanish_offers+=bool(mask&(1U<<18));
            }
            if(!o.self[AutoCommandAccepted]) {
                ++initial;
                phantom+=facts.measurement_known || facts.measurement_seconds!=0;
            } else if(facts.measurement_known) {
                ++measured;longest=std::max(longest,facts.measurement_seconds);
            }
            if((o.trigger_mask&(1U<<AutoRelease)) && !(o.weapon_mask&(1U<<static_cast<unsigned>(Intent::Rune)))) {
                ++hold;false_secondary+=bool(o.trigger_mask&(1U<<AutoSecondary));
            }
        }
        return true;
    }
    Poll read_autonomous_inference(std::span<AutonomousOutput> batch) override {
        for(unsigned i=0;i<batch.size();++i) {
            auto &out=batch[i];
            out={};out.typed_clocked=true;out.request_logits.fill(-20);
            out.request_logits[16]=out.request_logits[17]=20; // Rune and Sneak: canonical extra channels.
            if(input[i].model%classes==stealth_model) {
                out.request_logits[17]=-20;out.request_logits[18]=20;
            }
            if(input[i].observation.trigger_mask&(1U<<AutoDismount))
                out.request_logits[AutoDismount]=out.request_logits[AutoMount]=20;
            out.focus_logits.fill(-20);out.focus_logits.back()=0;out.goal_logits=out.focus_logits;
        }
        return Poll::Ready;
    }
    std::string_view device() const override { return "Forced typed native-admission fixture"; }
};
}
int main(int argc,char **argv) {
    try {
        require(argc>=2,"Repository root required");const std::filesystem::path root=argv[1];
        const auto catalog=load_catalog(root/"assets",{});const auto profiles=load_profiles(root/"assets/core/combat_ai.lua");
        MapRecipe recipe{.id="test:typed_native",.radius=68,.relief=0};recipe.geometry=h3::Geometry::Flat;recipe.curvature_radius=96;
        recipe.generate_scenery=false;recipe.layout=TerrainLayout{.height=+[](double,double){return 2.;},.trail=+[](double,double){return 0.;}};
        Terrain terrain(recipe,81351);auto backend=std::make_unique<Forced>();auto *forced=backend.get();
        Learner learner(profiles,{},std::move(backend),{.weights=WeightSet::AutonomousTypedClocked});learner.mode(Mode::Frozen);
        World world(catalog,terrain,false,16,std::span<const PropPlacement>{},false);world.reinforce_rate=0;world.attach_combat_ai(&learner);
        const auto point=[&](double right,double forward) { return terrain.surface(terrain.space().from_fermi(right,forward)); };
        for(unsigned tick=0;tick<90;++tick) world.step(); // Spawn well after the start of the world.
        const auto mage=world.spawn("core:arcanist",0,point(0,0),0.);
        const auto rogue=world.spawn("core:infiltrator",0,point(10,0),0.);
        const auto rider=world.spawn("core:swordsman",0,point(-10,0),0.);
        require(mage && rogue && rider && world.use_mount(rider),"Typed native fixture spawn/mount failed");
        for(unsigned tick=0;tick<36;++tick) world.step();
        require(forced->typed_seen,"World did not supply typed observation facts");
        require((forced->accepted&(1U<<16))!=0,"Canonical Rune request never received native admission");
        require((forced->accepted&(1U<<17))!=0,"Canonical Sneak request never received native admission");
        require(world.inspect(mage)->combat_rune_hold_until>world.time(),"Typed Rune request did not enter the native hold");
        for(const auto &input:forced->input) {
            const auto &o=input.observation;require(o.typed.self.valid,"Missing typed physical self facts");
            require(o.typed.self.measurement_known && o.typed.self.measurement_seconds>0,"Native motion measurement lost its interval");
            for(unsigned sample=0;sample<24;++sample) require(o.typed.self.support[sample],"Flat native support became a missing support");
            const auto &a=o.typed.self.abilities[0];
            require(a.present && a.cost_known && a.identity!=0,"Typed public ability descriptor missing");
            if(a.cost>0) require(a.resource!=0 && a.capacity>0,"Ability cost lost its actual resource type/capacity");
            auto packet=std::make_unique<TypedPacket>();encode_typed_observation(o,*packet);
            for(auto z:*packet) require(std::isfinite(z.real()) && std::isfinite(z.imag()),"Native typed packet is not finite");
        }
        // A nearby public object cannot re-enable Use when the actor is disabled.
        // Also exercise a formerly legal action that arrives after a stagger starts.
        constexpr auto id=autonomous_object_id(AutonomousKind::Exit,11);
        unsigned uses=0;
        world.set_autonomous_object_handlers([&](Handle,Handle,std::vector<curved::AutonomousObject> &objects) {
            objects.push_back({.id=id,.kind=AutonomousKind::Exit,.point=point(0,0),
                               .knowledge=AutonomousKnowledge::Public,.interactable=true});
        },[&](Handle pilot,Handle body,std::uint64_t selected,Credit) {
            require(pilot==mage && body==mage && selected==id,"Use resolved the wrong entity or object");
            ++uses;return true;
        });
        auto observe_use=[&](bool allowed) {
            auto sample=std::make_unique<Sample>();
            auto &o=sample->autonomous_observation;
            if(!allowed) o.trigger_mask&=~(1U<<AutoUse);
            world.autonomous_objectives(*sample,mage,mage);
            bool present=false,eligible=false;
            for(unsigned row=0;row<autonomous_objects;++row) if(sample->autonomous_ids[row]==id) {
                present=true;eligible=o.objects[row][AutoUseEligible]!=0;
            }
            require(present,"Use fixture failed to supply a public object");
            return std::pair{bool(o.trigger_mask&(1U<<AutoUse)),eligible};
        };
        require(observe_use(true)==std::pair{true,true},"Available public Use action was lost");
        auto *actor=const_cast<Actor *>(world.inspect(mage));
        actor->stagger_until=world.time()+1;
        const auto blocked=observe_use(false);
        Choice stale;stale.tick=1000;stale.autonomous=AutonomousAction{};stale.autonomous->use_id=id;
        stale.autonomous->triggers=1U<<AutoUse;
        world.apply_autonomous_objective(mage,mage,stale);
        const unsigned disabled_uses=uses;
        std::cout<<"Pre-command samples "<<forced->initial<<", phantom measurements "<<forced->phantom
                 <<", measured "<<forced->measured<<", longest interval "<<forced->longest
                 <<", hold samples "<<forced->hold<<", false secondary "<<forced->false_secondary
                 <<", disabled use mask/row/callback "<<blocked.first<<"/"<<blocked.second<<"/"<<disabled_uses
                 <<", remounted "<<world.inspect(rider)->mount.traveling()<<"\n";
        actor->stagger_until=0;
        require(observe_use(true)==std::pair{true,true},"Recovered public Use action was lost");
        ++stale.tick;stale.autonomous->triggers=0;world.apply_autonomous_objective(mage,mage,stale);
        ++stale.tick;stale.autonomous->triggers=1U<<AutoUse;world.apply_autonomous_objective(mage,mage,stale);
        require(uses==disabled_uses+1,"Recovered Use edge was not applied exactly once");
        require(forced->initial>=2 && forced->phantom==0,"Reported motion before receiving a command");
        require(forced->measured>0 && forced->longest>0 && forced->longest<=.2f,"Bad command measurement duration");
        require(forced->hold>0 && !forced->false_secondary,"Secondary offered a second Rune during a hold");
        require(blocked==std::pair{false,false} && disabled_uses==0,"Disabled Use was advertised or executed");
        require((forced->accepted&(1U<<AutoDismount)) && !world.inspect(rider)->mount.traveling(),
                "Simultaneous toggle and dismount re-mounted the actor");
        // Walk through the real jump, landing and admission paths. Supply only the
        // earned charge and stagger so this does not depend on combat targeting.
        auto *infiltrator=const_cast<Actor *>(world.inspect(rogue));
        require(learner.profile(infiltrator->base,forced->stealth_model),"Missing Infiltrator profile");
        world.break_concealment(rogue);
        infiltrator->sneak_ready_at=0;
        require(world.jump(rogue),"Infiltrator could not jump");
        for(unsigned tick=0;tick<60 && infiltrator->airborne;++tick) world.step();
        require(!infiltrator->airborne && forced->airborne>0,"Jump supplied no airborne decisions");
        infiltrator->sneak_vanish_ready=true;infiltrator->stagger_until=world.time()+1;
        for(unsigned tick=0;tick<12;++tick) world.step();
        require(forced->disabled>0 && infiltrator->sneak_vanish_ready,"Stagger lost the stored Vanish");
        infiltrator->stagger_until=0;
        for(unsigned tick=0;tick<12;++tick) world.step();
        std::cout<<"Stealth offers airborne "<<forced->air_offers<<"/"<<forced->airborne
                 <<", staggered "<<forced->disabled_offers<<"/"<<forced->disabled
                 <<", available Vanish "<<forced->vanish_offers<<", executed "<<world.stats().sneak_vanishes<<"\n";
        require(forced->vanish_offers && (forced->accepted&(1U<<18)) && world.stats().sneak_vanishes==1 &&
                infiltrator->sneaking && !infiltrator->sneak_vanish_ready,"Vanish did not recover exactly once");
        require(!forced->air_offers && !forced->disabled_offers,"Stealth entry offered while airborne or disabled");
        std::cout<<"Typed native observations, resource descriptors, canonical requests and admission receipts passed\n";return 0;
    } catch(const std::exception &error) { std::cerr<<error.what()<<"\n";return 1; }
}
