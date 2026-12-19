#include "typed_microarena.hpp"
#include "sim/autonomous_objectives.hpp"
#include "sim/weapon.hpp"
#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numbers>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>

namespace micro=curved::typed_microarena;
namespace ai=curved::combat_ai;
using Json=nlohmann::json;
namespace {
void require(bool value,const char *message){if(!value)throw std::runtime_error(message);}
unsigned number(std::string_view value){unsigned n=0;const auto p=std::from_chars(value.data(),value.data()+value.size(),n);require(p.ec==std::errc{}&&p.ptr==value.data()+value.size(),"Expected unsigned integer");return n;}
micro::Split split(std::string_view text){if(text=="train")return micro::Split::Train;if(text=="selection")return micro::Split::Selection;if(text=="final-holdout")return micro::Split::FinalHoldout;throw std::invalid_argument("Expected train,selection or final-holdout");}
ai::AutonomousOutput idle(const ai::AutonomousInput &input){ai::AutonomousOutput output{};output.typed_clocked=true;output.memory=input.memory;
    output.focus_logits.fill(-20);output.focus_logits[ai::autonomous_none]=20;output.goal_logits=output.focus_logits;output.request_logits.fill(-20);return output;}
bool same_facts(const ai::TypedFacts &a,const ai::TypedFacts &b) {
    const auto self=[](const auto &s){return std::tie(s.valid,s.resource,s.water_present,s.water_mode,s.submerged,s.breath_capacity,
        s.measurement_seconds,s.measurement_known,s.requested,s.accepted,s.support,s.faction,s.combat_seconds,s.idle_seconds,s.in_combat,s.capabilities);};
    if(self(a.self)!=self(b.self))return false;
    const auto timer=[](const auto &v){return std::tie(v.remaining,v.duration,v.duration_known,v.active);};
    for(unsigned i=0;i<a.self.timers.size();++i)if(timer(a.self.timers[i])!=timer(b.self.timers[i]))return false;
    const auto ability=[](const auto &v){return std::tie(v.cost,v.capacity,v.cooldown,v.current,v.resource,v.present,v.cost_known,v.kind,v.identity);};
    for(unsigned i=0;i<a.self.abilities.size();++i)if(ability(a.self.abilities[i])!=ability(b.self.abilities[i]))return false;
    const auto object=[](const auto &v){return std::tie(v.identity,v.parent,v.valid,v.actor,v.direction_known,v.velocity_known,v.state_known,
        v.orientation_known,v.fine_kind,v.knowledge,v.current_goal,v.current_focus,v.stamina_capacity,v.windup_duration,v.recovery_duration,
        v.phase_duration,v.windup_known,v.recovery_known,v.phase_known,v.scene_seconds,v.combat_seconds,v.idle_seconds,v.in_combat,v.capabilities,v.variant);};
    for(unsigned i=0;i<a.objects.size();++i)if(object(a.objects[i])!=object(b.objects[i]))return false;
    return true;
}
Json observation_difference(const ai::AutonomousObservation &a,const ai::AutonomousObservation &b) {
    Json first=nullptr;
    const auto inspect=[&](std::string path,const auto &x,const auto &y){if(first.is_null()&&x!=y)first={{"path",path},{"fresh",x},{"reused",y}};};
    for(unsigned i=0;i<a.self.size();++i)inspect("self["+std::to_string(i)+"]",a.self[i],b.self[i]);
    for(unsigned i=0;i<a.objects.size();++i)for(unsigned j=0;j<a.objects[i].size();++j)
        inspect("objects["+std::to_string(i)+"]["+std::to_string(j)+"]",a.objects[i][j],b.objects[i][j]);
    inspect("weapon_mask",a.weapon_mask,b.weapon_mask);inspect("trigger_mask",a.trigger_mask,b.trigger_mask);
#define SELF(field) inspect("typed.self." #field,a.typed.self.field,b.typed.self.field)
    SELF(valid);SELF(resource);SELF(water_present);SELF(water_mode);SELF(submerged);SELF(breath_capacity);
    SELF(measurement_seconds);SELF(measurement_known);SELF(requested);SELF(accepted);SELF(faction);
    SELF(combat_seconds);SELF(idle_seconds);SELF(in_combat);SELF(capabilities);
#undef SELF
    for(unsigned i=0;i<a.typed.self.support.size();++i)inspect("typed.self.support["+std::to_string(i)+"]",a.typed.self.support[i],b.typed.self.support[i]);
    for(unsigned i=0;i<a.typed.self.timers.size();++i){const auto &x=a.typed.self.timers[i],&y=b.typed.self.timers[i];
        const auto at="typed.self.timers["+std::to_string(i)+"].";
#define FIELD(field) inspect(at+#field,x.field,y.field)
        FIELD(remaining);FIELD(duration);FIELD(duration_known);FIELD(active);
#undef FIELD
    }
    for(unsigned i=0;i<a.typed.self.abilities.size();++i){const auto &x=a.typed.self.abilities[i],&y=b.typed.self.abilities[i];
        const auto at="typed.self.abilities["+std::to_string(i)+"].";
#define FIELD(field) inspect(at+#field,x.field,y.field)
        FIELD(cost);FIELD(capacity);FIELD(cooldown);FIELD(current);FIELD(resource);FIELD(present);FIELD(cost_known);FIELD(kind);FIELD(identity);
#undef FIELD
    }
    for(unsigned i=0;i<a.typed.objects.size();++i){const auto &x=a.typed.objects[i],&y=b.typed.objects[i];const auto at="typed.objects["+std::to_string(i)+"].";
#define FIELD(field) inspect(at+#field,x.field,y.field)
        FIELD(identity);FIELD(parent);FIELD(valid);FIELD(actor);FIELD(direction_known);FIELD(velocity_known);FIELD(state_known);
        FIELD(orientation_known);FIELD(fine_kind);FIELD(knowledge);FIELD(current_goal);FIELD(current_focus);FIELD(stamina_capacity);
        FIELD(windup_duration);FIELD(recovery_duration);FIELD(phase_duration);FIELD(windup_known);FIELD(recovery_known);FIELD(phase_known);
        FIELD(scene_seconds);FIELD(combat_seconds);FIELD(idle_seconds);FIELD(in_combat);FIELD(capabilities);FIELD(variant);
#undef FIELD
    }
    return first;
}
Json frame_context(const micro::Episode &episode,unsigned at) {
    const auto &frame=episode.frames[at];Json actors=Json::array();
    for(unsigned i=0;i<ai::autonomous_actor_rows;++i)if(frame.observation.objects[i][ai::AutoPresent]>0){const auto &fact=frame.observation.typed.objects[i];
        actors.push_back({{"slot",i},{"identity",fact.identity},{"world_epoch",fact.identity>>32},{"local_identity",fact.identity&0xffffffffULL},
            {"current_goal",fact.current_goal},{"current_focus",fact.current_focus}});}
    Json previous=nullptr;if(at){const auto &label=episode.frames[at-1].label;
        previous={{"focus",label.focus},{"goal",label.goal},{"goal_active",label.goal_active},{"requests",label.semantic_requests}};}
    return {{"episode",frame.episode},{"decision",frame.decision},{"tick",frame.tick},{"role",frame.role},{"seed",frame.seed},
        {"scenario",micro::name(static_cast<micro::Scenario>(frame.scenario))},{"layout",frame.layout},{"actor_contacts",actors},
        {"previous_label",previous},{"current_label_goal",frame.label.goal},{"current_label_goal_active",frame.label.goal_active},
        {"native_requested",frame.observation.typed.self.requested},{"native_accepted",frame.observation.typed.self.accepted},
        {"first_incoming_memory_max_abs",episode.metrics.at("initial_incoming_memory_max_abs")},
        {"incoming_memory_max_abs",episode.metrics.at("decision_context").at("incoming_memory_max_abs").at(at)},
        {"prior_native_goal_id",episode.metrics.at("decision_context").at("prior_native_goal_ids").at(at)},
        {"continuity_max_error",episode.metrics.at("recurrent_continuity_max_error")},{"outgoing_memory_max_abs",episode.metrics.at("outgoing_memory_max_abs")},
        {"pilot_identity",episode.metrics.at("physical").at("pilot_identity")},{"pilot_world_epoch",episode.metrics.at("physical").at("pilot_world_epoch")},
        {"execution",episode.metrics.at("execution")}};
}
void hash_word(std::uint64_t &hash,std::uint32_t word){for(unsigned byte=0;byte<4;++byte){hash^=(word>>(8*byte))&255U;hash*=1099511628211ULL;}}
void hash_float(std::uint64_t &hash,float value){hash_word(hash,std::bit_cast<std::uint32_t>(value));}
Json compare_episode(const micro::Episode &fresh,const micro::Episode &reused) {
    auto a=fresh.metrics,b=reused.metrics;
    for(auto *metrics:{&a,&b}){auto &execution=metrics->at("execution");
        require(execution.at("learner_settled_at_boundary")==true&&execution.at("pending_bridge_inference_at_boundary")==false,
                "Session boundary left unsettled/pending inference");
        for(const char *key:{"learner_initialization_seconds","world_setup_seconds","rollout_and_boundary_seconds","session_episode_index","learner_reused"})execution.erase(key);
        metrics->erase("episode");}
    require(fresh.frames.size()==reused.frames.size(),"Fresh/reused frame counts differ");
    require(!fresh.frames.empty()&&fresh.frames.front().label.goal_active==1&&reused.frames.front().label.goal_active==1,
            "Session episode did not begin with a native goal decision");
    require(a.at("initial_incoming_memory_max_abs")==0&&a.at("recurrent_continuity_max_error")==0&&
            a.at("accepted_training_updates")==0&&a.at("rejected_training_updates")==0&&a.at("missed_native_decisions")==0,
            "Session reset/continuity/update/miss invariant failed");
    std::uint64_t encoded_hash=14695981039346656037ULL,label_hash=encoded_hash;
    ai::TypedPacket x{},y{};
    for(unsigned i=0;i<fresh.frames.size();++i){const auto &p=fresh.frames[i],&q=reused.frames[i];
        const auto identity=[](const auto &f){return std::tie(f.decision,f.tick,f.seed,f.role,f.scenario,f.layout,f.split);};
        require(identity(p)==identity(q),"Session frame identity/cadence differs");
        require(p.episode==fresh.spec.episode&&q.episode==reused.spec.episode,"Session episode ordinal did not match its own Spec");
        require(p.decision==i&&(!i||p.tick==fresh.frames[i-1].tick+3),"Session frame cadence is not three native ticks");
        const auto &u=p.observation,&v=q.observation;
        ai::encode_typed_observation(u,x);ai::encode_typed_observation(v,y);
        if(u.self!=v.self||u.objects!=v.objects||u.weapon_mask!=v.weapon_mask||u.trigger_mask!=v.trigger_mask||!same_facts(u.typed,v.typed)){
            Json encoded=nullptr;for(unsigned k=0;k<x.size();++k)if(x[k]!=y[k]){encoded={{"column",k},{"feature",ai::typed_feature_schema().at(k).name},
                {"fresh",{x[k].real(),x[k].imag()}},{"reused",{y[k].real(),y[k].imag()}}};break;}
            throw std::runtime_error("Fresh/reused original native observations differ: "+Json{{"first_difference",observation_difference(u,v)},
                {"first_encoded_difference",encoded},{"fresh_context",frame_context(fresh,i)},{"reused_context",frame_context(reused,i)}}.dump());
        }
        for(unsigned k=0;k<x.size();++k){if(std::bit_cast<std::uint32_t>(x[k].real())!=std::bit_cast<std::uint32_t>(y[k].real())||
                std::bit_cast<std::uint32_t>(x[k].imag())!=std::bit_cast<std::uint32_t>(y[k].imag()))
            throw std::runtime_error("Fresh/reused encoded TypedPacket differs: "+Json{{"column",k},{"feature",ai::typed_feature_schema().at(k).name},
                {"fresh",{x[k].real(),x[k].imag()}},{"reused",{y[k].real(),y[k].imag()}},
                {"fresh_component_bits",{std::bit_cast<std::uint32_t>(x[k].real()),std::bit_cast<std::uint32_t>(x[k].imag())}},
                {"reused_component_bits",{std::bit_cast<std::uint32_t>(y[k].real()),std::bit_cast<std::uint32_t>(y[k].imag())}},
                {"fresh_context",frame_context(fresh,i)},{"reused_context",frame_context(reused,i)}}.dump());
            hash_float(encoded_hash,x[k].real());hash_float(encoded_hash,x[k].imag());}
        hash_word(encoded_hash,u.weapon_mask);hash_word(encoded_hash,u.trigger_mask);
        const auto behavior=[](const auto &label){return std::tie(label.controls,label.log_probability,label.value,label.weapon,label.triggers,
            label.focus,label.goal,label.goal_active,label.semantic_requests);};
        require(behavior(p.label)==behavior(q.label),"Fresh/reused behavior labels differ");
        for(float value:p.label.controls)hash_float(label_hash,value);
        hash_float(label_hash,p.label.log_probability);hash_float(label_hash,p.label.value);
        for(unsigned word:{p.label.weapon,p.label.triggers,p.label.focus,p.label.goal,p.label.goal_active,p.label.semantic_requests})hash_word(label_hash,word);
    }
    if(a!=b)throw std::runtime_error("Fresh/reused native metric mismatch: "+Json::diff(a,b).dump());
    return {{"passed",true},{"frames_compared",fresh.frames.size()},{"encoded_input_fnv1a64_decimal",std::to_string(encoded_hash)},
        {"behavior_fields_fnv1a64_decimal",std::to_string(label_hash)},
        {"comparison","All original observation fields, encoded float component bits, masks and behavior fields; no padding-byte comparisons"},
        {"excluded_fields",{"execution.learner_initialization_seconds","execution.world_setup_seconds","execution.rollout_and_boundary_seconds",
            "execution.session_episode_index","execution.learner_reused","episode ordinal metadata"}}};
}
struct ParityCase {micro::Scenario scenario;unsigned seed,seconds;micro::Mode mode;bool memory_control;};
constexpr ParityCase parity_cases[]={{micro::Scenario::MountNear,370145,24,micro::Mode::Teacher,false},
        {micro::Scenario::Capture,370303,8,micro::Mode::Frozen,true},
        {micro::Scenario::FocusSupport,370247,24,micro::Mode::Teacher,false},
        {micro::Scenario::Capture,370319,8,micro::Mode::Frozen,false}};
micro::Spec parity_specification(const ParityCase &test,unsigned ordinal){micro::Spec spec;spec.role=1;spec.seed=test.seed;spec.layout=0;
    spec.scenario=test.scenario;spec.horizon_seconds=test.seconds;spec.episode=ordinal;return spec;}
micro::Policy parity_callback(const ParityCase &test){micro::Policy policy;
        if(test.mode==micro::Mode::Frozen)policy=[write_memory=test.memory_control](const auto &input){auto output=idle(input);
            if(write_memory)output.memory[0]+=.125f;return output;};return policy;}
void parity_outcome(const micro::Episode &episode,const ParityCase &test) {
    require(episode.metrics.at("passed")== (test.mode==micro::Mode::Teacher),"Qualified teacher or idle negative-control physical outcome changed");
    if(test.memory_control)require(episode.metrics.at("outgoing_memory_max_abs").get<double>()>0,"Synthetic recurrent control did not write memory");
}
struct ParityHeader {
    std::array<char,8> magic{'T','M','R','E','F','0','1','\0'};
    std::uint32_t version=1,typed_schema=ai::typed_schema_version,header_bytes=sizeof(ParityHeader),frame_bytes=sizeof(micro::Frame);
    std::uint32_t frames=0,case_index=0;
    std::uint64_t frames_fnv1a64=0;
};
void exclusive_write(const std::filesystem::path &path,std::span<const std::byte> bytes) {
#ifdef _WIN32
    auto *file=_wfopen(path.c_str(),L"wbx");
#else
    auto *file=std::fopen(path.c_str(),"wbx");
#endif
    require(file!=nullptr,"Preserve existing parity trace; exclusive creation failed");
    const bool ok=std::fwrite(bytes.data(),1,bytes.size(),file)==bytes.size();const int closed=std::fclose(file);
    require(ok&&closed==0,"Parity trace write failed; preserve partial file");
}
void record_session_reference(const std::filesystem::path &root,const std::filesystem::path &directory) {
    namespace fs=std::filesystem;
    require(!fs::exists(directory),"Parity reference requires a fresh directory; preserve prior traces");
    fs::create_directories(directory);Json rows=Json::array();unsigned index=0;
    // This arm must start in a fresh process and construct precisely these four
    // Worlds. Native epochs are part of the real encoded actor identities.
    for(const auto &test:parity_cases){const auto fresh=micro::run_episode(root/"assets",parity_specification(test,index),test.mode,parity_callback(test));
        parity_outcome(fresh,test);
        require(fresh.metrics.at("physical").at("pilot_world_epoch")==index+1,"Reference arm was not started in a fresh isolated process");
        ParityHeader header;header.frames=static_cast<unsigned>(fresh.frames.size());header.case_index=index;header.frames_fnv1a64=micro::digest(fresh.frames);
        require(header.frames==test.seconds*10,"Reference arm has an incomplete decision cadence");
        std::vector<std::byte> bytes(sizeof(header)+fresh.frames.size()*sizeof(micro::Frame));
        const auto prefix=std::as_bytes(std::span(&header,1)),payload=std::as_bytes(std::span(fresh.frames));
        std::copy(prefix.begin(),prefix.end(),bytes.begin());std::copy(payload.begin(),payload.end(),bytes.begin()+sizeof(header));
        const auto filename="case-"+std::to_string(index)+".parity-frames";exclusive_write(directory/filename,bytes);
        rows.push_back({{"index",index},{"filename",filename},{"frames",header.frames},{"frames_fnv1a64_decimal",std::to_string(header.frames_fnv1a64)},
            {"scenario",micro::name(test.scenario)},{"seed",test.seed},{"seconds",test.seconds},{"role_index",1},{"layout",0},
            {"synthetic_state_reset_control",test.memory_control},{"metrics",fresh.metrics}});
        std::cout<<Json{{"stage","session-parity-reference"},{"index",index},{"scenario",micro::name(test.scenario)}}.dump()<<'\n'<<std::flush;++index;
    }
    const Json manifest={{"schema","typed-microarena-parity-reference-v1"},{"passed",true},{"cases",rows},{"GPU_used",false},
        {"training_corpus",false},{"identity_scope","Fresh isolated process; native world epochs1..4; no identity/input normalization"},
        {"limits",{"Diagnostic-only Frames use distinct parity magic and must never enter training","FNV checks payload integrity; scientific equality uses individual fields and encoded components"}}};
    const auto text=manifest.dump(2)+"\n";exclusive_write(directory/"reference.json",std::as_bytes(std::span(text.data(),text.size())));
    std::cout<<manifest.dump(2)<<'\n';
}
std::vector<micro::Episode> read_session_reference(const std::filesystem::path &directory) {
    namespace fs=std::filesystem;const auto metadata=directory/"reference.json";
    require(fs::file_size(metadata)<=1024*1024,"Parity reference metadata exceeds its bound");
    Json manifest;{std::ifstream file(metadata);file>>manifest;}
    require(manifest.at("schema")=="typed-microarena-parity-reference-v1"&&manifest.at("passed")==true&&
        manifest.at("training_corpus")==false&&manifest.at("cases").size()==std::size(parity_cases),"Invalid parity reference manifest");
    std::vector<micro::Episode> references;unsigned index=0;
    for(const auto &test:parity_cases){const auto &row=manifest.at("cases").at(index);
        const auto filename="case-"+std::to_string(index)+".parity-frames";const auto path=directory/filename;
        require(row.at("index")==index&&row.at("filename")==filename&&row.at("frames")==test.seconds*10&&
            row.at("scenario")==micro::name(test.scenario)&&row.at("seed")==test.seed&&row.at("seconds")==test.seconds&&
            row.at("role_index")==1&&row.at("layout")==0&&row.at("synthetic_state_reset_control")==test.memory_control,
            "Parity reference case schedule differs");
        require(fs::file_size(path)==sizeof(ParityHeader)+std::uint64_t(test.seconds*10)*sizeof(micro::Frame),"Parity reference byte bound/ABI differs");
        ParityHeader header{},expected{};std::ifstream file(path,std::ios::binary);file.read(reinterpret_cast<char*>(&header),sizeof(header));
        require(bool(file)&&header.magic==expected.magic&&header.version==1&&header.typed_schema==ai::typed_schema_version&&
            header.header_bytes==sizeof(header)&&header.frame_bytes==sizeof(micro::Frame)&&header.frames==test.seconds*10&&header.case_index==index,
            "Parity-only reference header/schema differs; training corpora are not accepted");
        micro::Episode episode;episode.spec=parity_specification(test,index);episode.metrics=row.at("metrics");episode.frames.resize(header.frames);
        file.read(reinterpret_cast<char*>(episode.frames.data()),episode.frames.size()*sizeof(micro::Frame));
        require(bool(file)&&micro::digest(episode.frames)==header.frames_fnv1a64&&row.at("frames_fnv1a64_decimal")==std::to_string(header.frames_fnv1a64),
            "Parity reference payload integrity differs");
        for(const auto &frame:episode.frames)micro::validate_frame(frame);
        parity_outcome(episode,test);require(episode.metrics.at("physical").at("pilot_world_epoch")==index+1,"Reference world identity scope differs");
        references.push_back(std::move(episode));++index;
    }
    return references;
}
void session_parity(const std::filesystem::path &root,const std::filesystem::path &directory) {
    Json rows=Json::array();const auto references=read_session_reference(directory);unsigned index=0;
    micro::Session session(root/"assets");index=0;
    for(const auto &test:parity_cases){const auto &fresh=references[index];
        const auto reused=session.run(parity_specification(test,100+index),test.mode,parity_callback(test));parity_outcome(reused,test);
        require(reused.metrics.at("physical").at("pilot_world_epoch")==index+1,"Reused arm was not started in a fresh isolated process");
        auto proof=compare_episode(fresh,reused);
        proof["scenario"]=micro::name(test.scenario);proof["seed"]=test.seed;proof["role_index"]=1;
        proof["synthetic_state_reset_control"]=test.memory_control;proof["teacher_actions_executed"]=test.mode==micro::Mode::Teacher;
        proof["fresh_metrics"]=fresh.metrics;proof["reused_metrics"]=reused.metrics;
        rows.push_back(std::move(proof));
        std::cout<<Json{{"stage","session-parity-case"},{"index",index},{"scenario",micro::name(test.scenario)},{"passed",true}}.dump()<<'\n'<<std::flush;
        ++index;
    }
    std::cout<<Json{{"schema","typed-microarena-session-parity-v1"},{"passed",true},{"cases",rows},
        {"GPU_used",false},{"accepted_training_updates",0},{"no_actual_battleground_loaded",true},
        {"reference_directory",directory.string()},{"identity_scope","Two isolated processes with exactly matched native World creation order; full actor IDs and encoded inputs preserved"},
        {"limits",{"Synthetic nonzero-memory and idle controls are reset/negative controls, not NN competence",
                   "Session reuse amortizes constructor work; CPU full-bank storage remains allocated",
                   "Only the declared case/role/seed/layout/horizon combinations are qualified by this receipt"}}}.dump(2)<<'\n';
}
template<class F> void rejects(F action,std::string_view expected){bool rejected=false;try{action();}catch(const std::exception &e){rejected=std::string_view(e.what()).find(expected)!=std::string_view::npos;}require(rejected,"Expected codec/partition rejection was not observed");}
void annotation_codec_tests(const std::filesystem::path &target){
    namespace fs=std::filesystem;require(!fs::exists(target),"Preserve prior annotation codec fixtures");fs::create_directories(target);
    Json checks=Json::array();const auto checked=[&](std::string_view label){checks.push_back({{"test",label},{"passed",true}});};
    // Synthetic ABI/provenance fixtures only. Stub pin verifiers below test
    // callback enforcement, NOT cryptographic SHA or native Teacher success.
    const std::string dummy_sha(64,'a');const Json pin={{"path","codec-only-nonexistent-receipt"},{"sha256",dummy_sha}};
    micro::AnnotatedEpisode e;e.episode.spec.scenario=micro::Scenario::FocusSupport;e.episode.spec.horizon_seconds=8;
    const auto &s=e.episode.spec;auto physical=micro::physical_recipe(s);physical["admitted_geometry_fnv1a64"]="codec-only-not-native";
    physical["admission"]={{"passed",true},{"codec_fixture_only",true}};
    e.provenance={{"round",0U},{"source_policy",{{"weights",pin},{"runtime",pin},{"graph_identity","codec-only"},{"route_identity","original-input-codec-only"}}},
        {"seed_registry",pin},{"disjoint_train_seed_audit",pin},{"ordinary_teacher_qualification",pin}};
    e.provenance["disjoint_train_seed_audit"]["passed"]=true;
    e.provenance["ordinary_teacher_qualification"]["case"]={{"passed",true},{"role_index",s.role},{"seed",s.seed},{"layout",s.layout},
        {"scenario",micro::name(s.scenario)},{"oracle_revision",micro::oracle_revision},{"requested_geometry_fnv1a64",physical.at("requested_geometry_fnv1a64")},
        {"horizon_seconds",s.horizon_seconds},{"frames",s.horizon_seconds*10},{"ticks",s.horizon_seconds*30},
        {"admitted_geometry_fnv1a64",physical.at("admitted_geometry_fnv1a64")}};
    const auto segments=[](bool mixed,unsigned size){Json rows=Json::array({{{"first_decision",0},{"end_decision_exclusive",mixed?32U:size},
        {"controller","frozen-learner"},{"teacher_actions_executed",false}}});
        if(mixed)rows.push_back({{"first_decision",32},{"end_decision_exclusive",size},{"controller","native-teacher-with-shadow-memory"},{"teacher_actions_executed",true}});return rows;};
    e.episode.metrics={{"schema","typed-microarena-annotated-episode-v1"},{"codec_fixture_only",true},{"oracle_revision",micro::oracle_revision},
        {"purpose","training-augmentation"},{"label_provenance","observation-only-native-expert"},{"behavior_provenance","frozen-learner"},
        {"competency_qualification",false},{"annotation_admissible",true},{"teacher_actions_executed",false},
        {"teacher_actions_executed_any",false},{"teacher_actions_executed_all",false},{"no_model_memory_labels",true},
        {"accepted_training_updates",0},{"rejected_training_updates",0},{"missed_native_decisions",0},{"recurrent_continuity_max_error",0},
        {"initial_incoming_memory_max_abs",0},{"reinforcement_rows",0},{"passed",false},{"failure_reasons",{"synthetic-codec-only-no-native-world"}},
        {"physical_recipe",physical},{"behavior_segments",segments(false,80)}};
    const ai::AutonomousMemory zero{};std::uint64_t zero_hash=14695981039346656037ULL;
    for(auto byte:std::as_bytes(std::span(zero))){zero_hash^=std::to_integer<unsigned char>(byte);zero_hash*=1099511628211ULL;}
    for(unsigned i=0;i<80;++i){micro::AnnotatedFrame r{};r.frame.seed=s.seed;r.frame.role=s.role;r.frame.scenario=static_cast<unsigned>(s.scenario);
        r.frame.layout=s.layout;r.frame.split=s.split;r.frame.tick=1+3*i;r.frame.decision=i;r.frame.label.goal_active=i%10==0;
        auto &o=r.frame.observation;o.typed.self.valid=1;o.self[ai::AutoClass]=float(s.role);o.trigger_mask=0;
        constexpr auto site=ai::autonomous_actor_rows;
        o.objects[site][ai::AutoPresent]=o.objects[site][ai::AutoGoalEligible]=1;
        o.typed.objects[site].valid=1;o.typed.objects[site].identity=0x8001000000000011ULL;
        r.sampled_request.goal_index=site;r.sampled_request.goal_id=o.typed.objects[site].identity;
        r.sampled_request.goal_changed=i==0;
        r.sampled_action_present=1;r.native_choice_tick=r.frame.tick;r.incoming_memory_fnv1a64=r.outgoing_memory_fnv1a64=zero_hash;
        e.records.push_back(r);e.episode.frames.push_back(r.frame);}
    micro::AnnotationOptions options;options.provenance=e.provenance;micro::validate_annotation_options(s,options);
    auto bad=options;bad.provenance["ordinary_teacher_qualification"]["case"]["passed"]=false;
    rejects([&]{micro::validate_annotation_options(s,bad);},"exact passed ordinary Teacher");
    bad=options;bad.provenance["ordinary_teacher_qualification"]["case"]["horizon_seconds"]=24;
    rejects([&]{micro::validate_annotation_options(s,bad);},"exact passed ordinary Teacher");
    bad=options;bad.provenance["ordinary_teacher_qualification"]["case"]["frames"]=240;
    rejects([&]{micro::validate_annotation_options(s,bad);},"exact passed ordinary Teacher");
    bad=options;bad.provenance["ordinary_teacher_qualification"]["case"]["ticks"]=720;
    rejects([&]{micro::validate_annotation_options(s,bad);},"exact passed ordinary Teacher");
    checked("Teacher_horizon_frame_and_tick_counts_match_exact_requested_annotation_horizon");
    bad=options;bad.provenance["disjoint_train_seed_audit"]["passed"]=false;
    rejects([&]{micro::validate_annotation_options(s,bad);},"passed disjointness");
    bad=options;bad.execution=micro::AnnotationExecution::TakeoverAfter32;
    rejects([&]{micro::validate_annotation_options(s,bad);},"recovery-diagnostic only");
    auto held=s;held.split=micro::Split::Selection;held.seed|=1U<<30;held.layout=4;
    rejects([&]{micro::validate_annotation_options(held,options);},"require TRAIN");
    checked("exact_teacher_seed_partition_and_diagnostic_only_takeover_guards");
    require(micro::annotation_controller(micro::AnnotationExecution::TakeoverAfter32,31)==micro::AnnotationController::FrozenLearner&&
        micro::annotation_controller(micro::AnnotationExecution::TakeoverAfter32,32)==micro::AnnotationController::NativeTeacherWithShadowMemory,
        "Takeover did not switch exactly at32");checked("takeover_boundary32");
    const auto binary=target/"annotated.bin",metadata=target/"annotated.json";
    // Different values in the formerly implicit gap must not affect new wire
    // output, and canonicalization must not rewrite the caller's records.
    for(unsigned i=0;i<e.records.size();++i)e.records[i].wire_reserved=0xa5a50000U+i;
    micro::write_annotated_corpus(binary,metadata,std::span(&e,1));
    rejects([&]{micro::read_corpus(binary);},"ABI/bounds");
    rejects([&]{micro::write_corpus(target/"ordinary.bin",target/"ordinary.json",std::span(&e.episode,1));},"distinct corpus writer");
    checked("annotated_records_never_ordinary_teacher_format");
    unsigned verified_files=0,verified_provenance=0;micro::AnnotationReadPins pins;
    pins.binary_sha256=pins.metadata_sha256=dummy_sha;pins.expected_identity={{"source_policy",e.provenance.at("source_policy")},{"round",0U}};
    pins.verify_file=[&](const auto &,std::string_view digest){++verified_files;return digest==dummy_sha;};
    pins.verify_provenance=[&](const auto &p){++verified_provenance;return p==e.provenance;};
    const auto read=micro::read_annotated_corpus(binary,metadata,pins);
    require(read.episodes.size()==1&&read.episodes[0].episode.frames.size()==80&&read.records.size()==80&&
        read.episodes[0].episode.metrics.at("passed")==false&&verified_files==4&&verified_provenance==1,"Annotation roundtrip/callback checks differ");
    require(std::all_of(read.records.begin(),read.records.end(),[](const auto &r){return r.wire_reserved==0;})&&
        e.records[0].wire_reserved==0xa5a50000U&&read.manifest.at("wire_reserved_contract")==micro::annotation_wire_reserved_contract,
        "Annotation reserved word was not canonicalized on a private copy");
    auto alternate=e;for(auto &r:alternate.records)r.wire_reserved=0x5a5a5a5aU;
    const auto alternate_binary=target/"alternate.bin",alternate_metadata=target/"alternate.json";
    micro::write_annotated_corpus(alternate_binary,alternate_metadata,std::span(&alternate,1));
    const auto alternate_read=micro::read_annotated_corpus(alternate_binary,alternate_metadata,pins);
    require(std::equal(std::as_bytes(std::span(read.records)).begin(),std::as_bytes(std::span(read.records)).end(),
        std::as_bytes(std::span(alternate_read.records)).begin()),"Reserved-word inputs changed canonical payload bytes");
    checked("canonical_reserved_word_exact_payload_and_immutable_caller_records");
    // Synthesize an authenticated historical v1 payload with arbitrary old
    // padding. New readers retain it; a declared canonical payload must be zero.
    const auto wire_variant=[&](std::string_view stem,bool declared,std::uint32_t reserved,bool change_identity=false) {
        auto manifest=read.manifest;auto records=read.records;
        for(auto &r:records)r.wire_reserved=reserved;
        if(change_identity)records[0].sampled_request.goal_id^=1ULL<<44;
        const auto digest=[](std::span<const std::byte> bytes){std::uint64_t h=14695981039346656037ULL;
            for(auto b:bytes){h^=std::to_integer<unsigned char>(b);h*=1099511628211ULL;}return h;};
        micro::AnnotatedHeader header;header.frame_count=unsigned(records.size());header.episode_count=1;
        header.payload_fnv1a64=digest(std::as_bytes(std::span(records)));
        std::array<char,16> hex{};const auto converted=std::to_chars(hex.data(),hex.data()+hex.size(),header.payload_fnv1a64,16);
        require(converted.ec==std::errc{},"Cannot encode fixture payload hash");
        manifest["payload_fnv1a64"]=std::string(hex.data(),converted.ptr);
        const auto variant_binary=target/(std::string(stem)+".bin"),variant_metadata=target/(std::string(stem)+".json");
        manifest["binary_filename"]=variant_binary.filename().string();if(!declared)manifest.erase("wire_reserved_contract");
        const auto text=manifest.dump(2)+"\n";header.metadata_fnv1a64=digest(std::as_bytes(std::span(text.data(),text.size())));
        {std::ofstream file(variant_binary,std::ios::binary);file.write(reinterpret_cast<const char*>(&header),sizeof(header));
            file.write(reinterpret_cast<const char*>(records.data()),records.size()*sizeof(micro::AnnotatedFrame));require(bool(file),"Fixture binary write failed");}
        {std::ofstream file(variant_metadata,std::ios::binary);file<<text;require(bool(file),"Fixture metadata write failed");}
        return std::pair{variant_binary,variant_metadata};
    };
    const auto legacy=wire_variant("legacy-padding",false,0x1badf00dU);
    const auto legacy_read=micro::read_annotated_corpus(legacy.first,legacy.second,pins);
    require(legacy_read.records[0].wire_reserved==0x1badf00dU,"Legacy v1 padding was rejected or rewritten");
    const auto bad_reserved=wire_variant("bad-canonical-reserved",true,1U);
    rejects([&]{micro::read_annotated_corpus(bad_reserved.first,bad_reserved.second,pins);},"Nonzero canonical annotation reserved word");
    const auto bad_identity=wire_variant("bad-sampled-identity",true,0U,true);
    rejects([&]{micro::read_annotated_corpus(bad_identity.first,bad_identity.second,pins);},"sampled request");
    checked("historical_v1_padding_accepted_and_rehashed_declared_nonzero_reserved_rejected");
    checked("failed_learner_outcome_preserved_under_distinct_admitted_annotation_type");
    auto rejected_pins=pins;rejected_pins.verify_file=[](const auto &,auto){return false;};
    rejects([&]{micro::read_annotated_corpus(binary,metadata,rejected_pins);},"SHA256 pins rejected");
    rejected_pins=pins;rejected_pins.expected_identity["round"]=1U;
    rejects([&]{micro::read_annotated_corpus(binary,metadata,rejected_pins);},"expected identity");
    rejected_pins=pins;rejected_pins.verify_provenance=[](const auto &){return false;};
    rejects([&]{micro::read_annotated_corpus(binary,metadata,rejected_pins);},"provenance pins rejected");
    checked("file_pin_source_identity_and_receipt_callback_fail_closed");
    auto malformed=e;malformed.records[1].incoming_memory_fnv1a64^=1;
    rejects([&]{micro::write_annotated_corpus(target/"bad-memory.bin",target/"bad-memory.json",std::span(&malformed,1));},"memory digest chain");
    malformed=e;malformed.records[0].sampled_action_present=0;
    rejects([&]{micro::write_annotated_corpus(target/"bad-request.bin",target/"bad-request.json",std::span(&malformed,1));},"request alignment");
    const auto invalid_request=[&](auto edit) {
        malformed=e;edit(malformed.records[0].sampled_request);
        rejects([&]{micro::write_annotated_corpus(target/"bad-output.bin",target/"bad-output.json",std::span(&malformed,1));},"sampled request");
    };
    invalid_request([](auto &a){a.focus_index=ai::autonomous_actor_rows;a.focus_id=a.goal_id;});
    invalid_request([](auto &a){a.goal_id^=1ULL<<44;});
    invalid_request([](auto &a){a.use_id=a.goal_id;});
    invalid_request([](auto &a){a.triggers=a.semantic_requests=1U<<ai::AutoUse;});
    invalid_request([](auto &a){a.triggers=1U<<ai::AutoPrimary;});
    invalid_request([](auto &a){a.look={0,.25f};});
    invalid_request([](auto &a){a.move={.8f,.8f};});
    invalid_request([](auto &a){a.goal_changed=false;});
    checked("sampled_request_eligibility_identity_masks_and_native_bounds");
    malformed=e;malformed.episode.metrics["behavior_segments"][0]["end_decision_exclusive"]=79;
    rejects([&]{micro::write_annotated_corpus(target/"bad-segment.bin",target/"bad-segment.json",std::span(&malformed,1));},"segments differ");
    checked("memory_chain_sampled_request_and_complete_segmentation_guards");
    auto mixed=e;mixed.execution=micro::AnnotationExecution::TakeoverAfter32;mixed.purpose=micro::AnnotationPurpose::RecoveryDiagnostic;
    mixed.episode.metrics.erase("teacher_actions_executed");mixed.episode.metrics["purpose"]="recovery-diagnostic";
    mixed.episode.metrics["behavior_provenance"]="learner-then-native-teacher-with-shadow-memory";
    mixed.episode.metrics["teacher_actions_executed_any"]=true;mixed.episode.metrics["behavior_segments"]=segments(true,80);
    mixed.episode.metrics["recovery_diagnostic"]={{"boundary",{{"decision",32}}}};
    for(auto &r:mixed.records){r.controller=micro::annotation_controller(mixed.execution,r.frame.decision);
        r.teacher_action_executed=r.controller==micro::AnnotationController::NativeTeacherWithShadowMemory;}
    micro::write_annotated_corpus(target/"mixed.bin",target/"mixed.json",std::span(&mixed,1));
    rejects([&]{micro::read_annotated_corpus(target/"mixed.bin",target/"mixed.json",pins);},"rejects diagnostic/mixed");
    auto diagnostic_pins=pins;diagnostic_pins.purpose=micro::AnnotationPurpose::RecoveryDiagnostic;
    const auto diagnostic=micro::read_annotated_corpus(target/"mixed.bin",target/"mixed.json",diagnostic_pins);
    require(diagnostic.episodes.front().execution==mixed.execution&&diagnostic.records[31].teacher_action_executed==0&&
        diagnostic.records[32].teacher_action_executed==1,"Mixed diagnostic controller attribution differs");checked("mixed_recovery_readable_only_with_diagnostic_opt_in");
    {std::ofstream append(metadata,std::ios::app);append<<' ';}
    rejects([&]{micro::read_annotated_corpus(binary,metadata,pins);},"metadata identity mismatch");checked("header_binds_exact_sidecar_bytes_even_if_JSON_still_parses");
    const Json receipt={{"schema","typed-microarena-annotation-codec-tests-v1"},{"passed",true},{"checks",checks},
        {"native_worlds_created",0},{"models_created",0},{"synthetic_codec_only",true},{"cryptographic_pin_implementation_tested",false},
        {"limits","Stub verifiers exercise callback rejection only; root owns real SHA256 known-vector tests. No native recovery/NN competence claimed."}};
    std::ofstream(target/"annotation-codec-results.json")<<receipt.dump(2)<<'\n';std::cout<<receipt.dump(2)<<'\n';
}
void codec_tests(const std::filesystem::path &root,const std::filesystem::path &directory) {
    namespace fs=std::filesystem;
    const auto base=fs::weakly_canonical(root/"out/activation-growth-study-20261122"),target=fs::weakly_canonical(directory);
    const auto relative=target.lexically_relative(base);
    require(!relative.empty()&&!relative.is_absolute()&&*relative.begin()!="..","Codec fixtures must be a child of the managed growth study");
    require(!fs::exists(target)||fs::is_empty(target),"Codec fixture directory must be new/empty; preserve prior outputs");
    fs::create_directories(target);
    Json checks=Json::array();
    const auto checked=[&](std::string_view name){checks.push_back({{"test",name},{"passed",true}});};
    micro::Spec recipe_spec;recipe_spec.seed=320001;recipe_spec.scenario=micro::Scenario::FocusSupport;
    const auto original_recipe=micro::physical_recipe(recipe_spec);
    require(original_recipe==micro::physical_recipe(recipe_spec),"Versioned physical recipe is not repeatable");
    for(unsigned role:{0U,1U,2U,3U,5U,6U}){auto same=recipe_spec;same.role=role;same.episode=97;
        require(original_recipe==micro::physical_recipe(same),"Role/episode contaminated shared physical recipe");}
    auto other=recipe_spec;other.seed++;
    require(original_recipe.at("requested")!=micro::physical_recipe(other).at("requested"),"Different seed changed only recipe metadata");
    checked("physical_recipe_repeatable_role_episode_independent_and_real_seed_variation");
    auto unchanged=recipe_spec;unchanged.scenario=micro::Scenario::MountLong;unchanged.seed=170003;
    const auto unchanged_recipe=micro::physical_recipe(unchanged);
    require(unchanged_recipe.at("schema")=="typed-microarena-physical-v2"&&unchanged_recipe.at("requested_geometry_fnv1a64")=="3bf0a38f200d5bda",
            "Cover-only repair changed a frozen non-cover physical recipe");
    auto failed=recipe_spec;failed.scenario=micro::Scenario::CoverReacquire;failed.seed=970027;
    const auto repaired=micro::physical_recipe(failed);auto legacy=repaired.at("requested");
    legacy["exit"]["fermi"]=repaired.at("repair").at("legacy_exit_fermi");
    std::uint64_t legacy_hash=14695981039346656037ULL;
    for(unsigned char c:"typed-microarena-physical-v2:"+legacy.dump()){legacy_hash^=c;legacy_hash*=1099511628211ULL;}
    require(repaired.at("schema")=="typed-microarena-physical-v3-cover-arrival-los"&&legacy_hash==0x21a35de84cd8779cULL,
            "Cover repair did not preserve the demonstrated v2 seed/poses/wall/timing witness");
    const auto &wall=repaired.at("requested").at("wall");
    const double north_extent=std::abs(std::sin(wall.at("yaw").get<double>()))*wall.at("width").get<double>()*.5+
        std::abs(std::cos(wall.at("yaw").get<double>()))*wall.at("depth").get<double>()*.5;
    require(repaired.at("requested").at("exit").at("fermi").at(1).get<double>()-1.5>wall.at("fermi").at(1).get<double>()+north_extent+.7,
            "Requested cover arrival region lacks its conservative north margin; native admission remains mandatory");
    checked("cover970027_preserved_v2_witness_new_full_arrival_margin_and_noncover_recipe_pin");
    for(unsigned scenario=0;scenario<=static_cast<unsigned>(micro::Scenario::DefendPost);++scenario){std::set<std::string> hashes;std::set<double> yaw,lateral;
        for(unsigned i=0;i<32;++i){auto spec=recipe_spec;spec.scenario=static_cast<micro::Scenario>(scenario);spec.seed+=i;
            const auto recipe=micro::physical_recipe(spec);const auto &r=recipe.at("requested");
            hashes.insert(recipe.at("requested_geometry_fnv1a64").get<std::string>());yaw.insert(r.at("trainee").at("yaw").get<double>());
            lateral.insert(r.at("trainee").at("fermi").at(0).get<double>());
            if(!r.at("patient").is_null())require(r.at("patient").at("health").get<double>()>=45&&r.at("patient").at("health").get<double>()<=85,"Patient HP left declared bounds");
            if(!r.at("cover_enable_tick").is_null())require(r.at("cover_enable_tick").get<unsigned>()>=48&&r.at("cover_enable_tick").get<unsigned>()<=72,"Cover tick left declared bounds");
        }
        require(hashes.size()==32&&yaw.size()==32&&lateral.size()==32,"Seed corpus lacks actual physical pose diversity");
    }
    checked("all_scenarios_have32_distinct_seeded_physical_recipes_and_declared_patient_cover_bounds");
    constexpr std::array yaw_base{0.,std::numbers::pi/2,-std::numbers::pi/2,std::numbers::pi};
    for(unsigned partition=0;partition<3;++partition)for(unsigned direction=0;direction<4;++direction){auto spec=recipe_spec;
        spec.layout=4*partition+direction;spec.split=static_cast<micro::Split>(partition);spec.seed=(partition<<30)|320001U;
        const auto r=micro::physical_recipe(spec);require(std::abs(r.at("requested").at("trainee").at("yaw").get<double>()-yaw_base[direction])<=.5,
            "Partition layout does not cover its signed initial heading family");}
    checked("train_selection_final_heading_families_and_partition_namespaces");
    // Pure fixture-oracle checks: identical public observations cannot acquire
    // different mounting labels from the calling non-combat scenario name.
    ai::AutonomousObservation nav{};const unsigned destination=ai::autonomous_actor_rows;
    auto &goal=nav.objects[destination];goal[ai::AutoPresent]=goal[ai::AutoGoalEligible]=1;
    constexpr unsigned native_scene=ai::AutoStateBegin+static_cast<unsigned>(curved::AutonomousKind::Exit)+1;
    goal[ai::AutoStateBegin+static_cast<unsigned>(curved::AutonomousKind::Exit)]=1;goal[native_scene+9]=1;
    goal[ai::AutoForward]=1;goal[ai::AutoDistance]=38;nav.self[ai::AutoLookRateLimit]=1;
    nav.self[ai::AutoMountAvailable]=1;
    nav.trigger_mask=(1U<<ai::AutoMount)|(1U<<ai::AutoDismount)|(1U<<ai::AutoFollowRoute)|(1U<<ai::AutoUse);
    const auto mounted_label=micro::navigation_demonstration(nav);
    require(mounted_label.pressed(ai::AutoMount),"Observable long public trip did not request an available mount");
    for(const auto context:{micro::Scenario::MountLong,micro::Scenario::MountNear,micro::Scenario::NavigationRoute,
                            micro::Scenario::Capture,micro::Scenario::CaptureBait,micro::Scenario::GoalAllocation,micro::Scenario::DefendPost}) {
        (void)context;const auto same=micro::navigation_demonstration(nav);
        require(same.look==mounted_label.look&&same.move==mounted_label.move&&same.weapon==mounted_label.weapon&&
                same.triggers==mounted_label.triggers&&same.focus_index==mounted_label.focus_index&&same.goal_index==mounted_label.goal_index&&
                same.focus_id==mounted_label.focus_id&&same.goal_id==mounted_label.goal_id&&same.use_id==mounted_label.use_id&&
                same.goal_changed==mounted_label.goal_changed&&same.semantic_requests==mounted_label.semantic_requests,
                "Scenario identity changed the observation-only navigation oracle");
    }
    checked("identical_noncombat_observations_have_identical_navigation_labels");
    for(float distance:{5.f,24.f,30.f}){goal[ai::AutoDistance]=distance;const auto a=micro::navigation_demonstration(nav);
        require(!a.pressed(ai::AutoMount)&&a.pressed(ai::AutoFollowRoute),"Nearby trip incorrectly requested a mount");}
    checked("near_and_medium_public_trips_do_not_mount");goal[ai::AutoDistance]=38;
    nav.self[ai::AutoMountAvailable]=0;require(!micro::navigation_demonstration(nav).pressed(ai::AutoMount),"Unavailable mount requested");
    nav.self[ai::AutoMountAvailable]=1;nav.trigger_mask&=~(1U<<ai::AutoMount);
    require(!micro::navigation_demonstration(nav).pressed(ai::AutoMount),"Unavailable native mount request bypassed mask");
    nav.trigger_mask|=1U<<ai::AutoMount;nav.self[ai::AutoVelocityForward]=.1f;
    require(micro::navigation_demonstration(nav).triggers==0,"Moving mount preparation should stop before casting");
    nav.self[ai::AutoVelocityForward]=0;nav.self[ai::AutoMountCasting]=1;
    require(micro::navigation_demonstration(nav).triggers==0,"Mount casting requested another action");
    nav.self[ai::AutoMountCasting]=0;nav.self[ai::AutoMounted]=1;goal[ai::AutoDistance]=3;
    require(micro::navigation_demonstration(nav).pressed(ai::AutoDismount),"Mounted arrival did not dismount");
    checked("mount_availability_mask_stationarity_casting_and_arrival_guards");
    nav.self[ai::AutoMounted]=0;goal[ai::AutoDistance]=5;
    require(micro::observable_context(nav)==micro::OracleContext::Exit,"Public Exit was not observable navigation context");
    auto &contact=nav.objects[0];contact[ai::AutoPresent]=contact[ai::AutoVisible]=contact[ai::AutoFocusEligible]=1;
    contact[ai::AutoRelation]=-1;contact[ai::AutoHealthFraction]=1;
    require(micro::observable_context(nav)==micro::OracleContext::Combat,"Eligible visible enemy did not select combat");
    require(micro::oracle_revision=="typed-microarena-oracle-v2-retained-exit","Unexpected oracle revision contract");
    auto phantom=nav;phantom.objects[destination+5][ai::AutoForward]=10000;phantom.objects[destination+5][ai::AutoRight]=-10000;
    phantom.objects[destination+5][ai::AutoGoalEligible]=1;phantom.typed.objects[destination+5].current_goal=1;
    require(micro::observable_context(phantom)==micro::OracleContext::Combat,"Absent hidden/future location changed initial combat context");
    auto &native_goal=nav.typed.objects[destination];native_goal.valid=native_goal.current_goal=1;nav.self[ai::AutoContextBegin]=1;
    require(micro::observable_context(nav)==micro::OracleContext::Exit&&micro::navigation_demonstration(nav).goal_index==destination,
            "Retained public Exit outside arrival region was abandoned at a visible enemy");
    nav.objects[destination+2]=goal;nav.objects[destination+2][ai::AutoDistance]=2;
    require(micro::navigation_demonstration(nav).goal_index==destination,"A nearer uncommitted Exit replaced the current public route");
    nav.objects[destination+2]={};goal[ai::AutoDistance]=1.25f;
    require(micro::observable_context(nav)==micro::OracleContext::Combat,"Arrival-region Exit commitment prevented visible combat");
    goal[ai::AutoDistance]=5;native_goal.current_goal=0;
    require(micro::observable_context(nav)==micro::OracleContext::Combat,"An unselected Exit changed initial FocusSupport combat");
    native_goal.current_goal=1;native_goal.valid=0;
    require(micro::observable_context(nav)==micro::OracleContext::Combat,"Invalid retained-goal fact acquired a route commitment");
    native_goal.valid=1;
    checked("retained_public_exit_commitment_initial_combat_arrival_and_hidden_future_counterexamples");
    auto &site=nav.objects[destination+1];site[ai::AutoPresent]=site[ai::AutoGoalEligible]=1;site[ai::AutoDistance]=6;
    site[ai::AutoStateBegin+static_cast<unsigned>(curved::AutonomousKind::Site)]=1;site[native_scene+1]=1;
    require(micro::observable_context(nav)==micro::OracleContext::Site&&micro::navigation_demonstration(nav).goal_index==destination+1,
            "Observable actionable Site did not outrank bait enemy/nearer Exit");
    native_goal.current_goal=0;
    site[ai::AutoRelation]=1;require(micro::observable_context(nav)==micro::OracleContext::Combat,"Uncontested friendly Site incorrectly remained actionable");
    site[native_scene+2]=1;require(micro::observable_context(nav)==micro::OracleContext::Site,"Contested friendly Site did not select defense context");
    site[native_scene+2]=0;contact[ai::AutoVisible]=0;
    require(micro::observable_context(nav)==micro::OracleContext::Exit,"Hidden enemy contact bypassed public Exit reacquisition context");
    contact[ai::AutoVisible]=1;contact[ai::AutoRelation]=1;contact[ai::AutoHealthFraction]=.5f;
    nav.self[ai::AutoAbilityBegin+26]=static_cast<unsigned>(curved::WeaponStyle::Staff);nav.weapon_mask|=1U<<static_cast<unsigned>(ai::Intent::Heal);
    require(micro::observable_context(nav)==micro::OracleContext::Combat,"Eligible injured ally did not select healing context");
    nav.weapon_mask&=~(1U<<static_cast<unsigned>(ai::Intent::Heal));
    require(micro::observable_context(nav)==micro::OracleContext::Exit,"Unavailable healing was treated as an eligible action");
    goal[native_scene+9]=0;require(micro::observable_context(nav)==micro::OracleContext::None,"Nonpublic Exit leaked into navigation context");
    checked("observable_site_before_bait_combat_healing_eligibility_and_LOS_exit_dispatch");
    micro::Episode e;e.spec.scenario=micro::Scenario::Capture;e.spec.horizon_seconds=8;
    micro::Frame f{};f.seed=e.spec.seed;f.role=e.spec.role;f.scenario=static_cast<unsigned>(e.spec.scenario);
    f.layout=e.spec.layout;f.split=e.spec.split;f.tick=1;f.label.goal_active=1;
    f.observation.typed.self.valid=1;f.observation.self[ai::AutoClass]=float(f.role);e.frames={f};
    // ABI-only one-row fixture. Never native solvability or trainable data.
    e.metrics={{"codec_fixture_only",true},{"teacher_actions_executed",true},{"passed",true}};
    micro::validate(e.spec);micro::validate_frame(f);
    auto wrong_role=f;wrong_role.observation.self[ai::AutoClass]=float(f.role+1);
    rejects([&]{micro::validate_frame(wrong_role);},"pilot class");
    for(unsigned partition=0;partition<3;++partition){auto s=e.spec;s.split=static_cast<micro::Split>(partition);s.seed=(partition<<30)|1100001U;s.layout=4*partition;micro::validate(s);}
    auto bad_spec=e.spec;bad_spec.split=micro::Split::Selection;
    rejects([&]{micro::validate(bad_spec);},"Layout family");bad_spec.layout=4;
    rejects([&]{micro::validate(bad_spec);},"Seed namespace");checked("disjoint_seed_and_layout_namespaces");
    const auto valid=target/"valid.bin",metadata=target/"valid.json";
    auto ordinary_frozen=e;ordinary_frozen.metrics["teacher_actions_executed"]=false;
    rejects([&]{micro::write_corpus(target/"frozen-train.bin",target/"frozen-train.json",std::span(&ordinary_frozen,1));},"executed Teacher provenance");
    auto failed_teacher=e;failed_teacher.metrics["passed"]=false;
    rejects([&]{micro::write_corpus(target/"failed-teacher.bin",target/"failed-teacher.json",std::span(&failed_teacher,1));},"Failed TRAIN teacher");
    checked("ordinary_train_Frozen_and_failed_Teacher_publication_rejected");
    micro::write_corpus(valid,metadata,std::span(&e,1));const auto frames=micro::read_corpus(valid);
    require(frames.size()==1&&micro::digest(frames)==micro::digest(e.frames),"Bounded corpus roundtrip changed data");
    Json meta;{std::ifstream file(metadata);file>>meta;}
    require(meta.at("frame_count")==1&&meta.at("episode_count")==1&&meta.at("frame_bytes")==sizeof(micro::Frame)&&
            meta.at("header_bytes")==sizeof(micro::Header)&&meta.at("no_model_memory_labels")==true,"Metadata/header ABI contract differs");
    checked("binary_metadata_roundtrip_and_ABI");
    rejects([&]{micro::write_corpus(valid,metadata,std::span(&e,1));},"Preserve existing");checked("exclusive_create_preserves_existing_corpus");
    auto raw=e;raw.spec.scenario=micro::Scenario::NavigationRaw;raw.frames[0].scenario=static_cast<unsigned>(raw.spec.scenario);
    raw.metrics["teacher_actions_executed"]=raw.metrics["passed"]=true;
    rejects([&]{micro::write_corpus(target/"raw-train.bin",target/"raw-train.json",std::span(&raw,1));},"diagnostic-only");
    require(!fs::exists(target/"raw-train.bin")&&!fs::exists(target/"raw-train.json"),"Rejected diagnostic-only data left published files");checked("raw_navigation_train_rejected_before_publication");
    const auto mutate_header=[&](std::string_view name,auto change){const auto path=target/(std::string(name)+".bin");fs::copy_file(valid,path);
        std::fstream file(path,std::ios::in|std::ios::out|std::ios::binary);micro::Header h{};file.read(reinterpret_cast<char*>(&h),sizeof(h));
        change(h);file.seekp(0);file.write(reinterpret_cast<const char*>(&h),sizeof(h));file.close();return path;};
    auto p=mutate_header("bad-magic",[](auto &h){h.magic[0]='X';});rejects([&]{micro::read_corpus(p);},"ABI/bounds");checked("invalid_magic_rejected");
    p=mutate_header("bad-frame-ABI",[](auto &h){++h.frame_bytes;});rejects([&]{micro::read_corpus(p);},"ABI/bounds");checked("frame_ABI_mismatch_rejected");
    p=mutate_header("bad-schema",[](auto &h){++h.typed_schema;});rejects([&]{micro::read_corpus(p);},"ABI/bounds");checked("typed_schema_mismatch_rejected");
    p=mutate_header("bad-episode-count",[](auto &h){++h.episode_count;});rejects([&]{micro::read_corpus(p);},"episode-count/header");checked("episode_count_mismatch_rejected");
    p=target/"truncated.bin";fs::copy_file(valid,p);fs::resize_file(p,fs::file_size(p)-1);rejects([&]{micro::read_corpus(p);},"byte length");checked("truncated_payload_rejected");
    p=target/"corrupt-payload.bin";fs::copy_file(valid,p);
    {std::fstream file(p,std::ios::in|std::ios::out|std::ios::binary);file.seekg(-1,std::ios::end);char byte=0;file.read(&byte,1);byte^=1;file.seekp(-1,std::ios::end);file.write(&byte,1);}
    rejects([&]{micro::read_corpus(p);},"FNV mismatch");checked("corrupt_payload_digest_rejected");
    p=target/"checksummed-bad-partition.bin";fs::copy_file(valid,p);
    {auto altered=f;altered.seed|=1U<<30;micro::Header h{};h.frame_count=h.episode_count=1;h.frames_fnv1a64=micro::digest(std::span(&altered,1));
        std::fstream file(p,std::ios::in|std::ios::out|std::ios::binary);file.write(reinterpret_cast<const char*>(&h),sizeof(h));file.write(reinterpret_cast<const char*>(&altered),sizeof(altered));}
    rejects([&]{micro::read_corpus(p);},"Seed namespace");checked("checksummed_cross_partition_record_rejected");
    auto final=e;final.spec.split=micro::Split::FinalHoldout;final.spec.seed|=2U<<30;final.spec.layout=8;
    final.frames[0].split=final.spec.split;final.frames[0].seed=final.spec.seed;final.frames[0].layout=8;
    micro::write_corpus(target/"final.bin",target/"final.json",std::span(&final,1));
    rejects([&]{micro::read_corpus(target/"final.bin");},"Final holdout");
    require(micro::read_corpus(target/"final.bin",true).size()==1,"Explicit final-evaluation reader rejected held-out data");checked("final_holdout_requires_explicit_evaluation_opt_in");
    const Json receipt={{"schema","typed-microarena-codec-tests-v1"},{"passed",true},{"checks",checks},
        {"models_created",0},{"native_worlds_created",0},{"GPU_used",false},{"fixtures_disposable",true},
        {"fixture_directory",target.string()},{"limits","One-row codec-only fixtures cannot satisfy the growth trainer's minimum32-row learning window"}};
    std::ofstream(target/"codec-results.json")<<receipt.dump(2)<<'\n';std::cout<<receipt.dump(2)<<'\n';
    annotation_codec_tests(target/"annotations");
}
}

