#include "ai/combat_learner.hpp"
#include "ai/combat_checkpoints.hpp"
#include "ai/typed_io.hpp"
#include "sim/limits.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <future>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <random>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace curved::combat_ai {
namespace {
bool valid_typed_sample(const Sample &sample,bool learning) {
    const auto &o=sample.autonomous_observation;
    if(!sample.actor || !valid_typed_native_observation(o,sample.input.model)) return false;
    for(unsigned i=0;i<autonomous_objects;++i) {
        if(o.objects[i][AutoPresent]<=0) continue;
        if(o.typed.objects[i].identity!=sample.autonomous_ids[i]) return false;
    }
    if(learning && sample.autonomous_teaching) {
        const auto &a=sample.autonomous_teaching->action;
        if(!std::isfinite(a.look.real()) || !std::isfinite(a.look.imag()) ||
           !std::isfinite(a.move.real()) || !std::isfinite(a.move.imag())) return false;
    }
    return true;
}
// Translate a learned row or local probe into a retained native request.
// Never index the contact memory directly by a typed actor row. These slots
// have different admission and retention rules.
std::optional<SenseRequest> field_request(const Sample &sample,const field::Requests &queries) {
    const auto &o=sample.autonomous_observation;
    const auto &self=o.self;
    const auto kind=queries.probe;
    if(queries.plan>=field::plans.size() || queries.skill>=field::skills.size() ||
        queries.sweep>field::Sweep::None ||
        (queries.sweep!=field::Sweep::None && self[field::SearchReady]!=1))return {};
    const auto &a=queries.attention;
    if(!std::ranges::all_of(a.adjustment,[](float v){return std::isfinite(v);}) ||
       (a.release_rows>>autonomous_actor_rows)!=0 ||
       (queries.sweep==field::Sweep::None && (a.release_rows ||
        std::ranges::any_of(a.adjustment,[](float v){return v!=0;}))))return {};
    if(a.release_rows) {
        std::array<bool,3> opened{};
        for(unsigned i=0;i<autonomous_actor_rows;++i)if(a.release_rows&(1U<<i)) {
            const auto &f=o.typed.objects[i];const auto id=sample.autonomous_ids[i];
            const auto slot=std::ranges::find(sample.sense_contacts,id);
            if(!id || id!=f.identity || !f.valid || !f.actor || !o.objects[i][AutoPresent] ||
               f.current_focus || f.current_goal || i==queries.actor ||
               slot==sample.sense_contacts.end() ||
               std::ranges::count(sample.sense_contacts,id)!=1)return {};
            const auto group=contact_group(static_cast<unsigned>(slot-sample.sense_contacts.begin()));
            const float relation=o.objects[i][AutoRelation];
            if(opened[group] || group!=(relation==0?neutral_group:unsigned(relation<0)))return {};
            const auto slots=std::span(sample.sense_contacts).subspan(group*contacts_per_side,contact_group_size[group]);
            if(std::ranges::find(slots,0)!=slots.end())return {};
            opened[group]=true;
        }
    }
    if(kind==SenseKind::None)return SenseRequest{};
    if(kind>=SenseKind::Count || self[field::ProbeReady]!=1)return {};
    if(kind==SenseKind::Cover || kind==SenseKind::Effects) {
        const auto i=queries.actor;
        if(i>=autonomous_actor_rows || !typed_pointer_eligible(o,i,false) ||
            !o.objects[i][AutoVisible] || (kind==SenseKind::Cover && o.objects[i][AutoRelation]>=0))
            return {};
        const auto id=sample.autonomous_ids[i];
        if(!id || std::ranges::find(sample.sense_contacts,id)==sample.sense_contacts.end())return {};
        return SenseRequest{kind,id};
    }
    const auto slot=kind==SenseKind::Route?TerrainTarget::Objective:TerrainTarget::Ahead;
    const auto &point=sample.terrain_points[static_cast<unsigned>(slot)];
    if(!point || self[field::CanFloor]!=1 || (kind==SenseKind::Route && self[field::CanRoute]!=1) ||
       (kind==SenseKind::View && (self[field::CanView]!=1 || !sample.terrain_view)))return {};
    return SenseRequest{kind,0,slot,*point,sample.terrain_view.value_or(h3::Vec{}),sample.terrain_revision};
}
ModelWeightAllocation learner_weight_allocation(const LearnerOptions &options,
        const std::filesystem::path &checkpoint,const Compute *compute) {
    validate_typed_control_options(options.typed_controls,combat_model(options.weights).typed_clocked());
    if(options.typed_controls.body_idle_radius>0.f&&(!checkpoint.empty()||!options.seed_checkpoint.empty()))
        throw std::invalid_argument("Experimental Typed motor contract requires an explicit graph receipt; generic checkpoints cannot carry it");
    if(compute && compute->field_policy() && !options.external_typed_inference_only)
        throw std::invalid_argument("Field banks require external frozen inference");
    if(!options.external_typed_inference_only) return ModelWeightAllocation::Allocate;
    if(options.weights!=WeightSet::AutonomousTypedClocked || !compute ||
       !compute->external_typed_inference_only_supported() || !checkpoint.empty() ||
       !options.seed_checkpoint.empty() || options.trial || options.initialization_seed ||
       options.initialization_dense_activation!=TypedActivation::Mixed)
        throw std::invalid_argument("External Typed inference requires capable backend, Typed identity and no checkpoint/training/initialization controls");
    return ModelWeightAllocation::MetadataOnly;
}
constexpr unsigned replay_size = 4096;
constexpr unsigned objective_replay_size = 512;
std::atomic<std::uint32_t> next_learner_id{1};

struct Record {
    ReplayStep step;
    std::uint64_t serial = 0, previous = 0, next = 0;
    bool closed = false;
};

struct Replay {
    struct CommitHistory {
        std::array<std::uint64_t, 256> serials{};
        std::uint64_t count = 0;
    };
    std::array<CommitHistory, 2> practice_commits;
    std::vector<Record> records;
    std::uint64_t newest = 0;

    Record *find(std::uint64_t serial) {
        if (!serial || records.empty())
            return nullptr;
        auto &record = records[serial % records.size()];
        return record.serial == serial ? &record : nullptr;
    }

    std::uint64_t add(const Sample &sample, unsigned action, unsigned aim, unsigned sense, unsigned focus,
                      std::uint64_t previous, const std::optional<PerceptionDecision> &perception, float perception_log_probability) {
        if (records.empty())
            records.resize(replay_size);
        const auto serial = ++newest;
        if (auto *record = find(previous)) {
            record->next = serial;
            record->step.discount = .97f;
            record->closed = true;
        } else
            previous = 0;
        records[serial % records.size()] = {{sample.input.observation, sample.mask, action, 0.f, 0.f, sense,
            sample.practice_action, sample.input.focus_mask, focus, sample.aim_mask, aim,
            sample.aim_objective, sample.aim_targets, perception ? 1U | (perception->explore_search ? 2U : 0U) : 0U,
            perception ? perception->release_mask : 0, perception ? perception->search : SearchControls{},
            perception_log_probability}, serial, previous};
        if (sample.practice_commit != PracticeCommit::None) {
            auto &history = practice_commits[static_cast<unsigned>(sample.practice_commit) - 1];
            history.serials[history.count++ % history.serials.size()] = serial;
        }
        return serial;
    }

    void finish(std::uint64_t serial) {
        if (auto *record = find(serial))
            record->closed = true;
    }

    bool sequence(std::uint64_t end, Sequence &sequence) {
        const auto *record = find(end);
        if (!record || !record->closed)
            return false;
        sequence = {};
        if (record->step.discount > 0) {
            const auto *next = find(record->next);
            if (!next)
                return false;
            sequence.back() = next->step;
        }
        for (unsigned i = sequence_steps - 1; i-- > 0 && record;) {
            sequence[i] = record->step;
            record = find(record->previous);
        }
        return true;
    }
};

struct ObjectiveRecord {
    ReplayStep step;
    std::uint64_t serial = 0;
    bool closed = false;
};

// Only the autonomous family allocates the larger physical observation and
// the exact recurrent state that preceded each sampled command.
struct AutonomousRecord {
    AutonomousReplayStep step;
    AutonomousMemory memory{};
    std::uint64_t serial=0,previous=0,next=0;
    bool closed=false;
    bool label_event=false;
    unsigned goal_pins=0,outcome_pins=0;
    std::uint64_t source=0,observed_tick=0,chain_decision=0,chain_id=0;
};
struct AutonomousReplay {
    static constexpr unsigned capacity=autonomous_replay_records_per_class;
    std::vector<AutonomousRecord> records;
    std::uint64_t newest=0;
    AutonomousRecord *find(std::uint64_t serial) {
        if(!serial || records.empty()) return nullptr;
        auto &record=records[serial%records.size()];return record.serial==serial?&record:nullptr;
    }
    std::uint64_t add(const AutonomousInput &input,const AutonomousBehavior &behavior,std::uint64_t previous,std::uint64_t tick) {
        if(records.empty()) records.resize(capacity);
        const auto serial=++newest;
        std::uint64_t chain_decision=0,chain_id=serial;
        if(auto *record=find(previous)) { record->next=serial;record->step.discount=.997f;record->closed=true;chain_decision=record->chain_decision+1;chain_id=record->chain_id; }
        else previous=0;
        records[serial%records.size()]={{input.observation,behavior,0,0,1},input.memory,serial,previous};
        records[serial%records.size()].observed_tick=tick;
        records[serial%records.size()].chain_decision=chain_decision;
        records[serial%records.size()].chain_id=chain_id;
        return serial;
    }
    bool sample_labels(std::mt19937 &random,AutonomousSequence &output,std::uint64_t &selected,
                       unsigned bucket,unsigned &selected_bucket,unsigned followup) {
        const auto eligible=std::min<std::uint64_t>(newest,capacity);
        selected_bucket=0;
        if(bucket) {
            // Reserve half the accepted selections for real sizeable steering
            // labels, cycling both signs of each axis. These anchors naturally
            // include a demonstration's early corrections, before bow events.
            const unsigned axis=(bucket-1)/2;const float sign=bucket%2?-1.f:1.f;
            std::uint64_t anchor=0;unsigned matches=0;
            for(std::uint64_t age=0;age<eligible;++age)
                if(const auto *record=find(newest-age);record && record->closed && record->step.supervised &&
                   sign*record->step.behavior.controls[axis]>=supervised_steering_threshold)
                    if(random()%++matches==0) anchor=record->serial;
            if(anchor) {
                auto *record=find(anchor);const unsigned after=std::min(followup,8+random()%9);
                for(unsigned i=0;i<after;++i) {
                    auto *next=find(record->next);if(!next || !next->closed) break;
                    record=next;
                }
                selected=record->serial;
                if(sequence(selected,output)) { selected_bucket=bucket;return true; }
            }
        }
        // Pick an event uniformly, then include its subsequent holds/recovery.
        // Following links cannot cross an actor lifetime or episode boundary.
        std::uint64_t event=0;unsigned events=0;
        for(std::uint64_t age=0;age<eligible;++age)
            if(const auto *record=find(newest-age);record && record->closed && record->label_event)
                if(random()%++events==0) event=record->serial;
        if(event) {
            auto *record=find(event);
            const unsigned after=8+random()%9;
            for(unsigned i=0;i<after;++i) {
                auto *next=find(record->next);if(!next || !next->closed) break;
                record=next;
            }
            selected=record->serial;
            if(sequence(selected,output)) return true;
        }
        for(unsigned attempt=0;eligible && attempt<32;++attempt) {
            selected=newest-random()%eligible;
            if(sequence(selected,output)) return true;
        }
        return false;
    }
    bool sample_pair(std::mt19937 &random,std::span<AutonomousSequence,2> output,
                     std::array<std::uint64_t,2> &selected,unsigned axis) {
        std::array<std::vector<std::uint64_t>,2> candidates;
        const auto eligible=std::min<std::uint64_t>(newest,capacity);
        for(std::uint64_t age=0;age<eligible;++age) {
            const auto *anchor=find(newest-age);
            if(!anchor || !anchor->closed || !anchor->step.supervised ||
               std::abs(anchor->step.behavior.controls[axis])<supervised_steering_threshold) continue;
            // Fifteen successors retain even a chain's first signed correction
            // inside sixteen real learning rows, with padded burn-in and the
            // true zero incoming state rather than fabricated earlier states.
            auto *end=anchor;
            for(unsigned i=0;i<15;++i) {
                const auto *next=find(end->next);if(!next || !next->closed) break;end=next;
            }
            const auto *prefix=end;unsigned count=0;
            for(;prefix && count<16;++count) prefix=find(prefix->previous);
            if(count==16) candidates[anchor->step.behavior.controls[axis]>0].push_back(end->serial);
        }
        if(candidates[0].empty() || candidates[1].empty()) return false;
        // Exhaust the available independent chain choices: a same-episode
        // pair is not a substitute for opposing trajectories.
        std::array<std::uint64_t,2> choice{};unsigned matches=0;
        for(auto negative:candidates[0]) for(auto positive:candidates[1])
            if(find(negative)->chain_id!=find(positive)->chain_id && random()%++matches==0)
                choice={negative,positive};
        if(!matches) return false;
        if(!sequence(choice[0],output[0],16) || !sequence(choice[1],output[1],16)) return false;
        selected=choice;return true;
    }
    [[gnu::noinline]] bool sequence(std::uint64_t serial,AutonomousSequence &output,
                                   unsigned learn_length=autonomous_learn_steps) {
        const auto *record=find(serial);if(!record || !record->closed) return false;
        output.initial_memory.fill(0.f);
        output.first_tick=output.last_tick=record->observed_tick;
        for(auto &step:output.steps) step={};
        if(record->step.discount>0) {
            const auto *next=find(record->next);if(!next) return false;
            output.steps[autonomous_burn_in+learn_length]=next->step;
        }
        for(unsigned i=autonomous_burn_in+learn_length;i-->0 && record;) {
            output.steps[i]=record->step;output.initial_memory=record->memory;output.first_tick=record->observed_tick;
            record=find(record->previous);
        }
        return std::ranges::count_if(std::span(output.steps).subspan(autonomous_burn_in,learn_length),
                                     [](const auto &step){return step.active!=0;})>=4;
    }
};

struct Agent {
    Choice choice;
    Memory memory;
    std::vector<float> expanded_memory;
    SenseRequest sense;
    std::uint64_t lifetime = 0, contact_tick = 0;
    AutonomousMemory autonomous_memory{};
    std::uint64_t autonomous_goal=0;
    unsigned autonomous_goal_age=autonomous_goal_period;
    std::uint64_t teaching_serial=0;
    unsigned teaching_model=0;
    bool teaching_executed=false;
};
// Both the external controller and the action decoder must see the same
// one-second goal boundary. The target identity itself stays in the adapter.
struct GoalWindow {
    unsigned retained=autonomous_none;
    bool active=false;
};
GoalWindow goal_window(const Agent &agent,const Sample &sample) {
    const auto &observation=sample.autonomous_observation;
    unsigned retained=autonomous_none;
    if(agent.autonomous_goal)
        for(unsigned i=0;i<autonomous_objects;++i)
            if(sample.autonomous_ids[i]==agent.autonomous_goal && observation.objects[i][AutoPresent]>0 &&
                observation.objects[i][AutoGoalEligible]>0) { retained=i;break; }
    const bool invalid=agent.autonomous_goal && retained==autonomous_none;
    return {retained,invalid || agent.autonomous_goal_age>=autonomous_goal_period};
}
struct Pending {
    Sample sample;
    std::uint64_t lifetime;
    std::uint64_t model_revision=0;
};
struct LayerCapture {
    NetworkTrace layers;
    std::uint64_t revision;
};
struct FrozenModels {
    ModelWeights weights;
    std::uint64_t revision;
};
struct FilteredUpdate {
    TrainingScratch scratch;
    std::optional<Weights> average;
    bool finite = false;
};
struct ExpandedUpdate {
    std::vector<float> candidate, average;
    bool finite = false;
};

template <class Read>
Poll read_compute(Read read, bool wait) {
    auto result = read();
    if (!wait || result != Poll::Busy)
        return result;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    do {
        std::this_thread::yield();
        result = read();
    } while (result == Poll::Busy && std::chrono::steady_clock::now() < deadline);
    return result;
}
} // namespace

