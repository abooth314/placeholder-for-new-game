#include "ai/autonomous_policy.hpp"
#include "ai/typed_input_view.hpp"
#include "app/typed_gpu_program.hpp"
#include "../tools/typed_focus_routing.hpp"
#include "../tools/typed_step_probe.hpp"
#include "../tools/typed_query_transfer.hpp"
#include <algorithm>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace curved::combat_ai;
void require(bool ok,const char *message){if(!ok)throw std::runtime_error(message);}
int main(){try{
    const auto &schema=typed_feature_schema();const auto &minimal=typed_input_view_columns(TypedInputView::ArcherMinimal);
    require(minimal.size()>20&&minimal.size()<typed_input_columns/10,"Archer view did not substantially reduce inputs");
    const auto present=[&](std::string_view name){const auto found=std::ranges::find(schema,name,&TypedFeature::name);require(found!=schema.end(),"Missing tested schema feature");return std::binary_search(minimal.begin(),minimal.end(),unsigned(found-schema.begin()));};
    require(present("self.pitch")&&present("self.look.rate_limit")&&present("object.0.position.fr")&&present("object.24.focus.eligible"),"Essential Archer input missing");
    require(!present("self.health")&&!present("self.yaw")&&!present("object.0.identity.0")&&!present("object.25.position.fr"),"Excluded Archer input leaked");
    const auto &contacts=typed_input_view_columns(TypedInputView::ArcherContacts);
    require(contacts.size()==minimal.size()+102&&std::includes(contacts.begin(),contacts.end(),minimal.begin(),minimal.end()),"Contacts view changed prior features or added the wrong cue count");
    const auto retained=[&](std::string_view name){const auto found=std::ranges::find(schema,name,&TypedFeature::name);require(found!=schema.end(),"Missing contacts schema field");return std::binary_search(contacts.begin(),contacts.end(),unsigned(found-schema.begin()));};
    require(retained("self.velocity.fr")&&retained("self.velocity.up")&&retained("object.0.current.focus")&&retained("object.24.velocity.known"),"Contacts view omitted focus/velocity cues");
    require(!retained("self.health")&&!retained("object.25.position.fr"),"Contacts view added unrelated fields or object slots");
    TypedPacket packet;for(unsigned i=0;i<packet.size();++i)packet[i]={float(i+1),-float(i+2)};const auto original=packet;
    apply_typed_input_view(packet,TypedInputView::Full);require(packet==original,"Full view modified the original packet");
    apply_typed_input_view(packet,TypedInputView::ArcherMinimal);
    for(unsigned i=0;i<packet.size();++i)require(packet[i]==(std::binary_search(minimal.begin(),minimal.end(),i)?original[i]:std::complex<float>{}),"Input view changed retained values or leaked discarded values");
    packet=original;apply_typed_input_view(packet,TypedInputView::ArcherContacts);
    for(unsigned i=0;i<packet.size();++i)require(packet[i]==(std::binary_search(contacts.begin(),contacts.end(),i)?original[i]:std::complex<float>{}),"Contacts view changed retained values or leaked discarded values");
    AutonomousObservation obs;obs.trigger_mask=0x123;obs.objects[0][AutoPresent]=obs.objects[0][AutoFocusEligible]=1;
    std::vector<float> full(curved::typed_gpu_detail::input_floats),masked(full.size());TypedPacket a,b;
    curved::typed_gpu_detail::pack_input(obs,nullptr,full,a);curved::typed_gpu_detail::pack_input(obs,nullptr,masked,b,TypedInputView::ArcherMinimal);
    require(std::equal(full.begin()+curved::typed_gpu_detail::mask_offset,full.end(),masked.begin()+curved::typed_gpu_detail::mask_offset),"Ablation changed authoritative legality masks");
    curved::typed_gpu_detail::pack_input(obs,nullptr,masked,b,TypedInputView::ArcherContacts);
    require(std::equal(full.begin()+curved::typed_gpu_detail::mask_offset,full.end(),masked.begin()+curved::typed_gpu_detail::mask_offset),"Contacts view changed authoritative legality masks");
    obs.self[AutoPitch]=.37f;obs.objects[7]=obs.objects[0];obs.objects[7][AutoForward]=9;
    obs.typed.objects[7].valid=obs.typed.objects[7].direction_known=1;obs.typed.objects[7].identity=123456;
    const auto canonical=curved::activation_lab_native::focus_canonical_observation(obs,7);
    require(canonical.self==obs.self&&canonical.trigger_mask==obs.trigger_mask&&canonical.weapon_mask==obs.weapon_mask&&canonical.objects[0]==obs.objects[7]&&canonical.typed.objects[0].identity==123456,"Focus routing changed self, masks or selected actor");
    for(unsigned i=1;i<64;++i)require(canonical.objects[i]==decltype(obs.objects)::value_type{}&&canonical.typed.objects[i].identity==0,"Focus routing retained another actor");
    auto permuted=obs;std::swap(permuted.objects[1],permuted.objects[7]);std::swap(permuted.typed.objects[1],permuted.typed.objects[7]);
    TypedPacket routed_a,routed_b;encode_typed_observation(canonical,routed_a);
    encode_typed_observation(curved::activation_lab_native::focus_canonical_observation(permuted,1),routed_b);
    require(routed_a==routed_b,"Focus-conditioned encoder depends on original target slot");
    const auto label_context=curved::activation_lab_native::focus_context_observation(obs,7,false);
    require(label_context.objects[7]==obs.objects[7]&&label_context.typed.objects[7].identity==obs.typed.objects[7].identity&&label_context.objects[0]==decltype(obs.objects)::value_type{},"Label context changed the selected original slot or retained another actor");
    const auto none=curved::activation_lab_native::focus_canonical_observation(obs,64);
    for(const auto &object:none.objects)require(object==decltype(obs.objects)::value_type{},"No-focus routing invented an actor");
    bool illegal=false;try{(void)curved::activation_lab_native::focus_canonical_observation(obs,3);}catch(const std::invalid_argument&){illegal=true;}
    require(illegal,"Focus routing accepted an ineligible object");
    // A same-bank discarded selector pass is safe only when every feature
    // coefficient of its focus query is zero, including imaginary components
    // and the None row. Biases may still implement a learned shared scorer.
    for(const auto *graph:{&direct_reduced_typed_graph,&typed_graph}) {
        std::vector<float> weights(2*graph->parameters);
        const auto &query=graph->matrices[graph->pointer_matrix];
        weights[2*(query.weights+query.columns)]=.75f;
        require(curved::activation_lab_native::constant_focus_query(weights,*graph),"Learned constant query bias was rejected");
        for(unsigned row:{0U,typed_object_columns})for(unsigned component:{0U,1U}) {
            const unsigned at=2*(query.weights+row*(query.columns+1)+query.columns-1)+component;
            weights[at]=1.e-30f;
            require(!curved::activation_lab_native::constant_focus_query(weights,*graph),"State-dependent focus query was accepted");
            weights[at]=0;
        }
        require(!curved::activation_lab_native::constant_focus_query(std::span(weights).first(weights.size()-1),*graph),"Wrong query bank shape was accepted");
    }
    {
        std::vector<float> source(2*typed_graph.parameters),destination(2*direct_reduced_typed_graph.parameters,.125f);
        const auto &from=typed_graph.matrices[typed_graph.pointer_matrix],&to=direct_reduced_typed_graph.matrices[direct_reduced_typed_graph.pointer_matrix];
        source[2*(from.weights+from.columns)]=.75f;
        const unsigned count=curved::activation_lab_native::copy_constant_focus_query(destination,direct_reduced_typed_graph,source,typed_graph);
        require(count==157850&&curved::activation_lab_native::constant_focus_query(destination,direct_reduced_typed_graph),"Transferred query has incorrect shape or state dependence");
        const unsigned first=2*to.weights;
        for(unsigned i=0;i<destination.size();++i)require(destination[i]==(i>=first&&i<first+count?source[2*from.weights+i-first]:.125f),"Focus transfer changed body, action/value heads or goal query");
        std::vector<float> biases(2*(typed_object_columns+1));biases[0]=.75f;
        curved::activation_lab_native::install_constant_focus_biases(destination,direct_reduced_typed_graph,biases);
        for(unsigned i=0;i<destination.size();++i)require(destination[i]==(i>=first&&i<first+count?source[2*from.weights+i-first]:.125f),"Query capsule differs from the full-bank transfer");
        source[2*from.weights]=1e-30f;bool rejected=false;
        try{curved::activation_lab_native::copy_constant_focus_query(destination,direct_reduced_typed_graph,source,typed_graph);}catch(const std::invalid_argument&){rejected=true;}
        require(rejected,"Focus transfer accepted a state-dependent source");
    }
    // A known recurrence independently checks the temporal probe's branch
    // history, stage offsets and complete recurrent-state carry.
    activation_dataset::Record probe_record;probe_record.role=1;probe_record.label.focus=0;
    probe_record.observation.objects[0][AutoPresent]=probe_record.observation.objects[0][AutoFocusEligible]=1;
    probe_record.observation.self[AutoLookRateLimit]=1;
    const auto fake_inference=[](std::span<const AutonomousInput> inputs,std::span<AutonomousOutput> outputs){
        for(unsigned branch=0;branch<inputs.size();++branch){outputs[branch]={};outputs[branch].typed_clocked=true;
            float value=inputs[branch].observation.self[AutoPitch];
            for(unsigned stage=0;stage<3;++stage){const unsigned h=2*stage*typed_width,c=2*(typed_state_cells+stage*typed_width);
                value=.75f*inputs[branch].memory[h]+.25f*value;
                outputs[branch].memory[h]=value;outputs[branch].memory[c]=2*value;
            }
            outputs[branch].heads[0]={value,value};
        }
    };
    const auto response=curved::activation_lab::pitch_step_response(probe_record,typed_graph,fake_inference);
    require(response["identical_before_step"]==true&&response["trace"].size()==128,"Step probe lost paired history");
    for(unsigned decision=0;decision<64;++decision)for(const auto &stage:response["trace"][decision]["stages"])
        require(stage["hidden_delta_norm"]==0&&stage["cell_delta_norm"]==0,"Step probe changed a pre-intervention branch");
    for(unsigned at=0;at<3;++at){const double expected=std::array{.05,.0875,.115625}[at];
        const auto &stage=response["trace"][64+at]["stages"][0];
        require(std::abs(stage["hidden_delta_norm"].get<double>()-expected)<1e-7&&
            std::abs(stage["cell_delta_norm"].get<double>()-2*expected)<1e-7,"Step probe lost hidden/cell carry or used wrong stage offsets");
    }
    require(response["summary"][0]["hidden"]["first_offset_at_half_last_sample_norm"]==2&&
        response["summary"][2]["hidden"]["first_offset_at_half_last_sample_norm"].get<unsigned>()>2,"Step probe reported wrong recurrence timing");
    bool nonfinite=false;try{curved::activation_lab::pitch_step_response(probe_record,typed_graph,
        [&](auto inputs,auto outputs){fake_inference(inputs,outputs);outputs[0].memory[0]=std::numeric_limits<float>::quiet_NaN();});
    }catch(const std::runtime_error&){nonfinite=true;}
    require(nonfinite,"Step probe accepted nonfinite recurrent state");
    bool divergent=false;try{curved::activation_lab::pitch_step_response(probe_record,typed_graph,
        [&](auto inputs,auto outputs){fake_inference(inputs,outputs);outputs[1].memory[0]+=.01f;});
    }catch(const std::runtime_error&){divergent=true;}
    require(divergent,"Step probe accepted different pre-intervention histories");
    std::cout<<"typed input view: full="<<typed_input_columns<<" archer-minimal="<<minimal.size()<<" exact values, legal masks, learned-focus routing, permutation invariance and paired recurrence probes passed\n";return 0;
}catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
