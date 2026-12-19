#pragma once
#include "ai/typed_policy.hpp"
#include "ai/combat_models.hpp"
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <algorithm>
#include <cmath>
#include <system_error>
#include <thread>
#include <chrono>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace curved::typed_growth {
namespace ai=combat_ai;
namespace fs=std::filesystem;
using Json=nlohmann::json;
inline void require(bool condition,const char *message) {if(!condition)throw std::runtime_error(message);}
inline Json read_json(const fs::path &path) {
    std::ifstream stream(path);Json result;require(bool(stream),"Cannot open growth JSON input");stream>>result;return result;
}
inline std::string hash(std::span<const float> weights) {
    std::ostringstream stream;stream<<std::hex<<std::setfill('0')<<std::setw(16)<<ai::hash_bytes(std::as_bytes(weights));return stream.str();
}
inline void write_json(const fs::path &path,const Json &value,std::chrono::milliseconds retry_budget=std::chrono::seconds(30)) {
    fs::create_directories(path.parent_path());const auto temporary=path.string()+".tmp";
    {std::ofstream stream(temporary);stream<<value.dump(2)<<'\n';stream.close();require(bool(stream),"Cannot write growth JSON receipt");}
    // Keep readers on a complete old or complete new snapshot. Retry only
    // transient Windows sharing races; never delete a committed receipt first.
#ifdef _WIN32
    const auto deadline=std::chrono::steady_clock::now()+retry_budget;
    const fs::path pending=temporary;
    while(!MoveFileExW(pending.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
        const auto error=GetLastError();
        if((error!=ERROR_ACCESS_DENIED&&error!=ERROR_SHARING_VIOLATION&&error!=ERROR_LOCK_VIOLATION)||std::chrono::steady_clock::now()>=deadline)
            throw std::system_error(static_cast<int>(error),std::system_category(),"Cannot atomically publish growth JSON receipt");
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
#else
    fs::rename(temporary,path);
#endif
}
inline bool write_progress(const fs::path &path,const Json &value) {
    try {write_json(path,value,std::chrono::milliseconds(250));return true;}
    catch(const std::system_error &error) {
#ifdef _WIN32
        const auto code=error.code().value();
        if(error.code().category()==std::system_category()&&
            (code==ERROR_ACCESS_DENIED||code==ERROR_SHARING_VIOLATION||code==ERROR_LOCK_VIOLATION))return false;
#endif
        throw;
    }
}
inline std::string graph_id(unsigned stages) {
    if(stages==0)return "single-dense-direct-lstm";
    if(stages==1)return "d1-l1-d4";
    if(stages==2)return "d1-l1-d2-l2-d4";
    if(stages==3)return "d1-l1-d2-l2-d3-l3-d4";
    throw std::invalid_argument("Unknown growth graph stage");
}
inline unsigned graph_stages(std::string_view id) {
    for(unsigned stages=0;stages<=3;++stages)if(id==graph_id(stages))return stages;
    throw std::invalid_argument("Unknown growth graph identity");
}
inline ai::TypedDenseDistributions parse_counts(const ai::TypedGraph &graph,const Json &counts) {
    require(counts.is_object(),"Dense counts must be an object keyed D1/D2/D3/D4");
    auto result=ai::typed_lab_dense_distributions(graph);unsigned provided=0;
    for(unsigned layer=1;layer<=4;++layer) {
        const auto key="D"+std::to_string(layer);const auto matrix=ai::typed_dense_matrix(graph,layer);
        if(matrix==~0U){require(!counts.contains(key),"Counts provided for a Dense layer absent from graph");continue;}
        require(counts.contains(key)&&counts.at(key).is_array()&&counts.at(key).size()==5,"Each present Dense requires five counts");
        ai::TypedActivationDistribution::Counts values{};
        for(unsigned i=0;i<5;++i) {
            const auto &n=counts.at(key).at(i);require(n.is_number_integer(),"Activation counts must be integers");
            const auto v=n.get<std::int64_t>();require(v>=0&&v<=graph.matrices[matrix].rows,"Activation count outside layer width");values[i]=static_cast<unsigned>(v);
        }
        result[matrix]=ai::TypedActivationDistribution(graph.matrices[matrix].rows,values);++provided;
    }
    require(provided==counts.size(),"Unknown Dense count key");ai::validate_typed_dense_distributions(graph,result);return result;
}
inline ai::TypedControlOptions parse_typed_controls(const Json &settings) {
    require(settings.is_object(),"Typed controls must be an object");
    for(const auto &[key,value]:settings.items())require(key=="body_idle_radius","Unknown Typed control option");
    ai::TypedControlOptions options;options.body_idle_radius=settings.value("body_idle_radius",0.f);
    ai::validate_typed_control_options(options);return options;
}
inline float parse_look_loss_weight(const Json &job) {
    if(!job.contains("training_options"))return 1.f;
    const bool version4=job.at("schema")=="typed-growth-job-v4";
    require(version4||job.at("schema")=="typed-growth-job-v3","Explicit training objectives require growth job version3 or4");
    require(job.value("mode",std::string("train"))=="train","Training objectives require an actual training job");
    const auto &settings=job.at("training_options");
    require(settings.is_object()&&settings.contains("look_loss_weight"),"Incomplete training objective");
    for(const auto &[key,value]:settings.items())
        require(key=="look_loss_weight"||(version4&&key=="frozen_real_head_rows"),"Unknown training objective option");
    const auto &value=settings.at("look_loss_weight");require(value.is_number(),"Look loss weight must be numeric");
    const float weight=value.get<float>();
    require(std::isfinite(weight)&&weight>0.f&&weight<=128.f,"Look loss weight must be finite and in0..128");
    return weight;
}
inline std::uint32_t parse_frozen_real_head_rows(const Json &job) {
    (void)parse_look_loss_weight(job);
    if(!job.contains("training_options")||!job.at("training_options").contains("frozen_real_head_rows"))return 0;
    require(job.at("schema")=="typed-growth-job-v4","Real-head row freezing requires growth job version4");
    const auto &rows=job.at("training_options").at("frozen_real_head_rows");
    require(rows.is_array(),"Frozen real-head rows must be an array");
    std::uint32_t mask=0;
    for(const auto &value:rows) {
        require(value.is_number_integer()&&!value.is_boolean(),"Frozen real-head row must be an integer");
        require(value>=0&&value<ai::typed_head_rows,"Frozen real-head row is absent from graph");
        const auto bit=1U<<value.get<unsigned>();require(!(mask&bit),"Duplicate frozen real-head row");mask|=bit;
    }
    return mask;
}
inline void validate_frozen_head_readout_fit(const Json &job,std::uint32_t frozen_rows) {
    if(!frozen_rows||!job.value("fit_readouts",false))return;
    // The legacy fit touches all action rows0..24, never the critic row25.
    auto fitted=(1U<<(ai::typed_head_rows-1))-1U;
    if(job.contains("readout_options")&&job.at("readout_options").contains("head_rows")) {
        const auto &rows=job.at("readout_options").at("head_rows");
        require(rows.is_array(),"Readout head rows must be an array");
        if(!rows.empty()) {
            fitted=0;
            for(const auto &row:rows) {
                require(row.is_number_integer()&&!row.is_boolean()&&row>=0&&row<ai::typed_head_rows-1,
                    "Readout action row is invalid");
                fitted|=1U<<row.get<unsigned>();
            }
        }
    }
    require(!(fitted&frozen_rows),"CPU readout fit would change a frozen real-head row");
}
inline Json control_contract(const ai::TypedControlOptions &options) {
    ai::validate_typed_control_options(options);
    return {{"id","idle-shifted-radial-tanh-v1"},{"body_idle_radius",options.body_idle_radius},
        {"applies_after_sampling",true},{"stored_corpus_body_labels","legacy-radial-tanh-v0"},
        {"training_target_adapter","legacy-physical-to-declared-inverse-v1"}};
}
inline ai::TypedControlOptions graph_typed_controls(const Json &description) {
    if(!description.contains("control_contract"))return {};
    const auto &contract=description.at("control_contract");
    ai::TypedControlOptions options;options.body_idle_radius=contract.at("body_idle_radius").get<float>();
    ai::validate_typed_control_options(options);
    require(options.body_idle_radius>0.f&&contract==control_contract(options),"Unknown or ambiguous checkpoint motor contract");
    return options;
}
inline Json describe_graph(const ai::TypedGraph &graph,const ai::TypedDenseDistributions &counts,const ai::TypedControlOptions &controls={}) {
    Json matrices=Json::array(),dense=Json::object();
    for(unsigned i=0;i<graph.matrix_count;++i) {
        const auto &m=graph.matrices[i];matrices.push_back({{"matrix",i},{"rows",m.rows},{"columns",m.columns},
            {"real_word_offset",2*m.weights},{"real_words",2*m.rows*(m.columns+1)},{"kind",unsigned(m.kind)}});
    }
    for(unsigned layer=1;layer<=4;++layer)if(auto i=ai::typed_dense_matrix(graph,layer);i!=~0U)dense["D"+std::to_string(layer)]=counts[i]->counts();
    Json result={{"id",graph_id(graph.stage_count)},{"recurrent_stages",graph.stage_count},{"real_parameters",2*graph.parameters},
        {"input_complex_columns",ai::typed_input_columns},{"lstm_width",ai::typed_width},{"clock_parameters",0},
        {"recurrent_timing","EveryDecision; one update per three native ticks"},{"dense_counts",dense},
        {"count_order",{"radial-tanh","split-silu","crelu","cardioid","linear"}},{"matrices",matrices}};
    ai::validate_typed_control_options(controls);
    if(controls.body_idle_radius>0.f)result["control_contract"]=control_contract(controls);
    return result;
}
inline std::uint32_t phase_mask(const ai::TypedGraph &graph,const Json &phase) {
    const auto name=phase.at("name").get<std::string>();std::uint32_t mask=0;
    if(name=="evaluate")return 0;
    if(name=="adapt-heads")mask=(1U<<graph.final_dense_matrix)|(1U<<graph.head_matrix)|(1U<<graph.pointer_matrix);
    else if(name=="adapt-new") {
        const auto &stage=graph.stages[graph.stage_count-1];
        mask=(1U<<stage.dense_matrix)|(1U<<stage.matrix)|(1U<<graph.final_dense_matrix)|(1U<<graph.head_matrix)|(1U<<graph.pointer_matrix);
    }else if(name=="joint")mask=(1U<<graph.matrix_count)-1;
    else throw std::invalid_argument("Unknown growth training phase");
    if(phase.contains("trainable_matrix_mask")) {
        const auto custom=phase.at("trainable_matrix_mask").get<std::uint32_t>();
        require((custom>>graph.matrix_count)==0,"Trainability mask names an absent matrix");mask=custom;
    }
    // The explicit freeze remains a constraint even when a custom mask is
    // supplied. Applying it before the override would silently train Dense1.
    if(phase.value("freeze_dense1",false))mask&=~(1U<<graph.stages[0].dense_matrix);
    return mask;
}
inline void validate_readout_schedule(const ai::TypedGraph &graph,const Json &schedule,bool fit_readouts) {
    if(!fit_readouts)return;
    require(schedule.is_array()&&!schedule.empty(),"Readout fitting needs an explicit head-trainable final phase");
    require((phase_mask(graph,schedule.back())&(1U<<graph.head_matrix))!=0,
        "CPU readout fitting cannot override a frozen final head matrix");
}
inline bool within(const fs::path &path,const fs::path &root) {
    const auto relative=fs::weakly_canonical(path).lexically_relative(fs::weakly_canonical(root));
    return !relative.empty()&&!relative.is_absolute()&&std::ranges::none_of(relative,[](const auto &part){return part=="..";});
}
inline std::vector<float> read_bank(const fs::path &path,unsigned words) {
    require(fs::file_size(path)==std::uint64_t(words)*sizeof(float),"Checkpoint size differs from graph");
    std::vector<float> result(words);std::ifstream stream(path,std::ios::binary);
    stream.read(reinterpret_cast<char*>(result.data()),static_cast<std::streamsize>(result.size()*sizeof(float)));
    require(bool(stream),"Cannot read complete growth checkpoint");return result;
}
struct ParentBank {
    std::vector<float> weights;
    ai::TypedGraph graph;
    Json counts,receipt;
    unsigned role=0,stages=0;
    ai::TypedControlOptions controls{};
};
inline ParentBank read_parent(const fs::path &path,unsigned role,const fs::path &receipt_path={}) {
    ParentBank parent;const auto metadata=receipt_path.empty()?path.parent_path()/"checkpoint.json":receipt_path;
    parent.receipt=read_json(metadata);
    const auto checkpoint_schema=parent.receipt.value("schema",std::string{});
    if(checkpoint_schema=="typed-growth-checkpoint-v1"||checkpoint_schema=="typed-growth-checkpoint-v2") {
        require(parent.receipt.value("completed",false),"Parent checkpoint was not committed");
        parent.role=parent.receipt.at("role");parent.stages=graph_stages(parent.receipt.at("graph").at("id").get<std::string>());
        require(parent.role==role,"Cross-class checkpoint transfer is forbidden");
        require(parent.stages>0,"Growth checkpoint has invalid direct graph identity");
        parent.graph=ai::typed_lab_graph(parent.stages);parent.counts=parent.receipt.at("graph").at("dense_counts");
        parent.controls=graph_typed_controls(parent.receipt.at("graph"));
        require((parent.controls.body_idle_radius>0.f)==(checkpoint_schema=="typed-growth-checkpoint-v2"),
            "Nonlegacy motor checkpoints require version2; old readers must fail closed");
        (void)parse_counts(parent.graph,parent.counts);
        require(parent.receipt.at("graph").at("real_parameters")==2*parent.graph.parameters&&
            parent.receipt.at("graph").at("clock_parameters")==0,"Parent graph dimensions or clock contract differ");
        parent.weights=read_bank(path,2*parent.graph.parameters);
        require(hash(parent.weights)==parent.receipt.at("weights_fnv1a64").get<std::string>(),"Parent growth checkpoint digest differs");
        require(ai::valid_typed_lab_weights(parent.weights,parent.graph),"Invalid growth parent coefficients");
    }else {
        // Only explicit, completed direct one-Dense v2 exports can seed first
        // growth. Old class/graph and exact count/hash checks are mandatory.
        const auto &protocol=parent.receipt.at("protocol");const auto &result=parent.receipt.at("results").at(0);
        require(parent.receipt.value("completed",false)&&protocol.value("direct_lstm_output",false)&&!protocol.value("lstm_only",false),"Legacy parent must be a completed direct one-Dense export");
        parent.role=result.at("class");parent.graph=ai::direct_reduced_typed_graph;parent.stages=0;
        require(parent.role==role&&protocol.at("class")==parent.role,"Cross-class checkpoint transfer is forbidden");
        require(protocol.at("graph_id")=="typed-reduced-13590-768-lstm384-direct-v1"&&protocol.at("input_columns")==ai::typed_input_columns&&
            protocol.at("lstm_cells")==ai::typed_width&&protocol.at("clock_parameters")==0&&protocol.at("real_parameters_per_class")==2*parent.graph.parameters&&
            parent.receipt.at("input_ablation").at("name")=="full","Legacy parent graph, input view or clock contract differs");
        require(result.at("configuration").at("count_order")==Json::array({"radial-tanh","split-silu","crelu","cardioid","linear"}),"Legacy activation count order differs");
        require(result.at("configuration").at("dense_neuron_counts").size()==1,"Legacy parent does not have exactly one Dense count vector");
        parent.counts={{"D1",result.at("configuration").at("dense_neuron_counts").at(0)}};
        const auto &old=parent.counts.at("D1");require(old.is_array()&&old.size()==5,"Legacy parent must identify all five activation counts");
        ai::TypedActivationDistribution::Counts values{};
        for(unsigned i=0;i<5;++i){require(old[i].is_number_integer(),"Legacy activation counts must be integers");const auto n=old[i].get<std::int64_t>();require(n>=0&&n<=768,"Invalid legacy activation count");values[i]=static_cast<unsigned>(n);}
        const ai::TypedActivationDistribution distribution(768,values);
        require(distribution.support_mask()==result.at("configuration").at("mask").get<unsigned>(),"Legacy support mask differs from actual nonzero activation counts");
        parent.weights=read_bank(path,2*parent.graph.parameters);
        require(hash(parent.weights)==result.at("final_hash").get<std::string>(),"Legacy parent coefficient digest differs");
        require(ai::valid_reduced_typed_weights(parent.weights,true),"Invalid direct parent coefficients");
    }
    require(parent.role==role,"Cross-class checkpoint transfer is forbidden");return parent;
}
inline Json transfer_parent(const ParentBank &parent,std::span<float> destination,const ai::TypedGraph &graph) {
    require(parent.stages==graph.stage_count||parent.stages+1==graph.stage_count||(!parent.stages&&graph.stage_count==1),"Growth transfer must retain the same graph or add one stage");
    require(destination.size()==2*graph.parameters,"Destination graph bank length differs");
    Json copied=Json::array();
    const auto copy=[&](unsigned source_index,unsigned destination_index) {
        const auto &a=parent.graph.matrices[source_index],&b=graph.matrices[destination_index];
        require(a.rows==b.rows&&a.columns==b.columns&&a.kind==b.kind,"Retained matrix dimensions differ");
        const auto words=2*a.rows*(a.columns+1);auto source=std::span(parent.weights).subspan(2*a.weights,words);
        auto target=destination.subspan(2*b.weights,words);std::copy(source.begin(),source.end(),target.begin());
        require(std::equal(source.begin(),source.end(),target.begin()),"Retained matrix coefficients changed during transfer");
        copied.push_back({{"from_matrix",source_index},{"to_matrix",destination_index},{"words",words},{"fnv1a64",hash(source)}});
    };
    const unsigned old_stages=parent.stages?parent.stages:1;
    for(unsigned stage=0;stage<old_stages;++stage) {
        copy(parent.graph.stages[stage].dense_matrix,graph.stages[stage].dense_matrix);
        copy(parent.graph.stages[stage].matrix,graph.stages[stage].matrix);
    }
    if(parent.graph.has_final_dense)copy(parent.graph.final_dense_matrix,graph.final_dense_matrix);
    else {
        const auto &m=graph.matrices[graph.final_dense_matrix];auto block=destination.subspan(2*m.weights,2*m.rows*(m.columns+1));
        std::fill(block.begin(),block.end(),0);for(unsigned row=0;row<m.rows;++row)block[2*row*(m.columns+1)+2*row]=1;
    }
    copy(parent.graph.head_matrix,graph.head_matrix);copy(parent.graph.pointer_matrix,graph.pointer_matrix);
    return {{"parent_stages",parent.stages},{"copied_blocks",copied},{"new_final_dense_identity",!parent.graph.has_final_dense},
        {"same_class",true},{"optimizer_continuation",false},{"optimizer_state","fresh per-matrix state from weight-only parent"},
        {"policy_parity_guaranteed",false},{"parity_note","Requires measured identity-linear parity; added recurrent stages and nonlinear activations need adaptation"}};
}
inline Json export_bank(const fs::path &directory,std::span<const float> weights,unsigned role,const Json &graph,const Json &provenance) {
    fs::create_directories(directory);const auto path=directory/"weights.f32";
    require(!fs::exists(path)&&!fs::exists(directory/"checkpoint.json"),"Checkpoint export never overwrites a prior bank");
    const auto temporary=directory/"weights.f32.pending";require(!fs::exists(temporary),"Interrupted checkpoint export exists; inspect before retry");
    {std::ofstream stream(temporary,std::ios::binary);stream.write(reinterpret_cast<const char*>(weights.data()),static_cast<std::streamsize>(weights.size_bytes()));stream.close();require(bool(stream),"Cannot write growth checkpoint bank");}
    const auto roundtrip=read_bank(temporary,static_cast<unsigned>(weights.size()));require(hash(roundtrip)==hash(weights),"Exported checkpoint did not round-trip");
    fs::rename(temporary,path);
    const auto controls=graph_typed_controls(graph);
    Json receipt{{"schema",controls.body_idle_radius>0.f?"typed-growth-checkpoint-v2":"typed-growth-checkpoint-v1"},{"completed",true},{"role",role},{"graph",graph},
        {"weights_path",path.string()},{"weights_fnv1a64",hash(weights)},{"bytes",weights.size_bytes()},
        {"optimizer_state_included",false},{"player_checkpoint_compatible",false},{"provenance",provenance}};
    write_json(directory/"checkpoint.json",receipt);return receipt;
}
} // namespace curved::typed_growth