struct Learner::Impl {
    Profiles profiles;
    std::filesystem::path checkpoint;
    const LearnerOptions options;
    const ModelSpec &spec;
    const std::uint32_t identity = next_learner_id.fetch_add(1, std::memory_order_relaxed);
    std::unique_ptr<Compute> compute;
    ModelWeights online, target;
    std::optional<FactionModes> factions;
    std::array<std::shared_ptr<const FrozenModels>, max_factions> frozen;
    std::array<Replay, classes> replay;
    std::array<AutonomousReplay,classes> autonomous_replay;
    std::array<AutonomousReplay,classes> autonomous_demonstrations;
    std::array<AutonomousReplay,classes> autonomous_recovery;
    std::array<std::array<std::uint64_t,2>,classes> supervised_updates{};
    std::array<unsigned,classes> demonstration_periods{4,4,4,4,4,4,4};
    std::array<std::map<std::uint64_t,AutonomousRecord>,classes> autonomous_objectives;
    std::vector<AutonomousInput> autonomous_inputs;
    std::vector<AutonomousOutput> autonomous_outputs;
    std::array<std::vector<ObjectiveRecord>, classes> objective_replay;
    std::array<std::uint64_t, classes> objective_serial{};
    std::map<std::uint64_t, Agent> agents;
    std::vector<Pending> pending;
    std::vector<NetworkInput> inputs;
    std::array<NetworkOutput, limits::actors> outputs{};
    std::vector<float> expanded_inputs, expanded_outputs, expanded_trace;
    std::uint64_t inspected_actor = 0;
    std::optional<LayerCapture> submitted_layers;
    std::optional<DecisionTrace> inspection;
    std::mt19937 random{1264250923};
    std::future<Weights> cpu_training;
    std::future<std::unique_ptr<FilteredUpdate>> filtered_training;
    std::future<ExpandedUpdate> expanded_training;
    std::shared_ptr<CpuTrainingWorkers> training_workers;
    std::array<std::vector<float>, classes> expanded_averages;
    std::vector<float> expanded_gpu_candidate;
    std::optional<unsigned> last_shared_average;
    std::unique_ptr<TrainingScratch> trial_scratch;
    std::unique_ptr<std::array<std::optional<Weights>, classes>> gradient_averages;
    std::unique_ptr<Weights> gpu_average;
    Stats stats;
    Mode mode = Mode::Off;
    std::uint64_t revision = 1, saved = 1, generation = 0, training_generation = 0, batch_tick = 0, lifetime = 0;
    mutable std::uint64_t digest_revision = 0, digest_value = 0;
    std::uint64_t last_training_tick = 0;
    std::uint64_t diagnostic_tick = 0;
    std::chrono::steady_clock::time_point training_started_at{};
    unsigned training_model = 0, next_model = 0;
    bool inference_busy = false, training_busy = false, training_on_gpu = false, fast_forward = false;
    CheckpointProgress progress;
    std::string status = "Fresh weights";

    Impl(Profiles definitions, std::filesystem::path path, std::unique_ptr<Compute> backend,
         LearnerOptions config)
        : profiles(std::move(definitions)), checkpoint(std::move(path)), options(std::move(config)),
          spec(combat_model(options.weights)), compute(spec.gpu_supported() ? std::move(backend) : nullptr),
          online(spec,learner_weight_allocation(options,checkpoint,compute.get())),
          target(spec,learner_weight_allocation(options,checkpoint,compute.get())) {
        if (spec.gpu_required() && !compute)
            throw std::invalid_argument(std::string(spec.name) + " requires a DirectCompute GPU");
        if (options.aim_objective == AimObjective::Fourier && !spec.fourier_aim)
            throw std::invalid_argument("Fourier aim requires Grokfast Shared Fourier Aim");
        if (options.aim_objective == AimObjective::Complex && !network_layout(spec.size).complex_aim)
            throw std::invalid_argument("Complex steering requires a Grokfast Full Complex model");
        if (options.trial && spec.compact())
            trial_scratch = std::make_unique<TrainingScratch>();
        if (spec.compact() && grokfast_enabled())
            gradient_averages = std::make_unique<std::array<std::optional<Weights>, classes>>();
        if (gradient_averages && compute && !options.trial)
            gpu_average = std::make_unique<Weights>();
        pending.reserve(limits::actors);
        inputs.reserve(limits::actors);
        if(options.external_typed_inference_only) {
            status=compute->field_policy()?"Field roster loaded (read-only)":
                "External Typed inference; coefficients and identity owned by backend; no local checkpoint";
            return;
        }
        initialize_model_weights(options.weights,online,options.initialization_seed,options.initialization_dense_activation);
        load_weights();
        if (options.weights == WeightSet::Grokfast && status == "Fresh weights")
            saved = 0;
        target = online;
        if (spec.autonomous() && compute)
            compute->configure_autonomous_training(spec.shared, grokfast_enabled());
    }

    bool grokfast_enabled() const {
        return options.trial ? options.trial == TrainingTrial::Grokfast : spec.grokfast;
    }

    void load_weights() {
        if (checkpoint.empty() && spec.compact())
            return;
        const auto saved_source = existing_model_checkpoint(checkpoint, options.weights);
        const auto &source = saved_source.empty() ? options.seed_checkpoint : saved_source;
        if (source.empty()) {
            if (!spec.compact() && !checkpoint.empty())
                saved = 0;
            return;
        }
        const auto seed_model = saved_source.empty() && spec.seeded_from_shared()
            ? WeightSet::Grokfast858k : options.weights;
        std::optional<CheckpointContents> contents;
        if (seed_model != options.weights) {
            auto seed = std::make_unique<ModelWeights>(combat_model(seed_model));
            contents = read_model_checkpoint(source, profiles, seed_model, *seed);
            if (contents) {
                const auto &seed_layout = network_layout(combat_model(seed_model).size);
                const auto &layout = network_layout(spec.size);
                for (unsigned role = 0; role < classes; ++role) {
                    std::copy_n((*seed)[role].begin(), seed_layout.lstm_offset, online[role].begin());
                    migrate_layers_after_encoder((*seed)[role], online[role], seed_layout, layout);
                }
            }
        } else
            contents = read_model_checkpoint(source, profiles, seed_model, online);
        if (!contents) {
            if (!spec.compact())
                throw std::runtime_error(std::string(spec.name) + " combat checkpoint could not be loaded: " + source.string());
            status = "Checkpoint rejected. Using fresh weights.";
            return;
        }
        if (spec.compact() && contents->version != spec.version && source == checkpoint &&
            (contents->version & 0xff) >= 8) {
            // Explicit legacy files keep their historical sibling migrations.
            const auto original = contents->version & 0xff;
            const unsigned current = spec.version & 0xff;
            for (unsigned version = current; version > original; --version) {
                auto sibling = checkpoint;
                sibling.replace_extension(".v" + std::to_string(version) + ".bin");
                if (auto migrated = read_model_checkpoint(sibling, profiles, options.weights, online)) {
                    contents = migrated;
                    break;
                }
            }
            checkpoint.replace_extension(".v" + std::to_string(current) + ".bin");
        }
        if (!spec.compact() && contents->version != spec.version && source == checkpoint) {
            for (const auto version : {21, 20, 19, 18}) {
                auto sibling = checkpoint;
                sibling.replace_extension(".v" + std::to_string(version) + ".bin");
                if (auto migrated = read_model_checkpoint(sibling, profiles, options.weights, online)) {
                    contents = migrated;
                    break;
                }
            }
            checkpoint.replace_extension(".v" + std::to_string(checkpoint_revision) + ".bin");
        }
        if (spec.compact() && contents->version != spec.version)
            status = "Checkpoint loaded from v" + std::to_string(contents->version & 0xff);
        else
            status = saved_source.empty() ? "Bundled checkpoint loaded" : "Checkpoint loaded";
        if (spec.seeded_from_shared() && saved_source.empty())
            saved = 0;
        progress = contents->progress;
    }

    void close(Agent &agent) {
        if (agent.teaching_serial)
            if (auto *record=(agent.teaching_executed?autonomous_demonstrations:autonomous_recovery)[agent.teaching_model].find(agent.teaching_serial)) record->closed=true;
        agent.teaching_serial=0;
        if (const auto credit = agent.choice.credit; credit && !credit.rotation()) {
            if(spec.autonomous()) {
                if(auto *record=autonomous_replay[credit.model].find(credit.serial)) record->closed=true;
            } else replay[credit.model].finish(credit.serial);
            ++stats.episodes;
        }
        agent.choice = {};
        agent.memory = {};
        std::ranges::fill(agent.expanded_memory, 0.f);
        agent.sense = {};
        agent.contact_tick = 0;
        agent.autonomous_memory={};agent.autonomous_goal=0;agent.autonomous_goal_age=autonomous_goal_period;
    }

