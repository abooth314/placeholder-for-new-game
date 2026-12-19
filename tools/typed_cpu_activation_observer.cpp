// Separate CPU descriptive observer; qualify independently of training runtimes.
// No Learner, World, GPU, optimizer, fit, checkpoint write or action execution.
#include "typed_growth_checkpoint.hpp"
#include "typed_growth_diagnostics.hpp"
#include "typed_growth_file_identity.hpp"
#include "typed_microarena.hpp"
#include "ai/typed_activation_dataset.hpp"
#include <bit>
#include <cmath>
#include <complex>
#include <cstdio>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <vector>

namespace ai=curved::combat_ai;
namespace growth=curved::typed_growth;
namespace micro=curved::typed_microarena;
namespace legacy=ai::activation_dataset;
namespace fs=std::filesystem;
using J=nlohmann::json;

namespace {
void require(bool ok,const char *why){growth::require(ok,why);}
void verify(const J &pin){require(growth::verify_file_sha256(pin.at("path").get<std::string>(),pin.at("sha256").get<std::string>()),"Observer input SHA mismatch");}
std::string bytes_hash(std::span<const std::byte> bytes){std::ostringstream text;text<<std::hex<<ai::hash_bytes(bytes);return text.str();}
template<class T>std::string object_hash(const T &value){return bytes_hash(std::as_bytes(std::span(&value,1)));}
void publish_new(const fs::path &path,const J &value){
    require(fs::is_directory(path.parent_path())&&!fs::exists(path),"Observer output must be new inside an already managed directory");
    const auto text=value.dump(2)+"\n";require(text.size()<=8*1024*1024,"Observer summary exceeds8MiB; reduce sample count");
#ifdef _WIN32
    auto *file=_wfopen(path.c_str(),L"wbx");
#else
    auto *file=std::fopen(path.c_str(),"wbx");
#endif
    require(file,"Cannot exclusively create observer output");
    const bool complete=std::fwrite(text.data(),1,text.size(),file)==text.size();const auto close=std::fclose(file);
    require(complete&&close==0,"Observer output failed; retain partial file");
}
struct Row {unsigned episode{},seed{},scenario{},layout{},decision{},tick{};ai::AutonomousObservation observation;};
struct Sample {Row row;ai::AutonomousInput input;};
struct Context {std::string id;J source;std::vector<Sample> samples;};

std::vector<Row> read_prefix(const J &context,const fs::path &runtime,unsigned role,unsigned last){
    verify(context.at("binary"));verify(context.at("metadata"));
    const fs::path binary=context.at("binary").at("path").get<std::string>();
    const auto metadata=growth::read_json(context.at("metadata").at("path").get<std::string>());
    const auto episode=context.at("episode").get<unsigned>(),seed=context.at("seed").get<unsigned>();
    std::vector<Row> result;
    const auto accept=[&](unsigned ep,unsigned frame_seed,unsigned scenario,unsigned layout,unsigned decision,unsigned tick,const auto &observation){
        if(ep!=episode)return;
        require(frame_seed==seed,"Observer selected episode seed differs");
        if(decision>last)return;
        require(decision==result.size()&&(!decision||tick==result.back().tick+3),"Observer prefix cadence/episode continuity differs");
        result.push_back({ep,frame_seed,scenario,layout,decision,tick,observation});
    };
    const auto kind=context.at("kind").get<std::string>();
    if(kind=="microarena"){
        require(metadata.at("schema")=="typed-microarena-corpus-v1","Observer accepts ordinary Teacher microarena corpora only");
        const auto frames=micro::read_corpus(binary);
        require(!frames.empty()&&std::stoull(metadata.at("frames_fnv1a64").get<std::string>(),nullptr,16)==micro::digest(frames),"Micro observer metadata digest differs");
        for(const auto &frame:frames){
            if(frame.episode!=episode)continue;
            require(frame.role==role&&frame.split==micro::Split::Train&&frame.scenario==context.at("scenario").get<unsigned>()&&frame.layout==context.at("layout").get<unsigned>(),"Observer selects non-TRAIN/cross-role/different micro case");
            accept(frame.episode,frame.seed,frame.scenario,frame.layout,frame.decision,frame.tick,frame.observation);
        }
    }else if(kind=="legacy-retention"){
        require(episode<legacy::train_episodes,"Observer cannot select held-out legacy episode");
        const auto records=legacy::read(runtime,binary);
        require(std::stoull(metadata.at("records_fnv1a64").get<std::string>(),nullptr,16)==legacy::digest(records),"Legacy observer metadata digest differs");
        for(const auto &record:records){
            if(record.episode!=episode)continue;
            require(record.role==role&&record.split==legacy::Split::Train,"Observer selects non-TRAIN/cross-role retention record");
            accept(record.episode,record.seed,context.at("scenario_tag").get<unsigned>(),0,record.decision,record.tick,record.observation);
        }
    }else throw std::runtime_error("Unknown observer corpus kind; annotations/memory corpora are not supported here");
    require(result.size()==last+1,"Observer selected TRAIN prefix is incomplete");
    verify(context.at("binary"));verify(context.at("metadata"));return result;
}

std::vector<float> read_point(const J &point,unsigned role,const ai::TypedGraph &graph){
    verify(point.at("weights"));verify(point.at("receipt"));
    const auto parent=growth::read_parent(point.at("weights").at("path").get<std::string>(),role,point.at("receipt").at("path").get<std::string>());
    require(parent.stages<=1,"Observer is restricted to original direct parents and g1 snapshots");
    require(parent.counts.at("D1")==J::array({48,592,0,128,0}),"Observer parent D1 is not the fixed learned mixture");
    require(point.at("dense_counts").at("D1")==parent.counts.at("D1"),"Observer changes frozen D1 counts");
    if(parent.stages){
        require(parent.graph==graph&&parent.counts==point.at("dense_counts"),"Snapshot graph/count metadata differs from observer declaration");
        require(parent.receipt.at("provenance").at("accepted_updates")==point.at("accepted_updates"),"Observer snapshot update point differs");
    }else require(point.at("accepted_updates")==0,"Only U0 may use a direct learned parent");
    const auto declared=growth::parse_typed_controls(point.at("typed_controls"));
    if(parent.controls.body_idle_radius!=declared.body_idle_radius)
        require(parent.stages==0&&point.at("accepted_updates")==0&&point.value("allow_control_contract_treatment",false),"Observer parent/declared motor contract differs without explicit U0 intervention");
    std::vector<float> weights(2*graph.parameters);(void)growth::transfer_parent(parent,weights,graph);
    require(ai::valid_typed_lab_weights(weights,graph),"Observer bank is invalid");
    verify(point.at("weights"));verify(point.at("receipt"));return weights;
}

J input_identity(const Sample &sample){
    const auto &o=sample.input.observation;J ids=J::array();
    ai::TypedPacket packet{};ai::encode_typed_observation(o,packet);
    for(unsigned slot=0;slot<ai::autonomous_objects;++slot)if(o.objects[slot][ai::AutoPresent]>0)
        ids.push_back({{"slot",slot},{"native_identity",o.typed.objects[slot].identity},{"actor",o.typed.objects[slot].actor}});
    return {{"episode",sample.row.episode},{"seed",sample.row.seed},{"scenario",sample.row.scenario},{"layout",sample.row.layout},
        {"decision",sample.row.decision},{"tick",sample.row.tick},{"role",sample.input.model},
        {"encoded_packet_FNV",object_hash(packet)},{"incoming_memory_bytes_fnv",object_hash(sample.input.memory)},
        {"life_seed_real_FP32_bits",std::bit_cast<std::uint32_t>(o.self[ai::AutoLifeSeedReal])},
        {"life_seed_imag_FP32_bits",std::bit_cast<std::uint32_t>(o.self[ai::AutoLifeSeedImag])},{"object_identities",ids}};
}

J dense_derivative_proxies(std::span<const float> weights,const ai::AutonomousInput &input,const ai::TypedGraph &graph,const ai::TypedDenseDistributions &counts){
    std::vector<std::complex<float>> nodes(graph.nodes);(void)ai::typed_lab_reference(weights,input,graph,counts,nodes);J result=J::object();
    constexpr std::array names{"radial-tanh","split-silu","crelu","cardioid","linear"};
    for(unsigned layer:{1U,4U}){
        const auto matrix=ai::typed_dense_matrix(graph,layer);const auto &m=graph.matrices[matrix];unsigned begin=0;J groups=J::object();
        for(unsigned group=0;group<5;++group){
            const unsigned count=counts[matrix]->counts()[group];unsigned small=0,nonfinite=0,radial_ceiling=0;std::vector<double> jacobian;
            for(unsigned row=begin;row<begin+count;++row){
                const auto pre=nodes[m.pre+row],post=nodes[m.output+row];const auto kind=counts[matrix]->activation(row);
                const auto a=ai::typed_activation_backward(pre,{1,0},kind),b=ai::typed_activation_backward(pre,{0,1},kind);
                const double norm=std::sqrt(std::norm(std::complex<double>(a))+std::norm(std::complex<double>(b)));
                if(std::isfinite(norm)){jacobian.push_back(norm);small+=norm<=.01;}else ++nonfinite;
                radial_ceiling+=std::abs(post)>=.99f;
            }
            groups[names[group]]={{"units",count},{"local_Jacobian_Frobenius",growth::growth_diagnostics_detail::distribution(jacobian)},
                {"Jacobian_Frobenius_le_0_01_fraction",count?J(double(small)/count):J(nullptr)},{"nonfinite_derivative_proxy_units",nonfinite},
                {"bounded_radial_output_norm_ge_0_99_fraction",group==0&&count?J(double(radial_ceiling)/count):J(nullptr)},
                {"interpretation","Small local Jacobian is a descriptive sensitivity proxy. Only radial-tanh has this bounded-output saturation measure; no universal saturation/dead-neuron claim."}};
            begin+=count;
        }
        result["D"+std::to_string(layer)]=std::move(groups);
    }
    return result;
}
}

