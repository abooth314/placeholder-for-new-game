#pragma once
#include "ai/field_network.hpp"
#include "ai/combat_learner.hpp"
#include <functional>

namespace curved::combat_ai::field {
struct Decision {
    unsigned focus=autonomous_none, goal=autonomous_none, plan=0;
    Vec<3> history{}, modes{};
    Vec<4> scans{};
    Vec<12> tracking{};
    Vec<48> fighting{};
    Vec<64> pressure{}, maneuver{};
    Vec<24> coordination{};
    Vec<32> tactics{};
    Vec<32> pursuit{}, navigation{};
    Vec<32> adaptation{};
    Vec<24> trajectory{}, strategy{};
    Vec<32> stabilize{};
    Vec<64> release{};
    bool release_window=false;
    Vec<64> formation{};
    Vec<32> posture{}, opportunity{}, commitment{};
    Vec<6> equipment{};
    Vec<32> exchange{};
    Vec<32> relay{};
    Vec<4> relay_bids{};
    Vec<32> escort{};
    Vec<3> escort_bids{};
    Vec<32> departure{};
    Vec<8> departure_bids{};
    Vec<64> dispatch{};
    Vec<4> dispatch_bids{};
    Vec<16> consult{};
    Vec<48> balance{};
    Vec<4> balance_bids{};
    Vec<48> detour{};
    Vec<8> detour_bids{};
    Vec<9> footing_bids{};
    Vec<2> recovery_bids{};
    bool recovery_active=false;
    Vec<3> patrol_bids{};
    bool patrol_active=false,patrol_reply=false;
    bool requested_footing=false,steered=false;
    float consult_bid=0;
    bool consult_team=false;
    Vec<16> utility{};
    Vec<32> traveling{};
    Vec<36> planning{};
    Vec<20> probing{};
    Vec<16> survey{};
    float survey_score=0;
    Vec<64> skill_input{};
    Vec<15> skill_output{};
    unsigned skill=ordinary, skill_target=autonomous_none;
    unsigned considered=ordinary, candidate=autonomous_none;
    Vec<6> probes{};
    std::array<bool,6> probe_eligible{};
    SenseKind probe=SenseKind::None;
    unsigned queried=autonomous_none;
    Sweep sweep=Sweep::None;
    Vec<48> attention_input{};
    Vec<9> bearings{};
    unsigned orientation=9;
    Vec<40> support_input{};
    Vec<3> support_bids{};
    Vec<2> support_delta{}, rune_adjustment{};
    Vec<autonomous_actor_rows> eviction_scores{};
    Attention attention{};
    Requests requests() const {return {sweep,probe,queried,plan,skill,consult_team,attention};}
};
AutonomousOutput predict(const Bank &,const AutonomousInput &,Decision &);
void choose_skill(const Weights &,const AutonomousObservation &,AutonomousOutput &,Decision &);
using Observer=std::function<void(const AutonomousInput &,const AutonomousOutput &,const Decision &)>;
using Roster=std::array<std::shared_ptr<const Bank>,classes>;
Roster load_roster(const std::filesystem::path &folder,bool require_manifest=false);
struct Frozen : Compute {
    explicit Frozen(Roster roster, Observer observer={});
    bool submit_inference(std::span<const ModelBank>,std::span<const NetworkInput>) override { return false; }
    Poll read_inference(std::span<NetworkOutput>) override { return Poll::Failed; }
    bool submit_training(const ::curved::combat_ai::Weights &,const ::curved::combat_ai::Weights &,std::span<const Sequence>) override { return false; }
    Poll read_training(::curved::combat_ai::Weights &) override { return Poll::Failed; }
    bool external_typed_inference_only_supported() const override { return true; }
    bool field_policy() const override { return true; }
    bool supports_role(unsigned role) const override { return role<banks_.size() && bool(banks_[role]); }
    std::optional<std::uint64_t> external_digest() const override;
    std::span<const Requests> field_requests() const override { return requests_; }
    bool submit_autonomous_inference(std::span<const ModelBank>,std::span<const AutonomousInput>) override;
    Poll read_autonomous_inference(std::span<AutonomousOutput>) override;
    std::string_view device() const override { return "Field / frozen native CPU"; }
    const Roster &roster() const { return banks_; }
  private:
    Roster banks_;
    Observer observer_;
    std::vector<AutonomousOutput> outputs_;
    std::vector<Requests> requests_;
    bool pending_=false;
};
LearnerOptions frozen_options();
} // namespace curved::combat_ai::field