    Mode faction_mode(int faction) const {
        if (!factions)
            return mode;
        return faction >= 0 && faction < static_cast<int>(factions->size()) ? (*factions)[faction] : Mode::Off;
    }

    std::pair<const ModelWeights &, std::uint64_t> model_bank(int faction) const {
        if (faction >= 0 && faction < static_cast<int>(frozen.size()) && frozen[faction]) {
            const auto &bank = *frozen[faction];
            return {bank.weights, bank.revision};
        }
        return {online, revision};
    }

    ObjectiveRecord *objective_record(unsigned model, std::uint64_t serial) {
        auto &pool = objective_replay[model];
        if (pool.empty())
            return nullptr;
        auto &record = pool[(serial & ~Credit::objective_tag) % pool.size()];
        return record.serial == serial ? &record : nullptr;
    }

    Credit add_objective(unsigned model, ReplayStep step, bool closed) {
        auto &pool = objective_replay[model];
        if (pool.empty())
            pool.resize(objective_replay_size);
        const auto serial = (++objective_serial[model]) | Credit::objective_tag;
        pool[(serial & ~Credit::objective_tag) % pool.size()] = {std::move(step), serial, closed};
        return {serial, model, identity};
    }

    unsigned choose_sense(const Sample &sample, const NetworkOutput &output, unsigned exploration) {
        if (sample.rotation_only)
            return sense_actions;
        const unsigned count = network_layout(spec.size).terrain_sensing ? sense_actions : first_terrain_request;
        const auto legal = [&](unsigned request) {
            if (request == 0)
                return true;
            if (!available_sense(sample.input.observation, request))
                return false;
            if (sense_terrain(request))
                return sample.terrain_points[sense_terrain_target(request)].has_value();
            return sample.sense_contacts[sense_contact(request)] != 0;
        };
        const auto score = [&](unsigned request) {
            return std::isfinite(output.sense_scores[request]) ? output.sense_scores[request] :
                                                               -std::numeric_limits<float>::infinity();
        };
        unsigned best = 0;
        for (unsigned request = 1; request < count; ++request)
            if (legal(request) && score(request) > score(best))
                best = request;
        if (exploration && random() % 100 < exploration) {
            std::array<unsigned, sense_actions> options{};
            unsigned options_count = 1;
            for (unsigned request = 1; request < count; ++request)
                if (legal(request))
                    options[options_count++] = request;
            best = options[random() % options_count];
        }
        return best;
    }

    unsigned choose_focus(const Sample &sample, const NetworkOutput &output, unsigned exploration) {
        if (sample.rotation_only)
            return focus_actions;
        const unsigned mask = sample.input.focus_mask;
        const int count = std::popcount(mask);
        if (count > 1 && exploration && random() % 100 < exploration / 3) {
            auto pick = random() % count;
            for (unsigned option = 0; option < focus_actions; ++option)
                if ((mask & (1U << option)) && pick-- == 0)
                    return option;
        }
        auto best = best_focus(output, mask);
        if (best == focus_actions && (mask & 1U))
            return 0;
        if (best > 0 && best < focus_actions)
            for (unsigned option = best + 1; option < focus_actions; ++option)
                if ((mask & (1U << option)) && output.focus_scores[option] == output.focus_scores[best] &&
                    sample.sense_contacts[focus_contact(option)] < sample.sense_contacts[focus_contact(best)])
                    best = option;
        return best;
    }

    unsigned explore_action(unsigned mask) {
        auto pick = random() % std::popcount(mask);
        for (unsigned i = 0; i < actions; ++i)
            if ((mask & (1U << i)) && pick-- == 0)
                return i;
        return 0;
    }

    void publish(const Sample &sample, const NetworkOutput &output, std::uint64_t tick, Agent &agent,
                 const LayerCapture *capture, bool gpu = false,
                 const ComplexAimOutput &complex_aim = {}) {
        const unsigned model = sample.input.model;
        unsigned action = best_action(output, sample.mask);
        if (action >= actions)
            action = 0;
        auto aim_scores = policy_aim_scores(output, sample.aim_reference, sample.aim_objective);
        auto rate_reference = sample.aim_reference;
        if (sample.aim_objective == AimObjective::Fourier) {
            if (spec.fourier_aim)
                aim_scores = fourier_aim_scores(sample.aim_reference,
                    model_bank(sample.faction).first[model].last(fourier_aim_parameters), sample.input.observation);
            rate_reference = aim_scores;
            if (sample.aim_rate_limit > 0.) {
                const auto proposals = policy_aim_scores(output, sample.aim_reference, AimObjective::Alignment);
                for (unsigned i = 0; i < aim_choices; ++i)
                    aim_scores[i] += proposals[i] - sample.aim_reference[i];
            }
        }
        const bool use_complex_aim = sample.aim_objective == AimObjective::Complex;
        unsigned aim = use_complex_aim ? hold_aim : best_aim(aim_scores, sample.aim_mask);
        const bool learning = faction_mode(sample.faction) == Mode::Learn;
        const unsigned exploration = learning ? (replay[model].newest < 1000 ? 24 : 10) : 0;
        // A three-second cast spans thirty decisions. Frequent independent
        // random actions erase almost every demonstration before it can finish.
        // Quiet objective rides need the same chance to repay their cast time.
        // The policy remains free to cancel; only random action exploration slows.
        const unsigned action_exploration = sample.quiet_mount ? std::min(exploration, 1U) : exploration;
        const auto practice = sample.practice_action;
        const bool guide_action = practice < actions && (sample.mask & (1U << practice));
        const bool guide_aim = practice > hold_aim && practice < score_count && (sample.aim_mask & (1U << (practice - hold_aim)));
        if (learning && sample.practice_demonstration && (guide_action || guide_aim)) {
            action = guide_action ? practice : 0;
            aim = guide_aim ? practice : hold_aim;
        } else if (action_exploration && sample.mask && random() % 100 < action_exploration) {
            action = explore_action(sample.mask);
            if (sample.aim_mask && sample.aim_rate_limit <= 0.)
                aim = hold_aim + explore_action(sample.aim_mask | 1U);
        }
        const auto intent = action_intent(profiles[model], action);
        std::optional<AimVector> aim_rate;
        if (sample.aim_rate_limit > 0. && !is_aim_intent(intent)) {
            const auto &observation = sample.input.observation;
            const AimVector error = std::numbers::pi * AimVector{observation[SteeringYawError], observation[SteeringPitchError]};
            constexpr auto seconds = decision_ticks * limits::step;
            const auto choice = use_complex_aim
                ? select_complex_aim_rate(complex_aim, error, sample.aim_mask, seconds, sample.aim_rate_limit)
                : select_aim_rate(rate_reference, aim_scores, sample.aim_mask, seconds, sample.aim_rate_limit);
            aim = choice.score;
            aim_rate = choice.rate;
            if (use_complex_aim && sample.aim_mask) {
                stats.complex_aim_holds += aim == hold_aim;
                stats.complex_aim_coarse += aim > hold_aim && aim < hold_aim + 5;
                stats.complex_aim_fine += aim >= hold_aim + 5;
            }
        }
        const auto turn = is_aim_intent(intent) ? intent : aim_intent(aim);
        const unsigned sense = choose_sense(sample, output, exploration);
        const unsigned focus = choose_focus(sample, output, exploration);
        std::uint64_t next_target = 0;
        if (focus == 0) {
            next_target = sample.contacts.enemy;
            ++stats.focus_keeps;
        } else if (focus < focus_actions) {
            next_target = sample.sense_contacts[focus_contact(focus)];
            ++stats.focus_selections;
        }
        const auto previous = !sample.rotation_only && !agent.choice.credit.rotation() &&
                              agent.choice.tick && tick - agent.choice.tick <= 4
                                  ? agent.choice.credit.serial : 0;
        if (!previous && agent.choice.credit)
            close(agent);
        std::optional<PerceptionDecision> perception;
        float perception_probability = 0;
        const auto finite = [](float value) { return std::isfinite(value); };
        if (sample.perception_due && !sample.rotation_only && std::ranges::all_of(output.search, finite) &&
            std::ranges::all_of(output.retention, finite)) {
            auto &decision = perception.emplace();
            decision.search = output.search;
            decision.contacts = sample.sense_contacts;
            decision.explore_search = learning && random() % 100 < 10;
            std::normal_distribution<float> noise(0.f, search_deviation);
            if (decision.explore_search)
                for (auto &value : decision.search)
                    value += noise(random);
            for (unsigned slot = 0; slot < observed_contact_count; ++slot) {
                if (!decision.contacts[slot])
                    continue;
                const float score = std::clamp(output.retention[slot], -40.f, 40.f);
                const bool keep = learning ? (random() >> 8) * (1.f / 16777216.f) < 1.f / (1.f + std::exp(-score))
                                           : score >= 0;
                if (!keep)
                    decision.release_mask |= 1U << slot;
            }
            perception_probability = perception_log_probability(output.search, output.retention, decision.search,
                decision.release_mask, sample.input.observation, decision.explore_search);
        }
        Credit credit;
        if (learning) {
            if (sample.rotation_only) {
                credit = add_objective(model, {sample.input.observation, sample.mask, action}, intent != Intent::Rotate);
            } else {
                const unsigned replay_focus = std::popcount(sample.input.focus_mask) > 1 ? focus : focus_actions;
                credit = {replay[model].add(sample, action, aim, sense, replay_focus, previous, perception, perception_probability), model, identity};
            }
            credit.source = sample.actor;
        }
        agent.choice = {intent, sample.contacts, credit, tick, next_target, turn, sample.pressure, aim_rate, perception};
        agent.memory = output.memory;
        agent.sense = {};
        if (sense_terrain(sense)) {
            const auto target = sense_terrain_target(sense);
            agent.sense = {.kind = sense_terrain_kind(sense), .slot = static_cast<TerrainTarget>(target),
                           .point = *sample.terrain_points[target], .view_from = sample.terrain_view.value_or(h3::Vec{}),
                           .geometry_revision = sample.terrain_revision};
        } else if (sense && sense < first_terrain_request) {
            const auto kind = sense_cover(sense) ? SenseKind::Cover : SenseKind::Effects;
            agent.sense = {kind, sample.sense_contacts[sense_contact(sense)]};
        }
        if (agent.sense.kind != SenseKind::None)
            ++stats.sense_requests[static_cast<unsigned>(agent.sense.kind)];
        if (capture) {
            inspection = DecisionTrace{sample.input, capture->layers, output, sample.sense_contacts, agent.sense,
                                       sample.contacts.enemy, next_target, tick, capture->revision, sample.mask,
                                       action, sense, focus, gpu, sample.aim_mask, aim, sample.aim_objective, {}, false, {}};
            inspection->terrain_sensing = network_layout(spec.size).terrain_sensing;
            inspection->perception = perception;
            if (gpu && spec.compact()) {
                inspection->layers.hidden.assign(output.memory.hidden.begin(), output.memory.hidden.end());
                inspection->layers.cell.assign(output.memory.cell.begin(), output.memory.cell.end());
            } else if (gpu) {
                const auto cells = network_layout(spec.size).memory_words();
                const auto state = std::span(agent.expanded_memory);
                inspection->layers.hidden.assign(state.begin(), state.begin() + cells);
                inspection->layers.cell.assign(state.begin() + cells, state.end());
            }
            std::ranges::copy(aim_scores, inspection->output.scores.begin() + hold_aim);
            if (use_complex_aim && aim_rate)
                inspection->complex_aim = ComplexAimTrace{complex_aim, *aim_rate};
        }
        if (sample.engaged)
            agent.contact_tick = tick;
        ++stats.decisions[model];
        stats.alignment_decisions += sample.aim_mask && sample.aim_objective == AimObjective::Alignment;
        stats.fourier_aim_decisions += sample.aim_mask && sample.aim_objective == AimObjective::Fourier;
        ++stats.intents[static_cast<unsigned>(agent.choice.intent)];
        if (turn != intent && is_aim_intent(turn))
            ++stats.intents[static_cast<unsigned>(turn)];
    }

