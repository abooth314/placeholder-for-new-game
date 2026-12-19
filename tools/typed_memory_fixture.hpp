#pragma once
#include "ai/autonomous_policy.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace curved::typed_memory_fixture {
namespace ai=combat_ai;
inline constexpr std::string_view task_revision="typed-memory-cue-exit-v1";
inline constexpr unsigned reserved_scenario=12; // Team scenarios10/11 remain reserved.
inline constexpr double terrain_radius=24.,terrain_curvature_radius=128.;
inline constexpr std::array<double,2> deployment_home(unsigned faction){return {(double(faction)-2.)*8.,-12.};}
enum class Split:std::uint32_t {Train,Selection,FinalHoldout};
enum class Mode:std::uint32_t {Teacher,Frozen};
enum class Diagnostic:std::uint32_t {None,ZeroAtRelease,ShuffleAtRelease,OppositeCueAtRelease};
struct Spec {
    unsigned role=1;std::uint32_t seed=2100001;Split split=Split::Train;
    unsigned layout=0,episode=0,horizon_seconds=24,cue_variant=1,release_decision=10;
    bool reverse_exit_insertion=false,swap_exit_ids=false;
};
struct ReleaseSnapshot;
struct Control {
    Diagnostic diagnostic=Diagnostic::None;
    unsigned shuffle_seed=310001;
    std::optional<ai::AutonomousMemory> opposite_cue_memory;
    nlohmann::json source_policy_identity; // Frozen caller pins bank/runtime/graph/route.
    bool prefix_only=false;
    // Required paired-reference comparison before any response action.
    // Prefix-only reference capture stays gated and stops instead.
    std::function<bool(const ReleaseSnapshot &)> release_guard;
};
using Policy=std::function<ai::AutonomousOutput(const ai::AutonomousInput &)>;
struct Frame {
    std::uint32_t episode=0,decision=0,tick=0,gate_active=0;
    ai::AutonomousObservation observation{};
    ai::AutonomousBehavior label{};
};
struct ReleaseSnapshot {
    ai::AutonomousInput native_input{},model_input{};
    nlohmann::json external_state;
};
struct Episode {
    Spec spec;
    std::vector<Frame> frames;
    nlohmann::json metrics;
    std::optional<ReleaseSnapshot> release;
};
struct FirstUseLatch {
    std::uint64_t id=0;unsigned tick=0;bool correct=false;
    // Called only after a normal native Use passes both object/body/range checks.
    void accepted(std::uint64_t object,unsigned native_tick,bool right_answer){if(!id){id=object;tick=native_tick;correct=right_answer;}}
};
// This oracle holds only the categorical cue actually delivered in a valid,
// visible Public Stand observation. It has no Spec/World/scorer access.
class ObservedCueOracle {
public:
    void observe(const ai::AutonomousObservation &,unsigned decision);
    ai::AutonomousAction action(const ai::AutonomousObservation &,bool release)const;
    unsigned observed_cue()const{return cue_;}
    unsigned cue_frames()const{return cue_frames_;}
    unsigned neutral_frames()const{return neutral_frames_;}
    std::optional<unsigned> first_cue_decision,first_neutral_decision;
private:
    unsigned cue_=0,cue_frames_=0,neutral_frames_=0;
    std::uint64_t stand_=0;
};
void validate(const Spec &,const Control & = {});
nlohmann::json geometry_recipe(const Spec &); // Deliberately excludes cue.
std::string pair_key(const Spec &);           // Excludes cue, includes task/timing/geometry.
std::string case_key(const Spec &);           // Includes cue; never a normal microarena key.
ai::AutonomousOutput gated_idle(const ai::AutonomousOutput &); // Preserves actual model memory.
class Session {
public:
    explicit Session(const std::filesystem::path &assets,ai::TypedControlOptions = {});
    ~Session();Session(const Session &)=delete;Session &operator=(const Session &)=delete;
    Episode run(const Spec &,Mode,Policy = {},const Control & = {});
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
// Requires opposite cues and exact current observations/encoded packets/native
// external state. Never changes/normalizes IDs, life seeds, or input fields.
nlohmann::json compare_release_pair(const Episode &,const Episode &);
// Pure counterfactual forwards on one real captured current packet. No physics,
// command execution, training, or competence claim. TRAIN diagnostics only.
nlohmann::json probe_release_memory(const Episode &,const Episode &,Policy,const nlohmann::json &source_policy_identity);

struct Header {
    std::array<char,8> magic{'T','M','M','E','M','1','\0','\0'};
    std::uint32_t version=1,typed_schema=ai::typed_schema_version;
    std::uint32_t header_bytes=sizeof(Header),frame_bytes=sizeof(Frame),frame_count=0,episode_count=0;
    std::uint64_t frames_fnv1a64=0,metadata_fnv1a64=0;
};
struct Corpus {nlohmann::json manifest;std::vector<Episode> episodes;};
using FileVerifier=std::function<bool(const std::filesystem::path &,std::string_view)>;
struct ReadPins {std::string binary_sha256,metadata_sha256;FileVerifier verify_file;bool training=true;};
// Exclusive-created distinct corpus. Teacher-training publication needs actual
// first-Use success, observed cue/neutralization and all gate/admission guards.
// Frozen episodes and memory-injection diagnostics are never training corpora.
void write_corpus(const std::filesystem::path &binary,const std::filesystem::path &metadata,std::span<const Episode>,bool diagnostic_only=false);
Corpus read_corpus(const std::filesystem::path &binary,const std::filesystem::path &metadata,const ReadPins &);
// Bounded diagnostic references carry real recurrent states, never labels.
// Caller registers their ordinary-C destination and pins both files by SHA256.
void write_pair_reference(const std::filesystem::path &binary,const std::filesystem::path &metadata,const Episode &);
Episode read_pair_reference(const std::filesystem::path &binary,const std::filesystem::path &metadata,const ReadPins &);
}
