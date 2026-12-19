#pragma once
#include "ai/autonomous_policy.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <nlohmann/json.hpp>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace curved::combat_ai::field { struct Requests; }
namespace curved::typed_microarena {
namespace ai = combat_ai;
enum class Split : std::uint32_t { Train, Selection, FinalHoldout };
enum class Scenario : std::uint32_t {
    MountLong, MountNear, NavigationRaw, NavigationRoute, Capture, CaptureBait,
    GoalAllocation, FocusSupport, CoverReacquire, DefendPost
};
enum class Mode { Teacher, Frozen };
enum class OracleContext { None, Site, Combat, Exit };
inline constexpr std::string_view oracle_revision="typed-microarena-oracle-v2-retained-exit";
class AdmissionError final:public std::runtime_error {
  public:
    explicit AdmissionError(nlohmann::json);
    nlohmann::json diagnostics;
};
struct Spec {
    unsigned role = 1;
    std::uint32_t seed = 1100001;
    Split split = Split::Train;
    Scenario scenario = Scenario::NavigationRoute;
    unsigned layout = 0, episode = 0, horizon_seconds = 24;
    bool distant_defense = false;
};
struct Frame {
    std::uint32_t episode{}, decision{}, tick{}, seed{}, role{}, scenario{}, layout{};
    Split split{};
    ai::AutonomousObservation observation{};
    ai::AutonomousBehavior label{};
};
struct Header {
    std::array<char,8> magic{'T','M','I','C','R','O','1','\0'};
    std::uint32_t version=1, typed_schema=ai::typed_schema_version;
    std::uint32_t header_bytes=sizeof(Header), frame_bytes=sizeof(Frame);
    std::uint32_t observation_bytes=sizeof(ai::AutonomousObservation), label_bytes=sizeof(ai::AutonomousBehavior);
    std::uint32_t frame_count=0, episode_count=0;
    std::uint64_t frames_fnv1a64=0;
};
static_assert(std::is_trivially_copyable_v<Frame> && std::is_trivially_copyable_v<Header>);
using Policy = std::function<ai::AutonomousOutput(const ai::AutonomousInput &)>;
using FieldPolicy = std::function<ai::AutonomousOutput(const ai::AutonomousInput &, ai::field::Requests &)>;
struct Episode {
    Spec spec{};
    std::vector<Frame> frames;
    nlohmann::json metrics;
};
// TRAIN-only counterfactual labels are a distinct format, never TMICRO1
// Teacher demonstrations or unaided competency qualifications.
enum class AnnotationExecution : std::uint32_t { Learner, TakeoverAfter32 };
enum class AnnotationPurpose : std::uint32_t { TrainingAugmentation, RecoveryDiagnostic };
enum class AnnotationController : std::uint32_t { FrozenLearner, NativeTeacherWithShadowMemory };
using ProvenanceVerifier = std::function<bool(const nlohmann::json &)>;
using FilePinVerifier = std::function<bool(const std::filesystem::path &,std::string_view)>;
struct AnnotationOptions {
    AnnotationExecution execution=AnnotationExecution::Learner;
    AnnotationPurpose purpose=AnnotationPurpose::TrainingAugmentation;
    // Caller verifies the pinned source bank/runtime, seed-registry and
    // disjointness/ordinary-Teacher receipts against these exact values.
    nlohmann::json provenance;
    ProvenanceVerifier verify_provenance;
};
struct AnnotatedFrame {
    Frame frame{};
    AnnotationController controller=AnnotationController::FrozenLearner;
    std::uint32_t teacher_action_executed=0, sampled_action_present=0;
    // Occupies the old four-byte alignment gap without changing the wire ABI.
    // Value initialization alone does not make implicit C++ padding stable.
    // New writers zero this named word; legacy v1 readers may ignore its value.
    std::uint32_t wire_reserved=0;
    std::uint64_t native_choice_tick=0;
    // Actual post-sampling Learner choice. This is a requested command, NOT
    // a claim that physics accepted it or that its effect committed.
    ai::AutonomousAction sampled_request{};
    std::uint64_t incoming_memory_fnv1a64=0,outgoing_memory_fnv1a64=0;
};
struct AnnotatedEpisode {
    Episode episode;
    AnnotationExecution execution=AnnotationExecution::Learner;
    AnnotationPurpose purpose=AnnotationPurpose::TrainingAugmentation;
    nlohmann::json provenance;
    std::vector<AnnotatedFrame> records;
};
struct AnnotatedHeader {
    std::array<char,8> magic{'T','M','A','N','N','1','\0','\0'};
    std::uint32_t version=1,typed_schema=ai::typed_schema_version;
    std::uint32_t header_bytes=sizeof(AnnotatedHeader),frame_bytes=sizeof(AnnotatedFrame);
    std::uint32_t observation_bytes=sizeof(ai::AutonomousObservation),label_bytes=sizeof(ai::AutonomousBehavior);
    std::uint32_t frame_count=0,episode_count=0;
    std::uint64_t payload_fnv1a64=0,metadata_fnv1a64=0;
};
static_assert(std::is_trivially_copyable_v<AnnotatedFrame> && std::is_trivially_copyable_v<AnnotatedHeader>);
static_assert(offsetof(AnnotatedFrame,wire_reserved)==offsetof(AnnotatedFrame,sampled_action_present)+sizeof(std::uint32_t));
static_assert(offsetof(AnnotatedFrame,native_choice_tick)==offsetof(AnnotatedFrame,wire_reserved)+sizeof(std::uint32_t));
inline constexpr std::string_view annotation_wire_reserved_contract="zero-reserved-word-before-choice-tick-v1";
struct AnnotatedCorpus {
    nlohmann::json manifest;
    std::vector<AnnotatedFrame> records;
    std::vector<AnnotatedEpisode> episodes;
};
struct AnnotationReadPins {
    std::string binary_sha256,metadata_sha256;
    FilePinVerifier verify_file;
    ProvenanceVerifier verify_provenance;
    // Required nonempty common key/value subset of each episode provenance.
    nlohmann::json expected_identity;
    // Training refuses mixed takeover episodes. Diagnostics must opt in.
    AnnotationPurpose purpose=AnnotationPurpose::TrainingAugmentation;
};
void validate_annotation_options(const Spec &,const AnnotationOptions &);
AnnotationController annotation_controller(AnnotationExecution,unsigned decision);
std::string_view name(Scenario);
Scenario scenario(std::string_view);
std::string_view name(Split);
void validate(const Spec &);
void validate_frame(const Frame &);
std::uint64_t digest(std::span<const Frame>);
// Observation-only fixture oracle; no scenario identity, world or hidden state.
// The diagnostic NavigationRaw arm may replace only its route assistance below.
ai::AutonomousAction navigation_demonstration(const ai::AutonomousObservation &);
OracleContext observable_context(const ai::AutonomousObservation &);
// Pure versioned recipe: no role, episode, World epoch or World RNG input.
nlohmann::json physical_recipe(const Spec &);
// assets is ROOT/assets; maps are generated here, never a battlefield factory.
// Policy receives original native inputs, never labels or scenario state.
class Session {
  public:
    explicit Session(const std::filesystem::path &assets,ai::TypedControlOptions = {});
    ~Session();
    Session(const Session &)=delete;
    Session &operator=(const Session &)=delete;
    Episode run(const Spec &,Mode,Policy = {});
    // Frozen spectator only. Carry the same optional requests and delayed
    // observations as a regular match, without touching the teacher ABI.
    Episode run_field(const Spec &,FieldPolicy);
    AnnotatedEpisode collect_annotated(const Spec &,Policy,const AnnotationOptions &);
  private:
    Episode run_impl(const Spec &,Mode,Policy,const AnnotationOptions *,std::vector<AnnotatedFrame> *);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
// Fresh-session reference wrapper; collectors/evaluators retain explicit Session.
Episode run_episode(const std::filesystem::path &assets, const Spec &, Mode, Policy = {},ai::TypedControlOptions = {});
// Exclusive-create only. Callers provision a registered data/output destination.
// JSON path must be a new sibling of the binary; no model/checkpoint is written.
void write_corpus(const std::filesystem::path &binary, const std::filesystem::path &metadata,
                  std::span<const Episode> episodes);
std::vector<Frame> read_corpus(const std::filesystem::path &binary, bool allow_final_holdout=false);
void write_annotated_corpus(const std::filesystem::path &binary,const std::filesystem::path &metadata,
                           std::span<const AnnotatedEpisode>);
AnnotatedCorpus read_annotated_corpus(const std::filesystem::path &binary,const std::filesystem::path &metadata,
                                     const AnnotationReadPins &);
}