    void publish_autonomous(const Sample &sample,const AutonomousOutput &output,
                            std::uint64_t tick,Agent &agent,std::uint64_t model_revision,field::Requests field_decision,
                            SenseRequest request) {
        const auto sweep=field_decision.sweep;
        if(compute->field_policy()) {
            ++stats.field_plans.at(field_decision.plan);
            ++stats.field_skills.at(field_decision.skill);
        }
        const auto &observation=sample.autonomous_observation;
        const unsigned model=sample.input.model;
        const auto [retained,choose_goal]=goal_window(agent,sample);
        AutonomousBehavior behavior;
        const bool learning=faction_mode(sample.faction)==Mode::Learn;
        const bool teacher_executed=learning && sample.autonomous_teaching && sample.autonomous_teaching->execute;
        auto action=spec.typed_clocked()?sample_typed_action(observation,output,learning,choose_goal,retained,random,behavior,options.typed_controls):
            sample_autonomous_action(observation,output,learning,choose_goal,retained,random,behavior);
        if (learning && sample.autonomous_teaching) {
            auto taught=sample.autonomous_teaching->action;
            if (taught.weapon>=autonomous_weapons || !(observation.weapon_mask&(1U<<taught.weapon))) taught.weapon=0;
            taught.triggers &= observation.trigger_mask;
            const auto pointer=[&](unsigned index, unsigned eligible) {
                return index<autonomous_objects && observation.objects[index][AutoPresent]>0 &&
                    observation.objects[index][eligible]>0 ? index : autonomous_none;
            };
            taught.focus_index=pointer(taught.focus_index,AutoFocusEligible);
            taught.goal_index=choose_goal?pointer(taught.goal_index,AutoGoalEligible):retained;
            AutonomousBehavior label;
            if(spec.typed_clocked()) {
                typed_teaching_behavior(observation,taught,choose_goal,label,options.typed_controls);
                // The native executor and the replay must see the same masked buttons,
                // whether the teacher used a legacy intent or a typed request.
                taught.semantic_requests=label.semantic_requests;
                taught.triggers=label.triggers;
                if(taught.weapon && !(typed_action_requests(AutonomousAction{.weapon=taught.weapon})&label.semantic_requests))
                    taught.weapon=0;
                if(observation.self[AutoLookRateLimit]<=0) taught.look={};
            } else {
                const float rate=std::max(.001f,observation.self[AutoLookRateLimit]);
                const std::array values{taught.look.real()/rate,taught.look.imag()/rate,taught.move.real(),taught.move.imag()};
                for (unsigned i=0;i<4;++i) label.controls[i]=std::atanh(std::clamp(values[i],-.98f,.98f));
                label.weapon=taught.weapon;label.triggers=taught.triggers;
                label.focus=taught.focus_index;label.goal=taught.goal_index;label.goal_active=choose_goal;
            }
            AutonomousInput actual;actual.observation=observation;actual.memory=agent.autonomous_memory;actual.model=model;
            const bool executed=sample.autonomous_teaching->execute;
            if(agent.teaching_serial && (agent.teaching_executed!=executed || agent.teaching_model!=model)) {
                if(auto *previous=(agent.teaching_executed?autonomous_demonstrations:autonomous_recovery)[agent.teaching_model].find(agent.teaching_serial)) previous->closed=true;
                agent.teaching_serial=0;
            }
            agent.teaching_model=model;
            agent.teaching_executed=executed;
            auto &examples=(executed?autonomous_demonstrations:autonomous_recovery)[model];
            const auto *previous=examples.find(agent.teaching_serial);
            const bool event=(label.weapon!=0 && (!previous || previous->step.behavior.weapon!=label.weapon)) ||
                (label.triggers & ~(previous?previous->step.behavior.triggers:0U)) ||
                (spec.typed_clocked() && (label.semantic_requests & ~(previous?previous->step.behavior.semantic_requests:0U)));
            agent.teaching_serial=examples.add(actual,label,agent.teaching_serial,tick);
            auto *record=examples.find(agent.teaching_serial);record->step.supervised=1;record->label_event=event;
            if (sample.autonomous_teaching->execute) {
                action=taught;behavior=label;++stats.demonstration_decisions[model];
            } else ++stats.recovery_labels[model];
        } else if(agent.teaching_serial) {
            if(auto *previous=(agent.teaching_executed?autonomous_demonstrations:autonomous_recovery)[agent.teaching_model].find(agent.teaching_serial)) previous->closed=true;
            agent.teaching_serial=0;
        }
        auto &diagnostic=stats.autonomous_controls[learning?0:1][model];
        ++diagnostic.decisions;
        const std::array commands{action.look.real(),action.look.imag(),action.move.real(),action.move.imag()};
        for(unsigned i=0;i<4;++i) {
            diagnostic.policy_mean[i].observe(i%2?output.heads[i/2].imag():output.heads[i/2].real());
            diagnostic.sampled_latent[i].observe(behavior.controls[i]);diagnostic.command[i].observe(commands[i]);
        }
        diagnostic.body_pitch.observe(observation.self[AutoPitch]);
        diagnostic.pitch_limit_decisions+=std::abs(observation.self[AutoPitch])>=1.4f;
        diagnostic.value.observe(output.heads.back().real());
        const bool receipt=spec.typed_clocked()?typed_measurement_known(observation):
            observation.self[AutoOutcomeBegin+autonomous_triggers]>0;
        const auto buttons=spec.typed_clocked()?typed_request_mask(observation):observation.trigger_mask;
        if(spec.typed_clocked()) {
            for(unsigned clock=0;clock<2;++clock) {
                diagnostic.clock_period[clock].observe(output.clock_periods[clock]);
                diagnostic.clock_openness[clock].observe(output.clock_openness[clock]);
            }
            for(unsigned i=0;i<typed_requests;++i) {
                if(buttons&(1U<<i)) {
                    ++diagnostic.semantic_available[i];
                    diagnostic.button_score[i].observe(output.request_logits[i]);
                    diagnostic.button_probability[i].observe(typed_sigmoid(output.request_logits[i]));
                }
                diagnostic.semantic_pressed[i]+=(behavior.semantic_requests&(1U<<i))!=0;
                diagnostic.semantic_accepted[i]+=receipt && (observation.typed.self.accepted&(1U<<i))!=0;
            }
        }
        if(!teacher_executed)
            diagnostic.behavior_log_probability.observe(behavior.log_probability);
        if(!spec.typed_clocked()) ++diagnostic.weapons[action.weapon];
        bool hostile=false,friendly=false;
        for(unsigned row=0;row<autonomous_actor_rows;++row)
            if(observation.objects[row][AutoPresent] && observation.objects[row][AutoVisible]) {
                hostile|=observation.objects[row][AutoRelation]<0;friendly|=observation.objects[row][AutoRelation]>0;
            }
        diagnostic.visible_hostile_decisions+=hostile;diagnostic.visible_friendly_decisions+=friendly;
        diagnostic.receipt_observations+=receipt;
        diagnostic.accepted_weapons+=receipt && observation.self[AutoOutcomeBegin+autonomous_triggers+1]!=0;
        for(unsigned button=0;button<autonomous_triggers;++button) {
            if(buttons&(1U<<button)) {
                ++diagnostic.available[button];diagnostic.pressed[button]+=action.pressed(static_cast<AutonomousTrigger>(button));
                if(!spec.typed_clocked()) {
                    const auto head=output.heads[2+autonomous_weapons+button];
                    diagnostic.button_score[button].observe(std::norm(head));
                    diagnostic.button_probability[button].observe(autonomous_trigger_probability(head));
                }
            }
            diagnostic.accepted[button]+=receipt && observation.self[AutoOutcomeBegin+button]!=0;
        }
        action.focus_id=action.focus_index<autonomous_objects?sample.autonomous_ids[action.focus_index]:0;
        action.goal_id=action.goal_index<autonomous_objects?sample.autonomous_ids[action.goal_index]:0;
        action.goal_changed=action.goal_id!=agent.autonomous_goal;
        const auto usable=[&](unsigned index) { return index<autonomous_objects && observation.objects[index][AutoPresent]>0 &&
            observation.objects[index][AutoUseEligible]>0; };
        // The selected pointer supplies the use identity; the world validates
        // admission, reach, occupancy and edge-trigger behavior.
        action.use_id=usable(action.focus_index)?action.focus_id:usable(action.goal_index)?action.goal_id:0;
        if(choose_goal) agent.autonomous_goal_age=0;
        ++agent.autonomous_goal_age;agent.autonomous_goal=action.goal_id;
        Credit credit;
        if(learning && !teacher_executed) {
            const auto previous=agent.choice.credit && !agent.choice.credit.rotation()?agent.choice.credit.serial:0;
            AutonomousInput actual;actual.observation=observation;actual.memory=agent.autonomous_memory;actual.model=model;
            credit={autonomous_replay[model].add(actual,behavior,previous,tick),model,identity};credit.source=sample.actor;
        }
        agent.choice={};agent.choice.intent=static_cast<Intent>(std::min(action.weapon,actions-1));
        // Native outcome attribution also applies to Frozen/teacher commands.
        // An empty serial/learner remains ineligible for reinforcement rewards.
        credit.source=sample.actor;credit.model=model;
        agent.choice.contacts=sample.contacts;agent.choice.credit=credit;agent.choice.tick=tick;
        agent.choice.focus=action.focus_id;agent.choice.autonomous=action;
        agent.choice.consult_team=compute->field_policy() && field_decision.consult_team &&
            observation.self[field::CanConsult]>0;
        agent.sense=request;
        if(request.kind!=SenseKind::None)++stats.sense_requests[static_cast<unsigned>(request.kind)];
        if(sweep!=field::Sweep::None) {
            auto &sight=agent.choice.perception.emplace();
            const auto &attention=field_decision.attention;
            const auto volume=field::volume(sweep,attention);
            sight.search=encode_search_volume(volume);
            sight.contacts=sample.sense_contacts;
            for(unsigned i=0;i<autonomous_actor_rows;++i)if(attention.release_rows&(1U<<i)) {
                const auto id=sample.autonomous_ids[i];
                if(id==action.focus_id || id==action.goal_id || id==request.target)continue;
                const auto slot=std::ranges::find(sight.contacts,id);
                if(slot!=sight.contacts.end())sight.release_mask|=1U<<(slot-sight.contacts.begin());
            }
            stats.field_release_requests+=std::popcount(sight.release_mask);
            stats.field_steered+=std::abs(std::arg(volume.direction))>.1;
            stats.field_radius_total+=volume.max_radius;
            stats.field_arc_total+=2*volume.far_half_width;
            ++stats.field_sweeps[static_cast<unsigned>(sweep)];
        }
        if(sample.engaged) agent.contact_tick=tick;
        ++stats.decisions[model];++stats.intents[static_cast<unsigned>(agent.choice.intent)];
        stats.focus_selections+=action.focus_id!=0;
        if(sample.actor==inspected_actor) {
            inspection.emplace();inspection->input=sample.input;inspection->tick=tick;inspection->revision=model_revision;
            inspection->gpu=!compute->field_policy();inspection->current_target=sample.contacts.enemy;inspection->next_target=action.focus_id;
            inspection->mask=observation.weapon_mask;inspection->action=action.weapon;
            inspection->request=request;
            inspection->field_decision=field_decision;
            inspection->contacts=sample.sense_contacts;
            inspection->perception=agent.choice.perception;
            inspection->layers.components=2;
            const unsigned cells=spec.typed_clocked()?typed_state_cells:autonomous_memory;
            if(compute->field_policy()) {
                for(unsigned stage=0;stage<3;++stage) {
                    const auto first=output.memory.begin()+32*stage;
                    auto &l=inspection->layers;
                    l.hidden.insert(l.hidden.end(),first,first+16);
                    l.cell.insert(l.cell.end(),first+16,first+32);
                }
            } else {
                inspection->layers.hidden.assign(output.memory.begin(),output.memory.begin()+2*cells);
                inspection->layers.cell.assign(output.memory.begin()+2*cells,output.memory.begin()+4*cells);
            }
            inspection->autonomous=std::make_shared<AutonomousTrace>(observation,action,output,behavior,sample.autonomous_ids,
                                                                     agent.autonomous_memory,teacher_executed);
        }
        agent.autonomous_memory=output.memory;
    }