int main(int argc,char **argv){try {
    require(argc>=2,"Usage: curved_typed_microarena_tests ROOT [--scenario smoke|all|NAME] [--role N|all] [--seed N] [--split train|selection|final-holdout] [--layout N] [--seconds8..60] [--output-prefix NEWPATH] [--idle-control true] [--reuse-session true] [--session-reference-record NEWDIR | --session-parity true --session-reference DIR]");
    const auto root=std::filesystem::absolute(argv[1]);
    micro::Spec spec;std::string selected="smoke",roles="1";std::filesystem::path output_prefix,codec_directory,reference_record,reference_directory;
    bool idle_control=false,codec_only=false,reuse_session=false,parity=false;
    for(int i=2;i<argc;i+=2){require(i+1<argc,"Missing microarena option value");const std::string key=argv[i],value=argv[i+1];
        if(key=="--scenario")selected=value;else if(key=="--role")roles=value;
        else if(key=="--seed")spec.seed=number(value);else if(key=="--split")spec.split=split(value);
        else if(key=="--layout")spec.layout=number(value);else if(key=="--seconds")spec.horizon_seconds=number(value);
        else if(key=="--output-prefix")output_prefix=std::filesystem::absolute(value);
        else if(key=="--codec-directory")codec_directory=std::filesystem::absolute(value);
        else if(key=="--codec-only"){require(value=="true","Expected --codec-only true");codec_only=true;}
        else if(key=="--reuse-session"){require(value=="true","Expected --reuse-session true");reuse_session=true;}
        else if(key=="--session-parity"){require(value=="true","Expected --session-parity true");parity=true;}
        else if(key=="--session-reference-record")reference_record=std::filesystem::absolute(value);
        else if(key=="--session-reference")reference_directory=std::filesystem::absolute(value);
        else if(key=="--idle-control"){require(value=="true","Expected --idle-control true");idle_control=true;}
        else throw std::invalid_argument("Unknown microarena option "+key);
    }
    require(reference_record.empty()||(!parity&&reference_directory.empty()&&!codec_only&&output_prefix.empty()&&!idle_control&&!reuse_session),
            "Parity reference recording owns its four-case schedule; do not combine execution modes");
    require(!parity||(!reference_directory.empty()&&!codec_only&&output_prefix.empty()&&!idle_control&&!reuse_session),
            "Session parity needs --session-reference from a separate fresh process; do not combine execution modes");
    require(reference_directory.empty()||parity,"--session-reference requires --session-parity true");
    if(!reference_record.empty()){record_session_reference(root,reference_record);return 0;}
    if(parity){session_parity(root,reference_directory);return 0;}
    if(codec_only){require(!codec_directory.empty(),"Codec-only checks require a fresh --codec-directory under the managed growth folder");codec_tests(root,codec_directory);return 0;}
    std::vector<micro::Scenario> cases;
    if(selected=="all")for(unsigned i=0;i<=static_cast<unsigned>(micro::Scenario::DefendPost);++i)cases.push_back(static_cast<micro::Scenario>(i));
    else if(selected=="smoke")cases={micro::Scenario::MountLong,micro::Scenario::MountNear,micro::Scenario::NavigationRoute,micro::Scenario::Capture,micro::Scenario::FocusSupport};
    else cases={micro::scenario(selected)};
    std::vector<unsigned> chosen;
    if(roles=="all")chosen={0,1,2,3,5,6};else chosen={number(roles)};
    // Pure invalid-input checks exercise the partition boundary before native setup.
    bool rejected=false;try{auto bad=spec;bad.role=4;micro::validate(bad);}catch(const std::exception &){rejected=true;}
    require(rejected,"Catapult unexpectedly admitted");
    rejected=false;try{auto bad=spec;bad.split=micro::Split::FinalHoldout;bad.seed=1;bad.layout=0;micro::validate(bad);}catch(const std::exception &){rejected=true;}
    require(rejected,"Final holdout partition unexpectedly overlaps training");
    std::unique_ptr<micro::Session> session;if(reuse_session)session=std::make_unique<micro::Session>(root/"assets");
    std::vector<micro::Episode> episodes;Json reports=Json::array(),qualified=Json::array();bool passed=true;unsigned index=0;
    for(unsigned role:chosen)for(auto scenario:cases){auto next=spec;next.role=role;next.scenario=scenario;next.episode=index++;next.seed=spec.seed+97*role+17*static_cast<unsigned>(scenario);
        auto result=session?session->run(next,micro::Mode::Teacher):micro::run_episode(root/"assets",next,micro::Mode::Teacher);
        const auto &frames=result.frames;require(!frames.empty()&&frames.front().label.goal_active==1,"First native goal decision not labelled");
        for(unsigned i=0;i<frames.size();++i){micro::validate_frame(frames[i]);require(frames[i].decision==i,"Microarena frame order changed");
            if(i)require(frames[i].tick==frames[i-1].tick+3,"Microarena command/label cadence changed");}
        passed&=result.metrics.at("passed").get<bool>();reports.push_back(result.metrics);
        qualified.push_back({{"scenario",micro::name(scenario)},{"role_index",role},{"seed",next.seed},{"layout",next.layout},
            {"split",micro::name(next.split)},{"oracle_passed",result.metrics.at("passed")},{"failure_reasons",result.metrics.at("failure_reasons")}});
        std::cout<<result.metrics.dump()<<'\n'<<std::flush;episodes.push_back(std::move(result));
    }
    Json idle_report=nullptr;
    if(idle_control){auto next=spec;next.role=chosen.front();next.scenario=micro::Scenario::Capture;next.episode=0;
        const auto result=session?session->run(next,micro::Mode::Frozen,idle):micro::run_episode(root/"assets",next,micro::Mode::Frozen,idle);idle_report=result.metrics;
        require(!result.metrics.at("passed").get<bool>()&&!result.metrics.at("teacher_actions_executed").get<bool>(),"Idle Frozen policy was artificially credited with capture");}
    if(!output_prefix.empty()) {
        require(passed,"Do not publish a corpus with failed teacher-solvability fixtures");
        auto binary=output_prefix;binary+=".bin";auto metadata=output_prefix;metadata+=".json";
        micro::write_corpus(binary,metadata,episodes);
        const auto read=micro::read_corpus(binary,spec.split==micro::Split::FinalHoldout);
        std::size_t expected=0;for(const auto &e:episodes)expected+=e.frames.size();require(read.size()==expected,"Corpus roundtrip lost frames");
        if(spec.split==micro::Split::FinalHoldout){bool denied=false;try{micro::read_corpus(binary);}catch(const std::exception &){denied=true;}require(denied,"Ordinary reader admitted final holdout");}
    }
    std::cout<<Json{{"schema","typed-microarena-qualification-v1"},{"passed",passed},{"episodes",reports},{"qualified_cases",qualified},
        {"idle_control",idle_report},{"no_actual_battleground_loaded",true},{"GPU_used",false},
        {"limits",{"Native teacher solvability and controls only; not learned policy competence","No sensing-volume, specialist ability, live-fire or vehicle qualification claimed"}}}.dump(2)<<'\n';
    return passed?0:1;
}catch(const std::exception &error){std::cerr<<"Microarena qualification failed: "<<error.what()<<'\n';return 1;}}
