#include "../tools/typed_standardized_readout.hpp"
#include <iostream>

using curved::activation_lab::StandardizedReadout;
namespace ai=curved::combat_ai;
using J=nlohmann::json;
void require(bool ok,const char *message){if(!ok)throw std::runtime_error(message);}
J fixture(){
    J out{{"schema","typed-standardized-readout-v1"},{"mean",std::vector<float>(StandardizedReadout::width,0)},
        {"scale",std::vector<float>(StandardizedReadout::width,1)},{"heads",J::array()}};
    out["mean"][0]=2;out["mean"][1]=-3;out["scale"][0]=2;out["scale"][1]=.5;
    for(auto [row,bias,x,y]:{std::array<float,4>{0,.25f,2,-1},std::array<float,4>{1,-.5f,.25f,.5f},
                           std::array<float,4>{10,-1,-.25f,2},std::array<float,4>{8,3,.75f,-2}}){
        std::vector<float> coefficients(StandardizedReadout::width+1);coefficients[0]=bias;coefficients[1]=x;coefficients[2]=y;
        out["heads"].push_back({{"head_row",unsigned(row)},{"coefficients",coefficients}});
    }
    return out;
}
void rejected(const J &data){bool failed=false;try{(void)StandardizedReadout::load(data);}catch(const std::exception&){failed=true;}require(failed,"Invalid standardized readout admitted");}
int main(){try{
    auto data=fixture();auto mapping=StandardizedReadout::load(data);
    std::array<float,StandardizedReadout::width> features{};features[0]=6;features[1]=-2;
    ai::AutonomousOutput out;out.heads.fill({4,5});out.request_logits.fill(-7);out.memory.fill(.125f);out.focus_logits.fill(2);out.goal_logits.fill(3);
    auto expected=out;expected.heads[0]={2.25f,1};expected.request_logits[ai::AutoPrimary]=2.5f;expected.request_logits[ai::AutoRelease]=.5f;
    mapping.apply(features,out);
    require(out.heads==expected.heads&&out.request_logits==expected.request_logits,"Normalized control/request projections differ from hand-calculated values");
    require(out.memory==expected.memory&&out.focus_logits==expected.focus_logits&&out.goal_logits==expected.goal_logits&&
        out.clock_openness==expected.clock_openness&&out.clock_periods==expected.clock_periods&&out.typed_clocked==expected.typed_clocked,
        "Normalized output heads changed recurrent state, pointers or clocks");
    data["heads"][0]["head_row"]=ai::typed_head_rows-1;rejected(data);data=fixture();
    data["heads"][1]["head_row"]=0;rejected(data);data=fixture();
    data["heads"][0]["coefficients"][1]=8.01;rejected(data);data=fixture();
    data["scale"][0]=0;rejected(data);data=fixture();
    data["mean"].push_back(0);rejected(data);data=fixture();
    data["heads"][0]["coefficients"].erase(data["heads"][0]["coefficients"].end()-1);rejected(data);
    bool failed=false;try{mapping.apply(std::span(features).first(2),out);}catch(const std::invalid_argument&){failed=true;}
    require(failed,"Incorrect GPU feature count admitted");
    std::cout<<"Hand-calculated standardized projections, isolated output mutation, bounds and schema guards passed\n";return 0;
}catch(const std::exception &error){std::cerr<<error.what()<<'\n';return 1;}}