    void poll_autonomous_inference(std::uint64_t tick,bool immediate=false) {
        if(!inference_busy || !compute) return;
        auto result=read_compute([&]{return compute->read_autonomous_inference(autonomous_outputs);},immediate);
        if(result==Poll::Busy) return;
        inference_busy=false;
        if(result==Poll::Ready && spec.typed_clocked() &&
           std::ranges::any_of(autonomous_outputs,[](const auto &out){return !out.typed_clocked || !finite_typed_output(out);}))
            result=Poll::Failed;
        const auto queries=compute->field_requests();
        std::vector<SenseRequest> requests;
        if(result==Poll::Ready && compute->field_policy()) {
            if(queries.size()!=pending.size()) result=Poll::Failed;
            else {
                requests.reserve(queries.size());
                for(unsigned i=0;i<queries.size();++i) {
                    const auto request=field_request(pending[i].sample,queries[i]);
                    if(!request) {result=Poll::Failed;break;}
                    requests.push_back(*request);
                }
            }
        }
        if(result==Poll::Ready && mode!=Mode::Off && tick<=batch_tick+decision_ticks) {
            if(compute->field_policy()) stats.cpu_inferences+=pending.size();
            else stats.gpu_inferences+=pending.size();
            for(unsigned i=0;i<pending.size();++i) {
                const auto &item=pending[i];const auto found=agents.find(item.sample.actor);
                if(found!=agents.end() && found->second.lifetime==item.lifetime)
                    publish_autonomous(item.sample,autonomous_outputs[i],tick,found->second,item.model_revision,
                                       compute->field_policy()?queries[i]:field::Requests{},
                                       compute->field_policy()?requests[i]:SenseRequest{});
            }
        } else {
            stats.missed+=pending.size();
            if(result==Poll::Failed) {
                if(options.external_typed_inference_only) throw std::runtime_error("External Typed inference failed; fallback forbidden");
                status="Autonomous GPU inference failed; last controls retained";compute.reset();
            }
        }
        pending.clear();
    }

    void tick_autonomous(std::uint64_t tick,std::span<const Sample> samples) {
        diagnostic_tick=tick;
        poll_autonomous_inference(tick);poll_training();
        if(mode==Mode::Off) return;
        if(options.external_typed_inference_only && !compute) throw std::runtime_error("External Typed inference backend is unavailable; CPU fallback forbidden");
        if(inference_busy || !compute) { stats.missed+=samples.size();return; }
        autonomous_inputs.clear();pending.clear();
        std::array<ModelBank,inference_banks> banks{};
        for(const auto &sample:samples) {
            if(faction_mode(sample.faction)==Mode::Off) continue;
            // Validate the local role before adding the bank offset. A bad role
            // must not alias the first class of the next faction's snapshot.
            if(sample.input.model>=classes || (spec.typed_clocked() &&
               !valid_typed_sample(sample,faction_mode(sample.faction)==Mode::Learn))) {
                if(options.external_typed_inference_only) throw std::invalid_argument("Invalid external Typed sample");
                ++stats.missed;status="Invalid autonomous observation or label; last controls retained";
                continue;
            }
            auto &agent=agents[sample.actor];if(!agent.lifetime) agent.lifetime=++lifetime;
            const auto [bank,model_revision]=model_bank(sample.faction);
            const unsigned index=model_revision==revision?0:1+static_cast<unsigned>(sample.faction);
            banks[index]=options.external_typed_inference_only
                ? ModelBank{nullptr,model_revision,nullptr,true}:ModelBank{nullptr,model_revision,&bank};
            AutonomousInput input;input.observation=sample.autonomous_observation;input.memory=agent.autonomous_memory;
            if(compute->field_policy())input.observation.self[field::GoalReady]=goal_window(agent,sample).active;
            input.model=sample.input.model+index*classes;
            autonomous_inputs.push_back(std::move(input));pending.push_back({sample,agent.lifetime,model_revision});
        }
        if(!autonomous_inputs.empty()) {
            autonomous_outputs.assign(autonomous_inputs.size(),{});
            inference_busy=compute->submit_autonomous_inference(banks,autonomous_inputs);batch_tick=tick;
            if(!inference_busy && options.external_typed_inference_only) throw std::runtime_error("External Typed inference submission failed");
            if(!inference_busy) { stats.missed+=pending.size();pending.clear();status="Autonomous GPU submission failed; last controls retained"; }
            else if(fast_forward || compute->field_policy()) poll_autonomous_inference(tick,true);
        }
        if(!options.external_typed_inference_only) schedule_training(tick);
    }

    void infer_cpu(const Sample &sample, std::uint64_t tick, Agent &agent) {
        ++stats.cpu_inferences;
        const auto [bank, model_revision] = model_bank(sample.faction);
        if (spec.compact() && sample.actor != inspected_actor) {
            publish(sample, infer(bank.compact()[sample.input.model], sample.input), tick, agent, nullptr);
            return;
        }
        std::optional<LayerCapture> capture;
        if (sample.actor == inspected_actor)
            capture.emplace(NetworkTrace{}, model_revision);
        auto memory = sample.input.memory;
        std::span<float> hidden = memory.hidden, cell = memory.cell;
        if (!spec.compact()) {
            const auto cells = network_layout(spec.size).memory_width;
            agent.expanded_memory.resize(2 * cells);
            const std::span state(agent.expanded_memory);
            hidden = state.first(cells);
            cell = state.last(cells);
        }
        const auto weights = bank[sample.input.model].first(network_layout(spec.size).parameters);
        const auto output = infer_cpu_network(spec.size, weights, sample.input, hidden, cell, capture ? &capture->layers : nullptr);
        publish(sample, output, tick, agent, capture ? &*capture : nullptr);
    }

    unsigned expanded_output_words() const {
        return network_layout(spec.size).output_words();
    }

    NetworkOutput unpack_expanded(unsigned index, Agent &agent, ComplexAimOutput &complex_aim) const {
        const auto &layout = network_layout(spec.size);
        const unsigned cells = layout.memory_words();
        auto from = expanded_outputs.begin() + index * expanded_output_words();
        NetworkOutput output{};
        std::copy_n(from, score_count, output.scores.begin());
        from += score_count;
        agent.expanded_memory.assign(from, from + 2 * cells);
        from += 2 * cells;
        std::copy_n(from, sense_actions, output.sense_scores.begin());
        std::copy_n(from + sense_actions, focus_actions, output.focus_scores.begin());
        if (layout.complex_aim) {
            const auto steering = from + sense_actions + focus_actions;
            for (unsigned head = 0; head < complex_aim.size(); ++head)
                complex_aim[head] = {steering[2 * head], steering[2 * head + 1]};
        }
        const auto perception = expanded_outputs.begin() + index * expanded_output_words() + layout.perception_output();
        std::copy_n(perception, search_values, output.search.begin());
        std::copy_n(perception + search_values, observed_contact_count, output.retention.begin());
        return output;
    }

    unsigned capture_expanded_trace() {
        expanded_trace.clear();
        if (!spec.gpu_required() || !inspected_actor)
            return no_inference_trace;
        const auto selected = std::ranges::find_if(pending, [&](const auto &item) { return item.sample.actor == inspected_actor; });
        if (selected == pending.end())
            return no_inference_trace;
        const auto &layout = network_layout(spec.size);
        const auto cells = layout.memory_words();
        const auto &state = agents.at(inspected_actor).expanded_memory;
        auto &capture = submitted_layers.emplace(NetworkTrace{}, model_bank(selected->sample.faction).second);
        capture.layers.components = layout.components();
        capture.layers.previous_hidden.assign(state.begin(), state.begin() + cells);
        capture.layers.previous_cell.assign(state.begin() + cells, state.end());
        expanded_trace.resize(layout.trace_values() * layout.components());
        return static_cast<unsigned>(selected - pending.begin());
    }

    void unpack_expanded_trace(NetworkTrace &trace) const {
        const auto &layout = network_layout(spec.size);
        auto next = expanded_trace.begin();
        const auto unpack = [&](auto &field, unsigned values) {
            const auto end = next + values * layout.components();
            field.assign(next, end);
            next = end;
        };
        unpack(trace.dense_input, layout.encoded_features);
        unpack(trace.encoded, layout.width);
        unpack(trace.decision, layout.width);
        unpack(trace.input_gate, layout.memory_width);
        unpack(trace.forget_gate, layout.memory_width);
        unpack(trace.candidate, layout.memory_width);
        unpack(trace.output_gate, layout.memory_width);
        unpack(trace.residual, layout.residual_width);
    }

    void poll_inference(std::uint64_t tick, bool immediate = false) {
        if (!inference_busy)
            return;
        const auto result = read_compute([&] {
            return spec.compact() ? compute->read_inference(std::span(outputs).first(pending.size()))
                                  : compute->read_expanded_inference(expanded_outputs, expanded_trace);
        }, immediate);
        const bool timely = mode != Mode::Off && tick == batch_tick + (immediate ? 0 : 1);
        if (result == Poll::Ready && (spec.compact() || timely))
            stats.gpu_inferences += pending.size();
        if (timely) {
            if (result != Poll::Ready)
                stats.missed += pending.size();
            else if (spec.gpu_required() && submitted_layers)
                unpack_expanded_trace(submitted_layers->layers);
            for (unsigned i = 0; i < pending.size(); ++i) {
                const auto &item = pending[i];
                if (auto agent = agents.find(item.sample.actor); agent != agents.end() &&
                    agent->second.lifetime == item.lifetime) {
                    if (result == Poll::Ready) {
                        ComplexAimOutput complex_aim{};
                        const auto output = spec.compact() ? outputs[i] : unpack_expanded(i, agent->second, complex_aim);
                        publish(item.sample, output, tick, agent->second,
                                item.sample.actor == inspected_actor && submitted_layers ? &*submitted_layers : nullptr,
                                true, complex_aim);
                    } else if (!spec.gpu_required()) {
                        infer_cpu(item.sample, tick, agent->second);
                    }
                }
            }
        }
        if (result == Poll::Busy && !immediate)
            return;
        inference_busy = false;
        submitted_layers.reset();
        if (result != Poll::Ready) {
            compute.reset();
            if (training_on_gpu)
                training_busy = training_on_gpu = false;
        }
        pending.clear();
    }

    void apply_expanded_training(std::span<const float> candidate, std::vector<float> &average, bool finite) {
        if (!finite) {
            if (training_generation == generation && mode == Mode::Learn)
                ++stats.rejected_updates;
        } else if (accept_training(candidate) && grokfast_enabled()) {
            expanded_averages[training_model].swap(average);
            if (spec.shared)
                last_shared_average = training_model;
        }
    }

