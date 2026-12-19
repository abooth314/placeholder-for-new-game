#pragma once
#include "ai/combat_models.hpp"
#include "ai/combat_profiles.hpp"
#include "ai/combat_sight.hpp"
#include "ai/field_query.hpp"
#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>

namespace curved::combat_ai {

inline constexpr unsigned decision_ticks = 3;
inline constexpr unsigned inference_banks = 1 + max_factions;
inline constexpr unsigned no_inference_trace = ~0U;
inline constexpr float death_penalty = .65f;
inline constexpr float max_combat_reward = 3.f;
struct ModelBank {
    const Models *models = nullptr;
    // Typed residency keys include class, storage and revision. Change the
    // revision when editing in place or recycling an allocation. UINT64_MAX
    // requests an upload on every submission, including raw laboratory banks.
    std::uint64_t revision = 0;
    const ModelWeights *expanded = nullptr;
    // External tool adapters own the actual coefficients; never dereference a local bank.
    bool externally_backed = false;
};
enum class Poll { Busy, Ready, Failed };
enum class TrainingTrial { Baseline, HigherRate, Grokfast };
enum class SupervisedReplaySampling { ButtonEvents, SteeringCoverage, PairedTrajectories };
inline constexpr float supervised_steering_threshold=.08f; // Normalized look latent, not an input angle.
struct LearnerOptions {
    WeightSet weights = WeightSet::Standard;
    std::optional<TrainingTrial> trial;
    bool independent_aim = true;
    std::optional<AimObjective> aim_objective;
    std::filesystem::path seed_checkpoint;
    SupervisedReplaySampling supervised_sampling=SupervisedReplaySampling::ButtonEvents;
    unsigned accepted_updates_per_class_limit=0; // Native validation only; 0 leaves ordinary training unbounded.
    unsigned steering_followup_decisions=16;
    // Validation-only fresh-bank controls; ordinary players keep random Typed
    // initialization and Mixed dense activations. Checkpoint loads still win.
    std::optional<std::uint32_t> initialization_seed;
    TypedActivation initialization_dense_activation=TypedActivation::Mixed;
    // Tool-only opt-in; also requires an explicitly capable external Compute adapter.
    bool external_typed_inference_only=false;
    TypedControlOptions typed_controls{}; // Default radius0 preserves the existing motor contract.
};

class Compute {
  public:
    virtual ~Compute() = default;
    virtual bool submit_inference(std::span<const ModelBank>, std::span<const NetworkInput>) = 0;
    virtual Poll read_inference(std::span<NetworkOutput>) = 0;
    virtual void prepare_training() {}
    virtual bool external_typed_inference_only_supported() const { return false; }
    // Separate batch-aligned sensor decisions preserve the original motor and GPU ABI.
    virtual bool field_policy() const { return false; }
    virtual bool supports_role(unsigned) const { return true; }
    virtual std::optional<std::uint64_t> external_digest() const { return {}; }
    virtual std::span<const field::Requests> field_requests() const { return {}; }
    virtual bool submit_training(const Weights &, const Weights &, std::span<const Sequence>) = 0;
    virtual Poll read_training(Weights &) = 0;
    virtual bool submit_grokfast_training(const Weights &, const Weights &, std::span<const Sequence>, const Weights *) {
        return false;
    }
    virtual Poll read_grokfast_training(Weights &, Weights &) { return Poll::Failed; }
    virtual bool submit_expanded_inference(std::span<const ModelBank>, std::span<const NetworkInput>,
                                          std::span<const float>, unsigned = no_inference_trace) { return false; }
    virtual Poll read_expanded_inference(std::span<float>, std::span<float> = {}) { return Poll::Failed; }
    // A class index keeps the Grokfast average on the device. That mode reads
    // back weights only and commits the average after the learner accepts them.
    // The online revision can identify the same weights in the live GPU bank.
    virtual bool submit_expanded_training(std::span<const float>, std::span<const float>, std::span<const Sequence>,
                                          float, bool, std::span<const float>, unsigned = classes, bool = false,
                                          std::uint64_t = 0) { return false; }
    virtual Poll read_expanded_training(std::span<float>, std::span<float>) { return Poll::Failed; }
    virtual void commit_expanded_update(std::uint64_t = 0) {}
    virtual bool submit_autonomous_inference(std::span<const ModelBank>, std::span<const AutonomousInput>) { return false; }
    // Validation labs may own one raw class slice without constructing a full
    // public model bank. Ordinary inference keeps its existing bank contract.
    virtual bool submit_autonomous_weights_inference(std::span<const float>,std::uint64_t,
                                                      std::span<const AutonomousInput>) { return false; }
    virtual Poll read_autonomous_inference(std::span<AutonomousOutput>) { return Poll::Failed; }
    // Optional offline observer: interleaved complex inputs to the real output
    // heads, in the same actor order as the completed inference. No CPU fallback.
    virtual Poll read_autonomous_readout_features(std::span<float>) { return Poll::Failed; }
    virtual bool submit_autonomous_training(std::span<const float>, const AutonomousSequence &, unsigned,
                                            std::uint64_t) { return false; }
    virtual bool submit_autonomous_training_batch(std::span<const float> weights,
            std::span<const AutonomousSequence> sequences, unsigned role, std::uint64_t revision) {
        return sequences.size()==1 && submit_autonomous_training(weights,sequences.front(),role,revision);
    }
    virtual Poll read_autonomous_training(std::span<float>) { return Poll::Failed; }
    // Configured once by the owning learner, before any submissions. Averages
    // live per class on the device and become persistent only on accepted updates.
    virtual void configure_autonomous_training(bool, bool) {}
    virtual bool read_autonomous_average(unsigned, std::span<float>) { return false; }
    virtual bool read_autonomous_weights(unsigned, std::span<float>) { return false; }
    virtual AutonomousTrainingDiagnostics autonomous_training_diagnostics() const { return {}; }
    virtual std::uint64_t autonomous_allocated_bytes() const { return 0; }
    virtual unsigned autonomous_inference_capacity() const { return 0; }
    virtual unsigned autonomous_resident_banks() const { return 0; }
    virtual void commit_autonomous_update(std::uint64_t) {}
    virtual std::string_view device() const = 0;
    virtual bool sight_available() const { return false; }
    virtual bool submit_sight(const SightScene &, std::span<const SightRay>) { return false; }
    virtual Poll read_sight(std::span<SightVerdict>) { return Poll::Failed; }
    virtual std::string_view sight_error() const { return {}; }
};

struct Contacts {
    std::uint64_t enemy = 0;
    unsigned rotation = 0;
};
enum class PracticeCommit { None, Attack, Release };
enum class MeleePressure { None, Engaged, InReach, Opening };
struct Sample {
    NetworkInput input;
    Contacts contacts;
    std::array<std::uint64_t, observed_contact_count> sense_contacts{};
    std::uint64_t actor = 0;
    unsigned mask = 1;
    bool engaged = false;
    bool rotation_only = false;
    bool quiet_mount = false;
    int faction = -1;
    unsigned practice_action = score_count;
    bool practice_demonstration = false;
    PracticeCommit practice_commit = PracticeCommit::None;
    unsigned aim_mask = 0;
    MeleePressure pressure = MeleePressure::None;
    AimObjective aim_objective = AimObjective::Combat;
    AimScores aim_reference{}, aim_targets{};
    double aim_rate_limit = 0.;
    std::array<std::optional<h3::Vec>, terrain_targets> terrain_points{};
    std::optional<h3::Vec> terrain_view;
    std::uint64_t terrain_revision = 0;
    bool perception_due = false;
    AutonomousObservation autonomous_observation{};
    std::array<std::uint64_t, autonomous_objects> autonomous_ids{};
    std::optional<AutonomousTeaching> autonomous_teaching;
};
struct PerceptionDecision {
    SearchControls search = default_search_controls;
    unsigned release_mask = 0;
    std::array<std::uint64_t, observed_contact_count> contacts{};
    bool explore_search = false;
};
struct Choice {
    Intent intent = Intent::Route;
    Contacts contacts;
    Credit credit;
    std::uint64_t tick = 0;
    std::uint64_t focus = 0;
    Intent aim = Intent::Route;
    MeleePressure pressure = MeleePressure::None;
    std::optional<AimVector> aim_rate;
    std::optional<PerceptionDecision> perception;
    std::optional<AutonomousAction> autonomous;
    bool consult_team=false;
};
struct ComplexAimTrace {
    ComplexAimOutput heads;
    AimVector turn_rate;
};
struct AutonomousTrace {
    AutonomousObservation observation;
    AutonomousAction action;
    AutonomousOutput output;
    AutonomousBehavior behavior;
    std::array<std::uint64_t,autonomous_objects> ids;
    AutonomousMemory initial_memory{};
    bool teacher_executed=false;
};
struct DecisionTrace {
    NetworkInput input;
    NetworkTrace layers;
    NetworkOutput output;
    std::array<std::uint64_t, observed_contact_count> contacts;
    SenseRequest request;
    std::uint64_t current_target, next_target;
    std::uint64_t tick, revision;
    unsigned mask, action, sense, focus;
    bool gpu;
    unsigned aim_mask = 0, aim = hold_aim;
    AimObjective aim_objective = AimObjective::Combat;
    std::optional<ComplexAimTrace> complex_aim = {};
    bool terrain_sensing = false;
    std::optional<PerceptionDecision> perception;
    std::shared_ptr<const AutonomousTrace> autonomous;
    field::Requests field_decision{};
};
struct ScalarMoments {
    std::uint64_t count = 0, nonfinite = 0;
    double sum = 0, sum_squared = 0, minimum = 0, maximum = 0;
    void observe(double value) {
        if (!std::isfinite(value)) { ++nonfinite; return; }
        if (!count) minimum = maximum = value;
        else { minimum = std::min(minimum,value); maximum = std::max(maximum,value); }
        ++count;sum += value;sum_squared += value*value;
    }
};
struct AutonomousControlDiagnostics {
    std::uint64_t decisions = 0, pitch_limit_decisions = 0, receipt_observations = 0, accepted_weapons = 0;
    std::uint64_t visible_hostile_decisions = 0, visible_friendly_decisions = 0;
    std::array<ScalarMoments,4> policy_mean{}, sampled_latent{}, command{};
    ScalarMoments body_pitch{}, value{}, behavior_log_probability{};
    std::array<std::uint64_t,autonomous_weapons> weapons{};
    std::array<std::uint64_t,autonomous_triggers> available{}, pressed{}, accepted{};
    // Typed adds seven request logits to the fourteen physical buttons.
    std::array<ScalarMoments,typed_requests> button_score{}, button_probability{};
    std::array<ScalarMoments,2> clock_period{}, clock_openness{};
    std::array<std::uint64_t,typed_requests> semantic_available{}, semantic_pressed{}, semantic_accepted{};
};
struct AutonomousRewardDiagnostics {
    std::uint64_t calls = 0, missing_records = 0, clipped = 0;
    double requested_positive = 0, requested_negative = 0, applied_positive = 0, applied_negative = 0;
};
struct AutonomousBatchDiagnostics {
    std::uint64_t sequence = 0, scheduled_tick = 0, completed_tick = 0, first_tick = 0, last_tick = 0;
    std::uint64_t replay_records = 0, newest_serial = 0;
    unsigned learning_steps = 0, burn_in_steps = 0;
    unsigned sequence_count = 1, paired_axis = 0; // paired_axis: 0 none, 1 yaw, 2 pitch.
    unsigned paired_attempts = 0, paired_fallbacks = 0;
    std::array<unsigned,2> sequence_learning_steps{};
    std::array<std::uint64_t,2> sequence_chain_ids{};
    std::array<std::array<float,2>,2> sequence_mean_look_targets{};
    // Observer metadata only; never changes the GPU replay/checkpoint layout.
    unsigned supervised_source = 0, label_events = 0; // 0 policy, 1 executed, 2 recovery
    // 0 existing event selection; 1/2 yaw -/+; 3/4 pitch -/+.
    unsigned steering_bucket = 0, early_supervised_steps = 0;
    std::array<unsigned,4> steering_labels{};
    std::uint64_t executed_records = 0, recovery_records = 0;
    std::array<unsigned,autonomous_weapons> weapon_labels{};
    std::array<unsigned,autonomous_triggers> trigger_labels{};
    bool archived = false, completed = false, accepted = false, demonstration = false;
    unsigned rejection = 0;
    double wall_seconds = 0;
    ScalarMoments rewards{}, behavior_log_probability{};
    AutonomousTrainingDiagnostics gpu{};
};
struct Stats {
    std::uint64_t gpu_inferences = 0, cpu_inferences = 0, missed = 0, episodes = 0, deaths = 0;
    std::uint64_t gpu_updates = 0, cpu_updates = 0, rejected_updates = 0, delayed_rewards = 0;
    std::uint64_t jumps = 0, sprint_ticks = 0;
    std::uint64_t aim_changes = 0, aimed_attacks = 0, rotations = 0, objective_rewards = 0;
    std::uint64_t turn_and_attack = 0, missed_melee_openings = 0, passive_melee_waits = 0, giving_ground_ticks = 0;
    std::uint64_t focus_keeps = 0, focus_selections = 0;
    std::uint64_t alignment_decisions = 0, fourier_aim_decisions = 0;
    std::uint64_t complex_aim_holds = 0, complex_aim_coarse = 0, complex_aim_fine = 0;
    std::uint64_t objective_archive_records = 0, objective_archive_evictions = 0;
    std::array<std::uint64_t, static_cast<unsigned>(SenseKind::Count)> sense_requests{};
    std::array<std::uint64_t, field::sweep_count> field_sweeps{};
    std::uint64_t field_release_requests=0,field_steered=0;
    double field_radius_total=0,field_arc_total=0;
    std::array<std::uint64_t,field::plans.size()> field_plans{};
    std::array<std::uint64_t,field::skills.size()> field_skills{};
    std::array<std::uint64_t, classes> decisions{}, updates{};
    std::array<std::uint64_t, static_cast<unsigned>(Intent::Count)> intents{};
    // Observer-only cumulative diagnostics, split by Learn/Frozen decisions.
    std::array<std::array<AutonomousControlDiagnostics,classes>,2> autonomous_controls{};
    std::array<AutonomousRewardDiagnostics,classes> autonomous_rewards{};
    std::array<AutonomousBatchDiagnostics,classes> autonomous_batches{};
    std::array<AutonomousBatchDiagnostics,classes> autonomous_completed_batches{};
    std::array<std::uint64_t,classes> demonstration_decisions{}, recovery_labels{}, demonstration_updates{};
};

class Learner {
  public:
    Learner(Profiles profiles, std::filesystem::path checkpoint, std::unique_ptr<Compute> compute = {},
            LearnerOptions options = {});
    ~Learner();
    void prepare_training();
    void mode(Mode mode);
    Mode mode() const;
    Mode mode(int faction) const;
    bool independent_aim() const;
    bool autonomous() const;
    bool field_policy() const;
    bool observes_neutrals() const;
    bool senses_terrain() const;
    AimObjective aim_objective(bool ranged = false) const;
    void configure_factions(const FactionModes &modes, bool fresh_world);
    const Profile *profile(std::string_view base, unsigned &model) const;
    const Profiles &profiles() const;
    const Choice *choice(std::uint64_t ref, std::uint64_t tick) const;
    const Choice *last_choice(std::uint64_t ref) const;
    // Only the selected actor's subsequent decisions are captured.
    void inspect_actor(std::uint64_t ref);
    const DecisionTrace *inspection() const;
    SenseRequest take_sense_request(std::uint64_t actor);
    bool recent_contact(std::uint64_t ref, std::uint64_t tick) const;
    void set_fast_forward(bool enabled);
    void tick(std::uint64_t tick, std::span<const Sample> samples);
    bool interrupt(std::uint64_t ref, bool death = false, float penalty = death_penalty);
    void truncate(std::uint64_t ref);
    void end_world();
    bool owns(Credit credit) const;
    bool reward(Credit credit, float value);
    void note_jump();
    void note_sprint();
    void note_aim();
    void note_aimed_attack(bool with_turn = false);
    void note_missed_melee_opening();
    void note_passive_melee_wait();
    void note_giving_ground();
    void note_rotation();
    void reward_objective(Credit credit, float value);
    Credit retain_objective_credit(Credit credit, ObjectiveRetention kind = ObjectiveRetention::Outcome);
    bool release_objective_credit(Credit credit, ObjectiveRetention kind = ObjectiveRetention::Outcome);
    const Stats &stats() const;
    std::uint64_t training_updates() const;
    CheckpointProgress training_progress() const;
    std::string_view device() const;
    WeightSet weight_set() const;
    Compute *compute() const;
    std::size_t local_weight_float_count() const;
    std::uint64_t digest() const;
    std::string_view checkpoint_status() const;
    bool save();
    // Finish submitted work before changing episode phase or replacing a writer.
    bool settle();
    void demonstration_replay_period(unsigned model, unsigned period);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace curved::combat_ai
