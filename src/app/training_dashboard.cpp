#include "app/training_dashboard.hpp"
#include "app/guided_curriculum.hpp"
#include <algorithm>
#include <cstdio>
#include <string>
#include <nlohmann/json.hpp>

namespace curved {
void TrainingDashboard::Series::push(float value) {
    values[next]=value;next=(next+1)%values.size();count=std::min<unsigned>(count+1,values.size());
}
void TrainingDashboard::observe(const nlohmann::json &panel,Clock::time_point now) {
    const auto &recent=panel.at("recent");
    for(const auto &episode:recent) {
        const auto cursor=episode.at("cursor").get<std::uint64_t>();
        if(seen_cursor_ && cursor<=last_cursor_) continue;
        seen_cursor_=true;last_cursor_=cursor;
        if(episode.value("lesson",std::string{})!=training_lesson_name(TrainingLesson::SkillCombat)) continue;
        const auto phase=episode.value("phase",std::string{});
        const bool frozen=phase==training_phase_name(TrainingPhase::Validation);
        if(!frozen && phase!=training_phase_name(TrainingPhase::Practice)) continue;
        const auto &metrics=episode.at("metrics");
        if(!metrics.contains("hits") || !metrics.contains("attempts")) continue;
        const auto hits=metrics.at("hits").get<unsigned>(),attempts=metrics.at("attempts").get<unsigned>();
        const unsigned index=frozen?1:0;last_hits_[index]=hits;last_attempts_[index]=attempts;
        (frozen?frozen_:practice_).push(attempts?100.f*hits/attempts:0.f);
    }
    if(!started_) {started_=true;start_=now;}
    const double wall=std::chrono::duration<double>(now-start_).count();
    if(sample_count_ && wall-samples_[(sample_next_+samples_.size()-1)%samples_.size()].wall<1.) return;
    const auto &progress=panel.at("progress");
    const Sample current{wall,progress.at("total_simulation_seconds").get<double>(),progress.at("training_updates").get<std::uint64_t>()};
    samples_[sample_next_]=current;sample_next_=(sample_next_+1)%samples_.size();
    sample_count_=std::min<unsigned>(sample_count_+1,samples_.size());
    const Sample *base=&current;
    for(unsigned i=0;i<sample_count_;++i) {
        const auto &sample=samples_[(sample_next_+samples_.size()-sample_count_+i)%samples_.size()];
        if(sample.wall>=wall-10.) {base=&sample;break;}
    }
    if(const double elapsed=wall-base->wall;elapsed>0) {
        update_rate_=current.updates>=base->updates?static_cast<float>(60.*(current.updates-base->updates)/elapsed):0.f;
        simulation_rate_=static_cast<float>(std::max(0.,current.simulation-base->simulation)/elapsed);
    }
    updates_.push(update_rate_);
}
nlohmann::json TrainingDashboard::snapshot() const {
    const auto samples=[](const Series &series) {
        auto values=nlohmann::json::array();
        for(unsigned i=0;i<series.count;++i)values.push_back(series.values[(series.offset()+i)%series.values.size()]);
        return values;
    };
    return {{"update_rate",update_rate_},{"simulation_rate",simulation_rate_},{"practice",samples(practice_)},
        {"frozen",samples(frozen_)},{"updates",samples(updates_)},{"last_hits",last_hits_},{"last_attempts",last_attempts_}};
}
} // namespace curved
