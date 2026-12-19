#include "../tools/typed_growth_checkpoint.hpp"
#include "../tools/typed_growth_readout.hpp"
#include "../tools/typed_growth_file_identity.hpp"
#include <cmath>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <memory>
#include <thread>
#include <chrono>

namespace ai=curved::combat_ai;
namespace growth=curved::typed_growth;
void typed_growth_replay_tests();
void typed_growth_sources_tests();
void typed_growth_readout_options_tests();
void typed_external_inference_tests();
void typed_idle_control_tests();
namespace {
unsigned checks=0;
void require(bool value,const char *message){++checks;if(!value)throw std::runtime_error(message);}
template<class F>void rejects(F action,const char *message){bool failed=false;try{action();}catch(const std::exception&){failed=true;}require(failed,message);}
ai::AutonomousInput input() {
    ai::AutonomousInput result;result.model=1;auto &o=result.observation;
    o.self[ai::AutoHealth]=80;o.self[ai::AutoMaxHealth]=100;o.self[ai::AutoLookRateLimit]=4;o.typed.self.valid=1;
    o.weapon_mask=0xffffffffU;o.trigger_mask=0xffffffffU;
    o.objects[3][ai::AutoPresent]=o.objects[3][ai::AutoFocusEligible]=o.objects[3][ai::AutoGoalEligible]=1;
    o.objects[3][ai::AutoForward]=14;o.objects[3][ai::AutoRight]=-4;
    o.typed.objects[3].valid=o.typed.objects[3].direction_known=o.typed.objects[3].state_known=1;
    o.typed.objects[3].identity=403;
    for(unsigned i=0;i<ai::typed_state_floats;++i)result.memory[i]=.02f*std::sin(i*.19f);
    return result;
}
void transfer_behavior() {
    const auto &graph=ai::typed_lab_graph(1);
    growth::ParentBank parent;parent.role=1;parent.graph=ai::direct_reduced_typed_graph;
    parent.weights.resize(2*parent.graph.parameters);ai::initialize_reduced_typed_weights(parent.weights,836031+983,11,true);
    std::vector<float> grown(2*graph.parameters);ai::initialize_typed_lab_weights(grown,17,graph);
    const auto receipt=growth::transfer_parent(parent,grown,graph);
    require(receipt.at("new_final_dense_identity").get<bool>(),"First growth failed to use identity Dense4");
    auto counts=ai::typed_lab_dense_distributions(graph);counts[0]=ai::TypedActivationDistribution(768,{48,592,0,128,0});
    counts[graph.final_dense_matrix]=ai::TypedActivationDistribution(384,{0,0,0,0,384});
    const auto incoming=input();const auto original=ai::reduced_typed_reference(parent.weights,incoming,11,{},true,false,ai::TypedInputView::Full,&*counts[0]);
    const auto expanded=ai::typed_lab_reference(grown,incoming,graph,counts);double error=0;
    const auto compare=[&](const auto &a,const auto &b){for(unsigned i=0;i<a.size();++i)error=std::max(error,double(std::abs(a[i]-b[i])));};
    compare(original.heads,expanded.heads);compare(original.request_logits,expanded.request_logits);
    compare(original.focus_logits,expanded.focus_logits);compare(original.goal_logits,expanded.goal_logits);compare(original.memory,expanded.memory);
    require(error<2.e-5,"Actual identity growth changed recurrent outputs or output heads");
    counts[graph.final_dense_matrix]=ai::TypedActivationDistribution(384,{384,0,0,0,0});
    const auto nonlinear=ai::typed_lab_reference(grown,incoming,graph,counts);
    require(nonlinear.heads!=expanded.heads,"Nonlinear Dense4 negative control failed to excite changed features");
    auto bad=graph;bad.matrices[bad.head_matrix].columns=12;
    rejects([&]{growth::transfer_parent(parent,grown,bad);},"Shape-incompatible readout transfer was admitted");
    const nlohmann::json invalid{{"D1",{48,592,0,128,0}},{"D4",{0,0,0,0,383}}};
    rejects([&]{growth::parse_counts(graph,invalid);},"Counts that lose a neuron were admitted");
    require((growth::phase_mask(graph,{{"name","joint"},{"trainable_matrix_mask",31},{"freeze_dense1",true}})&1U)==0,
        "A custom training mask overrode an explicit Dense1 freeze");
    const nlohmann::json train_heads=nlohmann::json::array({{{"name","adapt-heads"},{"updates",0},{"freeze_dense1",true}}});
    growth::validate_readout_schedule(graph,train_heads,true);
    const nlohmann::json frozen_heads=nlohmann::json::array({{{"name","joint"},{"trainable_matrix_mask",1U<<graph.final_dense_matrix}}});
    rejects([&]{growth::validate_readout_schedule(graph,frozen_heads,true);},"CPU output fit overrode a frozen head matrix");
    rejects([&]{growth::validate_readout_schedule(graph,nlohmann::json::array(),true);},"CPU output fit lacked an explicit head-trainable phase");
    growth::validate_readout_schedule(graph,frozen_heads,false);
    nlohmann::json objective{{"schema","typed-growth-job-v1"},{"mode","train"}};
    require(growth::parse_look_loss_weight(objective)==1.f,"Legacy growth objective changed");
    objective["training_options"]={{"look_loss_weight",4.f}};
    rejects([&]{growth::parse_look_loss_weight(objective);},"An old runtime could silently ignore an objective treatment");
    objective["schema"]="typed-growth-job-v3";
    require(growth::parse_look_loss_weight(objective)==4.f,"Explicit look objective did not reach the native options");
    for(const auto &bad_weight:nlohmann::json::array({0,-1,129,true,"4",nullptr})) {
        objective["training_options"]["look_loss_weight"]=bad_weight;
        rejects([&]{growth::parse_look_loss_weight(objective);},"Invalid look objective was admitted");
    }
    objective["training_options"]={{"look_loss_weight",4.f},{"unknown",1}};
    rejects([&]{growth::parse_look_loss_weight(objective);},"Unknown objective option was admitted");
    objective["training_options"]={{"look_loss_weight",4.f}};objective["mode"]="evaluate";
    rejects([&]{growth::parse_look_loss_weight(objective);},"An evaluation claimed an unused training treatment");
    objective={{"schema","typed-growth-job-v4"},{"mode","train"},
        {"training_options",{{"look_loss_weight",1.f},{"frozen_real_head_rows",{0,1}}}}};
    require(growth::parse_frozen_real_head_rows(objective)==3,"Explicit LOOK row freeze did not reach GPU options");
    auto older=objective;older["schema"]="typed-growth-job-v3";
    rejects([&]{growth::parse_frozen_real_head_rows(older);},"Old job schema admitted row freezing");
    for(const auto &bad_rows:nlohmann::json::array({nlohmann::json::array({0,0}),nlohmann::json::array({26}),
            nlohmann::json::array({-1}),nlohmann::json::array({true}),nlohmann::json::array({1.0}),"0,1",nullptr})) {
        auto invalid_objective=objective;invalid_objective["training_options"]["frozen_real_head_rows"]=bad_rows;
        rejects([&]{growth::parse_frozen_real_head_rows(invalid_objective);},"Invalid frozen row declaration admitted");
    }
    auto evaluation=objective;evaluation["mode"]="evaluate";
    rejects([&]{growth::parse_frozen_real_head_rows(evaluation);},"Evaluation claimed an unused optimizer treatment");
    growth::validate_frozen_head_readout_fit(objective,3);
    objective["fit_readouts"]=true;
    rejects([&]{growth::validate_frozen_head_readout_fit(objective,3);},"Default CPU fit overrode frozen LOOK");
    objective["readout_options"]={{"head_rows",nlohmann::json::array()}};
    rejects([&]{growth::validate_frozen_head_readout_fit(objective,3);},"Empty all-action CPU fit overrode frozen LOOK");
    objective["readout_options"]={{"head_rows",{2,3,9}}};
    growth::validate_frozen_head_readout_fit(objective,3);
    objective["readout_options"]["head_rows"]={1,9};
    rejects([&]{growth::validate_frozen_head_readout_fit(objective,3);},"Explicit CPU fit overrode frozen LOOK");
    objective.erase("readout_options");growth::validate_frozen_head_readout_fit(objective,1U<<25);
    std::cout<<"PASS actual direct-to-Dense4 identity transfer, nonlinear negative control, schema/shape rejection\n";
}
void readout_coordinates() {
    ai::TypedGraph graph{};graph.head_matrix=0;graph.parameters=ai::typed_head_rows*3;
    graph.matrices[0]={0,0,0,0,2,ai::typed_head_rows,ai::TypedMatrixKind::Real};
    std::vector<float> weights(2*graph.parameters);
    for(unsigned h=0;h<ai::typed_head_rows;++h) {
        const auto start=6*h;weights[start]=.11f*(h+1);weights[start+1]=-.07f;weights[start+2]=.06f;weights[start+3]=.02f;
    }
    growth::ReadoutCache cache,missed_rare;
    for(unsigned t=0;t<16;++t) {
        const std::array<float,4> memory{float(t)*.1f-.6f,.3f,float(t)*-.07f,.2f};
        std::array<float,4> features;for(unsigned k=0;k<4;++k)features[k]=std::tanh(memory[k]);
        ai::AutonomousOutput output;
        for(unsigned h=0;h<ai::typed_head_rows;++h) {
            float value=0;for(unsigned k=0;k<4;++k)value+=weights[6*h+k]*features[k];
            if(h<4){auto &z=output.heads[h/2];if(h%2)z.imag(value);else z.real(value);}
            else if(h<4+ai::typed_requests)output.request_logits[h-4]=value;else output.heads.back().real(value);
        }
        const auto observation=input().observation;ai::AutonomousBehavior label;label.controls={features[0],features[1],features[2],features[3]};
        cache.append(weights,graph,observation,label,output,features);
        missed_rare.note_available(observation,label);missed_rare.append(weights,graph,observation,label,output,features);
        if(t==15)rejects([&]{growth::ReadoutCache wrong;wrong.append(weights,graph,observation,label,output,memory);},"LSTM memory was accepted as nonlinear Dense4 features");
    }
    ai::AutonomousBehavior rare;rare.semantic_requests=1U<<ai::AutoUse;missed_rare.note_available(input().observation,rare);
    auto rare_weights=weights;const auto use_offset=6*(4+ai::AutoUse);const auto use_before=growth::hash(std::span(rare_weights).subspan(use_offset,6));
    const auto rare_result=missed_rare.fit(rare_weights,graph);bool skipped=false;
    for(const auto &h:rare_result.at("heads"))if(h.at("head")==4+ai::AutoUse)skipped=h.value("skipped_due_to_missing_cached_label",false);
    require(skipped&&growth::hash(std::span(rare_weights).subspan(use_offset,6))==use_before,"Sparse cache erased a rare positive request head");
    const auto critic_before=growth::hash(std::span(weights).last(6));const auto result=cache.fit(weights,graph);
    require(result.at("held_out_labels_used")==false,"Fit included validation data");
    require(growth::hash(std::span(weights).last(6))==critic_before,"Supervised real-head fit changed critic");
    std::cout<<"PASS nonlinear readout coordinate reconstruction, wrong-memory rejection, fit excludes critic\n";
}
void parent_admission(const std::filesystem::path &directory) {
    std::filesystem::create_directories(directory);const auto metadata=directory/"parent-admission.json",missing=directory/"intentionally-absent-model.f32";
    const auto denied=[&](const nlohmann::json &document,std::string_view expected) {
        growth::write_json(metadata,document);bool matched=false;
        try{(void)growth::read_parent(missing,1,metadata);}catch(const std::exception &e){matched=std::string_view(e.what()).find(expected)!=std::string_view::npos;}
        require(matched,"Parent metadata guard did not reject before model I/O with the expected cause");
    };
    auto counts=ai::typed_lab_dense_distributions(ai::typed_lab_graph(1));
    nlohmann::json parent{{"schema","typed-growth-checkpoint-v1"},{"completed",true},{"role",2},{"graph",growth::describe_graph(ai::typed_lab_graph(1),counts)}};
    denied(parent,"Cross-class");parent["role"]=1;parent["graph"]["dense_counts"].erase("D1");denied(parent,"Each present Dense");
    nlohmann::json old{{"completed",true},{"protocol",{{"direct_lstm_output",true},{"lstm_only",false},{"class",2}}},
        {"results",nlohmann::json::array({{{"class",2}}})}};
    denied(old,"Cross-class");
    std::cout<<"PASS actual parent-reader cross-class and malformed distribution admission guards\n";
}
void file_identities(const std::filesystem::path &directory) {
    // Use the attested existing directory's physical path. Logical aliases in
    // the user's protected Documents tree can deny new text files to a native
    // test, while the same managed SSD destination is writable directly.
    const auto path=std::filesystem::canonical(directory)/"sha256-known-vector.txt";
    const auto put=[&](std::string_view value){std::ofstream stream(path,std::ios::binary|std::ios::trunc);
        if(!stream.is_open())throw std::runtime_error("Cannot open SHA256 test fixture "+path.string()+": "+std::strerror(errno));
        stream.write(value.data(),value.size());stream.close();require(bool(stream),"Cannot write SHA256 test fixture");};
    put("");require(growth::file_sha256(path)=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855","Empty SHA256 known vector differs");
    put("abc");const std::string abc="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    require(growth::file_sha256(path)==abc&&growth::verify_file_sha256(path,abc),"SHA256 abc known vector differs");
    require(!growth::verify_file_sha256(path,"abc")&&!growth::verify_file_sha256(path,std::string(64,'z')),"Malformed SHA256 pin admitted");
    put(std::string(1000000,'a'));require(growth::file_sha256(path)=="cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0","Chunked million-a SHA256 known vector differs");
    require(!growth::verify_file_sha256(path,abc),"Changed input retained an old SHA256 identity");
    std::cout<<"PASS native SHA256 known vectors, chunking and changed/malformed pin rejection\n";
}
void motor_contract_metadata() {
    const auto &graph=ai::typed_lab_graph(1);const auto counts=ai::typed_lab_dense_distributions(graph);
    const auto legacy=growth::describe_graph(graph,counts);
    require(!legacy.contains("control_contract")&&growth::graph_typed_controls(legacy).body_idle_radius==0.f,
        "Legacy checkpoint acquired a different implicit motor contract");
    const ai::TypedControlOptions controls{1.3f};auto description=growth::describe_graph(graph,counts,controls);
    require(growth::graph_typed_controls(description).body_idle_radius==controls.body_idle_radius,
        "Graph receipt lost its exact FP32 body idle radius");
    require(growth::parse_typed_controls({{"body_idle_radius",1.3}}).body_idle_radius==controls.body_idle_radius,
        "Job motor contract differs from the graph receipt");
    description["control_contract"]["id"]="unrecognized";
    rejects([&]{(void)growth::graph_typed_controls(description);},"Unknown output contract was accepted");
    rejects([&]{(void)growth::parse_typed_controls({{"body_idle_radius",-1}});},"Negative idle radius was accepted");
    rejects([&]{(void)growth::parse_typed_controls({{"body_idle_radiuz",1}});},"Misspelled motor treatment was silently ignored");
    std::cout<<"PASS explicit versioned motor graph metadata and legacy/default rejection guards\n";
}
void json_publication(const std::filesystem::path &directory) {
    const auto path=std::filesystem::canonical(directory)/"publication-contention.json";
    growth::write_json(path,{{"revision",0}});
#ifdef _WIN32
    using Held=std::unique_ptr<void,decltype(&CloseHandle)>;
    const auto hold=[&](){Held handle(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,
        nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr),&CloseHandle);
        require(handle.get()!=INVALID_HANDLE_VALUE,"Cannot open the publication-sharing control");return handle;};
    auto reader=hold();
    require(!growth::write_progress(path,{{"revision",1}}),"Contended telemetry unexpectedly replaced an open snapshot");
    require(growth::read_json(path).at("revision")==0,"Deferred telemetry damaged the complete old snapshot");
    require(growth::read_json(path.string()+".tmp").at("revision")==1,"Latest deferred snapshot was not retained");
    reader.reset();
    require(growth::write_progress(path,{{"revision",2}})&&growth::read_json(path).at("revision")==2,
        "Telemetry did not recover after the reader released its handle");
    reader=hold();
    std::jthread release([held=std::move(reader)]()mutable{std::this_thread::sleep_for(std::chrono::milliseconds(3250));held.reset();});
    // This exceeds the old three-second budget and must still commit critical
    // evidence. A telemetry deferral never substitutes for a final result.
    growth::write_json(path,{{"revision",3}});
    require(growth::read_json(path).at("revision")==3,"Critical publication failed after bounded reader release");
#else
    require(growth::write_progress(path,{{"revision",3}}),"Uncontended telemetry failed");
#endif
    const auto invalid_parent=std::filesystem::canonical(directory)/"publication-not-a-directory.json";
    growth::write_json(invalid_parent,{{"fixture",true}});
    rejects([&]{(void)growth::write_progress(invalid_parent/"child.json",{});},
        "Telemetry hid an unrelated directory/write failure");
    std::cout<<"PASS contended telemetry deferral, coherent snapshots, mandatory critical retry and real error propagation\n";
}
}
int main(int argc,char **argv){try {transfer_behavior();readout_coordinates();typed_growth_replay_tests();typed_growth_sources_tests();typed_growth_readout_options_tests();typed_external_inference_tests();typed_idle_control_tests();motor_contract_metadata();require(argc==2,"Provide a managed fixture output directory");parent_admission(argv[1]);file_identities(argv[1]);json_publication(argv[1]);std::cout<<"PASS "<<checks<<" growth contract checks plus replay delivery tests\n";return 0;}
catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
