#include "ai/typed_policy.hpp"
#include "app/typed_gpu_program.hpp"
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
namespace ai=curved::combat_ai;
unsigned checks=0;
void require(bool value,const char *message){++checks;if(!value)throw std::runtime_error(message);}
template<class F>void rejects(F action,const char *message){bool failed=false;try{action();}catch(const std::invalid_argument&){failed=true;}require(failed,message);}
}
int main(){try {
    static_assert(ai::typed_lab_graphs[0]==ai::reduced_typed_graph);
    static_assert(ai::TypedLayout::real_parameters==31348842);
    static_assert(2*ai::typed_lab_graphs[0].parameters==25049192);
    static_assert(2*ai::typed_lab_graphs[1].parameters==28199016);
    static_assert(2*ai::typed_lab_graphs[2].parameters==31348840);
    for(unsigned stages=1;stages<=3;++stages) {
        const auto &g=ai::typed_lab_graph(stages);auto counts=ai::typed_lab_dense_distributions(g);
        require(g.stage_count==stages&&g.matrix_count==2*stages+3,"Staged graph shape is wrong");
        require(g.clock_count==0&&g.active_state_cells==stages*384,"Staged graph added clocks or wrong state width");
        require(g.final_dense_matrix==2*stages&&g.head_matrix==2*stages+1&&g.pointer_matrix==2*stages+2,"Final projection/readout matrix identities are wrong");
        require(ai::typed_dense_matrix(g,1)==0&&ai::typed_dense_matrix(g,4)==g.final_dense_matrix,"Dense1/Dense4 labels changed with stage count");
        require(g.matrices[g.final_dense_matrix].rows==384&&g.matrices[g.head_matrix].input==g.matrices[g.final_dense_matrix].output,"Heads bypass Dense4");
        counts[0]=ai::TypedActivationDistribution(768,{48,592,0,128,0});
        counts[g.final_dense_matrix]=ai::TypedActivationDistribution(384,{73,91,83,61,76});
        if(stages>=2)counts[ai::typed_dense_matrix(g,2)]=ai::TypedActivationDistribution(512,{128,64,256,32,32});
        if(stages>=3)counts[ai::typed_dense_matrix(g,3)]=ai::TypedActivationDistribution(512,{32,256,64,128,32});
        ai::validate_typed_dense_distributions(g,counts);
        if(stages==3)require(counts[2]->activation(100)!=counts[4]->activation(100),"Same-width middle Dense layers lost independent routing");
        const auto source=curved::typed_gpu_detail::shader_source(ai::TypedClockMode::EveryDecision,ai::TypedActivation::Mixed,g,0,
            false,false,false,1.f,nullptr,&counts,true);
        require(source.find("#define LAB_MATRIX_OPTIMIZERS 1\n")!=std::string::npos,"Lab optimizer mode was not explicit");
        require(source.find("#define DENSE_MATRIX_DISTRIBUTIONS 1\n")!=std::string::npos,"Shader omitted per-matrix routing");
        for(unsigned i=0;i<g.matrix_count;++i)if(counts[i])
            require(source.find("if(matrix_pre=="+std::to_string(g.matrices[i].pre)+"u)")!=std::string::npos,"Shader distribution does not identify its owning matrix");
        auto missing=counts;missing[g.final_dense_matrix].reset();
        rejects([&]{ai::validate_typed_dense_distributions(g,missing);},"Missing Dense4 distribution was accepted");
        auto wrong=counts;wrong[0]=ai::TypedActivationDistribution(384,{96,96,96,48,48});
        rejects([&]{ai::validate_typed_dense_distributions(g,wrong);},"Dense1 width mismatch was accepted");
        auto extra=counts;extra[g.head_matrix]=ai::TypedActivationDistribution(26,{26,0,0,0,0});
        rejects([&]{ai::validate_typed_dense_distributions(g,extra);},"A real readout accepted a Dense activation distribution");
    }
    rejects([]{(void)ai::typed_lab_graph(0);},"Zero recurrent stages accepted");
    rejects([]{(void)ai::typed_lab_graph(4);},"Four recurrent stages accepted");
    auto bad=ai::typed_lab_graph(1);++bad.matrices[0].weights;
    rejects([&]{ai::validate_typed_lab_graph(bad);},"Corrupt graph descriptor accepted");
    const auto old=curved::typed_gpu_detail::shader_source();
    require(old.find("#define LAB_MATRIX_OPTIMIZERS")==std::string::npos&&old.find("#define DENSE_MATRIX_DISTRIBUTIONS")==std::string::npos,"Ordinary shader enabled isolated laboratory controls");
    std::cout<<"typed_growth_manifest_checks="<<checks<<" passed\n";return 0;
}catch(const std::exception &error){std::cerr<<error.what()<<'\n';return 1;}}
