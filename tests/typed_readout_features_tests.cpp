#include "app/typed_gpu.hpp"
#include "../tools/typed_activation_native_config.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>

using namespace curved::combat_ai;
namespace {
void require(bool yes,const char *message){if(!yes)throw std::runtime_error(message);}
template<class F> void wait(F poll){
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(120);
    for(;;){const auto state=poll();if(state==Poll::Ready)return;
        require(state==Poll::Busy,"Readout observer GPU operation failed");
        require(std::chrono::steady_clock::now()<deadline,"Readout observer GPU timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));}
}
AutonomousInput fixture(unsigned row){
    AutonomousInput input;input.model=1;auto &o=input.observation;
    o.self[AutoHealth]=70;o.self[AutoMaxHealth]=100;o.self[AutoStamina]=60;o.self[AutoMaxStamina]=100;
    o.self[AutoYaw]=.37f*row;o.self[AutoPitch]=-.21f;o.self[AutoLookRateLimit]=4;o.typed.self.valid=1;
    o.trigger_mask=(1U<<autonomous_triggers)-1;o.weapon_mask=0xffffffffU;
    o.objects[0][AutoPresent]=o.objects[0][AutoFocusEligible]=o.objects[0][AutoGoalEligible]=1;
    o.objects[0][AutoForward]=8+row;o.objects[0][AutoRight]=-3.f+row;
    o.typed.objects[0].valid=o.typed.objects[0].direction_known=o.typed.objects[0].state_known=1;
    o.typed.objects[0].identity=123+row;
    for(unsigned i=0;i<typed_state_floats;++i)input.memory[i]=.04f*std::sin(i*.17f+row);
    return input;
}
void identical(const AutonomousOutput &a,const AutonomousOutput &b){
    const auto same=[](const auto &x,const auto &y){return std::memcmp(x.data(),y.data(),sizeof(x))==0;};
    require(same(a.heads,b.heads)&&same(a.request_logits,b.request_logits)&&same(a.focus_logits,b.focus_logits)&&
        same(a.goal_logits,b.goal_logits)&&same(a.memory,b.memory)&&same(a.clock_periods,b.clock_periods)&&
        same(a.clock_openness,b.clock_openness)&&a.typed_clocked==b.typed_clocked,"Observer or view expansion changed native GPU output bytes");
}
void expansion(std::span<const float> original){
    std::string error;curved::TypedLabOptions old_options,new_options;
    old_options.input_view=TypedInputView::ArcherMinimal;new_options.input_view=TypedInputView::ArcherContacts;
    auto old_gpu=curved::make_typed_gpu(error,false,{},TypedClockMode::EveryDecision,TypedActivation::Mixed,old_options);
    require(bool(old_gpu),error.c_str());
    auto new_gpu=curved::make_typed_gpu(error,false,{},TypedClockMode::EveryDecision,TypedActivation::Mixed,new_options);
    require(bool(new_gpu),error.c_str());
    std::array<AutonomousInput,1> inputs{fixture(0)};auto &o=inputs[0].observation;
    o.self[AutoVelocityForward]=2;o.self[AutoVelocityRight]=-1;o.self[AutoVelocityUp]=.5;
    for(unsigned row:{0U,24U,25U}){
        o.objects[row]=o.objects[0];o.typed.objects[row]=o.typed.objects[0];
        o.objects[row][AutoForward]=8.f+row;o.objects[row][AutoObjectVelocityForward]=3.f-row*.1f;
        o.objects[row][AutoObjectVelocityRight]=-2;o.objects[row][AutoObjectVelocityUp]=.7f;
        o.typed.objects[row].velocity_known=1;o.typed.objects[row].current_focus=row==24;
    }
    std::array<AutonomousOutput,1> old_result,new_result;
    require(old_gpu->submit_autonomous_weights_inference(original,1,inputs),"Minimal fixture rejected");
    wait([&]{return old_gpu->read_autonomous_inference(old_result);});
    require(new_gpu->submit_autonomous_weights_inference(original,1,inputs),"Unadapted contacts fixture rejected");
    wait([&]{return new_gpu->read_autonomous_inference(new_result);});
    require(old_result[0].memory!=new_result[0].memory,"Added input cues were not excited in the negative control");
    std::vector<float> weights(original.begin(),original.end());
    const auto changed=expand_typed_input_view(weights,typed_graph,TypedInputView::ArcherMinimal,TypedInputView::ArcherContacts);
    require(changed.input_complex_coefficients==102*768&&changed.pointer_complex_coefficients==8*385,"Expansion cleared the wrong parameter ranges");
    for(unsigned decision=0;decision<4;++decision){
        require(old_gpu->submit_autonomous_weights_inference(original,1,inputs),"Minimal expansion inference rejected");
        wait([&]{return old_gpu->read_autonomous_inference(old_result);});
        require(new_gpu->submit_autonomous_weights_inference(weights,2,inputs),"Adapted contacts inference rejected");
        wait([&]{return new_gpu->read_autonomous_inference(new_result);});
        identical(old_result[0],new_result[0]);inputs[0].memory=old_result[0].memory;
        o.self[AutoVelocityRight]*=-1;o.typed.objects[0].current_focus=decision%2;
        o.typed.objects[24].current_focus=!(decision%2);
    }
    std::cout<<"PASS 102-cue input expansion: full recurrent outputs and both pointers byte exact; unadapted negative control changed\n";
}
}
int main(){try{
    std::cout.setf(std::ios::unitbuf);
    curved::activation_lab_native::validate_configuration(1,8,4214101,TypedLayout::real_parameters,false,false,true);
    curved::activation_lab_native::validate_configuration(4,8,4214101,TypedLayout::real_parameters,false,false,true,true);
    bool wrong_siege_role=false;try{curved::activation_lab_native::validate_configuration(1,8,4214101,TypedLayout::real_parameters,false,false,true,true);}
    catch(const std::invalid_argument&){wrong_siege_role=true;}require(wrong_siege_role,"Siege flag admitted a different class");
    const auto foundation=curved::activation_lab_native::scenario_configuration("foundation");
    const auto tracking=curved::activation_lab_native::scenario_configuration("tracking");
    const auto distractors=curved::activation_lab_native::scenario_configuration("distractors");
    const auto contacts=curved::activation_lab_native::scenario_configuration("contacts");
    require(foundation.lesson_level==0&&!foundation.contacts&&!foundation.moving,"Foundation scenario changed");
    require(tracking.lesson_level==3&&tracking.moving&&!tracking.contacts&&!tracking.freeze_target,"Tracking scenario changed extra contacts");
    require(distractors.lesson_level==3&&!distractors.moving&&distractors.contacts&&distractors.freeze_target,"Distractor scenario did not freeze the native target");
    require(contacts.lesson_level==3&&contacts.moving&&contacts.contacts&&!contacts.freeze_target,"Combined scenario changed");
    bool unknown=false;try{(void)curved::activation_lab_native::scenario_configuration("unrecognized");}catch(const std::invalid_argument&){unknown=true;}
    require(unknown,"Unknown native scenario accepted");
    for(unsigned which=0;which<3;++which){bool rejected=false;try{
        curved::activation_lab_native::validate_configuration(which==0?4:1,8,4214101,
            which==1?TypedDirectReducedLayout::real_parameters:TypedLayout::real_parameters,which==2,false,true);
    }catch(const std::invalid_argument&){rejected=true;}require(rejected,"Full native trial admitted siege, wrong graph size or conflicting flags");}
    std::vector<float> weights(TypedLayout::real_parameters);initialize_typed_weights(weights,861031);
    std::string error;curved::TypedLabOptions options;options.capture_readout_features=true;
    auto observer=curved::make_typed_gpu(error,false,{},TypedClockMode::EveryDecision,TypedActivation::Mixed,options);
    require(bool(observer),error.c_str());
    auto ordinary=curved::make_typed_gpu(error,false,{},TypedClockMode::EveryDecision);
    require(bool(ordinary),error.c_str());
    const auto &head=typed_graph.matrices[typed_graph.head_matrix];const unsigned width=2*head.columns;
    std::array inputs{fixture(0),fixture(1),fixture(2)};
    std::array<AutonomousOutput,3> actual,plain;
    std::vector<float> features(inputs.size()*width),wrong(1);
    require(observer->read_autonomous_readout_features(features)==Poll::Failed,"Observer accepted uninitialized features");
    require(ordinary->read_autonomous_readout_features(features)==Poll::Failed,"Default backend enabled observer");
    float max_feature_error=0,max_head_error=0;
    for(unsigned decision=0;decision<4;++decision){
        require(observer->submit_autonomous_weights_inference(weights,1,inputs),"Observed inference rejected");
        require(observer->read_autonomous_readout_features(features)==Poll::Failed,"Observer exposed stale/incomplete features");
        wait([&]{return observer->read_autonomous_inference(actual);});
        require(observer->read_autonomous_readout_features(wrong)==Poll::Failed,"Observer accepted wrong feature length");
        wait([&]{return observer->read_autonomous_readout_features(features);});
        require(ordinary->submit_autonomous_weights_inference(weights,1,inputs),"Default inference rejected");
        wait([&]{return ordinary->read_autonomous_inference(plain);});
        require(ordinary->read_autonomous_readout_features(features)==Poll::Failed,"Default backend captured features");
        for(unsigned row=0;row<inputs.size();++row){
            identical(actual[row],plain[row]);
            std::vector<std::complex<float>> nodes(typed_graph.nodes);
            (void)typed_reference(weights,inputs[row],nodes,TypedClockMode::EveryDecision);
            for(unsigned col=0;col<head.columns;++col){
                const auto expected=nodes[head.input+col];
                max_feature_error=std::max({max_feature_error,std::abs(expected.real()-features[row*width+2*col]),
                    std::abs(expected.imag()-features[row*width+2*col+1])});
            }
            for(unsigned output=0;output<4+typed_requests;++output){
                const unsigned at=2*(head.weights+output*(head.columns+1));
                double value=weights[at+2*head.columns];
                for(unsigned col=0;col<head.columns;++col)
                    value+=double(weights[at+2*col])*features[row*width+2*col]+double(weights[at+2*col+1])*features[row*width+2*col+1];
                const float gpu=output<4?(output%2?actual[row].heads[output/2].imag():actual[row].heads[output/2].real()):actual[row].request_logits[output-4];
                max_head_error=std::max(max_head_error,float(std::abs(value-gpu)));
            }
            inputs[row].memory=actual[row].memory;
        }
    }
    inputs.front().memory[0]=std::numeric_limits<float>::quiet_NaN();
    require(!observer->submit_autonomous_weights_inference(weights,1,inputs),"Invalid readout input accepted");
    require(observer->read_autonomous_readout_features(features)==Poll::Failed,"Rejected input exposed the previous decision's features");
    require(max_feature_error<.002f,"Captured features disagree with independent full-graph CPU reference");
    require(max_head_error<.0001f,"Captured features do not reconstruct native GPU output heads");
    std::cout<<"PASS full three-LSTM GPU feature observer: CPU difference "<<max_feature_error
        <<", reconstructed head difference "<<max_head_error<<", default outputs bitwise unchanged\n";
    expansion(weights);
    return 0;
}catch(const std::exception &e){std::cerr<<"FAIL readout features: "<<e.what()<<'\n';return 1;}}
