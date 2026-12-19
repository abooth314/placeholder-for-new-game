#pragma once
#include "lab.hpp"
#include <cfenv>
#include <exception>
#include <thread>
#include <vector>

namespace curved::field_lab {

struct Skirmish {std::string task;unsigned seed,index;};
// Only independent compact matches with immutable banks and opponent
// definitions. Mutable learner state and the physical scene belong to the
// individual case. Never parallelize pilots or ticks inside a game.
inline void skirmishes(const Run &source,unsigned role,unsigned threads,std::span<const Skirmish> jobs) {
    check(!source.trace && threads>=1 && threads<=4 && !jobs.empty() && jobs.size()<=1000,
          "Invalid skirmish batch");
    std::vector<std::string> receipts(jobs.size());
    std::mutex gate;
    unsigned next=0;
    std::exception_ptr failed;
    // On Windows the process starter and a new thread can have different
    // x87 precision. Match the serial simulation's environment before
    // performing any geometry, scoring or number formatting.
    std::fenv_t serial{};
    check(!std::fegetenv(&serial),"Cannot capture the serial floating-point environment");
    const auto simulate=[&] {
        if(std::fesetenv(&serial)) {
            std::lock_guard guard(gate);
            failed=std::make_exception_ptr(std::runtime_error("Cannot set the skirmish floating-point environment"));
            return;
        }
        while(true) {
            std::unique_lock opening(gate);
            if(failed || next==jobs.size())return;
            const auto index=next++;
            try {
                OrderedCase target{opening,receipts[index],jobs[index].index};
                Run r=source;
                r.task=jobs[index].task;r.seed=jobs[index].seed;r.count=1;r.ordered=&target;
                if(r.task.starts_with("marks-"))marksmanship(r,role);
                else team(r,role);
                check(!target.receipt.empty(),"Missing skirmish receipt");
            } catch(...) {
                if(!opening.owns_lock())opening.lock();
                if(!failed)failed=std::current_exception();
                return;
            }
        }
    };
    {
        std::vector<std::jthread> helpers;
        for(unsigned i=1;i<std::min(threads,unsigned(jobs.size()));++i)helpers.emplace_back(simulate);
        simulate();
    }
    if(failed)std::rethrow_exception(failed);
    for(const auto &line:receipts)std::cout<<line<<'\n';
    std::cout.flush();
}

inline void training_batch(const Run &source,unsigned role,const J &job) {
    const auto &cases=job.at("cases");
    check(!source.split && cases.is_array() && cases.size()==source.count && source.count<=256,
          "Invalid training batch");
    std::vector<Skirmish> jobs;
    for(const auto &c:cases) {
        Skirmish item{c.at("task").get<std::string>(),c.at("seed").get<unsigned>(),c.at("index").get<unsigned>()};
        const auto kind=item.task.substr(0,item.task.find('-'));
        check((kind=="duel" || kind=="cross" || kind=="squad" || kind=="contest" ||
               (item.task.starts_with("marks-") && (role==1 || role==3))) &&
              item.seed<1000000000 && item.index<1000 &&
              item.task.find("-film")==std::string::npos,"Unsupported parallel exercise");
        jobs.push_back(std::move(item));
    }
    skirmishes(source,role,job.at("threads").get<unsigned>(),jobs);
}

// A validation run never parses candidate patches or accepts per-case
// seeds. Match the serial role order and increment the seed exactly once.
inline void validation_batch(const Run &source,unsigned role,unsigned threads) {
    check(source.count<=1000 && source.seed+source.count<=1000000000 &&
          source.task.find("-film")==std::string::npos && source.task.find("-profile")==std::string::npos,
          "Unsupported parallel validation");
    std::vector<Skirmish> jobs;
    jobs.reserve(source.count);
    for(unsigned i=0;i<source.count;++i)jobs.push_back({source.task,source.seed+i,i});
    skirmishes(source,role,threads,jobs);
}
} // namespace curved::field_lab
