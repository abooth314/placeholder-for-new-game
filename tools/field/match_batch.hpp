#pragma once
#include "lab.hpp"
#include <cfenv>
#include <iostream>
#include <limits>
#include <mutex>
#include <thread>

namespace curved::field_lab {
struct Trial {
    fs::path models;
    std::string side;
    unsigned seconds, lineup;
    bool detail,collect=false;
};

// Construct matches in input order so body identities are repeatable.
// Release the lock once the world and all initial actors have been created.
template<class RunCase>
void run_match_jobs(unsigned threads, RunCase simulate) {
    J spec;
    std::cin>>spec;
    const auto &cases=spec.at("cases");
    check(threads>=1 && threads<=8 && cases.is_array() && !cases.empty() && cases.size()<=256,"Invalid batch size");
    std::vector<Trial> jobs;
    for(const auto &entry:cases) {
        check(entry.at("seconds").is_number_unsigned() && entry.at("seconds")<=3600 &&
              (!entry.contains("lineup") || (entry.at("lineup").is_number_unsigned() &&
               entry.at("lineup")<=std::numeric_limits<unsigned>::max())),"Invalid case");
        jobs.push_back({entry.at("models").get<std::string>(),entry.at("side").get<std::string>(),
                        entry.at("seconds").get<unsigned>(),entry.value("lineup",0u),entry.value("detail",false),entry.value("collect",false)});
    }
    std::fenv_t serial{};
    check(!std::fegetenv(&serial),"Cannot capture serial floating point environment");
    std::mutex order;
    unsigned next=0;
    std::exception_ptr failure;
    auto worker=[&] {
        while(true) {
            std::unique_lock lock(order);
            if(failure || next==jobs.size())return;
            const unsigned i=next++;
            try {
                check(!std::fesetenv(&serial),"Cannot apply serial floating point environment");
                simulate(jobs[i],i,lock);
            } catch(...) {
                if(!lock.owns_lock())lock.lock();
                if(!failure)failure=std::current_exception();
                return;
            }
        }
    };
    {
        std::vector<std::jthread> helpers;
        for(unsigned i=1;i<std::min(threads,unsigned(jobs.size()));++i)helpers.emplace_back(worker);
        worker();
    }
    if(failure)std::rethrow_exception(failure);
}
} // namespace curved::field_lab
