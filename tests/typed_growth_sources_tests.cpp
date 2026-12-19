#include "../tools/typed_growth_sources.hpp"
#include <algorithm>
#include <array>
#include <iostream>
#include <set>
#include <stdexcept>

namespace growth=curved::typed_growth;
namespace {
void check(bool value,const char *message){if(!value)throw std::runtime_error(message);}
template<class F>void rejects(F action,const char *message){bool rejected=false;try{action();}catch(const std::exception&){rejected=true;}check(rejected,message);}
}
void typed_growth_sources_tests() {
    // Unequal pool sizes and a long240-row corrective episode expose accidental
    // coupling of visits to the full pooled episode count.
    const std::array sources{growth::ReplaySource::OriginalTeacher,growth::ReplaySource::Correction,
        growth::ReplaySource::RetentionTeacher,growth::ReplaySource::OriginalTeacher,
        growth::ReplaySource::Correction,growth::ReplaySource::Correction};
    std::vector<growth::ReplayPlan> plans(sources.size());
    for(auto &plan:plans){for(unsigned start=0;start<240;start+=16)plan.temporal_starts.push_back(start);plan.event_starts={64,128,192,208};}
    const growth::BalancedSourceReplay schedule(sources);
    std::array<unsigned,3> counts{};std::vector<std::set<unsigned>> delivered(sources.size());
    for(unsigned u=0;u<180;++u) {
        const auto windows=schedule.windows(u,plans);
        check(windows[0].stream==0&&windows[1].stream==1,"Source streams changed order");
        check(windows[1].source==growth::ReplaySource::Correction,"Corrective stream lost its source");
        for(const auto &w:windows) {
            check(w.source==sources[w.episode]&&w.start+16<=240,"Source window crossed identity or bounds");
            ++counts[static_cast<unsigned>(w.source)];
            for(unsigned t=w.start;t<w.start+16;++t)delivered[w.episode].insert(t);
        }
    }
    check(counts==std::array<unsigned,3>{90,90,180},"Correction recipe lost its exact25/25/50 source quota");
    for(const auto &rows:delivered)check(rows.size()==240,"Unequal source pool sizes starved an episode's temporal coverage");
    rejects([&]{(void)growth::BalancedSourceReplay(std::span(sources).first(2));},"Missing retention source was admitted");
    rejects([&]{(void)schedule.windows(0,std::span(plans).first(1));},"Absent episode plan was admitted");
    auto invalid=sources;invalid[0]=static_cast<growth::ReplaySource>(99);
    rejects([&]{(void)growth::BalancedSourceReplay(invalid);},"Unknown replay source was admitted");
    std::cout<<"PASS balanced corrective replay source quotas, episode identity and full late-row coverage\n";
}
