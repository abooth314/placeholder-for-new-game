#include "lab.hpp"
#include "measurement.hpp"
#include "ai/typed_io.hpp"
#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include <random>

namespace curved::field_lab {
namespace {
constexpr unsigned duration=150;
constexpr unsigned spell=1u<<ai::AutoBothBumpers;
J position(const Actor &a) {
    const auto &p=a.position;
    return {{"ref",a.handle.ref},{"position",{p.t,p.x,p.y,p.z}},{"hp",a.values.health()},{"yaw",a.yaw}};
}
bool afflicted(const Actor &a,std::uint64_t tick) {
    return std::ranges::any_of(a.debuffs,[&](const auto &e) {
        return e.id==healing_absorb_effect && e.active(tick);
    });
}
}

// Matched triplets of real worlds. Neither position nor spawn order reveals
// the illness. The effect has no source, so no combat flag gives away the label.
// Health is sampled independently of the condition and identical in each twin.
void triage(const Run &r,unsigned role) {
    check(role==2,"Triage exercise requires a Cleric");
    static const auto profiles=ai::load_profiles(r.root/"assets/core/combat_ai.lua");
    static const auto catalog=[&] {
        auto c=load_catalog(r.root/"assets",{},r.root/"assets/testingroom");
        author_combat_drill(c);
        return c;
    }();
    const auto base=profiles.at(role).base;
    check(catalog.units.at(base).extra_abilities.at(2)=="core:purify","Unexpected class configuration");
    const int ill=r.task.starts_with("triage-left")?0:r.task.starts_with("triage-right")?1:-1;
    check(ill>=0 || r.task.starts_with("triage-clean"),"Unknown triage condition");
    for(unsigned k=0;k<r.count;++k) {
        const auto seed=(r.split<<30)|(r.seed+k);
        std::mt19937 random(seed);
        auto roll=[&](double a,double b){return a+(b-a)*random()/double(std::mt19937::max());};
        MapRecipe m;
        m.id="field:ward";m.name="Aid station";m.radius=45;m.curvature_radius=128;m.relief=0;
        m.generate_scenery=false;
        m.layout=TerrainLayout{.height=+[](double,double){return 2.;},.trail=+[](double,double){return 0.;}};
        m.layout->grass_blades=false;
        for(unsigned i=0;i<catalog.factions.size();++i)m.layout->homes.push_back({double(i)*5.-10.,-18.});
        Terrain terrain(m,seed,128,49);
        const auto &space=terrain.space();
        const auto at=[&](double x,double z){return terrain.surface(space.from_fermi(x,z));};
        std::array<Handle,2> patients{};
        unsigned asks[2]{},answers[2]{},signs=0,eligible=0,requests=0,wrong=0,admitted=0,cast=0;
        unsigned first_signal=0,first_request=0,changed=0;
        J trace=J::array(),starts=J::array();
        ai::AutonomousMemory previous{};
        Information info;
        auto backend=std::make_unique<Instrument>(r,[&](const ai::AutonomousInput &in,
                   const ai::AutonomousOutput &out,const field::Decision &d) {
            check(in.model==role && in.memory==previous,"Broken triage identity or state");
            previous=out.memory;
            const auto &o=in.observation;
            const auto &s=o.self;
            info.read(o,d);
            const auto index=[&](unsigned slot) {
                if(slot>=ai::autonomous_actor_rows)return -1;
                const auto id=o.typed.objects[slot].identity;
                return id==patients[0].ref?0:id==patients[1].ref?1:-1;
            };
            const auto focus=index(d.focus);
            const int recipient=d.probe==ai::SenseKind::Effects?index(d.queried):-1;
            if(recipient>=0)++asks[recipient];
            const int reply=s[field::ReplyStatus]>0 && s[field::PreviousProbe]==float(ai::SenseKind::Effects)
                ? index(unsigned(s[field::ReplySlot])-1):-1;
            if(reply>=0)++answers[reply];
            const bool legal=ai::typed_request_mask(o)&spell;
            eligible+=legal;
            const bool pressed=legal && out.request_logits[ai::AutoBothBumpers]>0;
            if(pressed) {
                if(!first_request)first_request=info.policy_count;
                ++requests;wrong+=(ill<0 || focus!=ill);
            }
            if(s[field::Negative]) {
                check(reply==ill && ill>=0,"An effect was attributed to the wrong patient");
                if(!first_signal)first_signal=info.policy_count;
                ++signs;
                // A read-only counterfactual. Hold every other fact, bank
                // and recurrent input fixed. Never execute its output.
                auto masked=in;
                masked.observation.self[field::Negative]=0;
                field::Decision alternate;
                const auto copy=field::predict(*r.banks[role],masked,alternate);
                if(pressed && focus==ill && copy.request_logits[ai::AutoBothBumpers]<=0)++changed;
            }
            admitted+=bool(o.typed.self.accepted&spell);
            if(r.trace)trace.push_back({{"step",info.policy_count},{"focus",focus},{"probe",unsigned(d.probe)},
                {"asked",recipient},{"reply",reply},{"negative",s[field::Negative]},{"skill",d.skill},
                {"accepted",o.typed.self.accepted},{"available",legal},{"request",pressed},
                {"planning",d.planning},{"probing",d.probing},{"survey",d.survey},
                {"survey_score",d.survey_score},{"skill_input",d.skill_input}});
        });
        ai::Learner learner(profiles,{},std::move(backend),field::frozen_options());
        learner.mode(ai::Mode::Frozen);
        World world(catalog,terrain,false,12,std::span<const PropPlacement>{},false);
        world.reinforce_rate=0;world.ai=world.combat=true;
        ai::FactionModes modes{};modes.fill(ai::Mode::Off);modes[0]=ai::Mode::Frozen;
        world.attach_combat_ai(&learner,modes);
        world.set_fast_forward(true);
        const auto pilot=world.spawn(base,0,at(0,-2),roll(-.65,.65),ActorRole::Field);
        check(pilot && world.learned_controls(pilot),"Missing trained support");
        starts.push_back(position(*world.inspect(pilot)));
        const bool reverse=random()%2;
        for(unsigned i=0;i<2;++i) {
            const auto side=i^unsigned(reverse);
            auto &h=patients[side];
            const double x=(side?1.:-1.)*roll(1.15,3.3),z=roll(1.25,7.9);
            const double hp=roll(54.,87.);
            h=world.spawn("core:ai_test_target",0,at(x,z),0.,ActorRole::Npc);
            check(h && world.set_ai(h,false) && world.set_actor_value(h,Value::MaxHealth,115.) &&
                world.set_actor_value(h,Value::HealthCurrent,hp),"Missing patient");
            auto row=position(*world.inspect(h));row["side"]=side;starts.push_back(row);
        }
        if(ill>=0)check(world.apply_healing_absorb(patients[ill],{.expires=duration+90,.data={180.,0.}}),
                        "Missing native absorb effect");
        for(unsigned i=1;i<=duration;++i) {
            const auto before=world.inspect(pilot)->ability_ready_at[2];
            const bool active=ill>=0 && afflicted(*world.inspect(patients[ill]),world.stats().ticks);
            world.step();
            const auto *cleric=world.inspect(pilot);
            check(cleric && world.inspect(patients[0]) && world.inspect(patients[1]),"Missing aid station subject");
            if(cleric->ability_ready_at[2]>before+1.e-6) {
                check(active && !afflicted(*world.inspect(patients[ill]),world.stats().ticks),
                    "A cast did not remove the observed debuff");
                if(!cast)cast=i;
            }
        }
        check(learner.settle() && !learner.stats().missed && !learner.training_updates() && !info.unbound &&
              world.errors().empty() && info.policy_count==duration/ai::decision_ticks,"Invalid triage trial");
        auto reasons=J::array();
        if(ill>=0 && !signs)reasons.push_back("missed harmful effect");
        if(ill>=0 && !cast)reasons.push_back("no timely dispel");
        if(wrong)reasons.push_back("unnecessary or wrong dispel request");
        J row={{"seed",seed},{"task","triage"},{"start",starts},{"patient",ill},{"reverse",reverse},
            {"asks",asks},{"answers",answers},{"harmful_replies",signs},{"eligible",eligible},
            {"purify_requests",requests},{"wrong_requests",wrong},{"admitted",admitted},{"cast_tick",cast},
            {"first_harmful",first_signal},{"first_request",first_request},{"same_packet_changes",changed},
            {"teacher",false},{"updates",learner.training_updates()},{"information",info.json()},
            {"probe_requests",learner.stats().sense_requests},{"sweep_requests",learner.stats().field_sweeps},
            {"missed",learner.stats().missed},{"ticks",duration},{"continuity",true},
            {"world_digest",std::to_string(world.digest())},{"passed",reasons.empty()},{"failure_reasons",reasons}};
        if(r.trace)row["trace"]=std::move(trace);
        emit(r,role,std::move(row));
        learner.end_world();
    }
}
} // namespace curved::field_lab
