#include "app/guided_curriculum.hpp"
#include <algorithm>
#include <array>

namespace curved {
namespace {
using Json=nlohmann::json;
constexpr std::array skills{TrainingLesson::SkillCombat,TrainingLesson::SkillNavigation,TrainingLesson::SkillRiding,TrainingLesson::SkillWater};
constexpr std::array keys{"combat","navigation","riding","water"};
unsigned skill_index(TrainingLesson lesson) {
    const auto found=std::ranges::find(skills,lesson);
    return found==skills.end()?0:static_cast<unsigned>(found-skills.begin());
}
unsigned minimum_level(const Json &evidence,unsigned skill) {
    const auto found=evidence.find(keys[skill]);if(found==evidence.end() || found->empty()) return 0;
    unsigned level=4;
    for(const auto &value:found->items()) level=std::min(level,value.value().value("level",0U));
    return level;
}
std::uint32_t seed(std::uint64_t value) {
    value+=0x9e3779b97f4a7c15ULL;value=(value^(value>>30))*0xbf58476d1ce4e5b9ULL;
    value=(value^(value>>27))*0x94d049bb133111ebULL;
    return static_cast<std::uint32_t>(value^(value>>31))&0x3fffffffU;
}
}
std::string_view training_phase_name(TrainingPhase phase) {
    constexpr std::array names{"Demonstration","Independent practice","Frozen validation","Held-out evaluation"};
    return names.at(static_cast<unsigned>(phase));
}
TrainingRegimenPlan guided_curriculum_plan(std::uint64_t cursor,const Json &evidence,bool demonstrations,bool saltwake) {
    const auto block=cursor<2?0:(cursor-2)/6;
    const unsigned slot=cursor<2?0:static_cast<unsigned>((cursor-2)%6);
    unsigned unlocked=0;
    while(unlocked<3 && minimum_level(evidence,unlocked)>=1) ++unlocked;
    // Keep foundations in rotation. A bounded next-family probe can reveal
    // competence without allowing a difficult class to starve every other skill.
    unsigned skill=static_cast<unsigned>(block%(unlocked+1));
    if(slot==5 && block%8==7) skill=std::min(3U,unlocked+1);
    auto phase=cursor<2 || slot==0?TrainingPhase::Demonstration:slot==4?TrainingPhase::Validation:TrainingPhase::Practice;
    if(slot>=4 && block%8==6 && minimum_level(evidence,0)>=1) {
        // Ordinary deployments, both sides of a paired seed, in an evaluation
        // domain never used for either training or promotion decisions.
        const auto pair=block/8;
        const auto lesson=pair%3==0?TrainingLesson::FrozenCombat:pair%3==1?TrainingLesson::FrozenWaypost:TrainingLesson::FrozenGulch;
        TrainingEpisodeSpec evaluation{lesson,seed(0xf17e000000ULL+pair)|0x80000000U,
            slot-4,3,static_cast<unsigned>(block)};
        evaluation.phase=TrainingPhase::Evaluation;evaluation.demonstrations=false;
        return {evaluation,cursor,block,lesson==TrainingLesson::FrozenCombat?120U:lesson==TrainingLesson::FrozenWaypost?180U:240U,true,false};
    }
    if(slot==5 && block%4==3 && minimum_level(evidence,0)>=2 && minimum_level(evidence,3)>=1) {
        std::vector<TrainingLesson> transfer{TrainingLesson::TeamCombat,TrainingLesson::SelfPlay,
            TrainingLesson::WaypostNear,TrainingLesson::WaypostOpen,TrainingLesson::GulchFlags,TrainingLesson::GulchOpen};
        if(saltwake) transfer.insert(transfer.end(),{TrainingLesson::SaltwakeGlaive,TrainingLesson::SaltwakeCannon,TrainingLesson::SaltwakeOpen});
        const auto lesson=transfer[(block/4)%transfer.size()];
        TrainingEpisodeSpec independent{lesson,seed(0x71a000000ULL+block),static_cast<unsigned>(block%2),
            std::min(3U,minimum_level(evidence,0)),static_cast<unsigned>(block)};
        independent.demonstrations=false;
        return {independent,cursor,block,lesson==TrainingLesson::TeamCombat || lesson==TrainingLesson::SelfPlay?120U:
            lesson==TrainingLesson::GulchOpen?240U:lesson==TrainingLesson::SaltwakeOpen?300U:180U,false,false};
    }
    if(!demonstrations && phase==TrainingPhase::Demonstration) phase=TrainingPhase::Practice;
    if(cursor>=2 && slot==0 && block%2 && minimum_level(evidence,skill)>=2) phase=TrainingPhase::Practice;
    const auto domain=phase==TrainingPhase::Validation?0x40000000U:0U;
    TrainingEpisodeSpec spec{skills[skill],seed(cursor*0xd6e8feb86659fd93ULL+skill)|domain,0,0,static_cast<unsigned>(block)};
    spec.phase=phase;spec.demonstrations=demonstrations;
    if(const auto found=evidence.find(keys[skill]);found!=evidence.end())
        for(unsigned model=0;model<spec.class_levels.size();++model)
            if(const auto value=found->find(std::to_string(model));value!=found->end())
                spec.class_levels[model]=std::min(skill==0?4U:2U,value->value("level",0U));
    if(slot==5) for(auto &level:spec.class_levels) {
        if(block%2) level=std::min(skill==0?4U:2U,level+1);
        else if(level) --level;
    }
    const bool frozen=phase==TrainingPhase::Validation;
    const unsigned seconds=skill==0?(frozen?8:24):skill==1?32:skill==2?40:40;
    return {spec,cursor,block,seconds,frozen,false};
}
void record_guided_curriculum(Json &evidence,const TrainingRegimenPlan &plan,const Json &metrics) {
    if(!skill_training_lesson(plan.episode.lesson) || plan.episode.phase!=TrainingPhase::Validation ||
        !metrics.contains("per_class") || !metrics["per_class"].is_object()) return;
    const unsigned skill=skill_index(plan.episode.lesson);
    for(const auto &[name,values]:metrics["per_class"].items()) {
        if(!values.contains("model") || !values.contains("success") || !values["success"].is_boolean()) continue;
        const unsigned model=values.at("model").get<unsigned>();if(model>=7) continue;
        auto &record=evidence[keys[skill]][std::to_string(model)];
        if(!record.is_object()) record=Json::object();
        const unsigned level=record.value("level",0U);
        if(plan.episode.class_levels[model]!=level) continue;
        auto &window=record["validation"];if(!window.is_array()) window=Json::array();
        window.push_back(values.at("success"));while(window.size()>40) window.erase(window.begin());
        unsigned passed=0;for(const auto &item:window) passed+=item.get<bool>();
        record["class"]=name;record["level"]=level;record["passed"]=passed;record["trials"]=window.size();
        if(window.size()==40 && passed>=32 && level<(skill==0?4U:2U)) {
            record["last_promotion"]={{"from",level},{"passed",passed},{"trials",40},{"cursor",plan.cursor}};
            record["level"]=level+1;window=Json::array();
        }
    }
}
}