    void poll_training(bool wait = false) {
        if (!training_busy)
            return;
        if(spec.autonomous()) {
            auto &diagnostic=stats.autonomous_batches[training_model];
            const auto complete=[&](bool accepted,unsigned rejection) {
                diagnostic.completed=true;diagnostic.accepted=accepted;diagnostic.rejection=rejection;
                diagnostic.completed_tick=diagnostic_tick;
                diagnostic.wall_seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-training_started_at).count();
                stats.autonomous_completed_batches[training_model]=diagnostic;
            };
            if(!compute) { training_busy=training_on_gpu=false;++stats.rejected_updates;complete(false,2);return; }
            const auto result=read_compute([&]{return compute->read_autonomous_training(expanded_gpu_candidate);},wait);
            if(result==Poll::Busy) return;
            training_busy=false;
            if(result==Poll::Ready) {
                const bool accepted=accept_training(expanded_gpu_candidate);
                diagnostic.gpu=compute->autonomous_training_diagnostics();
                complete(accepted,accepted?0:3);
                if(accepted) {
                    compute->commit_autonomous_update(revision);
                    if(diagnostic.demonstration) ++stats.demonstration_updates[training_model];
                    if(diagnostic.supervised_source) ++supervised_updates[training_model][diagnostic.supervised_source-1];
                }
            } else { ++stats.rejected_updates;status="Autonomous GPU replay failed";complete(false,2); }
            training_on_gpu=false;return;
        }
        if (expanded_training.valid()) {
            if (expanded_training.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return;
            training_busy = false;
            auto update = expanded_training.get();
            apply_expanded_training(update.candidate, update.average, update.finite);
            return;
        }
        if (!spec.compact() && training_on_gpu) {
            const auto result = read_compute([&] {
                return compute->read_expanded_training(expanded_gpu_candidate, {});
            }, wait);
            if (result == Poll::Busy && !wait)
                return;
            training_busy = false;
            if (result == Poll::Ready) {
                if (accept_training(expanded_gpu_candidate))
                    compute->commit_expanded_update(revision);
            } else {
                compute.reset();
                inference_busy = false;
                submitted_layers.reset();
                pending.clear();
            }
            training_on_gpu = false;
            return;
        }
        if (filtered_training.valid()) {
            if (filtered_training.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return;
            auto update = filtered_training.get();
            training_busy = false;
            if (!update->finite) {
                if (training_generation == generation && mode == Mode::Learn)
                    ++stats.rejected_updates;
            } else if (accept_training(update->scratch.candidate)) {
                (*gradient_averages)[training_model] = std::move(update->average);
            }
            return;
        }
        Weights candidate;
        if (training_on_gpu) {
            const auto result = gpu_average ? compute->read_grokfast_training(candidate, *gpu_average)
                                            : compute->read_training(candidate);
            if (result == Poll::Busy)
                return;
            if (result == Poll::Failed) {
                compute.reset();
                inference_busy = training_busy = training_on_gpu = false;
                pending.clear();
                return;
            }
        } else {
            if (cpu_training.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return;
            candidate = cpu_training.get();
        }
        training_busy = false;
        if (training_on_gpu && gpu_average) {
            if (!std::ranges::all_of(*gpu_average, [](float value) { return std::isfinite(value); })) {
                if (training_generation == generation && mode == Mode::Learn)
                    ++stats.rejected_updates;
                return;
            }
            if (accept_training(candidate))
                (*gradient_averages)[training_model] = *gpu_average;
        } else {
            accept_training(candidate);
        }
    }

    bool accept_training(std::span<const float> candidate) {
        if (training_generation != generation || mode != Mode::Learn)
            return false;
        if (!valid_model_weights(candidate,spec)) {
            ++stats.rejected_updates;
            return false;
        }
        auto updated = online[training_model];
        if (spec.shared && !spec.gpu_required())
            apply_shared_update(updated, candidate);
        else
            std::ranges::copy(candidate, updated.begin());
        if (spec.shared)
            publish_shared_weights(online, training_model, spec.size);
        progress.trained |= 1ULL << training_model;
        auto &count = progress.updates[training_model];
        if (count != std::numeric_limits<std::uint64_t>::max())
            ++count;
        if (++stats.updates[training_model] % 16 == 0) {
            if (spec.shared)
                copy_class_parameters(updated, target[training_model], spec.size);
            else
                std::ranges::copy(updated, target[training_model].begin());
        }
        if (spec.shared && (stats.cpu_updates + stats.gpu_updates + 1) % (16 * classes) == 0) {
            copy_shared_parameters(updated, target[training_model], spec.size);
            publish_shared_weights(target, training_model, spec.size);
        }
        ++revision;
        ++(training_on_gpu ? stats.gpu_updates : stats.cpu_updates);
        return true;
    }

    std::shared_ptr<CpuTrainingWorkers> cpu_workers() {
        if (!fast_forward || (options.trial && spec.compact()))
            return {};
        if (!training_workers)
            training_workers = std::make_shared<CpuTrainingWorkers>();
        return training_workers;
    }

    void train_expanded(unsigned model, std::unique_ptr<std::array<Sequence, training_batch>> batch) {
        const bool grokfast = grokfast_enabled();
        const float scale = spec.learning_rate_scale() * (options.trial == TrainingTrial::HigherRate ? 1.f + grokfast_gain : 1.f);
        if (compute && compute->submit_expanded_training(online[model], target[model], *batch, scale, grokfast, {},
                                                         model, spec.shared, revision)) {
            expanded_gpu_candidate.resize(spec.parameters_per_class());
            training_busy = training_on_gpu = true;
            if (!options.trial && !fast_forward)
                return;
            poll_training(true);
            if (compute)
                return;
        }
        if (spec.gpu_required()) {
            ++stats.rejected_updates;
            return;
        }
        auto average = expanded_averages[model];
        if (last_shared_average && *last_shared_average != model) {
            average.resize(spec.parameters_per_class());
            copy_shared_parameters(expanded_averages[*last_shared_average], average);
        }
        const auto calculate = [size = spec.size, grokfast, scale, workers = cpu_workers()](
            std::span<const float> online, std::span<const float> target, std::span<const Sequence> batch,
            std::vector<float> average) {
            std::vector<float> gradient(online.size()), candidate(online.size());
            const bool finite = train_cpu_network(size, online, target, batch, gradient, candidate, scale,
                                                  grokfast ? &average : nullptr, workers.get());
            return ExpandedUpdate{std::move(candidate), std::move(average), finite};
        };
        if (options.trial) {
            auto update = calculate(online[model], target[model], *batch, std::move(average));
            apply_expanded_training(update.candidate, update.average, update.finite);
            return;
        }
        const auto copy = [](std::span<const float> weights) {
            return std::vector<float>(weights.begin(), weights.end());
        };
        expanded_training = std::async(std::launch::async,
            [online = copy(online[model]), target = copy(target[model]),
             average = std::move(average), batch = std::move(batch), calculate]() mutable {
                return calculate(online, target, *batch, std::move(average));
            });
        training_busy = true;
    }

    [[gnu::noinline]] void schedule_autonomous_training(std::uint64_t tick) {
        if(mode!=Mode::Learn || training_busy || !compute || (last_training_tick && tick-last_training_tick<30)) return;
        for(unsigned n=0;n<classes;++n) {
            const unsigned model=(next_model+n)%classes;
            if(options.accepted_updates_per_class_limit && stats.updates[model]>=options.accepted_updates_per_class_limit) continue;
            auto &pool=autonomous_replay[model];
            const bool paired_sampling=spec.typed_clocked() && options.supervised_sampling==SupervisedReplaySampling::PairedTrajectories;
            std::vector<AutonomousSequence> batches(paired_sampling?2:1);auto *batch=&batches.front();
            bool found=false,archived=false;unsigned sequence_count=1,learn_length=autonomous_learn_steps,paired_axis=0;
            unsigned paired_attempts=0,paired_fallbacks=0;
            std::array<std::uint64_t,2> selected_sequences{};
            AutonomousReplay *examples=nullptr;unsigned supervised_source=0,steering_bucket=0;std::uint64_t selected=0;
            const unsigned period=demonstration_periods[model];
            const bool demonstration=(autonomous_demonstrations[model].newest || autonomous_recovery[model].newest) &&
                (!pool.newest || stats.updates[model]%period==0);
            if(demonstration) {
                const auto &counts=supervised_updates[model];
                const unsigned preferred=counts[0]<=counts[1]?0:1;
                for(unsigned attempt=0;!found && attempt<2;++attempt) {
                    const unsigned source=(preferred+attempt)%2;
                    examples=source?&autonomous_recovery[model]:&autonomous_demonstrations[model];
                    const unsigned phase=counts[source]%8;
                    const unsigned bucket=spec.typed_clocked() && options.supervised_sampling==SupervisedReplaySampling::SteeringCoverage && phase%2?
                        phase/2+1:0;
                    if(spec.typed_clocked() && options.supervised_sampling==SupervisedReplaySampling::PairedTrajectories && phase%2) {
                        const unsigned axis=(phase/2)%2;
                        ++paired_attempts;
                        found=examples->sample_pair(random,std::span(batches).first<2>(),selected_sequences,axis);
                        if(found) {sequence_count=2;learn_length=16;paired_axis=axis+1;selected=selected_sequences[0];}
                        else ++paired_fallbacks;
                    }
                    // Missing independent opposite trajectories retain the
                    // original event/bow sequence, never an unpaired anchor.
                    if(!found) found=examples->sample_labels(random,*batch,selected,bucket,steering_bucket,options.steering_followup_decisions);
                    if(found) supervised_source=source+1;
                }
            }
            if(!found && demonstration) {
                // Do not materialize a whole (~0.85 MiB) sequence on the
                // Windows caller's stack merely to clear this heap batch.
                for(auto &step:batch->steps) step={};
                batch->initial_memory.fill(0.f);batch->first_tick=batch->last_tick=0;
            }
            const auto &objectives=autonomous_objectives[model];
            if(!found && !objectives.empty() && (stats.updates[model]%4==3 || pool.newest<32)) {
                const unsigned start=random()%objectives.size();auto it=objectives.begin();std::advance(it,start);
                for(unsigned attempt=0;attempt<objectives.size();++attempt) {
                    if(it==objectives.end()) it=objectives.begin();
                    if(it->second.closed && it->second.step.reward!=0) {
                        batch->initial_memory=it->second.memory;batch->steps[autonomous_burn_in]=it->second.step;
                        batch->first_tick=batch->last_tick=it->second.observed_tick;found=archived=true;break;
                    }
                    ++it;
                }
            }
            const auto eligible=std::min<std::uint64_t>(pool.newest,AutonomousReplay::capacity);
            for(unsigned attempt=0;!found && eligible && attempt<32;++attempt)
                found=pool.sequence(pool.newest-random()%eligible,*batch);
            if(!found) continue;
            training_model=model;training_generation=generation;next_model=(model+1)%classes;last_training_tick=tick;
            auto &diagnostic=stats.autonomous_batches[model];const auto serial=diagnostic.sequence+1;
            diagnostic={};diagnostic.sequence=serial;diagnostic.scheduled_tick=tick;
            diagnostic.first_tick=batch->first_tick;diagnostic.last_tick=batch->last_tick;
            diagnostic.sequence_count=sequence_count;diagnostic.paired_axis=paired_axis;
            diagnostic.paired_attempts=paired_attempts;diagnostic.paired_fallbacks=paired_fallbacks;
            diagnostic.replay_records=eligible;diagnostic.newest_serial=pool.newest;
            for(unsigned sequence=0;sequence<sequence_count;++sequence) {
              const auto &part=batches[sequence];
              diagnostic.first_tick=std::min(diagnostic.first_tick,part.first_tick);
              diagnostic.last_tick=std::max(diagnostic.last_tick,part.last_tick);
              for(unsigned i=0;i<autonomous_burn_in+learn_length;++i) if(part.steps[i].active) {
                if(i<autonomous_burn_in) ++diagnostic.burn_in_steps;
                else {
                    ++diagnostic.learning_steps;
                    ++diagnostic.sequence_learning_steps[sequence];
                    for(unsigned axis=0;axis<2;++axis)
                        diagnostic.sequence_mean_look_targets[sequence][axis]+=part.steps[i].behavior.controls[axis];
                    if(!part.steps[i].supervised) {
                        diagnostic.rewards.observe(part.steps[i].reward);
                        diagnostic.behavior_log_probability.observe(part.steps[i].behavior.log_probability);
                    }
                }
              }
              for(auto &mean:diagnostic.sequence_mean_look_targets[sequence])
                  mean/=std::max(1U,diagnostic.sequence_learning_steps[sequence]);
            }
            diagnostic.archived=archived;
            diagnostic.demonstration=std::ranges::any_of(batch->steps,[](const auto &step){return step.active && step.supervised;});
            if(diagnostic.demonstration) {
                diagnostic.supervised_source=supervised_source;
                diagnostic.steering_bucket=steering_bucket;
                diagnostic.replay_records=std::min<std::uint64_t>(examples->newest,AutonomousReplay::capacity);
                diagnostic.newest_serial=examples->newest;
                selected_sequences[0]=selected;
                for(unsigned sequence=0;sequence<sequence_count;++sequence) {
                  for(unsigned i=autonomous_burn_in;i<autonomous_burn_in+learn_length;++i) {
                    const auto &step=batches[sequence].steps[i];if(!step.active) continue;
                    ++diagnostic.weapon_labels[step.behavior.weapon];
                    for(unsigned button=0;button<autonomous_triggers;++button)
                        diagnostic.trigger_labels[button]+=(step.behavior.triggers&(1U<<button))!=0;
                    for(unsigned bucket=0;bucket<4;++bucket)
                        diagnostic.steering_labels[bucket]+=(bucket%2?1.f:-1.f)*step.behavior.controls[bucket/2]>=supervised_steering_threshold;
                  }
                  if(auto *record=examples->find(selected_sequences[sequence])) {
                    diagnostic.sequence_chain_ids[sequence]=record->chain_id;
                    for(unsigned i=0;i<learn_length && record;++i,record=examples->find(record->previous)) {
                        diagnostic.label_events+=record->label_event;
                        diagnostic.early_supervised_steps+=record->chain_decision<10;
                    }
                  }
                }
            }
            diagnostic.executed_records=std::min<std::uint64_t>(autonomous_demonstrations[model].newest,AutonomousReplay::capacity);
            diagnostic.recovery_records=std::min<std::uint64_t>(autonomous_recovery[model].newest,AutonomousReplay::capacity);
            training_started_at=std::chrono::steady_clock::now();
            expanded_gpu_candidate.resize(spec.parameters_per_class());
            training_on_gpu=compute->submit_autonomous_training_batch(online[model],
                std::span<const AutonomousSequence>(batches).first(sequence_count),model,revision);
            training_busy=training_on_gpu;
            if(!training_busy) {
                ++stats.rejected_updates;diagnostic.completed=true;diagnostic.completed_tick=tick;diagnostic.rejection=1;
                stats.autonomous_completed_batches[model]=diagnostic;
            }
            return;
        }
    }

    void schedule_training(std::uint64_t tick) {
        if(spec.autonomous()) { schedule_autonomous_training(tick);return; }
        if (mode != Mode::Learn || training_busy || (last_training_tick && tick - last_training_tick < 6))
            return;
        for (unsigned n = 0; n < classes; ++n) {
            const unsigned model = (next_model + n) % classes;
            auto &pool = replay[model];
            auto &objectives = objective_replay[model];
            if (pool.newest < 12 && objective_serial[model] < 8)
                continue;
            auto batch = std::make_unique<std::array<Sequence, training_batch>>();
            unsigned count = 0;
            // A draw or release occupies one decision in a long aim sequence.
            // Give each kind of commit its own quota so turns and cooldown
            // waits do not dominate all practice batches.
            for (const auto &commits : pool.practice_commits) {
                const auto available = std::min<std::uint64_t>(commits.count, commits.serials.size());
                for (unsigned attempt = 0, used = 0; available && attempt < 12 && used < 2; ++attempt) {
                    const auto serial = commits.serials[(commits.count - 1 - random() % available) % commits.serials.size()];
                    if (pool.sequence(serial, (*batch)[count])) {
                        ++count;
                        ++used;
                    }
                }
            }
            const auto eligible = std::min<std::uint64_t>(pool.newest, replay_size);
            for (unsigned attempt = 0; eligible && attempt < 32 && count < batch->size(); ++attempt)
                if (pool.sequence(pool.newest - random() % eligible, (*batch)[count]))
                    ++count;
            if (!objectives.empty()) {
                const auto available = std::min<std::uint64_t>(objective_serial[model], objectives.size());
                const unsigned quota = count >= batch->size() ? 2 : static_cast<unsigned>(batch->size()) - count;
                for (unsigned attempt = 0, added = 0; attempt < 48 && added < quota; ++attempt) {
                    const auto serial = objective_serial[model] - random() % available;
                    const auto &record = objectives[serial % objectives.size()];
                    if (!record.closed)
                        continue;
                    auto &example = (*batch)[count < batch->size() ? count++ : batch->size() - 1 - added];
                    example = {};
                    example[burn_in] = record.step;
                    ++added;
                }
            }
            if (count < batch->size())
                continue;
            training_model = model;
            next_model = (model + 1) % classes;
            training_generation = generation;
            last_training_tick = tick;
            if (!spec.compact()) {
                try {
                    train_expanded(model, std::move(batch));
                } catch (const std::system_error &) {
                    ++stats.rejected_updates;
                }
                break;
            }
            const auto &online = this->online.compact();
            const auto &target = this->target.compact();
            auto *average = gradient_averages ? &(*gradient_averages)[model] : nullptr;
            if (trial_scratch) {
                // Commit on this tick so CPU scheduling cannot change the training budget.
                const float scale = options.trial == TrainingTrial::HigherRate ? 1.f + grokfast_gain : 1.f;
                if (train_cpu_batch(online[model], target[model], *batch, *trial_scratch, scale, average))
                    accept_training(trial_scratch->candidate);
                else
                    ++stats.rejected_updates;
                break;
            }
            training_on_gpu = compute && (average
                ? compute->submit_grokfast_training(online[model], target[model], *batch,
                                                   average->has_value() ? &average->value() : nullptr)
                : compute->submit_training(online[model], target[model], *batch));
            if (!training_on_gpu) {
                auto weights = std::make_unique<std::array<Weights, 2>>();
                (*weights)[0] = online[model];
                (*weights)[1] = target[model];
                try {
                    auto workers = cpu_workers();
                    if (average) {
                        auto update = std::make_unique<FilteredUpdate>();
                        update->average = *average;
                        filtered_training = std::async(std::launch::async,
                            [weights = std::move(weights), batch = std::move(batch), update = std::move(update),
                             workers = std::move(workers)]() mutable {
                                update->finite = train_cpu_batch((*weights)[0], (*weights)[1], *batch,
                                                                 update->scratch, 1.f, &update->average, workers.get());
                                return std::move(update);
                            });
                    } else {
                        cpu_training = std::async(std::launch::async,
                            [weights = std::move(weights), batch = std::move(batch), workers = std::move(workers)] {
                                return train((*weights)[0], (*weights)[1], *batch, workers.get());
                            });
                    }
                } catch (const std::system_error &) {
                    ++stats.rejected_updates;
                    return;
                }
            }
            training_busy = true;
            break;
        }
    }
};

Learner::Learner(Profiles profiles, std::filesystem::path checkpoint, std::unique_ptr<Compute> compute,
                 LearnerOptions options)
    : impl_(std::make_unique<Impl>(std::move(profiles), std::move(checkpoint), std::move(compute), options)) {}
Learner::~Learner() = default;

void Learner::prepare_training() {
    if(impl_->options.external_typed_inference_only) throw std::logic_error("External Typed inference cannot prepare training");
    if (impl_->compute)
        impl_->compute->prepare_training();
}

void Learner::mode(Mode mode) {
    auto &me = *impl_;
    if(me.options.external_typed_inference_only && mode==Mode::Learn) throw std::logic_error("External Typed inference cannot Learn");
    if (mode != me.mode || me.factions) {
        end_world();
        ++me.generation;
        me.factions.reset();
        me.frozen.fill({});
        me.mode = mode;
    }
}

Mode Learner::mode() const { return impl_->mode; }
Mode Learner::mode(int faction) const { return impl_->faction_mode(faction); }
bool Learner::independent_aim() const { return impl_->spec.autonomous() || impl_->options.independent_aim; }
bool Learner::autonomous() const { return impl_->spec.autonomous(); }
bool Learner::field_policy() const { return impl_->compute && impl_->compute->field_policy(); }
bool Learner::observes_neutrals() const { return true; }
bool Learner::senses_terrain() const {
    // External Field queries use the typed observation and request adapter.
    // The asynchronous route queue checks this capability again on later
    // ticks, when the legacy layout alone cannot describe that adapter.
    return field_policy() || network_layout(impl_->spec.size).terrain_sensing;
}
AimObjective Learner::aim_objective(bool ranged) const {
    if(impl_->spec.autonomous()) return AimObjective::Combat;
    if (network_layout(impl_->spec.size).complex_aim)
        return impl_->options.aim_objective.value_or(AimObjective::Complex);
    const auto ranged_objective = impl_->spec.fourier_aim ? AimObjective::Fourier : AimObjective::Fixed;
    return impl_->options.aim_objective.value_or(ranged ? ranged_objective : AimObjective::Alignment);
}

void Learner::configure_factions(const FactionModes &modes, bool fresh_world) {
    auto &me = *impl_;
    if(me.options.external_typed_inference_only && std::ranges::find(modes,Mode::Learn)!=modes.end())
        throw std::logic_error("External Typed inference cannot configure a Learn faction");
    if (fresh_world) {
        end_world();
        me.frozen.fill({});
    }
    const auto mode = *std::ranges::max_element(modes);
    if (mode != me.mode)
        ++me.generation;
    me.mode = mode;
    me.factions = modes;
    std::shared_ptr<const FrozenModels> snapshot;
    for (unsigned faction = 0; faction < modes.size(); ++faction) {
        auto &bank = me.frozen[faction];
        if (modes[faction] != Mode::Frozen || me.options.external_typed_inference_only)
            bank.reset();
        else if (!bank) {
            if (!snapshot)
                snapshot = std::make_shared<FrozenModels>(me.online, me.revision);
            bank = snapshot;
        }
    }
}

const Profile *Learner::profile(std::string_view base, unsigned &model) const {
    const auto &profiles = impl_->profiles;
    for (model = 0; model < profiles.size(); ++model)
        if (profiles[model].base == base && (!impl_->compute || impl_->compute->supports_role(model)))
            return &profiles[model];
    return nullptr;
}

const Choice *Learner::choice(std::uint64_t ref, std::uint64_t tick) const {
    const auto *choice = last_choice(ref);
    if(impl_->spec.autonomous()) return choice;
    return choice && tick - choice->tick < decision_ticks ? choice : nullptr;
}

const Choice *Learner::last_choice(std::uint64_t ref) const {
    const auto it = impl_->agents.find(ref);
    return it != impl_->agents.end() && it->second.choice.tick ? &it->second.choice : nullptr;
}

void Learner::inspect_actor(std::uint64_t ref) {
    auto &me = *impl_;
    if(ref && me.options.external_typed_inference_only && !field_policy()) throw std::logic_error("External Typed inference has no local coefficient inspection");
    if (ref == me.inspected_actor)
        return;
    me.inspected_actor = ref;
    me.inspection.reset();
    me.submitted_layers.reset();
}

const DecisionTrace *Learner::inspection() const {
    if(impl_->options.external_typed_inference_only && !field_policy()) throw std::logic_error("External Typed inference has no local coefficient inspection");
    return impl_->inspection ? &*impl_->inspection : nullptr;
}

SenseRequest Learner::take_sense_request(std::uint64_t ref) {
    const auto it = impl_->agents.find(ref);
    return it != impl_->agents.end() ? std::exchange(it->second.sense, SenseRequest{}) : SenseRequest{};
}

bool Learner::recent_contact(std::uint64_t ref, std::uint64_t tick) const {
    const auto it = impl_->agents.find(ref);
    return it != impl_->agents.end() && it->second.contact_tick && tick - it->second.contact_tick <= contact_life;
}

void Learner::set_fast_forward(bool enabled) { impl_->fast_forward = enabled; }

void Learner::tick(std::uint64_t tick, std::span<const Sample> samples) {
    auto &me = *impl_;
    if(me.spec.autonomous()) { me.tick_autonomous(tick,samples);return; }
    me.poll_inference(tick);
    me.poll_training();
    if (me.mode == Mode::Off)
        return;
    me.inputs.clear();
    me.expanded_inputs.clear();
    std::array<ModelBank, inference_banks> banks{};
    for (auto sample : samples) {
        if (me.faction_mode(sample.faction) == Mode::Off)
            continue;
        auto &agent = me.agents[sample.actor];
        if (!agent.lifetime)
            agent.lifetime = ++me.lifetime;
        if (agent.choice.tick && tick - agent.choice.tick > 4)
            me.close(agent);
        sample.input.memory = agent.memory;
        if ((me.fast_forward && me.spec.compact()) || me.inference_busy || !me.compute) {
            if (me.spec.gpu_required())
                ++me.stats.missed;
            else
                me.infer_cpu(sample, tick, agent);
        } else {
            const auto [bank, revision] = me.model_bank(sample.faction);
            // A newly frozen copy can share the live GPU bank until learning updates it.
            const unsigned index = revision == me.revision ? 0 : 1 + static_cast<unsigned>(sample.faction);
            const auto &source = index ? bank : me.online;
            banks[index] = {me.spec.compact() ? &source.compact() : nullptr, revision, &source};
            me.inputs.push_back(sample.input);
            me.inputs.back().model += index * classes;
            if (!me.spec.compact()) {
                const auto cells = network_layout(me.spec.size).memory_words();
                agent.expanded_memory.resize(2 * cells);
                me.expanded_inputs.insert(me.expanded_inputs.end(), agent.expanded_memory.begin(), agent.expanded_memory.end());
            }
            me.pending.push_back({sample, agent.lifetime});
        }
    }
    if (!me.inputs.empty()) {
        if (me.spec.compact()) {
            me.inference_busy = me.compute->submit_inference(banks, me.inputs);
        } else {
            me.expanded_outputs.resize(me.inputs.size() * me.expanded_output_words());
            const auto trace = me.capture_expanded_trace();
            me.inference_busy = me.compute->submit_expanded_inference(banks, me.inputs, me.expanded_inputs, trace);
        }
        me.batch_tick = tick;
        if (!me.inference_busy) {
            if (me.spec.gpu_required())
                me.stats.missed += me.pending.size();
            else
                for (const auto &item : me.pending)
                    me.infer_cpu(item.sample, tick, me.agents.at(item.sample.actor));
            me.submitted_layers.reset();
            me.pending.clear();
        } else if (me.inspected_actor && !me.spec.gpu_required()) {
            const auto selected = std::ranges::find_if(me.pending, [&](const auto &item) {
                return item.sample.actor == me.inspected_actor;
            });
            if (selected != me.pending.end()) {
                // Mirror only this actor's intermediates using the exact weights
                // and recurrent input submitted with the GPU batch.
                const auto &input = selected->sample.input;
                const auto [bank, revision] = me.model_bank(selected->sample.faction);
                auto &capture = me.submitted_layers.emplace();
                capture.revision = revision;
                if (me.spec.compact()) {
                    auto memory = input.memory;
                    infer_cpu_network(me.spec.size, bank[input.model], input, memory.hidden, memory.cell, &capture.layers);
                } else {
                    const auto cells = network_layout(me.spec.size).memory_width;
                    auto memory = me.agents.at(selected->sample.actor).expanded_memory;
                    auto state = std::span(memory);
                    infer_cpu_network(me.spec.size, bank[input.model], input, state.first(cells), state.last(cells), &capture.layers);
                }
            }
        }
        if (!me.spec.compact() && me.fast_forward)
            me.poll_inference(tick, true);
    }
    me.schedule_training(tick);
}

bool Learner::interrupt(std::uint64_t ref, bool death, float penalty) {
    auto &me = *impl_;
    bool rewarded = false;
    if (const auto it = me.agents.find(ref); it != me.agents.end()) {
        if (death && it->second.choice.credit) {
            rewarded = reward(it->second.choice.credit, -penalty);
            ++me.stats.deaths;
        }
        me.close(it->second);
        me.agents.erase(it);
    }
    return rewarded;
}

void Learner::truncate(std::uint64_t ref) {
    auto &me = *impl_;
    const auto it = me.agents.find(ref);
    if (it == me.agents.end())
        return;
    if(it->second.teaching_serial)
        if(auto *record=(it->second.teaching_executed?me.autonomous_demonstrations:me.autonomous_recovery)[it->second.teaching_model].find(it->second.teaching_serial)) record->closed=true;
    if (const auto credit = it->second.choice.credit; credit && !credit.rotation())
        ++me.stats.episodes;
    // Leave the final transition open. Earlier decisions can still bootstrap from its live observation.
    me.agents.erase(it);
}

void Learner::end_world() {
    auto &me = *impl_;
    inspect_actor(0);
    for (auto &[ref, agent] : me.agents)
        me.close(agent);
    me.agents.clear();
    if(me.spec.autonomous())
        for(auto &pool:me.autonomous_objectives)
            for(auto &[serial,record]:pool) { record.closed=true;record.goal_pins=record.outcome_pins=0; }
    me.last_training_tick = 0;
}

bool Learner::owns(Credit credit) const {
    return credit && credit.model < classes && credit.learner == impl_->identity;
}

bool Learner::reward(Credit credit, float value) {
    auto &me = *impl_;
    if (!owns(credit) || me.mode != Mode::Learn)
        return false;
    if(me.spec.autonomous()) {
        auto &diagnostic=me.stats.autonomous_rewards[credit.model];++diagnostic.calls;
        const float requested=value*credit.impact_scale;
        (requested>0?diagnostic.requested_positive:diagnostic.requested_negative)+=requested;
        AutonomousRecord *record=nullptr;
        if(credit.rotation()) {
            auto &pool=me.autonomous_objectives[credit.model];
            const auto found=pool.find(credit.serial);if(found!=pool.end()) record=&found->second;
        } else record=me.autonomous_replay[credit.model].find(credit.serial);
        if(!record) { ++diagnostic.missing_records;return false; }
        me.stats.delayed_rewards+=record->closed;
        const float before=record->step.reward;
        record->step.reward=std::clamp(before+requested,-max_combat_reward,max_combat_reward);
        const float applied=record->step.reward-before;
        (applied>0?diagnostic.applied_positive:diagnostic.applied_negative)+=applied;
        diagnostic.clipped+=record->step.reward!=before+requested;
        if(credit.rotation()) record->closed=true;
        return true;
    }
    if (credit.rotation()) {
        if (auto *record = me.objective_record(credit.model, credit.serial)) {
            record->step.reward = std::clamp(record->step.reward + value, -max_combat_reward, max_combat_reward);
            record->closed = true;
            return true;
        }
        return false;
    }
    bool rewarded = false;
    const auto apply = [&](std::uint64_t serial, float amount) {
        if (auto *record = me.replay[credit.model].find(serial)) {
            me.stats.delayed_rewards += record->closed;
            record->step.reward = std::clamp(record->step.reward + amount, -max_combat_reward, max_combat_reward);
            rewarded = true;
        }
    };
    apply(credit.serial, value * credit.impact_scale);
    if (credit.aim_serial != credit.serial)
        apply(credit.aim_serial, .45f * value * credit.impact_scale);
    return rewarded;
}

void Learner::note_jump() { ++impl_->stats.jumps; }
void Learner::note_sprint() { ++impl_->stats.sprint_ticks; }
void Learner::note_aim() { ++impl_->stats.aim_changes; }
void Learner::note_aimed_attack(bool with_turn) {
    ++impl_->stats.aimed_attacks;
    impl_->stats.turn_and_attack += with_turn;
}
void Learner::note_missed_melee_opening() { ++impl_->stats.missed_melee_openings; }
void Learner::note_passive_melee_wait() { ++impl_->stats.passive_melee_waits; }
void Learner::note_giving_ground() { ++impl_->stats.giving_ground_ticks; }
void Learner::note_rotation() { ++impl_->stats.rotations; }
void Learner::reward_objective(Credit credit, float value) {
    if(impl_->spec.autonomous()) {
        if(reward(credit,value)) ++impl_->stats.objective_rewards;
        return;
    }
    if (owns(credit) && impl_->mode == Mode::Learn &&
        (credit.rotation() ? impl_->objective_record(credit.model, credit.serial) != nullptr
                             : impl_->replay[credit.model].find(credit.serial) != nullptr)) {
        ++impl_->stats.objective_rewards;
        reward(credit, value);
    }
}

Credit Learner::retain_objective_credit(Credit credit,ObjectiveRetention kind) {
    auto &me = *impl_;
    if (!owns(credit) || me.mode != Mode::Learn)
        return {};
    if(me.spec.autonomous()) {
        auto &pool=me.autonomous_objectives[credit.model];
        const AutonomousRecord *record=nullptr;
        if(credit.rotation()) {
            const auto found=pool.find(credit.serial);
            if(found==pool.end()) return {};
            auto &pins=kind==ObjectiveRetention::Goal?found->second.goal_pins:found->second.outcome_pins;
            if(pins==std::numeric_limits<unsigned>::max()) return {};
            ++pins;
            return credit;
        } else record=me.autonomous_replay[credit.model].find(credit.serial);
        if(!record) return {};
        const auto serial=(++me.objective_serial[credit.model])|Credit::objective_tag;
        auto retained=*record;retained.serial=serial;retained.previous=retained.next=0;retained.closed=false;
        retained.goal_pins=kind==ObjectiveRetention::Goal;retained.outcome_pins=kind==ObjectiveRetention::Outcome;
        retained.source=credit.source;
        retained.step.reward=retained.step.discount=0;
        if(pool.size()>=autonomous_retained_records_per_class) {
            auto old=std::ranges::find_if(pool,[](const auto &entry){return !entry.second.goal_pins && !entry.second.outcome_pins;});
            if(old==pool.end()) old=std::ranges::find_if(pool,[](const auto &entry){return !entry.second.goal_pins && entry.second.closed;});
            if(old==pool.end()) old=std::ranges::find_if(pool,[](const auto &entry){return !entry.second.goal_pins;});
            if(old==pool.end()) old=pool.begin();
            me.stats.objective_archive_evictions+=old->second.goal_pins || old->second.outcome_pins;
            pool.erase(old);
        } else {
            ++me.stats.objective_archive_records;
        }
        pool.emplace(serial,std::move(retained));
        Credit result{serial,credit.model,me.identity};result.source=credit.source;return result;
    }
    if (credit.rotation())
        return me.objective_record(credit.model, credit.serial) ? credit : Credit{};
    const auto *record = me.replay[credit.model].find(credit.serial);
    if (!record)
        return {};
    auto step = record->step;
    step.reward = step.discount = 0.f;
    step.sense = sense_actions;
    if (step.aim_objective != AimObjective::Combat)
        step.aim_mask = 0;
    auto retained = me.add_objective(credit.model, std::move(step), false);
    retained.source = credit.source;
    return retained;
}

bool Learner::release_objective_credit(Credit credit,ObjectiveRetention kind) {
    auto &me=*impl_;
    if(!me.spec.autonomous() || !owns(credit) || !credit.rotation()) return false;
    const auto found=me.autonomous_objectives[credit.model].find(credit.serial);
    if(found==me.autonomous_objectives[credit.model].end()) return false;
    auto &pins=kind==ObjectiveRetention::Goal?found->second.goal_pins:found->second.outcome_pins;
    if(!pins) return false;
    --pins;
    return true;
}

const Stats &Learner::stats() const { return impl_->stats; }
const Profiles &Learner::profiles() const { return impl_->profiles; }
std::uint64_t Learner::training_updates() const {
    const auto &updates = impl_->progress.updates;
    return std::accumulate(updates.begin(), updates.end(), std::uint64_t{});
}
CheckpointProgress Learner::training_progress() const { return impl_->progress; }
std::string_view Learner::device() const {
    if (impl_->compute)
        return impl_->compute->device();
    return impl_->spec.gpu_required() ? "GPU unavailable" : "CPU";
}
WeightSet Learner::weight_set() const { return impl_->options.weights; }
Compute *Learner::compute() const { return impl_->compute.get(); }
std::size_t Learner::local_weight_float_count() const {
    const auto &me=*impl_;std::size_t count=me.online.allocated_float_count()+me.target.allocated_float_count();
    std::array<const FrozenModels*,max_factions> seen{};unsigned used=0;
    for(const auto &bank:me.frozen)if(bank&&std::find(seen.begin(),seen.begin()+used,bank.get())==seen.begin()+used) {
        seen[used++]=bank.get();count+=bank->weights.allocated_float_count();
    }
    return count;
}
std::uint64_t Learner::digest() const {
    const auto &me = *impl_;
    if(me.options.external_typed_inference_only) {
        if(me.compute) if(const auto digest=me.compute->external_digest())return *digest;
        throw std::logic_error("External policy identity must be read from its actual backend bank");
    }
    // Only accepted training changes online weights after construction. Cursor
    // saves and Frozen checks often ask repeatedly for the same large bank.
    if (me.digest_revision != me.revision) {
        me.digest_value = model_digest(me.online);
        me.digest_revision = me.revision;
    }
    return me.digest_value;
}
std::string_view Learner::checkpoint_status() const { return impl_->status; }

bool Learner::save() {
    auto &me = *impl_;
    if(me.options.external_typed_inference_only) throw std::logic_error("External Typed inference cannot save a local checkpoint");
    me.poll_training();
    if (me.checkpoint.empty() || me.saved == me.revision)
        return true;
    try {
        save_model_checkpoint(me.checkpoint, me.profiles, me.options.weights, me.online, me.progress);
        me.saved = me.revision;
        me.status = "Checkpoint saved";
        return true;
    } catch (const std::exception &) {
        me.status = "Checkpoint write failed";
        return false;
    }
}
bool Learner::settle() {
    auto &me=*impl_;
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
    while(me.inference_busy || me.training_busy) {
        if(me.spec.autonomous()) me.poll_autonomous_inference(me.batch_tick,true);
        else me.poll_inference(me.batch_tick,true);
        me.poll_training(true);
        if(std::chrono::steady_clock::now()>=deadline) return false;
        std::this_thread::yield();
    }
    return true;
}
void Learner::demonstration_replay_period(unsigned model,unsigned period) {
    if(impl_->options.external_typed_inference_only) throw std::logic_error("External Typed inference cannot configure replay training");
    if(model>=classes || period<1 || period>64) throw std::invalid_argument("Invalid demonstration replay period");
    impl_->demonstration_periods[model]=period;
}
} // namespace curved::combat_ai

