#include "../tools/typed_growth_diagnostics.hpp"
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace {
namespace detail=curved::typed_growth::growth_diagnostics_detail;
using Complex=std::complex<float>;
unsigned checks=0;
void require(bool value,const char *message){++checks;if(!value)throw std::runtime_error(message);}
void near(double observed,double expected,const char *message){require(std::abs(observed-expected)<1.e-6,message);}
template<class F>void rejects(F action,const char *message){bool failed=false;try{action();}catch(const std::exception&){failed=true;}require(failed,message);}
void identity_and_rotation(){const std::array<Complex,5> values{{{1,0},{0,1},{-1,0},{0,-1},{0,0}}};
    const auto linear=detail::paired_activation(values,values);
    require(linear.at("paired_phase_valid_count")==4&&linear.at("paired_phase_undefined_count")==1,"Identity valid-phase count included zero");
    near(linear.at("phase_change_coherence"),1,"Identity linear phase change lost coherence");
    near(linear.at("mean_angular_drift_radians"),0,"Identity linear phase drift is not zero");
    near(linear.at("mean_absolute_angular_drift_radians"),0,"Identity absolute drift is not zero");
    near(linear.at("exact_zero_output_fraction"),.2,"Identity zero fraction changed");
    near(linear.at("post_magnitude").at("rms"),std::sqrt(.8),"Identity RMS magnitude is wrong");
    require(linear.at("dead_neuron_fraction").is_null(),"One observation falsely identified persistent dead units");
    auto rotated=values;for(auto &value:rotated)value*=Complex{0,1};const auto rotation=detail::paired_activation(values,rotated);
    near(rotation.at("phase_change_coherence"),1,"Uniform rotation coherence is wrong");
    near(rotation.at("mean_angular_drift_radians"),std::numbers::pi/2,"Uniform rotation drift is wrong");
}
void crelu_quadrants(){const std::array<Complex,4> pre{{{1,1},{-1,1},{-1,-1},{1,-1}}};
    // Independent explicit CReLU outputs, rather than calling its implementation.
    const std::array<Complex,4> post{{{1,1},{0,1},{0,0},{1,0}}};const auto result=detail::paired_activation(pre,post);
    require(result.at("pre_phase_valid_count")==4&&result.at("post_phase_valid_count")==3&&result.at("paired_phase_valid_count")==3,"CReLU phase validity counted the annihilated quadrant");
    require(result.at("exact_zero_output_count")==1&&result.at("nonzero_input_suppressed_count")==1,"CReLU zero-output suppression was lost");
    near(result.at("exact_zero_output_fraction"),.25,"CReLU zero fraction is wrong");near(result.at("zero_component_fraction"),.5,"CReLU component zero fraction is wrong");
    near(result.at("pre_magnitude").at("rms"),std::sqrt(2.),"CReLU pre magnitude is wrong");near(result.at("post_magnitude").at("rms"),1,"CReLU post magnitude is wrong");
    near(result.at("phase_change_coherence"),(1+std::sqrt(2.))/3,"CReLU quadrant phase coherence is wrong");
    near(result.at("mean_angular_drift_radians"),0,"Symmetric CReLU drift is biased");
    near(result.at("mean_absolute_angular_drift_radians"),std::numbers::pi/6,"Mean drift concealed CReLU's individual angular changes");
}
void undefined_and_validation(){const std::array<Complex,2> zero{};const auto absent=detail::paired_activation(zero,zero);
    require(absent.at("paired_phase_valid_count")==0&&absent.at("phase_change_coherence").is_null()&&absent.at("mean_angular_drift_radians").is_null(),"Zero phase received an invented angle");
    const auto empty=detail::paired_activation({},{});require(empty.at("units")==0&&empty.at("exact_zero_output_fraction").is_null()&&empty.at("pre_magnitude").at("minimum").is_null(),"Empty activation group lost its undefined denominator");
    const std::array<Complex,2> pre{{{1,0},{1,0}}},post{{{1,0},{-1,0}}};const auto cancelled=detail::paired_activation(pre,post);
    near(cancelled.at("phase_change_coherence"),0,"Opposed phase changes have nonzero coherence");require(cancelled.at("mean_angular_drift_radians").is_null(),"Zero circular resultant received a mean angle");near(cancelled.at("mean_absolute_angular_drift_radians"),std::numbers::pi/2,"Opposed phase drift was discarded");
    rejects([&]{(void)detail::paired_activation(std::span(pre).first(1),post);},"Mismatched paired sizes accepted");
    rejects([&]{(void)detail::paired_activation(pre,post,0);},"Zero phase threshold accepted");
    auto bad=pre;bad[0]={std::numeric_limits<float>::infinity(),0};rejects([&]{(void)detail::paired_activation(bad,post);},"Nonfinite activation accepted");
}
void gates_and_output(){const std::array<Complex,3> logits{{{-8,0},{0,0},{8,0}}};const auto gates=detail::gate_distribution(logits);
    require(gates.at("below_0_01_count")==1&&gates.at("above_0_99_count")==1,"Gate saturation counts are wrong");near(gates.at("sigmoid").at("median"),.5,"Gate midpoint is not one half");near(gates.at("saturation_fraction"),2./3,"Gate saturation fraction is wrong");
    curved::combat_ai::AutonomousOutput cpu,gpu;cpu.typed_clocked=gpu.typed_clocked=true;
    const auto exact=detail::compare_output(cpu,gpu);require(exact.at("within_reference_tolerance"),"Identical outputs differ");
    gpu.heads[0]={.125f,0};gpu.memory[0]=.25f;gpu.focus_logits[0]=.5f;
    const auto mismatch=detail::compare_output(cpu,gpu);near(mismatch.at("heads_max_absolute_error"),.125,"Head error was not isolated");near(mismatch.at("memory_max_absolute_error"),.25,"Memory error was not isolated");near(mismatch.at("maximum_absolute_error"),.5,"Maximum output error is wrong");require(!mismatch.at("within_reference_tolerance").get<bool>(),"Actual output mismatch was hidden");
    gpu.request_logits[0]=std::numeric_limits<float>::quiet_NaN();rejects([&]{(void)detail::compare_output(cpu,gpu);},"Nonfinite actual GPU output accepted");
}
void coefficient_rejections(){namespace ai=curved::combat_ai;ai::TypedGraph graph{};graph.parameters=4;graph.matrix_count=2;
    graph.matrices[0]={0,0,0,0,1,1,ai::TypedMatrixKind::Mixed};graph.matrices[1]={2,0,0,0,1,1,ai::TypedMatrixKind::Real};
    std::array<float,8> accepted{8,0,9,0,-8,0,8,0};auto proposed=accepted;proposed[6]=8.0005f;
    const auto bad=curved::typed_growth::coefficient_validation_diagnostics(proposed,graph,accepted);
    require(!bad.at("valid").get<bool>()&&bad.at("out_of_bound_components")==1&&bad.at("nonfinite_components")==0,"Finite coefficient-bound crossing was not isolated");
    const auto &word=bad.at("violations").at(0);require(word.at("matrix")==1&&word.at("row")==0&&word.at("column")==1&&word.at("bias").get<bool>()&&word.at("previous_value")==8,"Wrong coefficient coordinate/before-value diagnosed");
    require(curved::typed_growth::coefficient_validation_diagnostics(accepted,graph).at("valid").get<bool>(),"Finite raw core bias9 was incorrectly rejected");
    proposed=accepted;proposed[2]=std::numeric_limits<float>::quiet_NaN();const auto nonfinite=curved::typed_growth::coefficient_validation_diagnostics(proposed,graph);
    require(nonfinite.at("nonfinite_components")==1&&nonfinite.at("out_of_bound_components")==0&&nonfinite.at("violations").at(0).at("value")=="NaN","Nonfinite raw bias was hidden or serialized as an ordinary finite value");
}
}
int main(){try{identity_and_rotation();crelu_quadrants();undefined_and_validation();gates_and_output();coefficient_rejections();std::cout<<"typed_growth_diagnostics_checks="<<checks<<" passed; analytical helper cases only, no model/GPU allocation\n";return 0;}
catch(const std::exception &error){std::cerr<<error.what()<<'\n';return 1;}}