int main(int argc,char **argv){try{
    require(argc==3,"Usage: CPU_OBSERVER PINNED_MANIFEST NEW_MANAGED_OUTPUT_JSON");
    const fs::path manifest=fs::absolute(argv[1]),output=fs::absolute(argv[2]);const auto manifest_sha=growth::file_sha256(manifest);const auto job=growth::read_json(manifest);
    require(job.at("schema")=="typed-cpu-activation-observer-v1"&&job.at("graph")=="d1-l1-d4","Unknown CPU observer manifest/graph");
    const unsigned role=job.at("role");require(legacy::humanoid(role),"Observer excludes siege/nonexistent role");
    require(job.at("contexts").is_array()&&job.at("contexts").size()>0&&job.at("contexts").size()<=2&&job.at("points").is_array()&&job.at("points").size()>0&&job.at("points").size()<=16,"CPU observer context/point bound exceeded");
    const auto &graph=ai::typed_lab_graph(1);const auto &anchor_spec=job.at("anchor");const auto anchor_counts=growth::parse_counts(graph,anchor_spec.at("dense_counts"));
    require(anchor_spec.at("typed_controls")==job.at("typed_controls"),"Anchor declared motor contract differs");
    require(anchor_spec.at("accepted_updates")==0&&anchor_spec.at("dense_counts").at("D4")==J::array({0,0,0,0,384}),"Common history anchor must be original identity-linear U0");
    const auto anchor=read_point(anchor_spec,role,graph);const auto core_words=2*graph.matrices[graph.final_dense_matrix].weights;
    const auto core_hash=growth::hash(std::span(anchor).first(core_words));std::vector<Context> contexts;std::set<std::string> context_ids;unsigned total_samples=0,anchor_forwards=0;
    for(const auto &spec:job.at("contexts")){
        Context context;context.id=spec.at("id");context.source=spec;require(context_ids.insert(context.id).second,"Duplicate observer context ID");
        const auto choices=spec.at("sample_decisions").get<std::vector<unsigned>>();require(!choices.empty()&&choices.size()<=4,"Observer sample count exceeds bound");
        const std::set<unsigned> selected(choices.begin(),choices.end());require(selected.size()==choices.size()&&*selected.rbegin()<64,"Duplicate/too-late observer sample");
        const auto prefix=read_prefix(spec,job.at("runtime_root").get<std::string>(),role,*selected.rbegin());ai::AutonomousInput input;input.model=role;
        for(const auto &row:prefix){input.observation=row.observation;if(selected.contains(row.decision))context.samples.push_back({row,input});
            input.memory=ai::typed_lab_reference(anchor,input,graph,anchor_counts).memory;++anchor_forwards;}
        total_samples+=static_cast<unsigned>(context.samples.size());contexts.push_back(std::move(context));
    }
    require(total_samples*job.at("points").size()<=64,"CPU observer exceeds64 diagnostic samples");
    J report{{"schema","typed-cpu-activation-observer-result-v1"},{"role",role},{"graph","d1-l1-d4"},{"manifest_SHA256",manifest_sha},
        {"native_Worlds_created",0},{"GPU_submissions",0},{"training_updates",0},{"fit_performed",false},{"parameter_writes",false},
        {"history","Immutable TRAIN observation prefixes from zero memory under pinned identity-linear anchor. Exact D1/L1 coefficients/counts are required across all points; g1 recurrence is upstream of D4. Same cached incoming states are reused without normalization."},
        {"scope","CPU reference descriptive observer only, not actual GPU activation capture, native policy fitness or learned-memory proof"},
        {"declared_typed_controls",job.at("typed_controls")},{"motor_decoding_or_label_retarget_performed",false},
        {"anchor_core_FNV",core_hash},{"anchor_CPU_forward_calls",anchor_forwards},{"contexts",J::array()},{"points",J::array()}};
    for(const auto &context:contexts){J samples=J::array();for(const auto &sample:context.samples)samples.push_back(input_identity(sample));report["contexts"].push_back({{"id",context.id},{"source",context.source},{"samples",samples}});}
    std::set<std::string> point_ids;
    for(const auto &point:job.at("points")){
        const auto id=point.at("id").get<std::string>();require(point_ids.insert(id).second,"Duplicate observer point ID");
        require(point.at("typed_controls")==job.at("typed_controls"),"Observer points must share one declared motor contract");
        auto weights=read_point(point,role,graph);const auto before=growth::hash(weights);const auto counts=growth::parse_counts(graph,point.at("dense_counts"));
        require(growth::hash(std::span(weights).first(core_words))==core_hash,"Observer cannot claim common recurrence after D1/L1 weight change");
        J samples=J::array();for(const auto &context:contexts)for(const auto &sample:context.samples){
            auto statistics=growth::activation_diagnostics(weights,sample.input,graph,counts);statistics["dense_sensitivity_proxies"]=dense_derivative_proxies(weights,sample.input,graph,counts);
            samples.push_back({{"context",context.id},{"input",input_identity(sample)},{"statistics",std::move(statistics)}});
        }
        require(before==growth::hash(weights),"CPU observer mutated parameter memory");verify(point.at("weights"));verify(point.at("receipt"));
        report["points"].push_back({{"id",id},{"point",point},{"weights_FNV",before},{"samples",std::move(samples)}});
    }
    for(const auto &context:job.at("contexts")){verify(context.at("binary"));verify(context.at("metadata"));}
    verify(anchor_spec.at("weights"));verify(anchor_spec.at("receipt"));require(growth::file_sha256(manifest)==manifest_sha,"CPU observer manifest changed");
    report["CPU_forward_calls"]=anchor_forwards+2*total_samples*job.at("points").size();report["passed"]=true;publish_new(output,report);return 0;
}catch(const std::exception &error){std::cerr<<"CPU observer failed: "<<error.what()<<'\n';return 1;}}
