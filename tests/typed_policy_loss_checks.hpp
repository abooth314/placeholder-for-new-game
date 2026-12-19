#pragma once
#include "ai/teacher_loss.hpp"
#include <array>
#include <stdexcept>

namespace curved::typed_test {
inline void policy_losses() {
    using namespace combat_ai;
    const auto require=[](bool ok,const char *why) { if(!ok) throw std::runtime_error(why); };
    policy_loss::Categorical<float> winner{0,9};
    for(unsigned i=0;i<3;++i) winner.add(i,i==0?9:-9);
    const double expected=std::log1p(2*std::exp(-18.));
    require(std::abs(winner.loss(9)/expected-1)<2e-7,"CPU action log probability lost the winning tail");

    // Near-agreement example from A Fix for Softmax and Cross-Entropy.
    // Reference values use the exact FP32 inputs and 85-digit arithmetic.
    using policy_loss::teacher_cross_entropy;
    const std::array teacher{2.f,1.f,0.f},student{2.f-1e-7f,1.f+1e-7f,0.f};
    std::array<float,3> g;
    const double loss=teacher_cross_entropy(student,teacher,g);
    require(std::abs(loss-.8323955818399441)<1e-14,"Soft target loss");
    const std::array reference{-4.595504334917698e-8,4.1441901593195265e-8,4.513141755981719e-9};
    for(unsigned i=0;i<3;++i)
        require(std::abs(g[i]/reference[i]-1)<2e-6,"Near-matched teacher lost a gradient or reversed sign");
    require(std::abs(double(g[0])+g[1]+g[2])<4e-15,"Soft target gradients must balance");
    for(float shift:{0.f,64.f}) {
        const std::array same{2.f+shift,1.f+shift,shift};
        teacher_cross_entropy(same,teacher,g);
        require(g==std::array<float,3>{},"Exact agreement and common shifts must produce no drift");
    }
    std::array<float,2> pair;
    teacher_cross_entropy(std::array{1e-25f,0.f},std::array{0.f,0.f},pair);
    require(std::abs(pair[0]/2.5e-26-1)<1e-6 && pair[1]==-pair[0],"Soft gradient below probability precision");
    const double distant=teacher_cross_entropy(std::array{1000.f,-1000.f},std::array{-1000.f,1000.f},pair);
    require(pair[0]==1 && pair[1]==-1 && distant==2000,"Distant teachers must stay finite");
    teacher_cross_entropy(std::array{50.f,0.f},std::array{1000.f,0.f},pair);
    require(std::abs(pair[1]/std::exp(-50.)-1)<1e-6 && pair[0]==-pair[1],"Saturated teacher lost the smaller class");
}
} // namespace curved::typed_test
