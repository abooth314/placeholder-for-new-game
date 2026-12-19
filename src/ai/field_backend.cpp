#include "ai/field_policy.hpp"
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <utility>

namespace curved::combat_ai::field {
Roster load_roster(const std::filesystem::path &folder,bool require_manifest) {
    Roster result{};
    for(unsigned role:roles)
        result[role]=Bank::load(folder/("role-"+std::to_string(role)+".field"),role);
    const auto manifest=folder/"roster.json";
    if(require_manifest || std::filesystem::exists(manifest)) {
        // Each file has a validated header and payload. Also reject a mix
        // of independently valid files from different training runs.
        std::ifstream input(manifest,std::ios::binary);
        if(!input || std::filesystem::file_size(manifest)>16384)
            throw std::runtime_error("Missing or oversized Field roster manifest");
        const auto info=nlohmann::json::parse(input);
        if(info.at("format")!=version || info.at("parameters_per_role")!=sizeof(Weights)/sizeof(float) ||
           !info.at("banks").is_array() || info.at("banks").size()!=std::size(roles) ||
           info.at("roster")!=std::to_string(*Frozen(result).external_digest()))
            throw std::runtime_error("The Field roster does not match its manifest");
        unsigned index=0;
        for(unsigned role:roles) {
            const auto &bank=info.at("banks").at(index++);
            if(bank.at("role")!=role || bank.at("seed")!=result[role]->seed ||
               bank.at("digest")!=std::to_string(result[role]->digest))
                throw std::runtime_error("Incorrect Field roster member for role "+std::to_string(role));
        }
    }
    return result;
}
LearnerOptions frozen_options() {
    LearnerOptions o;
    o.weights=WeightSet::AutonomousTypedClocked;
    o.external_typed_inference_only=true;
    o.typed_controls.body_idle_radius=idle_radius;
    return o;
}
Frozen::Frozen(Roster roster,Observer observer):banks_(std::move(roster)),observer_(std::move(observer)) {
    for(unsigned role:roles) if(!banks_[role] || banks_[role]->role!=role)
        throw std::invalid_argument("Missing or mismatched Field bank");
}
std::optional<std::uint64_t> Frozen::external_digest() const {
    // The report identity includes the complete ordered roster, even when
    // only a single actor is on the field. No local learner tensors exist.
    std::uint64_t result=14695981039346656037ULL;
    const auto append=[&](std::uint64_t v) {
        for(unsigned b=0;b<8;++b) result=(result^((v>>(8*b))&255))*1099511628211ULL;
    };
    append(version);
    for(auto role:roles) {append(role);append(banks_[role]->digest);}
    return result;
}
bool Frozen::submit_autonomous_inference(std::span<const ModelBank> banks,std::span<const AutonomousInput> inputs) {
    if(pending_ || inputs.empty() || banks.empty() || !banks[0].externally_backed ||
       banks[0].models || banks[0].expanded) return false;
    for(const auto &input:inputs)
        if(input.model>=classes || !banks_[input.model]) return false;
    outputs_.resize(inputs.size());
    requests_.resize(inputs.size());
    for(std::size_t i=0;i<inputs.size();++i) {
        const auto &input=inputs[i];
        Decision decision;
        outputs_[i]=predict(*banks_[input.model],input,decision);
        requests_[i]=decision.requests();
        if(observer_) observer_(input,outputs_[i],decision);
    }
    pending_=true;
    return true;
}
Poll Frozen::read_autonomous_inference(std::span<AutonomousOutput> out) {
    if(!pending_ || out.size()!=outputs_.size()) return Poll::Failed;
    std::copy(outputs_.begin(),outputs_.end(),out.begin());
    pending_=false;
    return Poll::Ready;
}
} // namespace curved::combat_ai::field
