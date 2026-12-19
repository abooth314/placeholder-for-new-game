#pragma once
#include "typed_growth_replay.hpp"
#include <array>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace curved::typed_growth {
enum class ReplaySource : unsigned { OriginalTeacher, RetentionTeacher, Correction };
inline std::string_view name(ReplaySource source) {
    switch(source) {
    case ReplaySource::OriginalTeacher:return "original-teacher";
    case ReplaySource::RetentionTeacher:return "retention-teacher";
    case ReplaySource::Correction:return "correction";
    }
    throw std::invalid_argument("Unknown supervised replay source");
}
struct SourceWindow {
    unsigned episode=0,start=0,stream=0;
    std::uint64_t visit=0;
    ReplaySource source=ReplaySource::OriginalTeacher;
};
// An explicit diagnostic recipe: one16-row stream alternates retained combat
// and original micro tasks; the other is fresh correction data. Correction can
// be expert-trajectory control data or annotations, declared by the caller.
// Both arms therefore retain exactly25% combat rows and32 total rows/update.
class BalancedSourceReplay {
public:
    explicit BalancedSourceReplay(std::span<const ReplaySource> sources) {
        for(unsigned i=0;i<sources.size();++i) {
            const auto source=static_cast<unsigned>(sources[i]);
            if(source>=pools_.size())throw std::invalid_argument("Invalid replay source classification");
            pools_[source].push_back(i);
        }
        for(const auto &pool:pools_)if(pool.empty())throw std::invalid_argument("Balanced correction replay needs all three sources");
    }
    std::array<SourceWindow,2> windows(std::uint64_t update,std::span<const ReplayPlan> plans)const {
        const auto primary=update%2?ReplaySource::OriginalTeacher:ReplaySource::RetentionTeacher;
        return {window(primary,update/2,0,plans),window(ReplaySource::Correction,update,1,plans)};
    }
    const std::array<std::vector<unsigned>,3> &pools()const{return pools_;}
private:
    std::array<std::vector<unsigned>,3> pools_;
    SourceWindow window(ReplaySource source,std::uint64_t ordinal,unsigned stream,std::span<const ReplayPlan> plans)const {
        const auto &pool=pools_[static_cast<unsigned>(source)];
        const auto episode=pool[ordinal%pool.size()];
        if(episode>=plans.size())throw std::invalid_argument("Replay source references an absent episode plan");
        const auto visit=ordinal/pool.size();
        // Each episode alternates a complete temporal cycle with its semantic
        // menu. Separate source sizes cannot starve a source's tail windows.
        const auto starts=plans[episode].starts(visit/2);
        return {episode,starts[visit%2],stream,visit,source};
    }
};
} // namespace curved::typed_growth
