#include "typed_growth_checkpoint.hpp"
#include "typed_growth_readout.hpp"
#include "typed_growth_diagnostics.hpp"
#include "typed_growth_replay.hpp"
#include "typed_growth_sources.hpp"
#include "typed_growth_annotation_inputs.hpp"
#include "typed_growth_policy_trace.hpp"
#include "typed_microarena.hpp"
#include "typed_activation_native.hpp"
#include "typed_lab_wait.hpp"
#include "app/typed_gpu.hpp"
#include "ai/typed_activation_dataset.hpp"
#include <chrono>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <tuple>

namespace ai=curved::combat_ai;
namespace micro=curved::typed_microarena;
namespace growth=curved::typed_growth;
namespace fs=std::filesystem;
using J=nlohmann::json;
using Clock=std::chrono::steady_clock;
namespace {
curved::activation_lab::PollWait poll_wait{true};
template<class F> void wait_gpu(F poll) {
    const auto deadline=Clock::now()+std::chrono::seconds(240);
    for(;;) {
        const auto state=poll();if(state==ai::Poll::Ready)return;
        growth::require(state==ai::Poll::Busy,"Growth GPU operation failed");
        growth::require(Clock::now()<deadline,"Growth GPU operation timed out");poll_wait.pause();
    }
}
ai::AutonomousOutput infer(ai::Compute &gpu,std::span<const float> weights,std::uint64_t revision,const ai::AutonomousInput &input) {
    ai::AutonomousOutput output;
    growth::require(gpu.submit_autonomous_weights_inference(weights,revision,std::span(&input,1)),"Growth inference submission rejected");
    wait_gpu([&]{return gpu.read_autonomous_inference(std::span(&output,1));});
    growth::require(output.typed_clocked,"Growth backend returned a different policy family");return output;
}
micro::Split split(std::string_view value) {
    if(value=="train")return micro::Split::Train;
    if(value=="selection")return micro::Split::Selection;
    if(value=="final-holdout")return micro::Split::FinalHoldout;
    throw std::invalid_argument("Unknown corpus/evaluation partition");
}
micro::Spec spec(const J &value,unsigned role,micro::Split partition,unsigned episode) {
    micro::Spec result;result.role=role;result.split=partition;result.episode=episode;
    result.scenario=micro::scenario(value.at("scenario").get<std::string>());result.seed=value.at("seed");
    result.layout=value.value("layout",0U);result.horizon_seconds=value.value("horizon_seconds",24U);micro::validate(result);return result;
}
using Episode=std::vector<micro::Frame>;
using EpisodeKey=std::tuple<unsigned,unsigned,unsigned>;
EpisodeKey episode_key(const Episode &episode) {
    growth::require(!episode.empty(),"Empty supervised episode identity");
    const auto &frame=episode.front();return {frame.seed,frame.scenario,frame.layout};
}
std::vector<std::vector<bool>> readout_selection(const std::vector<Episode> &episodes,unsigned budget) {
    growth::require(budget>=64&&budget<=4096,"Readout row budget must be64..4096");
    std::vector<std::vector<bool>> selected;for(const auto &e:episodes)selected.emplace_back(e.size(),false);
    unsigned used=0;const auto add=[&](unsigned e,unsigned t) {
        if(selected[e][t])return;
        growth::require(used<budget,"Readout budget cannot preserve observed action/sign coverage");selected[e][t]=true;++used;
    };
    std::array<std::array<bool,2>,ai::typed_requests> seen{};std::array<std::array<bool,2>,4> control_seen{};
    for(unsigned e=0;e<episodes.size();++e)for(unsigned t=0;t<episodes[e].size();++t) {
        const auto &f=episodes[e][t];const auto mask=ai::typed_request_mask(f.observation);
        for(unsigned k=0;k<ai::typed_requests;++k)if(mask&(1U<<k)) {
            const unsigned sign=bool(f.label.semantic_requests&(1U<<k));if(!seen[k][sign]){add(e,t);seen[k][sign]=true;}
        }
        for(unsigned k=0;k<4;++k)if(std::abs(f.label.controls[k])>.1f) {
            const unsigned sign=f.label.controls[k]>0;if(!control_seen[k][sign]){add(e,t);control_seen[k][sign]=true;}
        }
    }
    // Fill the remainder across episodes and across each episode's duration.
    // Reserving rare labels above prevents a uniform stride from dropping a
    // one-decision arrival/use/release transition.
    const unsigned bins=std::max(2U,budget/static_cast<unsigned>(episodes.size()));
    for(unsigned bin=0;bin<bins&&used<budget;++bin)for(unsigned e=0;e<episodes.size()&&used<budget;++e)
        add(e,static_cast<unsigned>((std::uint64_t(bin)*(episodes[e].size()-1))/(bins-1)));
    for(unsigned e=0;e<episodes.size()&&used<budget;++e)for(unsigned t=0;t<episodes[e].size()&&used<budget;++t)add(e,t);
    return selected;
}
std::vector<Episode> training_episodes(const J &paths,unsigned role) {
    growth::require(paths.is_array()&&!paths.empty(),"Training requires an explicit nonempty corpus list");
    std::vector<Episode> episodes;
    std::map<std::tuple<unsigned,unsigned,unsigned>,bool> seen;
    for(const auto &path:paths) {
        auto frames=micro::read_corpus(path.get<std::string>());Episode current;
        const auto finish=[&] {
            if(current.empty())return;
            const auto &f=current.front();auto key=std::tuple{f.seed,f.scenario,f.layout};
            growth::require(seen.emplace(key,true).second,"Duplicate training episode across corpora");
            growth::require(current.size()>=32,"Training episode is shorter than a complete supervised window");
            episodes.push_back(std::move(current));current={};
        };
        for(auto &frame:frames) {
            growth::require(frame.role==role&&frame.split==micro::Split::Train,"Selection/holdout or cross-class row in training corpus");
            if(!current.empty()&&(frame.episode!=current.front().episode||frame.seed!=current.front().seed||frame.scenario!=current.front().scenario||frame.layout!=current.front().layout))finish();
            growth::require(frame.decision==current.size(),"Training episode decisions are missing, reordered or duplicated");
            if(!current.empty())growth::require(frame.tick==current.back().tick+3,"Training decision cadence changed");
            current.push_back(std::move(frame));
        }
        finish();
    }
    growth::require(!episodes.empty(),"No usable training episodes");return episodes;
}
void append_retention_data(std::vector<Episode> &episodes,const J &paths,const fs::path &runtime,unsigned role,J &report) {
    namespace legacy=ai::activation_dataset;
    std::set<fs::path> seen;unsigned source_index=0;
    for(const auto &value:paths) {
        const fs::path path=value.at("path").get<std::string>();
        growth::require(seen.insert(fs::weakly_canonical(path)).second,"Duplicate original combat training dataset");
        const auto records=legacy::read(runtime,path);growth::require(records.front().role==role,"Retention data belongs to another class");
        const auto metadata=growth::read_json(value.at("metadata").get<std::string>());
        growth::require(std::stoull(metadata.at("records_fnv1a64").get<std::string>(),nullptr,16)==legacy::digest(records),"Retention corpus manifest digest differs");
        for(unsigned e=0;e<legacy::train_episodes;++e) {
            Episode converted;converted.reserve(legacy::decisions);
            for(unsigned t=0;t<legacy::decisions;++t) {
                const auto &r=records[e*legacy::decisions+t];growth::require(r.split==legacy::Split::Train,"Held-out source row entered retention training");
                micro::Frame f;f.episode=static_cast<unsigned>(episodes.size());f.decision=r.decision;f.tick=r.tick;f.seed=r.seed;f.role=r.role;
                // Internal-only provenance tag. These original drill records
                // are never serialized as a synthetic microarena scenario.
                f.scenario=1000+source_index;f.split=micro::Split::Train;f.observation=r.observation;f.label=r.label;converted.push_back(std::move(f));
            }
            episodes.push_back(std::move(converted));
        }
        report["retention_training_data"].push_back({{"path",path.string()},{"metadata",value.at("metadata")},
            {"original_records_fnv1a64",metadata.at("records_fnv1a64")},{"internal_scenario_tag",1000+source_index},
            {"training_episodes_used",legacy::train_episodes},{"held_out_rows_used",0},{"input_route","original complete observed packets"}});
        ++source_index;
    }
}
std::set<EpisodeKey> append_correction_data(std::vector<Episode> &episodes,const J &paths,unsigned role,J &report,
                                          growth::AnnotationInputVerifier &verifier) {
    growth::require(paths.is_array()&&!paths.empty(),"Correction replay needs an explicit nonempty correction corpus list");
    std::set<EpisodeKey> known,correction;
    for(const auto &episode:episodes)growth::require(known.insert(episode_key(episode)).second,"Duplicate original or retained episode identity");
    for(const auto &value:paths) {
        const fs::path binary=value.at("path").get<std::string>(),metadata=value.at("metadata").get<std::string>();
        verifier.pin({{"path",binary.string()},{"sha256",value.at("binary_sha256")}});
        verifier.pin({{"path",metadata.string()},{"sha256",value.at("metadata_sha256")}});
        std::vector<Episode> incoming;
        const auto kind=value.at("kind").get<std::string>();
        if(kind=="teacher-trajectory") {
            const auto manifest=growth::read_json(metadata);
            growth::require(manifest.at("schema")=="typed-microarena-corpus-v1","Correction Teacher corpus has a different schema");
            for(const auto &row:manifest.at("episodes")) {
                const auto &m=row.at("metrics");
                growth::require(m.at("schema")=="typed-microarena-episode-v1"&&m.at("teacher_actions_executed")==true&&
                    m.at("competency_qualification")==false&&m.at("passed")==true&&m.at("split")=="train"&&
                    m.at("oracle_revision")==micro::oracle_revision,"Correction control requires successful executed TRAIN Teacher trajectories");
            }
            incoming=training_episodes(J::array({binary.string()}),role);
            std::vector<micro::Frame> flat;
            for(const auto &episode:incoming)flat.insert(flat.end(),episode.begin(),episode.end());
            growth::require(std::stoull(manifest.at("frames_fnv1a64").get<std::string>(),nullptr,16)==micro::digest(flat)&&
                manifest.at("episode_count")==incoming.size(),"Correction Teacher binary/metadata identity differs");
        }else if(kind=="learner-annotation") {
            micro::AnnotationReadPins pins;
            pins.binary_sha256=value.at("binary_sha256").get<std::string>();pins.metadata_sha256=value.at("metadata_sha256").get<std::string>();
            pins.verify_file=growth::verify_file_sha256;
            pins.verify_provenance=[&](const auto &p){return verifier.provenance(p);};
            pins.expected_identity=value.at("expected_identity");
            for(const char *key:{"round","source_policy","seed_registry"})growth::require(pins.expected_identity.contains(key),
                "Annotated training must pin round, source policy and TRAIN seed registry");
            auto corpus=micro::read_annotated_corpus(binary,metadata,pins);
            for(auto &episode:corpus.episodes) {
                growth::require(episode.execution==micro::AnnotationExecution::Learner&&episode.purpose==micro::AnnotationPurpose::TrainingAugmentation&&
                    episode.episode.spec.role==role,"Only same-class unassisted learner annotations can enter correction training");
                incoming.push_back(std::move(episode.episode.frames));
            }
        }else throw std::invalid_argument("Unknown correction data kind");
        std::size_t rows=0;
        for(auto &episode:incoming) {
            growth::require(episode.size()>=32,"Correction episode is shorter than a supervised window");
            for(const auto &frame:episode)growth::require(frame.role==role&&frame.split==micro::Split::Train,"NonTRAIN or cross-class correction row");
            const auto key=episode_key(episode);
            growth::require(known.insert(key).second&&correction.insert(key).second,"Duplicate episode across original, retained or correction data");
            rows+=episode.size();episodes.push_back(std::move(episode));
        }
        report["correction_training_data"].push_back({{"kind",kind},{"path",binary.string()},{"metadata",metadata.string()},
            {"binary_sha256",value.at("binary_sha256")},{"metadata_sha256",value.at("metadata_sha256")},
            {"episodes",incoming.size()},{"rows",rows},{"held_out_rows_used",0},{"reinforcement_rows",0}});
    }
    return correction;
}
std::unique_ptr<ai::AutonomousSequence> sequence(ai::Compute &gpu,std::span<const float> weights,std::uint64_t revision,const Episode &episode,unsigned start,unsigned rows=16) {
    growth::require(rows>0&&rows<=32&&start+rows<=episode.size(),"Supervised replay window exceeds episode");
    const unsigned burn_start=start>=16?start-16:0;ai::AutonomousInput input;input.model=episode.front().role;
    for(unsigned t=0;t<burn_start;++t){input.observation=episode[t].observation;input.memory=infer(gpu,weights,revision,input).memory;}
    auto result=std::make_unique<ai::AutonomousSequence>();result->initial_memory=input.memory;
    result->first_tick=episode[burn_start].tick;result->last_tick=episode[start+rows-1].tick;
    for(unsigned t=burn_start;t<start;++t) {
        auto &step=result->steps[16-(start-t)];step.active=1;step.observation=episode[t].observation;
    }
    for(unsigned t=0;t<rows;++t) {
        auto &step=result->steps[16+t];step.active=step.supervised=1;
        step.observation=episode[start+t].observation;step.behavior=episode[start+t].label;
    }
    if(start+rows<episode.size()){auto &last=result->steps[16+rows];last.active=1;last.observation=episode[start+rows].observation;}
    return result;
}
J capture_state(curved::TypedLabCompute &gpu,unsigned role,const ai::TypedGraph &graph) {
    J rows=J::array();for(unsigned i=0;i<graph.matrix_count;++i) {
        curved::TypedLabMatrixState s;
        growth::require(gpu.read_matrix_state(role,i,s),"Cannot capture per-matrix optimizer state");
        rows.push_back({{"matrix",i},{"steps",s.steps},{"value_steps",s.value_steps},{"average_initialized",s.average_initialized},
            {"weight_words",s.weight_words},{"feature_words",s.feature_words},{"weights",s.weights_hash},
            {"m",s.first_moment_hash},{"v",s.second_moment_hash},{"ema",s.gradient_average_hash},{"features",s.feature_mean_hash}});
    }return rows;
}
J capture_head_rows(curved::TypedLabCompute &gpu,unsigned role,std::uint32_t rows) {
    curved::TypedLabHeadRowsState state;
    growth::require(gpu.read_real_head_rows_state(role,rows,state),"Cannot capture frozen real-head row state");
    return {{"row_mask",state.row_mask},{"weight_words",state.weight_words},{"weights_hash",state.weights_hash},
        {"first_moment_hash",state.first_moment_hash},{"second_moment_hash",state.second_moment_hash},
        {"gradient_average_hash",state.gradient_average_hash}};
}
void frozen_unchanged(const J &before,const J &after,std::uint32_t trainable) {
    for(unsigned i=0;i<before.size();++i)if(!(trainable&(1U<<i)))
        growth::require(before[i]==after[i],"Frozen matrix weights, optimizer state or counters changed");
}
struct LabelCoverage {
    std::array<unsigned,ai::typed_requests> eligible{},positive{};unsigned rows=0,goals=0,focus=0;
    std::array<unsigned,4> signed_look{};J scenarios=J::object();
    void observe(const micro::Frame &f) {
        ++rows;const auto key=std::to_string(f.scenario);scenarios[key]=scenarios.value(key,0U)+1;
        const auto mask=ai::typed_request_mask(f.observation);for(unsigned k=0;k<ai::typed_requests;++k)if(mask&(1U<<k)){++eligible[k];positive[k]+=bool(f.label.semantic_requests&(1U<<k));}
        goals+=f.label.goal_active;focus+=f.label.focus<64;
        for(unsigned axis=0;axis<2;++axis){const auto rate=f.observation.self[ai::AutoLookRateLimit]*std::tanh(f.label.controls[axis]);if(std::abs(rate)>.3f)++signed_look[axis*2+(rate>0)];}
    }
    J json()const {return {{"rows",rows},{"goal_active",goals},{"focus_positive",focus},{"request_eligible",eligible},{"request_positive",positive},
        {"large_signed_look_yaw_negative_positive_pitch_negative_positive",signed_look},{"scenario_rows",scenarios}};
    }
};
J label_coverage(const std::vector<Episode> &episodes) {LabelCoverage result;for(const auto &e:episodes)for(const auto &f:e)result.observe(f);return result.json();}
} // namespace
int main(int argc,char **argv) {
    fs::path output;J report=J::object();unsigned deferred_snapshots=0;
    const auto publish_progress=[&](const fs::path &path,const J &value){if(!growth::write_progress(path,value))++deferred_snapshots;};
    const auto telemetry=[&](){return J{{"snapshots_deferred",deferred_snapshots},{"mutable_retry_milliseconds",250},
        {"critical_retry_milliseconds",30000},{"deferred_snapshot_changes_weights_or_actions",false}};};
    try {
        growth::require(argc==3&&std::string_view(argv[1])=="--growth-job","Usage: curved_typed_growth_lab --growth-job JOB.json");
        const auto job=growth::read_json(argv[2]);
        growth::require(job.at("schema")=="typed-growth-job-v1"||job.at("schema")=="typed-growth-job-v2"||job.at("schema")=="typed-growth-job-v3"||job.at("schema")=="typed-growth-job-v4","Unsupported growth job schema");
        const auto mode=job.value("mode",std::string("train"));const unsigned role=job.at("role");
        const auto controls=growth::parse_typed_controls(job.value("typed_controls",J::object()));
        growth::require(controls.body_idle_radius==0.f||job.at("schema")!="typed-growth-job-v1",
            "Nonlegacy motor jobs require version2 or later so older runtimes reject them");
        const float look_loss_weight=growth::parse_look_loss_weight(job);
        const auto frozen_real_head_rows=growth::parse_frozen_real_head_rows(job);
        growth::validate_frozen_head_readout_fit(job,frozen_real_head_rows);
        growth::require(role<7&&role!=4,"Growth study accepts the six humanoid classes only");
        output=fs::absolute(job.at("output_directory").get<std::string>());fs::create_directories(output);
        growth::require(!fs::exists(output/"results.json"),"Completed output exists; controller must validate and reuse it");
        const fs::path assets=job.at("assets").get<std::string>();growth::require(fs::is_directory(assets),"Assets directory is missing");
        const auto began=Clock::now();report={{"schema","typed-growth-result-v1"},{"completed",false},{"mode",mode},{"role",role},
            {"job",job},{"typed_schema",ai::typed_schema_version},{"actual_battleground_loads",0},{"gpu_poll_wait","scoped-high-resolution-waitable-timer-1ms"}};
        if(mode=="collect"||mode=="qualify") {
            growth::require(controls.body_idle_radius==0.f,"Ordinary Teacher corpora retain the legacy radius0 label/command contract");
            const auto partition=split(job.value("partition",std::string("train")));std::vector<micro::Episode> episodes;
            micro::Session session(assets);bool fixture_passed=true;
            for(const auto &value:job.at("cases")) {
                report["current_fixture"]={{"case",value},{"role",role},{"partition",job.value("partition",std::string("train"))}};
                auto episode=session.run(spec(value,role,partition,static_cast<unsigned>(report["teacher_episodes"].size())),micro::Mode::Teacher);
                fixture_passed&=episode.metrics.at("passed").get<bool>();
                report["teacher_episodes"].push_back(episode.metrics);
                if(mode=="collect")episodes.push_back(std::move(episode));
                publish_progress(output/"collection-progress.json",{{"completed",false},{"role",role},{"teacher_episodes",report["teacher_episodes"]}});
                publish_progress(output/"progress.json",{{"phase",mode=="qualify"?"qualifying_native_teacher":"collecting_native_teacher"},{"episodes_completed",report["teacher_episodes"].size()}});
            }
            report.erase("current_fixture");
            if(mode=="collect") {
                micro::write_corpus(output/"corpus.bin",output/"corpus.json",episodes);report["corpus"]=(output/"corpus.bin").string();
            }
            report["fixture_qualification_passed"]=fixture_passed;report["training_launched"]=false;
            report["completed"]=true;report["total_seconds"]=std::chrono::duration<double>(Clock::now()-began).count();
            publish_progress(output/"progress.json",{{"phase","complete"},{"episodes_completed",report["teacher_episodes"].size()}});
            report["telemetry_publication"]=telemetry();growth::write_json(output/"results.json",report);
            // A completed but unsolved fixture is different from an I/O or
            // execution fault. No training corpus is published by qualify.
            return fixture_passed?0:2;
        }
        growth::require(mode=="train"||mode=="evaluate"||mode=="collect-annotations","Unknown growth job mode");
        const unsigned stages=growth::graph_stages(job.at("graph").get<std::string>());growth::require(stages>0,"Use the frozen original tool for the direct baseline");
        const auto &graph=ai::typed_lab_graph(stages);const auto counts=growth::parse_counts(graph,job.at("dense_counts"));report["graph"]=growth::describe_graph(graph,counts,controls);
        if(mode=="train")growth::validate_readout_schedule(graph,job.at("schedule"),job.value("fit_readouts",false));
        if(job.contains("readout_options"))growth::require(mode=="train"&&job.value("fit_readouts",false),
            "Explicit readout options require an actual final CPU fit");
        if(job.contains("pre_readout_checkpoint_directory"))growth::require(mode=="train"&&job.value("fit_readouts",false),
            "Pre-readout diagnostic export requires training followed by an actual CPU fit");
        if(job.contains("phase_checkpoint_directories"))growth::require(mode=="train"&&job.at("phase_checkpoint_directories").is_object(),
            "Diagnostic phase checkpoints require a training phase/path map");
        std::vector<float> weights(2*graph.parameters),candidate;
        if(mode=="train")candidate.resize(weights.size());
        ai::initialize_typed_lab_weights(weights,job.value("seed",836031U)+983*role,graph);
        report["raw_initialized_fnv1a64"]=growth::hash(weights);
        bool new_coefficients_seeded=true;
        if(job.contains("parent_checkpoint")) {
            const auto parent=growth::read_parent(job.at("parent_checkpoint").get<std::string>(),role,job.value("parent_receipt",std::string{}));
            if(parent.controls.body_idle_radius!=controls.body_idle_radius) {
                growth::require(job.value("allow_control_contract_treatment",false),"Parent motor contract differs; an explicit decoder intervention is required");
                growth::require(mode!="collect-annotations","Annotation collection must use a committed same-contract source bank");
                report["control_contract_intervention"]={{"from_body_idle_radius",parent.controls.body_idle_radius},
                    {"to_body_idle_radius",controls.body_idle_radius},{"changes_policy_with_identical_weights",true},
                    {"compatibility_claim",false}};
            }
            const auto treatments=job.value("activation_treatment_layers",J::array());
            for(const auto &[layer,old_counts]:parent.counts.items())if(job.at("dense_counts").contains(layer)&&job.at("dense_counts").at(layer)!=old_counts) {
                growth::require(std::find(treatments.begin(),treatments.end(),J(layer))!=treatments.end(),"Retained layer activation changed outside the declared treatment");
                report["activation_interventions"].push_back({{"layer",layer},{"from",old_counts},{"to",job.at("dense_counts").at(layer)}});
            }
            report["transfer"]=growth::transfer_parent(parent,weights,graph);report["transfer"]["parent_fnv1a64"]=growth::hash(parent.weights);
            new_coefficients_seeded=parent.stages>0&&parent.stages<stages;
        }else growth::require(job.value("allow_fresh_diagnostic",false),"Growth requires a verified same-class parent; fresh initialization is diagnostic only");
        growth::require(ai::valid_typed_lab_weights(weights,graph),"Initial growth weights violate graph bounds");report["initial_fnv1a64"]=growth::hash(weights);
        report["replication_semantics"]={{"initialization_seed",job.value("seed",836031U)},{"initialization_seed_changes_retained_or_identity_coefficients",false},
            {"initialization_seed_controls_new_coefficients",new_coefficients_seeded},{"replay_seed",job.value("replay_seed",0U)},
            {"scope","Distinct replay ordering is optimization-order confirmation; independent initialization requires a different qualified source parent"}};
        curved::TypedLabOptions options;options.capture_readout_features=true;options.dense_distributions=counts;options.look_loss_weight=look_loss_weight;
        options.frozen_real_head_rows=frozen_real_head_rows;
        if(mode=="train")report["training_objective"]={{"look_loss_weight",options.look_loss_weight},
            {"source",job.contains("training_options")?(job.at("schema")=="typed-growth-job-v4"?"explicit version4 job":"explicit version3 job"):"legacy growth default"},
            {"aim_only",options.aim_only},{"bow_only",options.bow_only}};
        if(frozen_real_head_rows) {
            report["training_objective"]["frozen_real_head_rows"]=job.at("training_options").at("frozen_real_head_rows");
            report["real_head_row_freeze"]={{"rows",job.at("training_options").at("frozen_real_head_rows")},
                {"mask",frozen_real_head_rows},{"fixed_for_backend_lifetime",true}};
        }
        std::string error;auto gpu=curved::make_typed_lab_gpu(error,mode=="train",graph,options);growth::require(bool(gpu),error.c_str());
        report["device"]=gpu->device();std::uint64_t revision=1;unsigned accepted=0;
        const auto &heads=graph.matrices[graph.head_matrix];const unsigned value_start=2*(heads.weights+(ai::typed_head_rows-1)*(heads.columns+1));
        const auto value_hash=growth::hash(std::span(weights).subspan(value_start,2*(heads.columns+1)));
        growth::AnnotationInputVerifier annotation_verifier;
        if(mode=="collect-annotations") {
            growth::require(job.value("partition",std::string("train"))=="train"&&job.contains("parent_checkpoint")&&
                report.at("transfer").at("parent_stages")==stages&&job.value("activation_treatment_layers",J::array()).empty(),
                "Annotation collection requires an unchanged same-graph parent and TRAIN partition");
            growth::require(!job.value("fit_readouts",false)&&!job.value("export_checkpoint",false)&&
                job.value("schedule",J::array()).empty(),"Annotation collection cannot train, fit or export model weights");
            const auto &settings=job.at("annotation_options");micro::AnnotationOptions annotation;
            const auto execution=settings.at("execution").get<std::string>(),purpose=settings.at("purpose").get<std::string>();
            growth::require(execution=="learner"||execution=="takeover-after32","Unknown annotation execution");
            growth::require(purpose=="training-augmentation"||purpose=="recovery-diagnostic","Unknown annotation purpose");
            annotation.execution=execution=="learner"?micro::AnnotationExecution::Learner:micro::AnnotationExecution::TakeoverAfter32;
            annotation.purpose=purpose=="training-augmentation"?micro::AnnotationPurpose::TrainingAugmentation:micro::AnnotationPurpose::RecoveryDiagnostic;
            annotation.verify_provenance=[&](const auto &p){return annotation_verifier.provenance(p);};
            std::vector<micro::AnnotatedEpisode> annotated;micro::Session session(assets,controls);
            for(const auto &value:job.at("cases")) {
                annotation.provenance=value.at("provenance");const auto &source=annotation.provenance.at("source_policy");
                growth::require(fs::equivalent(source.at("weights").at("path").get<std::string>(),job.at("parent_checkpoint").get<std::string>())&&
                    fs::equivalent(source.at("runtime").at("path").get<std::string>(),fs::absolute(argv[0]))&&
                    source.at("graph_identity")==report.at("graph")&&source.at("route_identity")==growth::AnnotationInputVerifier::route,
                    "Annotation source bank/runtime/graph/route differs from actual collection");
                growth::PolicyTrace trace;
                auto episode=session.collect_annotated(spec(value,role,micro::Split::Train,static_cast<unsigned>(annotated.size())),
                    [&](const auto &input){growth::require(input.model==role,"Annotation model class differs");auto result=infer(*gpu,weights,revision,input);trace.observe(input,result);return result;},annotation);
                episode.episode.metrics["policy_signature"]=trace.json();report["annotated_episodes"].push_back(episode.episode.metrics);
                annotated.push_back(std::move(episode));
                publish_progress(output/"progress.json",{{"phase","collecting_learner_annotations"},{"execution",execution},{"purpose",purpose},
                    {"episodes_completed",annotated.size()},{"accepted_updates",0}});
            }
            micro::write_annotated_corpus(output/"annotations.bin",output/"annotations.json",annotated);
            annotation_verifier.recheck_all();
            growth::require(growth::hash(weights)==report.at("initial_fnv1a64").get<std::string>(),"Annotation collection changed its frozen source bank");
            report["annotated_corpus"]={{"binary",{{"path",(output/"annotations.bin").string()},{"sha256",growth::file_sha256(output/"annotations.bin")}}},
                {"metadata",{{"path",(output/"annotations.json").string()},{"sha256",growth::file_sha256(output/"annotations.json")}}}};
            report["accepted_updates"]=0;report["critic_unchanged"]=true;report["final_fnv1a64"]=growth::hash(weights);
            report["training_launched"]=false;report["annotation_publication_passed"]=true;report["competency_qualification"]=false;
            report["completed"]=true;report["total_seconds"]=std::chrono::duration<double>(Clock::now()-began).count();
            publish_progress(output/"progress.json",{{"phase","complete"},{"accepted_updates",0},{"episodes_completed",annotated.size()}});
            report["telemetry_publication"]=telemetry();growth::write_json(output/"results.json",report);
            return 0;
        }
        std::vector<Episode> episodes;
        if(mode=="train") {
            growth::require(job.contains("qualification")&&growth::read_json(job.at("qualification").get<std::string>()).value("passed",false),"Growth qualifications must pass before training");
            episodes=training_episodes(job.at("corpora"),role);
            if(job.contains("retention_corpora"))append_retention_data(episodes,job.at("retention_corpora"),job.at("runtime_root").get<std::string>(),role,report);
            std::set<EpisodeKey> correction_ids;
            const auto source_policy=job.value("replay_source_policy",std::string("legacy-single-pool-v2"));
            growth::require(source_policy=="legacy-single-pool-v2"||source_policy=="balanced-retention-correction-v1","Unknown replay source policy");
            if(job.contains("correction_corpora")) {
                growth::require(source_policy=="balanced-retention-correction-v1","Correction data requires its explicit balanced source policy");
                correction_ids=append_correction_data(episodes,job.at("correction_corpora"),role,report,annotation_verifier);
            }
            if(controls.body_idle_radius>0.f) {
                unsigned rows=0,nonzero_rows=0;double roundtrip_maximum=0;
                for(auto &episode:episodes)for(auto &frame:episode) {
                    const auto before=frame.label;
                    const auto physical=ai::decode_typed_body_move({before.controls[2],before.controls[3]},{});
                    frame.label=ai::retarget_typed_body_behavior(before,{},controls);
                    const auto decoded=ai::decode_typed_body_move({frame.label.controls[2],frame.label.controls[3]},controls);
                    roundtrip_maximum=std::max(roundtrip_maximum,double(std::abs(decoded-physical)));
                    ++rows;nonzero_rows+=physical!=std::complex<float>{};
                }
                report["supervised_body_label_transform"]={{"source","immutable corpus legacy-radial-tanh-v0"},
                    {"destination",growth::control_contract(controls)},{"applied_only_to_copied_supervised_labels",true},
                    {"actor_critic_behavior_retargeted",false},{"rows",rows},{"nonzero_physical_rows",nonzero_rows},
                    {"maximum_physical_roundtrip_error",roundtrip_maximum},{"original_corpus_bytes_changed",false}};
            }
            const auto replay_seed=job.value("replay_seed",0U);
            if(replay_seed){std::mt19937 replay_random(replay_seed+983*role);std::shuffle(episodes.begin(),episodes.end(),replay_random);}
            report["label_coverage"]=label_coverage(episodes);
            std::vector<growth::ReplaySource> episode_sources;
            for(const auto &episode:episodes)episode_sources.push_back(correction_ids.contains(episode_key(episode))?growth::ReplaySource::Correction:
                episode.front().scenario>=1000?growth::ReplaySource::RetentionTeacher:growth::ReplaySource::OriginalTeacher);
            std::unique_ptr<growth::BalancedSourceReplay> source_replay;
            if(source_policy=="balanced-retention-correction-v1")source_replay=std::make_unique<growth::BalancedSourceReplay>(episode_sources);
            report["replay_source_policy"]=source_policy;
            std::vector<growth::ReplayPlan> replay_plans;replay_plans.reserve(episodes.size());
            for(const auto &episode:episodes) {
                replay_plans.push_back(growth::make_replay_plan(episode));
                const auto &plan=replay_plans.back();
                report["replay_windows"].push_back({{"episode_seed",episode.front().seed},{"scenario_tag",episode.front().scenario},
                    {"temporal_starts",plan.temporal_starts},{"semantic_event_starts",plan.event_starts}});
            }
            LabelCoverage delivered;J delivered_sources=J::object();
            std::vector<std::vector<bool>> exposed;for(const auto &e:episodes)exposed.emplace_back(e.size(),false);
            report["replay_protocol"]="whole-episode-and-semantic-event-windows-v2; two16-row sequences per accepted update; fresh current-policy prefix memory";
            ai::AutonomousInput initial;initial.model=role;initial.observation=episodes.front().front().observation;(void)infer(*gpu,weights,revision,initial);
            for(const auto &phase:job.at("schedule")) {
                const auto trainable=growth::phase_mask(graph,phase);const unsigned updates=phase.at("updates");
                growth::require(trainable||updates==0,"A training phase has no trainable matrices");
                growth::require(gpu->set_trainable_matrices(role,trainable),"Trainability change requires a quiescent accepted boundary");
                const auto before=capture_state(*gpu,role,graph);J losses=J::array();LabelCoverage phase_coverage;J phase_sources=J::object();const auto phase_began=Clock::now();
                const auto head_rows_before=frozen_real_head_rows?capture_head_rows(*gpu,role,frozen_real_head_rows):J();
                report["current_phase"]={{"name",phase.at("name")},{"trainable_matrix_mask",trainable},{"before_state",before},{"accepted_in_phase",0}};
                for(unsigned u=0;u<updates;++u) {
                    const unsigned pooled_e=static_cast<unsigned>((accepted+u)%episodes.size()),cycle=static_cast<unsigned>((accepted+u)/episodes.size());
                    const auto pooled_starts=replay_plans[pooled_e].starts(cycle);
                    std::array<growth::SourceWindow,2> windows;
                    if(source_replay)windows=source_replay->windows(accepted+u,replay_plans);
                    else for(unsigned stream=0;stream<2;++stream)windows[stream]={pooled_e,pooled_starts[stream],stream,cycle,episode_sources[pooled_e]};
                    const auto &episode=episodes[windows[0].episode];
                    const std::array starts{windows[0].start,windows[1].start};
                    std::vector<ai::AutonomousSequence> replay;replay.reserve(2);
                    for(const auto &window:windows)replay.push_back(*sequence(*gpu,weights,revision,episodes[window.episode],window.start));
                    growth::require(gpu->submit_autonomous_training_batch(weights,replay,role,revision),"Growth supervised update submission rejected");
                    wait_gpu([&]{return gpu->read_autonomous_training(candidate);});const auto d=gpu->autonomous_training_diagnostics();
                    growth::require(d.valid&&d.values[ai::AutoTrainDemonstrationSteps]==32&&d.values[ai::AutoTrainSteps]==0&&std::isfinite(d.values[ai::AutoTrainDemonstrationLoss]),"Growth update used invalid diagnostics or reinforcement labels");
                    if(!ai::valid_typed_lab_weights(candidate,graph)) {
                        report["invalid_candidate"]=growth::coefficient_validation_diagnostics(candidate,graph,weights);
                        report["invalid_candidate"]["candidate_fnv1a64"]=growth::hash(candidate);
                        report["invalid_candidate"]["last_accepted_fnv1a64"]=growth::hash(weights);
                        report["invalid_candidate"]["accepted_updates_before_failure"]=accepted+u;
                        report["current_phase"]["accepted_loss_prefix"]=losses;
                        report["current_phase"]["failed_episode_seed"]=episode.front().seed;
                        report["current_phase"]["failed_scenario_tag"]=episode.front().scenario;
                        report["current_phase"]["failed_window_starts"]=starts;
                        report["invalid_candidate"]["uncommitted_candidate_discarded"]=gpu->discard_lab_update();
                        throw std::runtime_error("Growth update produced invalid coefficients");
                    }
                    gpu->commit_autonomous_update(++revision);weights.swap(candidate);losses.push_back(d.values[ai::AutoTrainDemonstrationLoss]);
                    J source_windows=J::array();
                    for(const auto &window:windows) {
                        const auto key=std::string(growth::name(window.source));const auto &source_episode=episodes[window.episode];
                        delivered_sources[key]=delivered_sources.value(key,0U)+16;phase_sources[key]=phase_sources.value(key,0U)+16;
                        for(unsigned t=window.start;t<window.start+16;++t){delivered.observe(source_episode[t]);phase_coverage.observe(source_episode[t]);exposed[window.episode][t]=true;}
                        source_windows.push_back({{"source",key},{"stream",window.stream},{"episode",window.episode},{"seed",source_episode.front().seed},
                            {"scenario_tag",source_episode.front().scenario},{"start",window.start},{"rows",16},{"source_episode_visit",window.visit}});
                    }
                    if(source_replay)report["source_window_delivery"].push_back({{"accepted_update",accepted+u+1},{"windows",source_windows}});
                    report["current_phase"]["accepted_in_phase"]=u+1;report["current_phase"]["last_loss"]=d.values[ai::AutoTrainDemonstrationLoss];
                    report["accepted_updates_so_far"]=accepted+u+1;
                    publish_progress(output/"progress.json",{{"phase",phase.at("name")},{"accepted_updates",accepted+u+1},{"phase_updates_completed",u+1},{"phase_updates_planned",updates},
                        {"episode_seed",episode.front().seed},{"scenario_tag",episode.front().scenario},{"window_starts",starts},{"source_windows",source_windows},{"last_loss",d.values[ai::AutoTrainDemonstrationLoss]}});
                }
                accepted+=updates;const auto after=capture_state(*gpu,role,graph);frozen_unchanged(before,after,trainable);
                report["phases"].push_back({{"name",phase.at("name")},{"trainable_matrix_mask",trainable},{"accepted_updates",updates},
                    {"seconds",std::chrono::duration<double>(Clock::now()-phase_began).count()},{"loss_by_update",losses},{"before_state",before},{"after_state",after},{"frozen_state_unchanged",true},
                    {"delivered_label_coverage",phase_coverage.json()},{"delivered_source_rows",phase_sources}});
                if(frozen_real_head_rows) {
                    const auto head_rows_after=capture_head_rows(*gpu,role,frozen_real_head_rows);
                    growth::require(head_rows_before==head_rows_after,"Frozen real-head coefficients or optimizer row state changed");
                    report["phases"].back()["real_head_rows_before"]=head_rows_before;
                    report["phases"].back()["real_head_rows_after"]=head_rows_after;
                }
                const auto phase_name=phase.at("name").get<std::string>();
                if(job.contains("phase_checkpoint_directories")&&job.at("phase_checkpoint_directories").contains(phase_name)) {
                    const fs::path state=job.at("phase_checkpoint_directories").at(phase_name).get<std::string>();
                    const fs::path runtime=job.at("runtime_root").get<std::string>();
                    growth::require(growth::within(state,runtime)&&fs::weakly_canonical(state).root_name()==fs::path("C:"),
                        "Phase checkpoint export requires registered runtime-contained ordinary C state");
                    report["phase_checkpoints"][phase_name]=growth::export_bank(state,weights,role,report["graph"],
                        {{"job_id",job.value("id",std::string{})},{"accepted_updates",accepted},{"diagnostic_stage",phase_name},
                         {"parent",job.value("parent_checkpoint",std::string{})}});
                }
            }
            report["delivered_training_label_coverage"]=delivered.json();unsigned distinct=0;for(const auto &e:exposed)distinct+=std::count(e.begin(),e.end(),true);
            report["delivered_source_rows"]=delivered_sources;
            report["distinct_training_rows_exposed"]=distinct;
            report.erase("current_phase");
            if(job.contains("pre_readout_checkpoint_directory")) {
                growth::require(job.value("fit_readouts",false),"Pre-readout diagnostic export requires an actual subsequent CPU fit");
                const fs::path state=job.at("pre_readout_checkpoint_directory").get<std::string>();
                const fs::path runtime=job.at("runtime_root").get<std::string>();
                growth::require(growth::within(state,runtime)&&fs::weakly_canonical(state).root_name()==fs::path("C:"),
                    "Pre-readout export requires registered runtime-contained ordinary C state");
                report["pre_readout_checkpoint"]=growth::export_bank(state,weights,role,report["graph"],
                    {{"job_id",job.value("id",std::string{})},{"accepted_updates",accepted},
                     {"diagnostic_stage","after GPU training, before CPU real-head fit"},{"parent",job.value("parent_checkpoint",std::string{})}});
            }
            if(job.value("fit_readouts",false)) {
                const auto capture_began=Clock::now();
                publish_progress(output/"progress.json",{{"phase","readout_feature_collection"},{"accepted_updates",accepted},{"episodes_completed",0},{"episodes_total",episodes.size()}});
                growth::ReadoutCache cache;const unsigned budget=job.value("readout_max_rows",640U);
                const auto selected=readout_selection(episodes,budget);
                const unsigned diagnostic_budget=job.value("diagnostic_samples",32U);
                growth::require(diagnostic_budget<=64,"Activation diagnostics are bounded to64 snapshots per job");
                std::set<unsigned> diagnostic_scenarios;
                report["activation_diagnostic_sampling"]={{"maximum_snapshots",diagnostic_budget},{"first_training_episode_per_scenario",true},
                    {"decisions",{0,48}},{"selection_or_holdout_rows_used",false},{"purpose","Descriptive per-layer phase/magnitude and CPU/GPU agreement; not a policy score"}};
                for(const auto &episode:episodes)for(const auto &frame:episode)cache.note_available(frame.observation,frame.label);
                for(unsigned e=0;e<episodes.size();++e) {
                    const auto &episode=episodes[e];const bool diagnose_scenario=diagnostic_scenarios.insert(episode.front().scenario).second;
                    ai::AutonomousInput input;input.model=role;
                    for(unsigned t=0;t<episode.size();++t) {
                        input.observation=episode[t].observation;auto result=infer(*gpu,weights,revision,input);
                        if(diagnose_scenario&&(t==0||t==48)&&report["activation_diagnostics"].size()<diagnostic_budget) {
                            auto diagnostic=growth::activation_diagnostics(weights,input,graph,counts,&result);
                            diagnostic["source_episode"]=e;diagnostic["source_decision"]=t;diagnostic["source_scenario_tag"]=episode[t].scenario;
                            report["activation_diagnostics"].push_back(std::move(diagnostic));
                        }
                        if(selected[e][t]) {
                            std::vector<float> features(2*heads.columns);wait_gpu([&]{return gpu->read_autonomous_readout_features(features);});
                            cache.append(weights,graph,input.observation,episode[t].label,result,features);
                        }
                        input.memory=result.memory;
                    }
                    if((e+1)%4==0||e+1==episodes.size())publish_progress(output/"progress.json",{{"phase","readout_feature_collection"},{"accepted_updates",accepted},{"episodes_completed",e+1},{"episodes_total",episodes.size()}});
                }
                report["readout_feature_collection_seconds"]=std::chrono::duration<double>(Clock::now()-capture_began).count();
                publish_progress(output/"progress.json",{{"phase","cpu_readout_fit"},{"accepted_updates",accepted},{"maximum_cached_rows",budget}});
                const auto fit_began=Clock::now();
                if(job.contains("readout_options")) {
                    const auto &settings=job.at("readout_options");growth::require(settings.is_object(),"Readout options must be an object");
                    for(const auto &[key,value]:settings.items())growth::require(key=="head_rows"||key=="negative_weight"||
                        key=="restore_request_class_mass"||key=="adapt_penalty_to_bounds","Unknown readout option");
                    growth::ReadoutFitOptions fit_options;
                    fit_options.head_rows=settings.value("head_rows",std::vector<unsigned>{});
                    fit_options.negative_weight=settings.value("negative_weight",.125);
                    fit_options.restore_request_class_mass=settings.value("restore_request_class_mass",false);
                    fit_options.adapt_penalty_to_bounds=settings.value("adapt_penalty_to_bounds",true);
                    report["readout_fit"]=cache.fit(weights,graph,fit_options);
                }else report["readout_fit"]=cache.fit(weights,graph);
                report["cpu_readout_fit_seconds"]=std::chrono::duration<double>(Clock::now()-fit_began).count();++revision;
                report["readout_fit_trainability"]={{"separate_final_cpu_phase",true},{"trainable_matrix_mask",1U<<graph.head_matrix},
                    {"critic_trainable",false},{"final_gpu_phase_admits_head_updates",true},{"gpu_optimizer_continues_after_fit",false}};
            }
        }
        annotation_verifier.recheck_all();
        growth::require(growth::hash(std::span(weights).subspan(value_start,2*(heads.columns+1)))==value_hash,"Supervised growth changed the critic coefficients");
        report["accepted_updates"]=accepted;report["rejected_updates"]=0;report["critic_unchanged"]=true;report["final_fnv1a64"]=growth::hash(weights);
        report["native_suites"]=J::array();const auto partition=split(job.value("partition",std::string("selection")));
        growth::require(partition!=micro::Split::Train||job.value("diagnostic_train_evaluation",false),"Autonomous ranking must use independent selection/final cases");
        std::unique_ptr<micro::Session> native_session;
        if(!job.value("cases",J::array()).empty())native_session=std::make_unique<micro::Session>(assets,controls);
        for(const auto &value:job.value("cases",J::array())) {
            report["current_fixture"]={{"case",value},{"role",role},{"partition",job.value("partition",std::string("selection"))}};
            auto setup=spec(value,role,partition,static_cast<unsigned>(report["native_suites"].size()));
            for(const auto &episode:episodes)growth::require(episode.front().seed!=setup.seed,"Native evaluation seed overlaps training");
            growth::PolicyTrace trace;const bool trace_policy=job.value("record_policy_signatures",false);
            auto episode=native_session->run(setup,micro::Mode::Frozen,[&](const auto &input){growth::require(input.model==role,"Native pilot class differs");
                auto result=infer(*gpu,weights,revision,input);if(trace_policy)trace.observe(input,result);return result;});
            if(trace_policy)episode.metrics["policy_signature"]=trace.json();
            report["native_suites"].push_back(episode.metrics);
            publish_progress(output/"progress.json",{{"phase","native_evaluation"},{"accepted_updates",accepted},{"native_episodes_completed",report["native_suites"].size()}});
        }
        report.erase("current_fixture");
        // Every microarena World and pending inference has settled. Release its
        // all-class CPU snapshots before a retention helper creates its own.
        native_session.reset();
        report["microarena_session_released_before_retention"]=true;
        if(job.contains("retention")) {
            const auto &r=job.at("retention");const fs::path root=assets.parent_path();
            const auto first_seed=r.at("seed").get<std::uint32_t>();const auto seed_count=r.value("episodes",4U);
            for(const auto &episode:episodes)growth::require(episode.front().seed<first_seed||std::uint64_t(episode.front().seed)>=std::uint64_t(first_seed)+seed_count,"Retention evaluation seeds overlap a training corpus");
            const auto route=r.value("focus_routing",std::string("none"));
            growth::require(route=="none"||route=="canonical","Unknown retention focus-input routing");
            const auto routing=route=="canonical"?curved::activation_lab_native::FocusRouting::Canonical:curved::activation_lab_native::FocusRouting::None;
            report["retention_input_route"]=route;
            for(const auto &scenario:r.value("scenarios",J::array({"foundation","contacts"}))) {
                auto result=curved::activation_lab_native::evaluate(root,role,*gpu,weights,revision,r.value("episodes",4U),r.at("seed"),scenario.get<std::string>(),
                    false,false,false,{},false,false,routing,{},false,false,false,nullptr,{},&graph,controls);
                report["retention"].push_back({{"scenario",scenario},{"outcome",result}});
            }
        }
        if(job.value("export_checkpoint",false)) {
            const fs::path state=job.at("state_directory").get<std::string>(),runtime=job.at("runtime_root").get<std::string>();
            growth::require(growth::within(state,runtime)&&fs::weakly_canonical(state).root_name()==fs::path("C:"),"Export requires registered runtime-contained ordinary C state");
            J provenance={{"job_id",job.value("id",std::string{})},{"accepted_updates",accepted},{"parent",job.value("parent_checkpoint",std::string{})}};
            if(frozen_real_head_rows)provenance["training_objective"]=report.at("training_objective");
            report["checkpoint"]=growth::export_bank(state,weights,role,report["graph"],provenance);
        }
        report["gpu_buffer_bytes"]=gpu->autonomous_allocated_bytes();report["total_seconds"]=std::chrono::duration<double>(Clock::now()-began).count();
        report["completed"]=true;
        publish_progress(output/"progress.json",{{"phase","complete"},{"accepted_updates",accepted},{"checkpoint_saved",job.value("export_checkpoint",false)}});
        report["telemetry_publication"]=telemetry();growth::write_json(output/"results.json",report);
        std::cout<<"Completed growth class"<<role<<" accepted"<<accepted<<" seconds"<<report["total_seconds"]<<'\n';return 0;
    }catch(const std::exception &e) {
        std::cerr<<e.what()<<'\n';if(!output.empty())try {
            if(const auto *admission=dynamic_cast<const micro::AdmissionError*>(&e)) {
                report["failure_kind"]="fixture_admission";report["fixture_admission"]=admission->diagnostics;report["policy_score"]=nullptr;
            }
            report["completed"]=false;report["failure"]=e.what();growth::write_json(output/"incomplete-results.json",report);
            growth::write_json(output/"failure.json",{{"completed",false},{"error",e.what()}});
        }catch(...){}return 1;
    }
}
