#pragma once

#include "ai/autonomous_policy.hpp"
#include "ai/typed_io.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <type_traits>

namespace curved::combat_ai::activation_dataset {
enum class Split : std::uint32_t { Train, HeldOut };
inline constexpr unsigned episodes=8, decisions=80, train_episodes=4;
inline constexpr std::uint32_t seed(unsigned episode) {
    return episode<train_episodes ? 921137U+episode : (0x80000000U | (348171U+episode-train_episodes));
}
struct Record {
    std::uint32_t episode{},seed{},role{},decision{},tick{};
    Split split{};
    AutonomousObservation observation{};
    AutonomousBehavior label{};
};
struct Header {
    std::array<char,8> magic{'A','H','T','D','A','T','A','1'};
    std::uint32_t version=1, schema=typed_schema_version, header_bytes=sizeof(Header), record_bytes=sizeof(Record);
    std::uint32_t observation_bytes=sizeof(AutonomousObservation), label_bytes=sizeof(AutonomousBehavior);
    std::uint32_t count=episodes*decisions, role=1;
    std::uint64_t records_fnv1a=0;
};
// Version2 retains the record ABI and stores the explicitly collected episode
// seeds. Version1 files keep their original fixed seed schedule unchanged.
struct SeededHeader {Header header{};std::array<std::uint32_t,episodes> seeds{};};
static_assert(std::is_trivially_copyable_v<Record> && std::is_trivially_copyable_v<Header>);
inline bool humanoid(unsigned role) { return role<7 && role!=4; }
inline std::uint64_t digest(std::span<const Record> records) {
    std::uint64_t h=14695981039346656037ULL;
    for(auto b:std::as_bytes(records)) { h^=std::to_integer<unsigned char>(b);h*=1099511628211ULL; }
    return h;
}
inline std::filesystem::path checked_path(const std::filesystem::path &root,const std::filesystem::path &file) {
    namespace fs=std::filesystem;
    const auto base=fs::canonical(root)/"out"/"activation-lab-20261120";
    const auto path=fs::weakly_canonical(fs::absolute(file));
    auto relative=path.lexically_relative(base);
    if(relative.empty() || relative.is_absolute() || *relative.begin()==".." || path.extension()!=".bin")
        throw std::runtime_error("Dataset must be a .bin inside repository out/activation-lab-20261120");
    return path;
}
inline void validate(const Record &r,unsigned index,unsigned role,std::uint32_t expected_seed) {
    const auto episode=index/decisions, decision=index%decisions;
    const auto &label=r.label;
    if(r.episode!=episode || r.seed!=expected_seed || r.role!=role || r.decision!=decision ||
       r.split!=(episode<train_episodes?Split::Train:Split::HeldOut) ||
       r.tick<3*decision+1 || r.tick>3*(decision+1) ||
       !valid_typed_native_observation(r.observation,role) || !valid_typed_behavior(r.observation,label))
        throw std::runtime_error("Invalid teacher dataset episode, split, timestamp, observation or action at record "+std::to_string(index));
}
inline void validate(const Record &r,unsigned index,unsigned role) {validate(r,index,role,seed(index/decisions));}
inline std::vector<Record> read(const std::filesystem::path &root,const std::filesystem::path &file,bool experimental_siege=false) {
    const auto path=checked_path(root,file);
    std::ifstream stream(path,std::ios::binary);Header h{}, expected{};
    if(!stream.read(reinterpret_cast<char*>(&h),sizeof(h)) || h.magic!=expected.magic || (h.version!=1&&h.version!=2) ||
       h.schema!=expected.schema || h.header_bytes!=(h.version==1?sizeof(Header):sizeof(SeededHeader)) || h.record_bytes!=sizeof(Record) ||
       h.observation_bytes!=sizeof(AutonomousObservation) || h.label_bytes!=sizeof(AutonomousBehavior) ||
       h.count!=episodes*decisions || !(humanoid(h.role)||(experimental_siege&&h.role==4)) ||
       std::filesystem::file_size(path)!=h.header_bytes+sizeof(Record)*h.count)
        throw std::runtime_error("Invalid native teacher dataset ABI or byte length");
    std::array<std::uint32_t,episodes> seeds{};
    if(h.version==2){if(!stream.read(reinterpret_cast<char*>(seeds.data()),sizeof(seeds)))throw std::runtime_error("Missing explicit dataset seeds");}
    else for(unsigned e=0;e<episodes;++e)seeds[e]=seed(e);
    for(unsigned i=0;i<episodes;++i)for(unsigned j=0;j<i;++j)
        if((seeds[i]&0x7fffffffU)==(seeds[j]&0x7fffffffU))throw std::runtime_error("Train/validation dataset seeds overlap");
    std::vector<Record> records(h.count);
    if(!stream.read(reinterpret_cast<char*>(records.data()),sizeof(Record)*h.count) || digest(records)!=h.records_fnv1a)
        throw std::runtime_error("Native teacher dataset content digest mismatch");
    for(unsigned i=0;i<records.size();++i) {
        validate(records[i],i,h.role,seeds[i/decisions]);
        if(records[i].decision && records[i].tick!=records[i-1].tick+3)
            throw std::runtime_error("Native teacher decision cadence mismatch");
    }
    return records;
}
} // namespace curved::combat_ai::activation_dataset
