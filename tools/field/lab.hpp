#pragma once
#include "ai/field_policy.hpp"
#include <nlohmann/json.hpp>
#include <iostream>
#include <mutex>
#include <stdexcept>
namespace curved::field_lab {
namespace fs=std::filesystem;
namespace ai=combat_ai;
namespace field=combat_ai::field;
using J=nlohmann::json;
struct OrderedCase {
    std::unique_lock<std::mutex> &opening;
    std::string &receipt;
    unsigned index;
};
struct Run {
    fs::path root, folder;
    field::Roster banks;
    field::Roster opponent;
    std::string task;
    unsigned seed=0,count=1,split=0;
    bool trace=false;
    OrderedCase *ordered=nullptr;
};
inline void check(bool ok,std::string_view msg) { if(!ok) throw std::runtime_error(std::string(msg)); }
inline void emit(const Run &run,unsigned role,J data) {
    data["bank"]=std::to_string(run.banks.at(role)->digest);
    data["role"]=role;data["initialization_seed"]=run.banks.at(role)->seed;data["experiment"]=run.task;
    if(run.ordered) {
        check(!run.ordered->opening.owns_lock() && run.ordered->receipt.empty(),"Duplicate or early batch receipt");
        run.ordered->receipt=data.dump();
    } else std::cout<<data.dump()<<std::endl;
}
void drill(const Run &,unsigned role);
void marksmanship(const Run &,unsigned role);
void triage(const Run &,unsigned role);
void relay(const Run &,unsigned role);
void team(const Run &,unsigned role);
void crowd(const Run &,unsigned role);
void approach(const Run &,unsigned role);
} // namespace curved::field_lab
